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

#include "azoth/base/config/platform.hpp"

#if AZOTH_OS_LINUX

	#include "azoth/core/profiling.hpp"
	#include "azoth/core/stl/array.hpp"
	#include "azoth/threads/cpu_set.hpp"
	#include "azoth/threads/cpu_topology.hpp"

	#include "cpu_topology_parse.hpp"

	#include <fcntl.h>
	#include <sched.h>
	#include <unistd.h>

	#include <algorithm>
	#include <cerrno>
	#include <charconv>
	#include <cstddef>
	#include <cstdint>
	#include <span>
	#include <string_view>

namespace azo::detail_thread
{
	namespace
	{
		constexpr std::string_view CpuRoot	  = "/sys/devices/system/cpu/cpu";
		constexpr std::string_view CgroupRoot = "/sys/fs/cgroup";

		// Reads a small file into buffer. Empty when it cannot be opened or read.
		[[nodiscard]] std::string_view read_file(const char * path, std::span<char> buffer) AZO_NOEXCEPT
		{
			int const file = open(path, O_RDONLY | O_CLOEXEC);
			if (file < 0)
			{
				return {};
			}

			std::size_t size = 0;
			while (size < buffer.size())
			{
				std::span<char> const rest = buffer.subspan(size);
				ssize_t const got		   = read(file, rest.data(), rest.size());
				if (got < 0 && errno == EINTR)
				{
					continue;
				}

				if (got <= 0)
				{
					break;
				}

				size += static_cast<std::size_t>(got);
			}

			close(file);

			return { buffer.data(), size };
		}

		[[nodiscard]] bool read_number(const char * path, unsigned & value) AZO_NOEXCEPT
		{
			azo::array<char, 32> buffer{};
			std::string_view text = trim_trailing_space(read_file(path, buffer));

			return take_number(text, value) && text.empty();
		}

		// SMT siblings share the lowest CPU id among them as their core.
		[[nodiscard]] std::uint16_t read_core(unsigned cpu) AZO_NOEXCEPT
		{
			path_buffer path;
			path.append(CpuRoot).append(cpu).append("/topology/thread_siblings_list");

			azo::array<char, 256> buffer{};
			cpu_set siblings;
			if (parse_cpu_list(read_file(path.c_str(), buffer), siblings))
			{
				for (unsigned sibling = 0; sibling < cpu; ++sibling)
				{
					if (siblings.has(sibling))
					{
						return static_cast<std::uint16_t>(sibling);
					}
				}
			}

			return static_cast<std::uint16_t>(cpu);
		}

		[[nodiscard]] unsigned read_cgroup_v2_quota() AZO_NOEXCEPT
		{
			azo::array<char, 4096> cgroups{};
			std::string_view group = find_cgroup_v2_path(read_file("/proc/self/cgroup", cgroups));

			// A limit on any ancestor applies so the tightest one wins.
			unsigned tightest = 0;
			for (; !group.empty(); group = parent_cgroup(group))
			{
				path_buffer path;
				path.append(CgroupRoot).append(group).append(group.back() == '/' ? "cpu.max" : "/cpu.max");

				azo::array<char, 64> buffer{};
				unsigned const quota = parse_cpu_max(read_file(path.c_str(), buffer));
				if (quota != 0 && (tightest == 0 || quota < tightest))
				{
					tightest = quota;
				}
			}

			return tightest;
		}

		[[nodiscard]] unsigned read_cgroup_v1_quota() AZO_NOEXCEPT
		{
			azo::array<char, 32> quotaText{};
			azo::array<char, 32> periodText{};
			std::string_view quota	= trim_trailing_space(read_file("/sys/fs/cgroup/cpu/cpu.cfs_quota_us", quotaText));
			std::string_view period = trim_trailing_space(read_file("/sys/fs/cgroup/cpu/cpu.cfs_period_us", periodText));

			std::int64_t quotaValue	 = 0;
			std::int64_t periodValue = 0;
			if (!take_number(quota, quotaValue) || !take_number(period, periodValue))
			{
				return 0;
			}

			return quota_to_cpus(quotaValue, periodValue);
		}
	} // namespace

	cpu_topology read_native_cpu_topology() AZO_NOEXCEPT
	{
		AZO_PROFILE_ZONE("thread::read_native_cpu_topology");
		cpu_set_t mask;
		CPU_ZERO(&mask);
		if (sched_getaffinity(0, sizeof(cpu_set_t), &mask) != 0)
		{
			return {};
		}

		// Hybrid x86 kernels list the efficiency cores here. Arm kernels report a capacity per CPU instead.
		azo::array<char, 256> atomText{};
		cpu_set atomCores;
		bool const hasAtomCores = parse_cpu_list(read_file("/sys/devices/cpu_atom/cpus", atomText), atomCores) && !atomCores.is_empty();

		azo::array<cpu_info, cpu_set::Capacity> cpus{};
		azo::array<unsigned, cpu_set::Capacity> speeds{};
		unsigned count = 0;
		for (unsigned cpu = 0; cpu < cpu_set::Capacity && cpu < CPU_SETSIZE; ++cpu)
		{
			if (!CPU_ISSET(cpu, &mask))
			{
				continue;
			}

			path_buffer capacityPath;
			capacityPath.append(CpuRoot).append(cpu).append("/cpu_capacity");
			unsigned speed = 0;
			if (!read_number(capacityPath.c_str(), speed) && hasAtomCores)
			{
				speed = atomCores.has(cpu) ? 1 : 2;
			}

			cpus[count] = {
				.id	   = static_cast<std::uint16_t>(cpu),
				.core  = read_core(cpu),
				.group = 0,
				.tier  = 0,
			};

			speeds[count] = speed;
			++count;
		}

		assign_tiers_by_speed(std::span{ cpus }.first(count), std::span<const unsigned>{ speeds }.first(count));

		unsigned quota = read_cgroup_v2_quota();
		if (quota == 0)
		{
			quota = read_cgroup_v1_quota();
		}

		return cpu_topology::from_cpus(std::span<const cpu_info>{ cpus }.first(count), quota);
	}
} // namespace azo::detail_thread

#endif
