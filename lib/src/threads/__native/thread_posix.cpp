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

#if AZOTH_POSIX_THREADS

	#include "azoth/core/profiling.hpp"
	#include "azoth/core/stl/bits.hpp"
	#include "azoth/threads/cpu_set.hpp"
	#include "azoth/threads/thread.hpp"

	#include "thread_native.hpp"

	#include <pthread.h>
	#include <sched.h>
	#include <unistd.h>

	#if AZOTH_OS_APPLE
		#include <mach/kern_return.h>
		#include <mach/mach_types.h>
		#include <mach/thread_act.h>
		#include <mach/thread_policy.h>
	#endif

	#include <bit>
	#include <cerrno>
	#include <cstddef>
	#include <expected>
	#include <limits>

namespace azo::thread_native
{
	namespace
	{
		void * posix_thread_start(void * startBlock)
		{
			run_start_block(startBlock);

			return nullptr;
		}

		[[nodiscard]] std::unexpected<thread_error> fail(thread_error_code code, int native) AZO_NOEXCEPT
		{
			return std::unexpected(thread_error{ code, native });
		}

		// pthread_attr_setstacksize on macOS refuses a size that is not a whole number of pages.
		[[nodiscard]] std::size_t round_up_to_page(std::size_t stackSize) AZO_NOEXCEPT
		{
			long const reported = sysconf(_SC_PAGESIZE);
			if (reported <= 0)
			{
				return stackSize;
			}

			std::size_t const rounded = round_up_to_multiple(stackSize, static_cast<std::size_t>(reported));

			// A wrapped round means the padding overflowed. Pass the size through unrounded.
			return rounded < stackSize ? stackSize : rounded;
		}
	} // namespace

	std::expected<native_thread_handle, thread_error> create(std::size_t stackSize, void * startBlock) AZO_NOEXCEPT
	{
		AZO_PROFILE_ZONE("thread_native::create");
		AZO_PROFILE_ZONE_VALUE(stackSize);
		pthread_attr_t attributes;
		if (int const error = pthread_attr_init(&attributes); error != 0)
		{
			return fail(error == ENOMEM ? thread_error_code::eOutOfMemory : thread_error_code::eSystem, error);
		}

		if (stackSize != 0)
		{
			if (int const error = pthread_attr_setstacksize(&attributes, round_up_to_page(stackSize)); error != 0)
			{
				pthread_attr_destroy(&attributes);
				return fail(thread_error_code::eInvalidStackSize, error);
			}
		}

		pthread_t created{};
		int const error = pthread_create(&created, &attributes, posix_thread_start, startBlock);
		pthread_attr_destroy(&attributes);

		// glibc takes an oversized stack at setstacksize and refuses it here when the size overflows.
		if (error == EINVAL && stackSize != 0)
		{
			return fail(thread_error_code::eInvalidStackSize, error);
		}

		if (error != 0)
		{
			return fail(error == EAGAIN ? thread_error_code::eOutOfResources : thread_error_code::eSystem, error);
		}

		return std::bit_cast<native_thread_handle>(created);
	}

	void join(native_thread_handle handle) AZO_NOEXCEPT
	{
		pthread_join(std::bit_cast<pthread_t>(handle), nullptr);
	}

	void detach(native_thread_handle handle) AZO_NOEXCEPT
	{
		pthread_detach(std::bit_cast<pthread_t>(handle));
	}

	bool set_current_name(const char * name) AZO_NOEXCEPT
	{
	#if AZOTH_OS_APPLE
		return pthread_setname_np(name) == 0;
	#elif AZOTH_OS_LINUX
		return pthread_setname_np(pthread_self(), name) == 0;
	#else
		return false;
	#endif
	}

	bool set_current_affinity([[maybe_unused]] const cpu_set & cpus) AZO_NOEXCEPT
	{
		AZO_PROFILE_ZONE("thread_native::set_current_affinity");
	#if AZOTH_OS_LINUX
		cpu_set_t native;
		CPU_ZERO(&native);
		for (unsigned cpu = 0; cpu < cpu_set::Capacity && cpu < CPU_SETSIZE; ++cpu)
		{
			if (cpus.has(cpu))
			{
				CPU_SET(cpu, &native);
			}
		}

		return pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &native) == 0;
	#elif AZOTH_OS_APPLE
		// The affinity tag names one group so only a single CPU can be asked for. Zero means no tag.
		if (cpus.get_count() != 1)
		{
			return false;
		}

		unsigned cpu = 0;
		while (!cpus.has(cpu))
		{
			++cpu;
		}

		thread_affinity_policy_data_t policy{ static_cast<integer_t>(cpu) + 1 };
		kern_return_t const result = thread_policy_set(pthread_mach_thread_np(pthread_self()),
			THREAD_AFFINITY_POLICY,
			// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): thread_policy_set takes thread_policy_t, reachable only by casting.
			reinterpret_cast<thread_policy_t>(&policy),
			THREAD_AFFINITY_POLICY_COUNT);
		return result == KERN_SUCCESS;
	#else
		return false;
	#endif
	}

	void yield() AZO_NOEXCEPT
	{
		sched_yield();
	}
} // namespace azo::thread_native

#endif
