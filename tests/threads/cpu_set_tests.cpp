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

#include "azoth/threads/cpu_set.hpp"

#include <gtest/gtest.h>

namespace azo
{
	namespace
	{
		TEST(CpuSet, StartsEmpty)
		{
			constexpr cpu_set cpus;
			EXPECT_TRUE(cpus.is_empty());
			EXPECT_EQ(cpus.get_count(), 0u);
			EXPECT_FALSE(cpus.has(0));
		}

		TEST(CpuSet, AddsAndRemovesAcrossWordBoundaries)
		{
			cpu_set cpus;
			EXPECT_TRUE(cpus.add(0));
			EXPECT_TRUE(cpus.add(63));
			EXPECT_TRUE(cpus.add(64));
			EXPECT_TRUE(cpus.add(cpu_set::Capacity - 1));
			EXPECT_EQ(cpus.get_count(), 4u);
			EXPECT_TRUE(cpus.has(63));
			EXPECT_TRUE(cpus.has(64));
			EXPECT_FALSE(cpus.has(65));

			cpus.remove(63);
			EXPECT_FALSE(cpus.has(63));
			EXPECT_TRUE(cpus.has(64));
			EXPECT_EQ(cpus.get_count(), 3u);
		}

		TEST(CpuSet, AddingTwiceCountsOnce)
		{
			cpu_set cpus;
			EXPECT_TRUE(cpus.add(7));
			EXPECT_TRUE(cpus.add(7));
			EXPECT_EQ(cpus.get_count(), 1u);
		}

		TEST(CpuSet, RejectsACpuPastTheCapacity)
		{
			cpu_set cpus;
			EXPECT_FALSE(cpus.add(cpu_set::Capacity));
			EXPECT_TRUE(cpus.is_empty());
			EXPECT_FALSE(cpus.has(cpu_set::Capacity));
			cpus.remove(cpu_set::Capacity);
			EXPECT_TRUE(cpu_set::single(cpu_set::Capacity).is_empty());
		}

		TEST(CpuSet, SingleHoldsOneCpu)
		{
			constexpr cpu_set cpus = cpu_set::single(5);
			EXPECT_EQ(cpus.get_count(), 1u);
			EXPECT_TRUE(cpus.has(5));
			EXPECT_EQ(cpus, cpu_set::single(5));
			EXPECT_NE(cpus, cpu_set::single(6));
		}
	} // namespace
} // namespace azo
