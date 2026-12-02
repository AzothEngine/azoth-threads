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
#include "azoth/threads/cpu_set.hpp"

#include <cstdint>
#include <span>

namespace azo
{
	struct cpu_info
	{
		std::uint16_t id;	 // Logical CPU id for cpu_set. Apple uses the CPU's position in the list.
		std::uint16_t core;	 // Physical core. SMT siblings share one.
		std::uint16_t group; // Windows processor group. Zero elsewhere.
		std::uint16_t tier;	 // Zero is the fastest tier.
	};

	class AZO_THREADS_API cpu_topology
	{
	public:
		// Zero quota means no limit. Ids past the cpu_set capacity and repeated ids are dropped. Tiers are renumbered from zero.
		[[nodiscard]] static cpu_topology from_cpus(std::span<const cpu_info> cpus, unsigned quota = 0) AZO_NOEXCEPT;

		// Only the CPUs the calling thread may run on. Fastest tier first.
		[[nodiscard]] std::span<const cpu_info> get_cpus() const AZO_NOEXCEPT;

		[[nodiscard]] cpu_set get_allowed() const AZO_NOEXCEPT;

		// The CPU to pin the index-th thread to. Empty past the count so that thread stays unpinned.
		[[nodiscard]] cpu_set get_pin(unsigned index) const AZO_NOEXCEPT;

		[[nodiscard]] unsigned get_count() const AZO_NOEXCEPT;

		[[nodiscard]] unsigned get_tier_count() const AZO_NOEXCEPT;

		[[nodiscard]] unsigned get_count_in_tier(unsigned tier) const AZO_NOEXCEPT;

		// The count capped by a container CPU quota and never zero. Size pools from this.
		[[nodiscard]] unsigned get_usable_count() const AZO_NOEXCEPT;

	private:
		azo::array<cpu_info, cpu_set::Capacity> m_cpus{};
		unsigned m_count{ 0 };
		unsigned m_tierCount{ 0 };
		unsigned m_quota{ 0 };
	};

	// Reads the OS on every call because a mask can change. Needs about 40 KB of stack so keep it off small fibers.
	[[nodiscard]] AZO_THREADS_API cpu_topology query_cpu_topology() AZO_NOEXCEPT;
} // namespace azo
