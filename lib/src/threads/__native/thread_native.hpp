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

#include "azoth/base/config/platform.hpp"
#include "azoth/base/pp/noexcept.hpp"
#include "azoth/threads/cpu_set.hpp"
#include "azoth/threads/thread.hpp"

#include <cstddef>
#include <expected>

namespace azo::thread_native
{
#if AZOTH_OS_LINUX
	// The Linux thread name limit includes the terminating null byte.
	// https://man7.org/linux/man-pages/man3/pthread_setname_np.3.html
	inline constexpr std::size_t NameCapacity = 16;
#else
	inline constexpr std::size_t NameCapacity = 64;
#endif

	// Runs on the new thread.
	void run_start_block(void * startBlock) AZO_NOEXCEPT;

	[[nodiscard]] std::expected<native_thread_handle, thread_error> create(std::size_t stackSize, void * startBlock) AZO_NOEXCEPT;
	void join(native_thread_handle handle) AZO_NOEXCEPT;
	void detach(native_thread_handle handle) AZO_NOEXCEPT;

	bool set_current_name(const char * name) AZO_NOEXCEPT;
	bool set_current_affinity(const cpu_set & cpus) AZO_NOEXCEPT;
	void yield() AZO_NOEXCEPT;
} // namespace azo::thread_native
