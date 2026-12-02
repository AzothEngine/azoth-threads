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

#include <bit>
#include <cstddef>
#include <cstdint>

namespace azo
{
	class cpu_set
	{
	public:
		static constexpr unsigned Capacity = 1024;

		constexpr bool add(unsigned cpu) AZO_NOEXCEPT
		{
			if (cpu >= Capacity)
			{
				return false;
			}

			m_words[cpu / BitsPerWord] |= bitOf(cpu);

			return true;
		}

		constexpr void remove(unsigned cpu) AZO_NOEXCEPT
		{
			if (cpu < Capacity)
			{
				m_words[cpu / BitsPerWord] &= ~bitOf(cpu);
			}
		}

		[[nodiscard]] constexpr bool has(unsigned cpu) const AZO_NOEXCEPT
		{
			return cpu < Capacity && (m_words[cpu / BitsPerWord] & bitOf(cpu)) != 0;
		}

		[[nodiscard]] constexpr unsigned get_count() const AZO_NOEXCEPT
		{
			unsigned count = 0;
			for (std::uint64_t const word : m_words)
			{
				count += static_cast<unsigned>(std::popcount(word));
			}

			return count;
		}

		[[nodiscard]] constexpr bool is_empty() const AZO_NOEXCEPT
		{
			for (std::uint64_t const word : m_words)
			{
				if (word != 0)
				{
					return false;
				}
			}

			return true;
		}

		[[nodiscard]] static constexpr cpu_set single(unsigned cpu) AZO_NOEXCEPT
		{
			cpu_set cpus;
			cpus.add(cpu);

			return cpus;
		}

		[[nodiscard]] friend constexpr bool operator==(const cpu_set &, const cpu_set &) AZO_NOEXCEPT = default;

	private:
		static constexpr unsigned BitsPerWord = 64;

		[[nodiscard]] static constexpr std::uint64_t bitOf(unsigned cpu) AZO_NOEXCEPT
		{
			return std::uint64_t{ 1 } << (cpu % BitsPerWord);
		}

		azo::array<std::uint64_t, Capacity / BitsPerWord> m_words{};
	};
} // namespace azo
