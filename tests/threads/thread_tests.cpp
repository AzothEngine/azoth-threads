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
#include "azoth/base/config/threading.hpp"
#include "azoth/base/pp/noexcept.hpp"
#include "azoth/core/stl/array.hpp"
#include "azoth/threads/cpu_set.hpp"
#include "azoth/threads/thread.hpp"
#include "azoth/threads/thread_format.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <expected>
#include <format>
#include <functional>
#include <latch>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

#if AZOTH_POSIX_THREADS
	#include <pthread.h>
#endif
#if AZOTH_OS_LINUX
	#include <sched.h>
#endif

#if AZOTH_OS_APPLE || defined(__GLIBC__)
	#define AZOTH_TEST_THREAD_READBACK 1
#else
	#define AZOTH_TEST_THREAD_READBACK 0
#endif

namespace azo
{
	namespace
	{
		constexpr std::size_t RefusedStackSize = std::numeric_limits<std::size_t>::max();

		struct probe
		{
			std::atomic<bool> ran{ false };
			thread_id id{};
		};

		void record_probe(void * context)
		{
			auto * const p = static_cast<probe *>(context);
			p->id		   = this_thread::get_id();
			p->ran.store(true, std::memory_order_release);
		}

		[[nodiscard]] thread spawn_or_fail(const thread_desc & desc, thread_entry entry, void * context)
		{
			std::expected<thread, thread_error> spawned = thread::spawn(desc, entry, context);
			EXPECT_TRUE(spawned.has_value());

			return spawned ? std::move(*spawned) : thread{};
		}

		TEST(Thread, StartsEmpty)
		{
			thread empty;
			EXPECT_FALSE(empty.is_joinable());
			EXPECT_EQ(empty.get_id(), thread_id{});
			EXPECT_EQ(empty.get_native_handle(), native_thread_handle{ 0 });
			empty.join();
			empty.detach();
		}

		TEST(Thread, SpawnRunsTheEntryAndJoins)
		{
			probe p;
			thread worker = spawn_or_fail({}, record_probe, &p);
			EXPECT_TRUE(worker.is_joinable());
			EXPECT_NE(worker.get_native_handle(), native_thread_handle{ 0 });

			worker.join();
			EXPECT_TRUE(p.ran.load(std::memory_order_acquire));
			EXPECT_FALSE(worker.is_joinable());
			EXPECT_EQ(worker.get_id(), thread_id{});
			worker.join();
		}

		TEST(Thread, SpawnOwnsACopyOfTheCallable)
		{
			auto token = std::make_shared<int>(0);
			{
				std::expected<thread, thread_error> worker = thread::spawn({},
					[token]
					{
						++*token;
					});
				ASSERT_TRUE(worker.has_value());
			}

			EXPECT_EQ(*token, 1);
			EXPECT_EQ(token.use_count(), 1);
		}

		TEST(Thread, SpawnReportsARefusedStackSize)
		{
			probe p;
			std::expected<thread, thread_error> const worker = thread::spawn({ .stack_size = RefusedStackSize }, record_probe, &p);
			ASSERT_FALSE(worker.has_value());
			EXPECT_EQ(worker.error().code, thread_error_code::eInvalidStackSize);
			EXPECT_FALSE(p.ran.load(std::memory_order_acquire));
		}

		TEST(Thread, FailedSpawnDestroysTheCallableWithoutRunningIt)
		{
			auto token										 = std::make_shared<int>(0);
			std::expected<thread, thread_error> const worker = thread::spawn({ .stack_size = RefusedStackSize },
				[token]
				{
					++*token;
				});
			EXPECT_FALSE(worker.has_value());
			EXPECT_EQ(*token, 0);
			EXPECT_EQ(token.use_count(), 1);
		}

		struct unallocatable_callable
		{
			static void * operator new(std::size_t /*size*/, const std::nothrow_t & /*tag*/) noexcept
			{
				return nullptr;
			}

			static void operator delete(void * /*memory*/) noexcept {}

			void operator()() const {}
		};

		TEST(Thread, SpawnReportsACallableItCouldNotAllocate)
		{
			std::expected<thread, thread_error> const spawned = thread::spawn({}, unallocatable_callable{});
			ASSERT_FALSE(spawned.has_value());
			EXPECT_EQ(spawned.error().code, thread_error_code::eOutOfMemory);
		}

		struct self_owner
		{
			thread self;
			std::latch handed{ 1 };
			std::latch released{ 1 };
		};

		TEST(Thread, AThreadThatDropsItsOwnHandleDoesNotWaitForItself)
		{
			auto const owner = std::make_shared<self_owner>();
			std::expected<thread, thread_error> spawned = thread::spawn({}, [owner]
			{
				owner->handed.wait();
				owner->self = thread{};
				owner->released.count_down();
			});
			ASSERT_TRUE(spawned.has_value());

			owner->self = std::move(*spawned);
			owner->handed.count_down();
			owner->released.wait();
			EXPECT_FALSE(owner->self.is_joinable());
		}

		TEST(Thread, DestructorJoins)
		{
			std::atomic<bool> finished{ false };
			{
				std::expected<thread, thread_error> worker = thread::spawn({},
					[&finished]
					{
						this_thread::sleep_for(std::chrono::milliseconds(20));
						finished.store(true, std::memory_order_release);
					});
				ASSERT_TRUE(worker.has_value());
			}

			EXPECT_TRUE(finished.load(std::memory_order_acquire));
		}

		TEST(Thread, DetachLetsTheThreadFinishAlone)
		{
			auto finished							   = std::make_shared<std::atomic<bool>>(false);
			std::expected<thread, thread_error> worker = thread::spawn({},
				[finished]
				{
					finished->store(true, std::memory_order_release);
					finished->notify_all();
				});
			ASSERT_TRUE(worker.has_value());

			worker->detach();
			EXPECT_FALSE(worker->is_joinable());
			finished->wait(false, std::memory_order_acquire);
			EXPECT_TRUE(finished->load(std::memory_order_acquire));
		}

		TEST(Thread, MoveTransfersOwnership)
		{
			probe p;
			thread first			= spawn_or_fail({}, record_probe, &p);
			thread_id const firstId = first.get_id();

			thread second(std::move(first));
			EXPECT_FALSE(first.is_joinable()); // NOLINT(bugprone-use-after-move): the moved-from state is the subject.
			EXPECT_TRUE(second.is_joinable());
			EXPECT_EQ(second.get_id(), firstId);

			thread third;
			third.swap(second);
			EXPECT_FALSE(second.is_joinable());
			EXPECT_EQ(third.get_id(), firstId);
		}

		TEST(Thread, MoveAssignmentJoinsTheThreadItReplaces)
		{
			std::atomic<bool> finished{ false };
			std::expected<thread, thread_error> replaced = thread::spawn({},
				[&finished]
				{
					this_thread::sleep_for(std::chrono::milliseconds(20));
					finished.store(true, std::memory_order_release);
				});
			ASSERT_TRUE(replaced.has_value());

			probe p;
			*replaced = spawn_or_fail({}, record_probe, &p);
			EXPECT_TRUE(finished.load(std::memory_order_acquire));
			EXPECT_TRUE(replaced->is_joinable());
		}

		TEST(ThreadId, MatchesTheIdTheThreadSeesItself)
		{
			probe p;
			thread worker			 = spawn_or_fail({}, record_probe, &p);
			thread_id const workerId = worker.get_id();
			worker.join();

			EXPECT_NE(workerId, thread_id{});
			EXPECT_EQ(p.id, workerId);
			EXPECT_NE(workerId, this_thread::get_id());
		}

		TEST(ThreadId, StaysTheSameForTheCallingThread)
		{
			thread_id const first = this_thread::get_id();
			EXPECT_NE(first, thread_id{});
			EXPECT_EQ(first, this_thread::get_id());
		}

		TEST(ThreadId, OrdersHashesAndFormats)
		{
			probe a;
			probe b;
			thread first			 = spawn_or_fail({}, record_probe, &a);
			thread second			 = spawn_or_fail({}, record_probe, &b);
			thread_id const firstId	 = first.get_id();
			thread_id const secondId = second.get_id();

			EXPECT_NE(firstId, secondId);
			EXPECT_EQ(firstId < secondId, firstId.get_value() < secondId.get_value());

			std::unordered_set<thread_id> ids{ firstId, secondId, firstId };
			EXPECT_EQ(ids.size(), 2u);
			EXPECT_EQ(std::format("{}", firstId), std::to_string(firstId.get_value()));
		}

		TEST(ThisThread, SetNameRejectsAnEmptyName)
		{
			EXPECT_FALSE(this_thread::set_name(""));
		}

		TEST(ThisThread, SetAffinityRejectsAnEmptySet)
		{
			EXPECT_FALSE(this_thread::set_affinity(cpu_set{}));
		}

		TEST(ThisThread, SleepsAtLeastAsLongAsAsked)
		{
			auto const start = std::chrono::steady_clock::now();
			this_thread::sleep_for(std::chrono::milliseconds(5));
			EXPECT_GE(std::chrono::steady_clock::now() - start, std::chrono::milliseconds(5));

			auto const deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(5);
			this_thread::sleep_until(deadline);
			EXPECT_GE(std::chrono::steady_clock::now(), deadline);
			this_thread::yield();
		}

		TEST(Thread, AnUnnamedUnpinnedThreadAppliesNothing)
		{
			probe p;
			thread const worker = spawn_or_fail({}, record_probe, &p);
			EXPECT_FALSE(worker.get_applied().name);
			EXPECT_FALSE(worker.get_applied().affinity);
		}

#if AZOTH_TEST_THREAD_READBACK
		struct native_probe
		{
			azo::array<char, 64> name{};
			std::size_t stack_size{ 0 };
			const char * rename{ nullptr };
			bool renamed{ false };
		};

		void record_native(void * context)
		{
			auto * const p = static_cast<native_probe *>(context);
			if (p->rename != nullptr)
			{
				p->renamed = this_thread::set_name(p->rename);
			}

			pthread_getname_np(pthread_self(), p->name.data(), p->name.size());
	#if AZOTH_OS_APPLE
			p->stack_size = pthread_get_stacksize_np(pthread_self());
	#else
			pthread_attr_t attributes;
			if (pthread_getattr_np(pthread_self(), &attributes) == 0)
			{
				pthread_attr_getstacksize(&attributes, &p->stack_size);
				pthread_attr_destroy(&attributes);
			}
	#endif
		}

		TEST(Thread, SpawnNamesTheThread)
		{
			native_probe p;
			thread worker = spawn_or_fail({ .name = "AzothProbe" }, record_native, &p);
			EXPECT_TRUE(worker.get_applied().name);
			worker.join();
			EXPECT_STREQ(p.name.data(), "AzothProbe");
		}

		TEST(Thread, SpawnTruncatesANameTheSystemCannotHold)
		{
			const std::string tooLong(200, 'n');
			native_probe p;
			thread worker = spawn_or_fail({ .name = tooLong }, record_native, &p);
			EXPECT_TRUE(worker.get_applied().name);
			worker.join();

			const std::string_view actual{ p.name.data() };
			EXPECT_FALSE(actual.empty());
			EXPECT_TRUE(std::string_view{ tooLong }.starts_with(actual));
		}

		TEST(ThisThread, SetNameRenamesTheCallingThread)
		{
			native_probe p{ .rename = "AzothRenamed" };
			spawn_or_fail({ .name = "AzothProbe" }, record_native, &p).join();
			EXPECT_TRUE(p.renamed);
			EXPECT_STREQ(p.name.data(), "AzothRenamed");
		}

		TEST(Thread, SpawnHonorsAStackSizeThatIsNotAWholePage)
		{
			constexpr std::size_t oddStackSize = 1'000'001;
			native_probe p;
			spawn_or_fail({ .stack_size = oddStackSize }, record_native, &p).join();
			EXPECT_GE(p.stack_size, oddStackSize);
		}
#endif

#if AZOTH_OS_APPLE
		TEST(ThisThread, SetAffinityRejectsMoreThanOneCpuOnApple)
		{
			cpu_set cpus;
			cpus.add(0);
			cpus.add(1);
			EXPECT_FALSE(this_thread::set_affinity(cpus));
		}
#endif

#if AZOTH_OS_LINUX
		struct affinity_probe
		{
			int first_allowed{ 0 };
			bool pinned{ false };
			int allowed_count{ 0 };
			bool on_requested_cpu{ false };
		};

		[[nodiscard]] int first_allowed_cpu()
		{
			cpu_set_t allowed;
			CPU_ZERO(&allowed);
			pthread_getaffinity_np(pthread_self(), sizeof(cpu_set_t), &allowed);
			int cpu = 0;
			while (cpu < CPU_SETSIZE && !CPU_ISSET(cpu, &allowed))
			{
				++cpu;
			}

			return cpu;
		}

		void read_affinity(affinity_probe & p)
		{
			cpu_set_t allowed;
			CPU_ZERO(&allowed);
			pthread_getaffinity_np(pthread_self(), sizeof(cpu_set_t), &allowed);
			p.allowed_count	   = CPU_COUNT(&allowed);
			p.on_requested_cpu = CPU_ISSET(p.first_allowed, &allowed) != 0;
		}

		void pin_then_read(void * context)
		{
			auto * const p = static_cast<affinity_probe *>(context);
			p->pinned	   = this_thread::set_affinity(cpu_set::single(static_cast<unsigned>(p->first_allowed)));
			read_affinity(*p);
		}

		void read_only(void * context)
		{
			read_affinity(*static_cast<affinity_probe *>(context));
		}

		TEST(ThisThread, SetAffinityPinsTheCallingThread)
		{
			affinity_probe p{ .first_allowed = first_allowed_cpu() };
			spawn_or_fail({}, pin_then_read, &p).join();
			EXPECT_TRUE(p.pinned);
			EXPECT_EQ(p.allowed_count, 1);
			EXPECT_TRUE(p.on_requested_cpu);
		}

		TEST(Thread, SpawnPinsTheThread)
		{
			affinity_probe p{ .first_allowed = first_allowed_cpu() };
			thread worker = spawn_or_fail({ .affinity = cpu_set::single(static_cast<unsigned>(p.first_allowed)) }, read_only, &p);
			EXPECT_TRUE(worker.get_applied().affinity);
			worker.join();
			EXPECT_EQ(p.allowed_count, 1);
			EXPECT_TRUE(p.on_requested_cpu);
		}

		TEST(ThisThread, SetAffinityRejectsACpuTheProcessCannotUse)
		{
			EXPECT_FALSE(this_thread::set_affinity(cpu_set::single(cpu_set::Capacity - 1)));
		}
#endif
	} // namespace
} // namespace azo
