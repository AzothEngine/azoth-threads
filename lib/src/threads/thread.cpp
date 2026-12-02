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

#include "azoth/threads/thread.hpp"

#include "azoth/base/attr/no_inline.hpp"
#include "azoth/core/profiling.hpp"
#include "azoth/core/stl/array.hpp"
#include "azoth/threads/cpu_set.hpp"

#include "__native/thread_native.hpp"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <latch>
#include <new>
#include <string_view>
#include <utility>

namespace azo
{
	namespace detail_thread
	{
		struct thread_id_source
		{
			[[nodiscard]] static thread_id make(std::uint64_t value) AZO_NOEXCEPT
			{
				return thread_id{ value };
			}
		};
	} // namespace detail_thread

	namespace
	{
		std::atomic<std::uint64_t> g_NextThreadId{ 1 };	  // NOLINT(*-avoid-non-const-global-variables)
		thread_local std::uint64_t t_CurrentThreadId = 0; // NOLINT(*-avoid-non-const-global-variables)

		[[nodiscard]] std::uint64_t take_thread_id() AZO_NOEXCEPT
		{
			return g_NextThreadId.fetch_add(1, std::memory_order_relaxed);
		}

		// The profiler keeps the name the OS cuts short.
		constexpr std::size_t ProfileNameCapacity = 64;

		// Shared by the spawning thread and the new one. The last of the two frees it.
		struct start_block
		{
			thread_entry entry{ nullptr };
			void * context{ nullptr };
			azo::array<char, ProfileNameCapacity> name{};
			cpu_set affinity{};
			thread_group group{ thread_group::eNone };
			std::uint64_t id{ 0 };
			thread_applied applied{};
			std::latch applied_ready{ 1 };
			std::atomic<unsigned> owners{ 2 };
		};

		void release(start_block * block) AZO_NOEXCEPT
		{
			if (block->owners.fetch_sub(1, std::memory_order_acq_rel) == 1)
			{
				delete block;
			}
		}

		template <std::size_t Capacity>
		[[nodiscard]] azo::array<char, Capacity> truncate_name(std::string_view name) AZO_NOEXCEPT
		{
			azo::array<char, Capacity> buffer{};
			std::ranges::copy(name.substr(0, Capacity - 1), buffer.begin());

			return buffer;
		}

		bool name_current_thread(std::string_view name, [[maybe_unused]] thread_group group) AZO_NOEXCEPT
		{
			if (name.empty() || name.front() == '\0')
			{
				return false;
			}

			bool const named = thread_native::set_current_name(truncate_name<thread_native::NameCapacity>(name).data());
			[[maybe_unused]] const auto profileName = truncate_name<ProfileNameCapacity>(name);
			AZO_PROFILE_SET_THREAD_NAME_HINT(profileName.data(), std::to_underlying(group));

			return named;
		}
	} // namespace

	void thread_native::run_start_block(void * startBlock) AZO_NOEXCEPT
	{
		auto * const block = static_cast<start_block *>(startBlock);
		t_CurrentThreadId  = block->id;

		block->applied.name		= name_current_thread(block->name.data(), block->group);
		block->applied.affinity = !block->affinity.is_empty() && set_current_affinity(block->affinity);

		thread_entry const entry = block->entry;
		void * const context	 = block->context;
		block->applied_ready.count_down();
		release(block);

		entry(context);
	}

	thread::thread(thread && other) AZO_NOEXCEPT
	{
		swap(other);
	}

	thread & thread::operator=(thread && other) AZO_NOEXCEPT
	{
		if (this != &other)
		{
			join();
			swap(other);
		}

		return *this;
	}

	thread::~thread()
	{
		join();
	}

	std::expected<thread, thread_error> thread::spawn(const thread_desc & desc, thread_entry entry, void * context) AZO_NOEXCEPT
	{
		AZO_PROFILE_ZONE("thread::spawn");
		if (!desc.name.empty())
		{
			AZO_PROFILE_ZONE_TEXT(desc.name.data(), desc.name.size());
		}

		auto * const block = new (std::nothrow) start_block;
		if (block == nullptr)
		{
			return std::unexpected(thread_error{ thread_error_code::eOutOfMemory, 0 });
		}

		block->entry	= entry;
		block->context	= context;
		block->name		= truncate_name<ProfileNameCapacity>(desc.name);
		block->affinity = desc.affinity;
		block->group	= desc.group;
		block->id		= take_thread_id();

		std::expected<native_thread_handle, thread_error> const created = thread_native::create(desc.stack_size, block);
		if (!created)
		{
			delete block;
			return std::unexpected(created.error());
		}

		{
			AZO_PROFILE_ZONE("thread::spawn wait for start");
			block->applied_ready.wait();
		}

		thread spawned;
		spawned.m_handle   = *created;
		spawned.m_id	   = detail_thread::thread_id_source::make(block->id);
		spawned.m_applied  = block->applied;
		spawned.m_joinable = true;
		release(block);

		return spawned;
	}

	void thread::join() AZO_NOEXCEPT
	{
		if (m_joinable)
		{
			AZO_PROFILE_ZONE("thread::join");
			thread joined;
			swap(joined);
			// A thread cannot wait for itself so it lets go of its own handle.
			if (joined.m_id == this_thread::get_id())
			{
				thread_native::detach(joined.m_handle);
			}
			else
			{
				thread_native::join(joined.m_handle);
			}

			joined.m_joinable = false;
		}
	}

	void thread::detach() AZO_NOEXCEPT
	{
		if (m_joinable)
		{
			thread detached;
			swap(detached);
			thread_native::detach(detached.m_handle);
			detached.m_joinable = false;
		}
	}

	void thread::swap(thread & other) AZO_NOEXCEPT
	{
		std::swap(m_handle, other.m_handle);
		std::swap(m_id, other.m_id);
		std::swap(m_applied, other.m_applied);
		std::swap(m_joinable, other.m_joinable);
	}

	bool thread::is_joinable() const AZO_NOEXCEPT
	{
		return m_joinable;
	}

	thread_id thread::get_id() const AZO_NOEXCEPT
	{
		return m_id;
	}

	thread_applied thread::get_applied() const AZO_NOEXCEPT
	{
		return m_applied;
	}

	native_thread_handle thread::get_native_handle() const AZO_NOEXCEPT
	{
		return m_handle;
	}

	AZO_ATTR_NOINLINE thread_id this_thread::get_id() AZO_NOEXCEPT
	{
		if (t_CurrentThreadId == 0)
		{
			t_CurrentThreadId = take_thread_id();
		}

		return detail_thread::thread_id_source::make(t_CurrentThreadId);
	}

	bool this_thread::set_name(std::string_view name, thread_group group) AZO_NOEXCEPT
	{
		return name_current_thread(name, group);
	}

	bool this_thread::set_affinity(const cpu_set & cpus) AZO_NOEXCEPT
	{
		return !cpus.is_empty() && thread_native::set_current_affinity(cpus);
	}

	void this_thread::yield() AZO_NOEXCEPT
	{
		thread_native::yield();
	}
} // namespace azo
