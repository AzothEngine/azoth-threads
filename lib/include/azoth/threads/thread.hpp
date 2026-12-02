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

#include "azoth/base/pp/forward.hpp"
#include "azoth/base/pp/noexcept.hpp"
#include "azoth/base/attr/export.hpp"
#include "azoth/base/attr/import.hpp"
#include "azoth/core/memory/owner.hpp"
#include "azoth/core/profiling.hpp"
#include "azoth/threads/cpu_set.hpp"

#include <chrono>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <new>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>

namespace azo
{
	// Threads that share a group sit together on the profiler timeline.
	enum class thread_group : std::int32_t
	{
		eNone	  = AZO_PROFILE_THREAD_GROUP_NONE,
		eJobs	  = AZO_PROFILE_THREAD_GROUP_JOBS,
		eIo		  = AZO_PROFILE_THREAD_GROUP_IO,
		eService  = AZO_PROFILE_THREAD_GROUP_SERVICE,
		eBlocking = AZO_PROFILE_THREAD_GROUP_BLOCKING,
	};

	struct thread_desc
	{
		std::string_view name{};
		std::size_t stack_size{ 0 }; // Zero takes the platform default.
		cpu_set affinity{};			 // Empty leaves the thread unpinned.
		thread_group group{ thread_group::eNone };
	};

	enum class thread_error_code : std::uint8_t
	{
		eInvalidStackSize,
		eOutOfMemory,
		eOutOfResources, //!< The OS refused another thread.
		eSystem,
	};

	struct thread_error
	{
		thread_error_code code;
		int native; // errno or GetLastError.
	};

	// True only for a hint that was requested and that the OS accepted.
	struct thread_applied
	{
		bool name;
		bool affinity;
	};

	using thread_entry = void (*)(void * context);

	// pthread_t or a Win32 HANDLE widened to one integer.
	using native_thread_handle = std::uintptr_t;

	namespace detail_thread
	{
		struct thread_id_source;
	} // namespace detail_thread

	// Unique for the life of the process. A default id names no thread.
	class thread_id
	{
	public:
		constexpr thread_id() AZO_NOEXCEPT = default;

		[[nodiscard]] friend constexpr bool operator==(thread_id, thread_id) AZO_NOEXCEPT				   = default;
		[[nodiscard]] friend constexpr std::strong_ordering operator<=>(thread_id, thread_id) AZO_NOEXCEPT = default;

		[[nodiscard]] constexpr std::uint64_t get_value() const AZO_NOEXCEPT
		{
			return m_value;
		}

	private:
		friend struct detail_thread::thread_id_source;

		constexpr explicit thread_id(std::uint64_t value) AZO_NOEXCEPT : m_value(value) {}

		std::uint64_t m_value{ 0 };
	};

	class AZO_THREADS_API thread
	{
	public:
		thread() AZO_NOEXCEPT = default;
		thread(thread && other) AZO_NOEXCEPT;
		thread & operator=(thread && other) AZO_NOEXCEPT;
		thread(thread const &)			   = delete;
		thread & operator=(thread const &) = delete;

		// Calls join(), which detaches when invoked on the current thread.
		~thread();

		// Waits for the new thread to attempt its name and affinity hints. Never call under the Windows loader lock.
		[[nodiscard]] static std::expected<thread, thread_error> spawn(const thread_desc & desc, thread_entry entry, void * context) AZO_NOEXCEPT;

		// Stores the callable by value.
		template <std::invocable F>
		[[nodiscard]] static std::expected<thread, thread_error> spawn(const thread_desc & desc, F && entry)
		{
			using CallableType	  = std::decay_t<F>;
			const gsl::owner<CallableType *> callable = new (std::nothrow) CallableType(AZO_FWD(entry)); // NOLINT(*-use-auto)
			if (callable == nullptr)
			{
				return std::unexpected(thread_error{ .code = thread_error_code::eOutOfMemory, .native = 0, });
			}

			// Allocated and freed in the caller's module.
			thread_entry const run = [](void * context)
			{
				std::unique_ptr<CallableType> const owned(static_cast<CallableType *>(context));
				std::invoke(*owned);
			};

			std::expected<thread, thread_error> spawned = spawn(desc, run, callable);
			if (!spawned)
			{
				delete callable;
			}

			return spawned;
		}

		// Does nothing on a thread that is not joinable.
		void join() AZO_NOEXCEPT;
		void detach() AZO_NOEXCEPT;
		void swap(thread & other) AZO_NOEXCEPT;

		[[nodiscard]] bool is_joinable() const AZO_NOEXCEPT;
		[[nodiscard]] thread_id get_id() const AZO_NOEXCEPT;
		[[nodiscard]] thread_applied get_applied() const AZO_NOEXCEPT;
		[[nodiscard]] native_thread_handle get_native_handle() const AZO_NOEXCEPT;

	private:
		native_thread_handle m_handle{ 0 };
		thread_id m_id;
		thread_applied m_applied{};
		bool m_joinable{ false };
	};

	namespace this_thread
	{
		[[nodiscard]] AZO_THREADS_API thread_id get_id() AZO_NOEXCEPT;

		// Names the thread for the OS and for the profiler.
		AZO_THREADS_API bool set_name(std::string_view name, thread_group group = thread_group::eNone) AZO_NOEXCEPT;
		AZO_THREADS_API bool set_affinity(const cpu_set & cpus) AZO_NOEXCEPT;

		AZO_THREADS_API void yield() AZO_NOEXCEPT;

		template <typename Rep, typename Period>
		void sleep_for(const std::chrono::duration<Rep, Period> & duration)
		{
			std::this_thread::sleep_for(duration);
		}

		template <typename Clock, typename Duration>
		void sleep_until(const std::chrono::time_point<Clock, Duration> & deadline)
		{
			std::this_thread::sleep_until(deadline);
		}
	} // namespace this_thread
} // namespace azo

template <>
struct std::hash<azo::thread_id>
{
	[[nodiscard]] std::size_t operator()(azo::thread_id id) const AZO_NOEXCEPT
	{
		return std::hash<std::uint64_t>{}(id.get_value());
	}
};
