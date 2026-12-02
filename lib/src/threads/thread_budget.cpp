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

#include "azoth/threads/thread_budget.hpp"

#include "azoth/algorithms/fold.hpp"
#include "azoth/core/profiling.hpp"
#include "azoth/core/stl/array.hpp"
#include "azoth/threads/cpu_topology.hpp"

#include <algorithm>
#include <cstdint>

namespace azo
{
	thread_budget make_thread_budget(unsigned concurrency)
	{
		AZO_PROFILE_ZONE("thread::make_thread_budget");
		AZO_PROFILE_ZONE_VALUE(concurrency);
		if (concurrency < 3)
		{
			return {
				.jobs	  = 1,
				.io		  = 1,
				.reserved = 0,
			};
		}

		constexpr azo::array<unsigned, 3> shares{ 90, 5, 5 };

		constexpr unsigned totalShare = azo::ranges::fold_left(shares,
			0U,
			[](unsigned total, unsigned share)
			{
				return total + share;
			});

		struct share_allocation
		{
			unsigned count;
			std::int64_t deficit;
		};

		azo::array<share_allocation, shares.size()> allocations{};

		std::uint64_t assigned = 0;

		std::ranges::transform(shares,
			allocations.begin(),
			[concurrency, &assigned](unsigned share)
			{
				auto const quota = static_cast<std::uint64_t>(concurrency) * share;
				auto const count = std::max(1U, static_cast<unsigned>(quota / totalShare));
				assigned += count;

				return share_allocation{
					.count	 = count,
					.deficit = static_cast<std::int64_t>(quota) - (static_cast<std::int64_t>(count) * totalShare),
				};
			});

		while (assigned < concurrency)
		{
			auto * const neediest = std::ranges::max_element(allocations, {}, &share_allocation::deficit);
			++neediest->count;
			neediest->deficit -= totalShare;
			++assigned;
		}

		while (assigned > concurrency)
		{
			auto * const surplus = std::ranges::min_element(allocations,
				[](const share_allocation & left, const share_allocation & right)
				{
					if (left.count == 1 || right.count == 1)
					{
						return left.count > 1 && right.count == 1;
					}

					return left.deficit < right.deficit;
				});

			--surplus->count;
			surplus->deficit += totalShare;
			--assigned;
		}

		auto const & [jobs, io, reserved] = allocations;

		return {
			.jobs	  = jobs.count,
			.io		  = io.count,
			.reserved = reserved.count,
		};
	}

	thread_budget make_thread_budget(const cpu_topology & topology)
	{
		return make_thread_budget(topology.get_usable_count());
	}
} // namespace azo
