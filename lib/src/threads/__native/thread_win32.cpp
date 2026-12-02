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

#if AZOTH_WIN32_THREADS

	#include "azoth/core/profiling.hpp"
	#include "azoth/core/stl/array.hpp"
	#include "azoth/threads/cpu_set.hpp"
	#include "azoth/threads/thread.hpp"

	#include "thread_native.hpp"

	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <process.h>
	#include "azoth/core/platform/win32/windows.hpp"

	#include <cerrno>
	#include <cstddef>
	#include <expected>
	#include <limits>

namespace azo::thread_native
{
	namespace
	{
		constexpr unsigned CpusPerGroup = 64;

		unsigned __stdcall win32_thread_start(void * startBlock)
		{
			run_start_block(startBlock);

			return 0;
		}

		[[nodiscard]] HANDLE to_handle(native_thread_handle handle) AZO_NOEXCEPT
		{
			// NOLINTNEXTLINE(performance-no-int-to-ptr): a HANDLE is stored widened to an integer.
			return reinterpret_cast<HANDLE>(handle);
		}
	} // namespace

	std::expected<native_thread_handle, thread_error> create(std::size_t stackSize, void * startBlock) AZO_NOEXCEPT
	{
		AZO_PROFILE_ZONE("thread_native::create");
		AZO_PROFILE_ZONE_VALUE(stackSize);
		if (stackSize > std::numeric_limits<unsigned>::max())
		{
			return std::unexpected(thread_error{ thread_error_code::eInvalidStackSize, 0 });
		}

		// Without this flag the size is the initial commit and not the reservation.
		unsigned const flags		 = stackSize != 0 ? STACK_SIZE_PARAM_IS_A_RESERVATION : 0u;
		std::uintptr_t const created = _beginthreadex(nullptr, static_cast<unsigned>(stackSize), win32_thread_start, startBlock, flags, nullptr);
		if (created == 0)
		{
			int const error = errno;
			thread_error_code code = thread_error_code::eSystem;
			if (error == EAGAIN)
			{
				code = thread_error_code::eOutOfResources;
			}
			else if (error == ENOMEM)
			{
				code = thread_error_code::eOutOfMemory;
			}

			return std::unexpected(thread_error{ code, error });
		}

		return static_cast<native_thread_handle>(created);
	}

	void join(native_thread_handle handle) AZO_NOEXCEPT
	{
		::WaitForSingleObject(to_handle(handle), INFINITE);
		::CloseHandle(to_handle(handle));
	}

	void detach(native_thread_handle handle) AZO_NOEXCEPT
	{
		::CloseHandle(to_handle(handle));
	}

	bool set_current_name(const char * name) AZO_NOEXCEPT
	{
		azo::array<WCHAR, NameCapacity> wide{};
		if (::MultiByteToWideChar(CP_UTF8, 0, name, -1, wide.data(), static_cast<int>(wide.size())) == 0)
		{
			return false;
		}

		// Resolved at run time because older Windows versions do not export it.
		HMODULE const kernel = ::GetModuleHandleW(L"kernel32.dll");
		if (kernel == nullptr)
		{
			return false;
		}

		using set_thread_description_ptr_t = HRESULT(WINAPI *)(HANDLE thread, PCWSTR description);
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): GetProcAddress returns an untyped function pointer.
		auto const setDescription = reinterpret_cast<set_thread_description_ptr_t>(::GetProcAddress(kernel, "SetThreadDescription"));

		return setDescription != nullptr && SUCCEEDED(setDescription(::GetCurrentThread(), wide.data()));
	}

	bool set_current_affinity(const cpu_set & cpus) AZO_NOEXCEPT
	{
		AZO_PROFILE_ZONE("thread_native::set_current_affinity");
		// A logical CPU id is its processor group times 64 plus its bit in that group. A thread runs in one group.
		GROUP_AFFINITY affinity{};
		bool found = false;
		for (unsigned cpu = 0; cpu < cpu_set::Capacity; ++cpu)
		{
			if (!cpus.has(cpu))
			{
				continue;
			}

			auto const group = static_cast<WORD>(cpu / CpusPerGroup);
			if (found && group != affinity.Group)
			{
				return false;
			}

			affinity.Group = group;
			affinity.Mask |= static_cast<KAFFINITY>(1) << (cpu % CpusPerGroup);
			found = true;
		}

		return found && ::SetThreadGroupAffinity(::GetCurrentThread(), &affinity, nullptr) != 0;
	}

	void yield() AZO_NOEXCEPT
	{
		::SwitchToThread();
	}
} // namespace azo::thread_native

#endif
