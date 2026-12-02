// Copyright (c) 2026 Ian Pike.
// SPDX-License-Identifier: LicenseRef-Azoth-Public-1.0 OR LicenseRef-Azoth-Commercial
//
// Licensed under the Azoth Public License, Version 1.0 (the "License"). You may
// not use this file except in compliance with the License. You may obtain a copy
// of the License in LICENSES/LicenseRef-Azoth-Public-1.0.txt or in a LICENSE
// file at the root of the repository or package that contains this file.
//
// Unless a Commercial License covers it, copying, modifying, distributing,
// deploying, installing, or running this file, or Training an AI System on it,
// with notice of the License accepts the License as its Section 8 provides. The
// License allows noncommercial use only, requires everything built from this
// file, including trained models and their weights, to be shared under the
// License with its source, and forbids Military Use and License Washing. Text
// and data mining of this file is reserved under Section 11.5 of the License.
//
// This file is provided "AS IS", WITHOUT WARRANTY OF ANY KIND. See the License
// for the terms governing it.
//
// Commercial licensing: ianpike98cs@gmail.com.

#pragma once

#include "azoth/base/pp/noexcept.hpp"
#include "azoth/core/stl/array.hpp"
#include "azoth/core/ascii.hpp"
#include "azoth/threads/cpu_set.hpp"
#include "azoth/threads/cpu_topology.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <string_view>
#include <system_error>

namespace azo::detail_thread
{
	using ascii::trim_trailing_space;

	// Reads leading decimal digits off text. False when there are none or the value overflows.
	template <typename Integer>
	[[nodiscard]] bool take_number(std::string_view & text, Integer & value) AZO_NOEXCEPT
	{
		const char * const begin = std::to_address(text.begin());
		const char * const end	 = std::to_address(text.end());
		if (begin == end || !ascii::is_digit(*begin))
		{
			return false;
		}

		const std::from_chars_result parsed = std::from_chars(begin, end, value);
		if (parsed.ec != std::errc{})
		{
			return false;
		}

		text.remove_prefix(static_cast<std::size_t>(parsed.ptr - begin));

		return true;
	}

	// Parses a kernel CPU list such as 0-3,8-11. Ids past the capacity are dropped.
	[[nodiscard]] inline bool parse_cpu_list(std::string_view text, cpu_set & cpus) AZO_NOEXCEPT
	{
		text = trim_trailing_space(text);
		while (!text.empty())
		{
			unsigned first = 0;
			if (!take_number(text, first))
			{
				return false;
			}

			unsigned last = first;
			if (!text.empty() && text.front() == '-')
			{
				text.remove_prefix(1);
				if (!take_number(text, last) || last < first)
				{
					return false;
				}
			}

			for (unsigned cpu = first; cpu <= last && cpu < cpu_set::Capacity; ++cpu)
			{
				cpus.add(cpu);
			}

			if (text.empty())
			{
				return true;
			}

			if (text.front() != ',' || text.size() == 1)
			{
				return false;
			}

			text.remove_prefix(1);
		}

		return true;
	}

	// Whole CPUs a CFS quota allows, rounded up. Zero means no limit.
	[[nodiscard]] constexpr unsigned quota_to_cpus(std::int64_t quota, std::int64_t period) AZO_NOEXCEPT
	{
		if (quota <= 0 || period <= 0)
		{
			return 0;
		}

		std::int64_t const cpus = (quota / period) + (quota % period == 0 ? 0 : 1);

		return cpus > std::numeric_limits<unsigned>::max() ? std::numeric_limits<unsigned>::max() : static_cast<unsigned>(cpus);
	}

	// Parses a cgroup v2 cpu.max line. Zero means no limit.
	[[nodiscard]] inline unsigned parse_cpu_max(std::string_view text) AZO_NOEXCEPT
	{
		text = trim_trailing_space(text);

		std::int64_t quota	= 0;
		std::int64_t period = 0;

		if (!take_number(text, quota) || text.empty() || text.front() != ' ')
		{
			return 0;
		}

		text.remove_prefix(1);
		if (!take_number(text, period) || !text.empty())
		{
			return 0;
		}

		return quota_to_cpus(quota, period);
	}

	// The unified hierarchy path in /proc/self/cgroup text. Empty when there is none.
	[[nodiscard]] constexpr std::string_view find_cgroup_v2_path(std::string_view text) AZO_NOEXCEPT
	{
		constexpr std::string_view unifiedPrefix = "0::";
		while (!text.empty())
		{
			std::size_t const lineEnd	= text.find('\n');
			std::string_view const line = text.substr(0, lineEnd);
			if (line.starts_with(unifiedPrefix))
			{
				return line.substr(unifiedPrefix.size());
			}

			if (lineEnd == std::string_view::npos)
			{
				break;
			}

			text.remove_prefix(lineEnd + 1);
		}

		return {};
	}

	// Gives tier zero to the highest speed. Equal speeds share a tier.
	inline void assign_tiers_by_speed(std::span<cpu_info> cpus, std::span<const unsigned> speeds) AZO_NOEXCEPT
	{
		std::uint16_t tier = 0;
		bool bounded	   = false;
		unsigned bound	   = 0;
		for (;;)
		{
			bool found		 = false;
			unsigned fastest = 0;
			for (std::size_t index = 0; index < cpus.size(); ++index)
			{
				if ((!bounded || speeds[index] < bound) && (!found || speeds[index] > fastest))
				{
					fastest = speeds[index];
					found	= true;
				}
			}

			if (!found)
			{
				return;
			}

			for (std::size_t index = 0; index < cpus.size(); ++index)
			{
				if (speeds[index] == fastest)
				{
					cpus[index].tier = tier;
				}
			}

			bound	= fastest;
			bounded = true;
			++tier;
		}
	}

	// A null-terminated string built without the heap. Overflow leaves it empty.
	class path_buffer
	{
	public:
		path_buffer & append(std::string_view text) AZO_NOEXCEPT
		{
			if (m_overflowed || text.size() >= m_text.size() - m_size)
			{
				m_overflowed = true;
				return *this;
			}

			std::ranges::copy(text, std::span{ m_text }.subspan(m_size).begin());
			m_size += text.size();

			return *this;
		}

		path_buffer & append(unsigned value) AZO_NOEXCEPT
		{
			azo::array<char, 10> digits{};
			const char * const end = std::to_chars(digits.begin(), digits.end(), value).ptr;

			return append(std::string_view{ digits.cbegin(), end });
		}

		[[nodiscard]] const char * c_str() AZO_NOEXCEPT
		{
			m_text[m_overflowed ? 0 : m_size] = '\0';

			return m_text.data();
		}

	private:
		azo::array<char, 512> m_text{};
		std::size_t m_size{ 0 };
		bool m_overflowed{ false };
	};

	// The parent of a cgroup path. Empty when there is none.
	[[nodiscard]] constexpr std::string_view parent_cgroup(std::string_view group) AZO_NOEXCEPT
	{
		std::size_t const parentEnd = group.rfind('/');
		if (group == "/" || parentEnd == std::string_view::npos)
		{
			return {};
		}

		return parentEnd == 0 ? std::string_view{ "/" } : group.substr(0, parentEnd);
	}

	struct perf_level
	{
		unsigned logical;
		unsigned physical;
	};

	struct cpu_list
	{
		azo::array<cpu_info, cpu_set::Capacity> cpus{};
		unsigned count{ 0 };
		unsigned core_count{ 0 };
	};

	// Appends one performance level. SMT siblings share a core when the counts divide evenly.
	inline void append_perf_level(cpu_list & list, perf_level level, unsigned tier) AZO_NOEXCEPT
	{
		bool const even				  = level.physical != 0 && level.logical != 0 && level.logical % level.physical == 0;
		unsigned const threadsPerCore = even ? level.logical / level.physical : 1;
		for (unsigned index = 0; index < level.logical && list.count < list.cpus.size(); ++index)
		{
			list.cpus[list.count] = {
				.id	   = static_cast<std::uint16_t>(list.count),
				.core  = static_cast<std::uint16_t>(list.core_count + (index / threadsPerCore)),
				.group = 0,
				.tier  = static_cast<std::uint16_t>(tier),
			};
			++list.count;
		}

		list.core_count += level.logical / threadsPerCore;
	}

	// Level zero is the fastest. The whole machine stands in when no level reports a CPU.
	[[nodiscard]] inline cpu_list make_cpu_list(std::span<const perf_level> levels, perf_level whole) AZO_NOEXCEPT
	{
		cpu_list list;
		for (unsigned tier = 0; tier < levels.size(); ++tier)
		{
			append_perf_level(list, levels[tier], tier);
		}

		if (list.count == 0)
		{
			append_perf_level(list, whole, 0);
		}

		return list;
	}

	// Every hardware thread as one tier. Used when the platform reader finds nothing.
	[[nodiscard]] inline cpu_topology make_flat_cpu_topology(unsigned hardware) AZO_NOEXCEPT
	{
		unsigned const count = std::clamp(hardware, 1U, cpu_set::Capacity);
		azo::array<cpu_info, cpu_set::Capacity> cpus{};
		for (unsigned id = 0; id < count; ++id)
		{
			cpus[id].id	  = static_cast<std::uint16_t>(id);
			cpus[id].core = static_cast<std::uint16_t>(id);
		}

		return cpu_topology::from_cpus(std::span<const cpu_info>{ cpus }.first(count));
	}

	// The platform reader behind query_cpu_topology. An empty result makes the caller fall back.
	[[nodiscard]] cpu_topology read_native_cpu_topology() AZO_NOEXCEPT;
} // namespace azo::detail_thread
