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
#include "azoth/core/stl/array.hpp"
#include "azoth/threads/cpu_set.hpp"
#include "azoth/threads/cpu_topology.hpp"
#include "azoth/threads/thread.hpp"
#include "azoth/threads/thread_budget.hpp"

#include "__native/cpu_topology_parse.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <span>
#include <string_view>

#if AZOTH_OS_APPLE
	#include <sys/sysctl.h>
#endif

namespace azo
{
	namespace
	{
		[[nodiscard]] constexpr cpu_info make_cpu(std::uint16_t id, std::uint16_t core, std::uint16_t tier)
		{
			return {
				.id	   = id,
				.core  = core,
				.group = 0,
				.tier  = tier,
			};
		}

		void expect_same_budget(const thread_budget & actual, const thread_budget & expected)
		{
			EXPECT_EQ(actual.jobs, expected.jobs);
			EXPECT_EQ(actual.io, expected.io);
			EXPECT_EQ(actual.reserved, expected.reserved);
		}

		TEST(CpuListParser, ReadsSinglesAndRanges)
		{
			cpu_set cpus;
			ASSERT_TRUE(detail_thread::parse_cpu_list("0-3,8-11,15\n", cpus));
			EXPECT_EQ(cpus.get_count(), 9u);
			EXPECT_TRUE(cpus.has(0));
			EXPECT_TRUE(cpus.has(3));
			EXPECT_FALSE(cpus.has(4));
			EXPECT_TRUE(cpus.has(8));
			EXPECT_TRUE(cpus.has(11));
			EXPECT_TRUE(cpus.has(15));
		}

		TEST(CpuListParser, AcceptsAnEmptyList)
		{
			cpu_set cpus;
			EXPECT_TRUE(detail_thread::parse_cpu_list("\n", cpus));
			EXPECT_TRUE(cpus.is_empty());
		}

		TEST(CpuListParser, RejectsMalformedText)
		{
			for (std::string_view const text : { "3-", "-3", "a", "1,,2", "1,", "4-2", "1 2", "0x3" })
			{
				cpu_set cpus;
				EXPECT_FALSE(detail_thread::parse_cpu_list(text, cpus)) << text;
			}
		}

		TEST(CpuListParser, DropsCpusPastTheCapacity)
		{
			cpu_set cpus;
			EXPECT_TRUE(detail_thread::parse_cpu_list("1022-1030,5000", cpus));
			EXPECT_EQ(cpus.get_count(), 2u);
			EXPECT_TRUE(cpus.has(1023));
		}

		TEST(CgroupQuota, ReadsCpuMax)
		{
			EXPECT_EQ(detail_thread::parse_cpu_max("max 100000\n"), 0u);
			EXPECT_EQ(detail_thread::parse_cpu_max("200000 100000\n"), 2u);
			EXPECT_EQ(detail_thread::parse_cpu_max("150000 100000\n"), 2u);
			EXPECT_EQ(detail_thread::parse_cpu_max("50000 100000\n"), 1u);
			EXPECT_EQ(detail_thread::parse_cpu_max("1 100000"), 1u);
		}

		TEST(CgroupQuota, TreatsBadTextAsNoLimit)
		{
			for (std::string_view const text : { "", "garbage", "200000", "200000 0", "-1 100000", "200000 x", "0 100000" })
			{
				EXPECT_EQ(detail_thread::parse_cpu_max(text), 0u) << text;
			}
		}

		TEST(CgroupQuota, RoundsAPartialCpuUp)
		{
			EXPECT_EQ(detail_thread::quota_to_cpus(250000, 100000), 3u);
			EXPECT_EQ(detail_thread::quota_to_cpus(-1, 100000), 0u);
			EXPECT_EQ(detail_thread::quota_to_cpus(100000, 0), 0u);
		}

		TEST(CgroupQuota, SaturatesAQuotaPastTheUnsignedRange)
		{
			EXPECT_EQ(detail_thread::quota_to_cpus(4294967296000, 1000), std::numeric_limits<unsigned>::max());
			EXPECT_EQ(detail_thread::quota_to_cpus(4294967297000, 1000), std::numeric_limits<unsigned>::max());
		}

		TEST(CgroupPath, FindsTheUnifiedHierarchyLine)
		{
			EXPECT_EQ(detail_thread::find_cgroup_v2_path("12:cpu,cpuacct:/legacy\n0::/user.slice/app.scope\n"), "/user.slice/app.scope");
			EXPECT_EQ(detail_thread::find_cgroup_v2_path("0::/\n"), "/");
			EXPECT_EQ(detail_thread::find_cgroup_v2_path("0::/no-newline"), "/no-newline");
			EXPECT_TRUE(detail_thread::find_cgroup_v2_path("12:cpu,cpuacct:/legacy\n").empty());
			EXPECT_TRUE(detail_thread::find_cgroup_v2_path("").empty());
		}

		TEST(CgroupPath, WalksUpToTheRootAndStops)
		{
			EXPECT_EQ(detail_thread::parent_cgroup("/user.slice/app.scope"), "/user.slice");
			EXPECT_EQ(detail_thread::parent_cgroup("/user.slice"), "/");
			EXPECT_TRUE(detail_thread::parent_cgroup("/").empty());
			EXPECT_TRUE(detail_thread::parent_cgroup("no-slash").empty());
			EXPECT_TRUE(detail_thread::parent_cgroup("").empty());
		}

		TEST(PathBuffer, JoinsTextAndNumbers)
		{
			detail_thread::path_buffer path;
			path.append("hw.perflevel").append(12u).append(".").append("logicalcpu");
			EXPECT_STREQ(path.c_str(), "hw.perflevel12.logicalcpu");
		}

		TEST(PathBuffer, OverflowLeavesItEmpty)
		{
			detail_thread::path_buffer path;
			for (unsigned part = 0; part < 60; ++part)
			{
				path.append("0123456789");
			}

			EXPECT_STREQ(path.c_str(), "");
		}

		TEST(PerfLevels, SmtSiblingsShareACore)
		{
			constexpr azo::array levels{ detail_thread::perf_level{ 4, 2 }, detail_thread::perf_level{ 2, 2 } };
			detail_thread::cpu_list const list = detail_thread::make_cpu_list(levels, { 99, 99 });

			ASSERT_EQ(list.count, 6u);
			EXPECT_EQ(list.cpus[0].core, 0);
			EXPECT_EQ(list.cpus[1].core, 0);
			EXPECT_EQ(list.cpus[2].core, 1);
			EXPECT_EQ(list.cpus[3].tier, 0);
			EXPECT_EQ(list.cpus[4].core, 2);
			EXPECT_EQ(list.cpus[4].tier, 1);
			EXPECT_EQ(list.cpus[5].id, 5);
		}

		TEST(PerfLevels, ALevelWithNoLogicalCpusAddsNothing)
		{
			constexpr azo::array levels{ detail_thread::perf_level{ 0, 4 }, detail_thread::perf_level{ 2, 0 } };
			detail_thread::cpu_list const list = detail_thread::make_cpu_list(levels, { 99, 99 });

			ASSERT_EQ(list.count, 2u);
			EXPECT_EQ(list.cpus[0].core, 0);
			EXPECT_EQ(list.cpus[1].core, 1);
			EXPECT_EQ(list.cpus[1].tier, 1);
		}

		TEST(PerfLevels, TheWholeMachineStandsInWhenNoLevelReports)
		{
			detail_thread::cpu_list const none = detail_thread::make_cpu_list({}, { 8, 4 });
			ASSERT_EQ(none.count, 8u);
			EXPECT_EQ(none.cpus[7].core, 3);
			EXPECT_EQ(none.cpus[7].tier, 0);

			constexpr azo::array silent{ detail_thread::perf_level{ 0, 0 } };
			EXPECT_EQ(detail_thread::make_cpu_list(silent, { 3, 3 }).count, 3u);
		}

		TEST(FlatTopology, TakesEveryHardwareThreadAsOneTier)
		{
			cpu_topology const four = detail_thread::make_flat_cpu_topology(4);
			EXPECT_EQ(four.get_count(), 4u);
			EXPECT_EQ(four.get_tier_count(), 1u);
			EXPECT_EQ(four.get_allowed().get_count(), 4u);

			EXPECT_EQ(detail_thread::make_flat_cpu_topology(0).get_count(), 1u);
			EXPECT_EQ(detail_thread::make_flat_cpu_topology(5000).get_count(), cpu_set::Capacity);
		}

		TEST(CpuTopology, DropsIdsPastTheCapacity)
		{
			constexpr azo::array cpus{ make_cpu(0, 0, 0), make_cpu(static_cast<std::uint16_t>(cpu_set::Capacity), 1, 0) };
			cpu_topology const topology = cpu_topology::from_cpus(cpus);
			EXPECT_EQ(topology.get_count(), 1u);
			EXPECT_TRUE(topology.get_allowed().has(0));
		}

		TEST(CpuTopology, DropsARepeatedIdAndKeepsTheFirst)
		{
			constexpr azo::array cpus{ make_cpu(3, 0, 0), make_cpu(3, 9, 0), make_cpu(5, 1, 0) };
			cpu_topology const topology = cpu_topology::from_cpus(cpus);
			ASSERT_EQ(topology.get_count(), 2u);
			EXPECT_EQ(topology.get_allowed().get_count(), 2u);
			EXPECT_EQ(topology.get_cpus()[0].core, 0);
		}

		TEST(CpuTopology, RenumbersSparseTiersFromZero)
		{
			constexpr azo::array cpus{ make_cpu(0, 0, 3), make_cpu(1, 1, 3), make_cpu(2, 2, 7) };
			cpu_topology const topology = cpu_topology::from_cpus(cpus);
			EXPECT_EQ(topology.get_tier_count(), 2u);
			EXPECT_EQ(topology.get_count_in_tier(0), 2u);
			EXPECT_EQ(topology.get_count_in_tier(1), 1u);
			EXPECT_EQ(topology.get_cpus()[2].id, 2);
		}

		TEST(CpuTopology, PinsThreadsInOrderAndLeavesTheRestUnpinned)
		{
			constexpr azo::array cpus{ make_cpu(6, 0, 1), make_cpu(9, 1, 0) };
			cpu_topology const topology = cpu_topology::from_cpus(cpus);
			EXPECT_EQ(topology.get_pin(0), cpu_set::single(9));
			EXPECT_EQ(topology.get_pin(1), cpu_set::single(6));
			EXPECT_TRUE(topology.get_pin(2).is_empty());
			EXPECT_TRUE(cpu_topology{}.get_pin(0).is_empty());
		}

		TEST(CpuTiers, RankTheHighestSpeedFirst)
		{
			azo::array cpus{ make_cpu(0, 0, 9), make_cpu(1, 1, 9), make_cpu(2, 2, 9), make_cpu(3, 3, 9) };
			constexpr azo::array<unsigned, 4> speeds{ 512, 1024, 512, 768 };
			detail_thread::assign_tiers_by_speed(cpus, speeds);
			EXPECT_EQ(cpus[0].tier, 2);
			EXPECT_EQ(cpus[1].tier, 0);
			EXPECT_EQ(cpus[2].tier, 2);
			EXPECT_EQ(cpus[3].tier, 1);
		}

		TEST(CpuTiers, EqualSpeedsShareTierZero)
		{
			azo::array cpus{ make_cpu(0, 0, 9), make_cpu(1, 1, 9) };
			constexpr azo::array<unsigned, 2> speeds{ 0, 0 };
			detail_thread::assign_tiers_by_speed(cpus, speeds);
			EXPECT_EQ(cpus[0].tier, 0);
			EXPECT_EQ(cpus[1].tier, 0);
		}

		TEST(CpuTopology, AnEmptyTopologyStillReportsOneUsableCpu)
		{
			cpu_topology const topology;
			EXPECT_EQ(topology.get_count(), 0u);
			EXPECT_EQ(topology.get_tier_count(), 0u);
			EXPECT_TRUE(topology.get_allowed().is_empty());
			EXPECT_EQ(topology.get_usable_count(), 1u);
		}

		TEST(CpuTopology, OrdersCpusFastestTierFirst)
		{
			constexpr azo::array cpus{ make_cpu(0, 0, 1), make_cpu(1, 1, 1), make_cpu(4, 2, 0), make_cpu(5, 2, 0) };
			cpu_topology const topology = cpu_topology::from_cpus(cpus);

			ASSERT_EQ(topology.get_count(), 4u);
			EXPECT_EQ(topology.get_cpus()[0].id, 4);
			EXPECT_EQ(topology.get_cpus()[1].id, 5);
			EXPECT_EQ(topology.get_cpus()[2].id, 0);
			EXPECT_EQ(topology.get_cpus()[3].id, 1);
			EXPECT_EQ(topology.get_tier_count(), 2u);
			EXPECT_EQ(topology.get_count_in_tier(0), 2u);
			EXPECT_EQ(topology.get_count_in_tier(1), 2u);
			EXPECT_EQ(topology.get_count_in_tier(2), 0u);
		}

		TEST(CpuTopology, AllowedHoldsExactlyItsCpus)
		{
			constexpr azo::array cpus{ make_cpu(2, 0, 0), make_cpu(7, 1, 0) };
			cpu_set const allowed = cpu_topology::from_cpus(cpus).get_allowed();
			EXPECT_EQ(allowed.get_count(), 2u);
			EXPECT_TRUE(allowed.has(2));
			EXPECT_TRUE(allowed.has(7));
		}

		TEST(CpuTopology, AQuotaCapsTheUsableCount)
		{
			constexpr azo::array cpus{ make_cpu(0, 0, 0), make_cpu(1, 1, 0), make_cpu(2, 2, 0), make_cpu(3, 3, 0) };
			EXPECT_EQ(cpu_topology::from_cpus(cpus).get_usable_count(), 4u);
			EXPECT_EQ(cpu_topology::from_cpus(cpus, 2).get_usable_count(), 2u);
			EXPECT_EQ(cpu_topology::from_cpus(cpus, 64).get_usable_count(), 4u);
		}

		TEST(ThreadBudget, FitsARestrictedTopology)
		{
			constexpr azo::array cpus{ make_cpu(8, 0, 0), make_cpu(9, 1, 0), make_cpu(10, 2, 0), make_cpu(11, 3, 0) };
			thread_budget const budget = make_thread_budget(cpu_topology::from_cpus(cpus));
			EXPECT_EQ(budget.jobs + budget.io + budget.reserved, 4u);
			expect_same_budget(budget, make_thread_budget(4u));
		}

		TEST(ThreadBudget, FollowsTheQuotaAndNotTheMask)
		{
			azo::array<cpu_info, 64> cpus{};
			for (std::uint16_t id = 0; id < cpus.size(); ++id)
			{
				cpus[id] = make_cpu(id, id, 0);
			}

			expect_same_budget(make_thread_budget(cpu_topology::from_cpus(cpus, 6)), make_thread_budget(6u));
		}

		TEST(CpuTopology, TheLiveQueryIsSelfConsistent)
		{
			cpu_topology const topology = query_cpu_topology();
			ASSERT_GE(topology.get_count(), 1u);
			EXPECT_GE(topology.get_tier_count(), 1u);
			EXPECT_GE(topology.get_usable_count(), 1u);
			EXPECT_LE(topology.get_usable_count(), topology.get_count());
			EXPECT_EQ(topology.get_allowed().get_count(), topology.get_count());

			unsigned inTiers = 0;
			for (unsigned tier = 0; tier < topology.get_tier_count(); ++tier)
			{
				EXPECT_GE(topology.get_count_in_tier(tier), 1u) << tier;
				inTiers += topology.get_count_in_tier(tier);
			}

			EXPECT_EQ(inTiers, topology.get_count());

			std::span<const cpu_info> const cpus = topology.get_cpus();
			for (std::size_t index = 1; index < cpus.size(); ++index)
			{
				EXPECT_LE(cpus[index - 1].tier, cpus[index].tier);
			}
		}

#if AZOTH_OS_APPLE
		[[nodiscard]] unsigned read_sysctl(const char * name)
		{
			int value		 = 0;
			std::size_t size = sizeof(value);

			return sysctlbyname(name, &value, &size, nullptr, 0) == 0 && value > 0 ? static_cast<unsigned>(value) : 0;
		}

		TEST(CpuTopology, TheLiveQueryMatchesTheAppleSysctls)
		{
			cpu_topology const topology = query_cpu_topology();
			EXPECT_EQ(topology.get_count(), read_sysctl("hw.logicalcpu"));

			unsigned const levels = read_sysctl("hw.nperflevels");
			if (levels != 0)
			{
				EXPECT_EQ(topology.get_tier_count(), levels);
				EXPECT_EQ(topology.get_count_in_tier(0), read_sysctl("hw.perflevel0.logicalcpu"));
			}
		}
#endif

#if AZOTH_OS_LINUX
		struct mask_probe
		{
			unsigned cpu{ 0 };
			bool pinned{ false };
			unsigned count{ 0 };
			unsigned only_id{ 0 };
			thread_budget budget{};
		};

		void pin_then_query(void * context)
		{
			auto * const p				= static_cast<mask_probe *>(context);
			p->pinned					= this_thread::set_affinity(cpu_set::single(p->cpu));
			cpu_topology const topology = query_cpu_topology();
			p->count					= topology.get_count();
			p->only_id					= topology.get_count() == 0 ? 0 : topology.get_cpus()[0].id;
			p->budget					= make_thread_budget(topology);
		}

		TEST(CpuTopology, ARestrictedMaskShrinksTheTopologyAndTheBudget)
		{
			cpu_topology const whole = query_cpu_topology();
			ASSERT_GE(whole.get_count(), 1u);

			mask_probe p{ .cpu = whole.get_cpus()[whole.get_count() - 1].id };
			std::expected<thread, thread_error> worker = thread::spawn({}, pin_then_query, &p);
			ASSERT_TRUE(worker.has_value());
			worker->join();

			EXPECT_TRUE(p.pinned);
			EXPECT_EQ(p.count, 1u);
			EXPECT_EQ(p.only_id, p.cpu);
			expect_same_budget(p.budget, make_thread_budget(1u));
		}
#endif
	} // namespace
} // namespace azo
