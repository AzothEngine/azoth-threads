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

#if AZOTH_OS_WINDOWS

	#include "azoth/core/profiling.hpp"
	#include "azoth/core/stl/array.hpp"
	#include "azoth/threads/cpu_set.hpp"
	#include "azoth/threads/cpu_topology.hpp"

	#include "cpu_topology_parse.hpp"

	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include "azoth/core/platform/win32/windows.hpp"

	#include <cstddef>
	#include <cstdint>
	#include <span>

namespace azo::detail_thread
{
	namespace
	{
		constexpr unsigned CpusPerGroup = 64;

		// The process mask only means something while the process sits in one processor group.
		struct process_restriction
		{
			bool active{ false };
			USHORT group{ 0 };
			DWORD_PTR mask{ 0 };

			[[nodiscard]] bool allows(USHORT cpuGroup, unsigned bit) const AZO_NOEXCEPT
			{
				return !active || (cpuGroup == group && (mask & (static_cast<DWORD_PTR>(1) << bit)) != 0);
			}
		};

		[[nodiscard]] process_restriction read_process_restriction() AZO_NOEXCEPT
		{
			process_restriction restriction;
			azo::array<USHORT, 64> groups{};
			auto groupCount		 = static_cast<USHORT>(groups.size());
			DWORD_PTR systemMask = 0;
			if (::GetProcessGroupAffinity(::GetCurrentProcess(), &groupCount, groups.data()) != 0 && groupCount == 1 &&
				::GetProcessAffinityMask(::GetCurrentProcess(), &restriction.mask, &systemMask) != 0)
			{
				restriction.active = true;
				restriction.group  = groups[0];
			}

			return restriction;
		}
	} // namespace

	cpu_topology read_native_cpu_topology() AZO_NOEXCEPT
	{
		AZO_PROFILE_ZONE("thread::read_native_cpu_topology");
		ULONG needed = 0;
		::GetSystemCpuSetInformation(nullptr, 0, &needed, ::GetCurrentProcess(), 0);
		if (needed == 0)
		{
			return {};
		}

		// VirtualAlloc keeps the query off the C++ heap so it cannot throw.
		void * const raw = ::VirtualAlloc(nullptr, needed, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
		if (raw == nullptr)
		{
			return {};
		}

		azo::array<cpu_info, cpu_set::Capacity> cpus{};
		azo::array<unsigned, cpu_set::Capacity> speeds{};
		unsigned count = 0;
		if (::GetSystemCpuSetInformation(static_cast<PSYSTEM_CPU_SET_INFORMATION>(raw), needed, &needed, ::GetCurrentProcess(), 0) != 0)
		{
			process_restriction const restriction = read_process_restriction();
			const auto * const bytes			  = static_cast<const std::byte *>(raw);
			for (ULONG offset = 0; offset < needed;)
			{
				// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the buffer is a run of variable-size records.
				const auto * const entry = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION *>(bytes + offset);
				if (entry->Size == 0)
				{
					break;
				}

				offset += entry->Size;

				if (entry->Type != CpuSetInformation)
				{
					continue;
				}

				// A logical CPU id is its processor group times 64 plus its index in that group.
				unsigned const id = (entry->CpuSet.Group * CpusPerGroup) + entry->CpuSet.LogicalProcessorIndex;
				if (id >= cpu_set::Capacity || count == cpus.size() || !restriction.allows(entry->CpuSet.Group, entry->CpuSet.LogicalProcessorIndex))
				{
					continue;
				}

				cpus[count] = {
					.id	   = static_cast<std::uint16_t>(id),
					.core  = static_cast<std::uint16_t>((entry->CpuSet.Group * CpusPerGroup) + entry->CpuSet.CoreIndex),
					.group = entry->CpuSet.Group,
					.tier  = 0,
				};

				speeds[count] = entry->CpuSet.EfficiencyClass;
				++count;
			}
		}

		::VirtualFree(raw, 0, MEM_RELEASE);

		// A higher efficiency class is a faster core.
		assign_tiers_by_speed(std::span{ cpus }.first(count), std::span<const unsigned>{ speeds }.first(count));

		return cpu_topology::from_cpus(std::span<const cpu_info>{ cpus }.first(count));
	}
} // namespace azo::detail_thread

#endif
