# Copyright (c) 2026 Ian Pike.
# SPDX-License-Identifier: LicenseRef-Azoth-Public-1.0 OR LicenseRef-Azoth-Commercial
#
# Licensed under the Azoth Public License, Version 1.0 (the "License"). You may
# not use this file except in compliance with the License. You may obtain a copy
# of the License in LICENSES/LicenseRef-Azoth-Public-1.0.txt or in a LICENSE
# file at the root of the repository or package that contains this file.
#
# Unless a Commercial License covers it, copying, modifying, distributing,
# deploying, installing, or running this file, or Training an AI System on it,
# with notice of the License accepts the License as its Section 8 provides. The
# License allows noncommercial use only, requires everything built from this
# file, including trained models and their weights, to be shared under the
# License with its source, and forbids Military Use and License Washing. Text
# and data mining of this file is reserved under Section 11.5 of the License.
#
# This file is provided "AS IS", WITHOUT WARRANTY OF ANY KIND. See the License
# for the terms governing it.
#
# Commercial licensing: ianpike98cs@gmail.com.

# No include guard: every scope that includes this needs the flag.

# Apple ld deduplication can fold a trivial main into an identical function and leave LC_MAIN at offset 0.
set(AZOTH_APPLE_LINK_CMAKE "${CMAKE_CURRENT_LIST_FILE}")
foreach(_azoth_language C CXX OBJC OBJCXX)
    if(CMAKE_${_azoth_language}_COMPILER_LINKER_ID STREQUAL "AppleClang")
        string(FIND " ${CMAKE_EXE_LINKER_FLAGS} " " -Wl,-keep_duplicate,_main " _azoth_keep_main)
        if(_azoth_keep_main EQUAL -1)
            string(APPEND CMAKE_EXE_LINKER_FLAGS " -Wl,-keep_duplicate,_main")
        endif()
        break()
    endif()
endforeach()
unset(_azoth_keep_main)
unset(_azoth_language)
