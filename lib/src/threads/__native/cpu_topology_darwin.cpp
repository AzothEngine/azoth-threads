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

#if AZOTH_OS_APPLE

	#include "azoth/core/profiling.hpp"
	#include "azoth/core/stl/array.hpp"
	#include "azoth/threads/cpu_set.hpp"
	#include "azoth/threads/cpu_topology.hpp"

	#include "cpu_topology_parse.hpp"

	#include <sys/sysctl.h>

	#include <algorithm>
	#include <cstddef>
	#include <cstdint>
	#include <span>
	#include <string_view>

namespace azo::detail_thread
{
	namespace
	{
		[[nodiscard]] unsigned read_sysctl(const char * name) AZO_NOEXCEPT
		{
			int value		 = 0;
			std::size_t size = sizeof(value);

			return sysctlbyname(name, &value, &size, nullptr, 0) == 0 && value > 0 ? static_cast<unsigned>(value) : 0;
		}

		[[nodiscard]] unsigned read_perf_level(unsigned level, std::string_view leaf) AZO_NOEXCEPT
		{
			path_buffer name;
			name.append("hw.perflevel").append(level).append(".").append(leaf);

			return read_sysctl(name.c_str());
		}
	} // namespace

	// macOS has no affinity mask so every CPU is allowed. Performance level zero is the fastest.
	cpu_topology read_native_cpu_topology() AZO_NOEXCEPT
	{
		AZO_PROFILE_ZONE("thread::read_native_cpu_topology");
		azo::array<perf_level, 16> levels{};
		unsigned const count = std::min(read_sysctl("hw.nperflevels"), static_cast<unsigned>(levels.size()));
		for (unsigned level = 0; level < count; ++level)
		{
			levels[level] = { read_perf_level(level, "logicalcpu"), read_perf_level(level, "physicalcpu") };
		}

		perf_level const whole{ read_sysctl("hw.logicalcpu"), read_sysctl("hw.physicalcpu") };
		cpu_list const list = make_cpu_list(std::span<const perf_level>{ levels }.first(count), whole);

		return cpu_topology::from_cpus(std::span<const cpu_info>{ list.cpus }.first(list.count));
	}
} // namespace azo::detail_thread

#endif
