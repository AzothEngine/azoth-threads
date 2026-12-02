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

#include "azoth/threads/cpu_topology.hpp"

#include "azoth/base/config/platform.hpp"
#include "azoth/core/profiling.hpp"
#include "azoth/threads/cpu_set.hpp"

#include "__native/cpu_topology_parse.hpp"

#include <algorithm>
#include <cstdint>
#include <span>
#include <thread>

namespace azo
{
	cpu_topology cpu_topology::from_cpus(std::span<const cpu_info> cpus, unsigned quota) AZO_NOEXCEPT
	{
		AZO_PROFILE_ZONE("cpu_topology::from_cpus");
		AZO_PROFILE_ZONE_VALUE(cpus.size());
		cpu_topology topology;
		topology.m_quota = quota;
		cpu_set seen;
		for (const cpu_info & cpu : cpus)
		{
			if (!seen.has(cpu.id) && seen.add(cpu.id))
			{
				topology.m_cpus[topology.m_count++] = cpu;
			}
		}

		std::span<cpu_info> const kept = std::span{ topology.m_cpus }.first(topology.m_count);
		std::ranges::sort(kept,
			[](const cpu_info & left, const cpu_info & right)
			{
				return left.tier != right.tier ? left.tier < right.tier : left.id < right.id;
			});

		std::uint16_t written = 0;
		for (cpu_info & cpu : kept)
		{
			if (topology.m_tierCount == 0 || cpu.tier != written)
			{
				written = cpu.tier;
				++topology.m_tierCount;
			}

			cpu.tier = static_cast<std::uint16_t>(topology.m_tierCount - 1);
		}

		return topology;
	}

	std::span<const cpu_info> cpu_topology::get_cpus() const AZO_NOEXCEPT
	{
		return std::span<const cpu_info>{ m_cpus }.first(m_count);
	}

	cpu_set cpu_topology::get_pin(unsigned const index) const AZO_NOEXCEPT
	{
		return index < m_count ? cpu_set::single(m_cpus[index].id) : cpu_set{};
	}

	unsigned cpu_topology::get_count() const AZO_NOEXCEPT
	{
		return m_count;
	}

	unsigned cpu_topology::get_tier_count() const AZO_NOEXCEPT
	{
		return m_tierCount;
	}

	cpu_set cpu_topology::get_allowed() const AZO_NOEXCEPT
	{
		cpu_set allowed;
		for (const cpu_info & cpu : get_cpus())
		{
			allowed.add(cpu.id);
		}

		return allowed;
	}

	unsigned cpu_topology::get_count_in_tier(unsigned tier) const AZO_NOEXCEPT
	{
		unsigned count = 0;
		for (const cpu_info & cpu : get_cpus())
		{
			count += cpu.tier == tier ? 1U : 0U;
		}

		return count;
	}

	unsigned cpu_topology::get_usable_count() const AZO_NOEXCEPT
	{
		unsigned const capped = m_quota == 0 ? m_count : std::min(m_count, m_quota);

		return std::max(capped, 1U);
	}

#if !AZOTH_OS_APPLE && !AZOTH_OS_LINUX && !AZOTH_OS_WINDOWS
	cpu_topology detail_thread::read_native_cpu_topology() AZO_NOEXCEPT
	{
		return {};
	}
#endif

	cpu_topology query_cpu_topology() AZO_NOEXCEPT
	{
		AZO_PROFILE_ZONE("thread::query_cpu_topology");
		cpu_topology native = detail_thread::read_native_cpu_topology();
		if (native.get_count() != 0)
		{
			return native;
		}

		return detail_thread::make_flat_cpu_topology(std::thread::hardware_concurrency());
	}
} // namespace azo
