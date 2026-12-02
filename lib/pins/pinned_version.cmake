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

include_guard(GLOBAL)

# The version a release tag names, such as v4.6.4, release-3.4.10 or VER-2-14-3. A commit, branch or suffixed tag names none.
function(azoth_pinned_version tag out)
    set(_version "${tag}")
    foreach(_prefix release- VER- v)
        string(LENGTH "${_prefix}" _length)
        string(SUBSTRING "${_version}" 0 ${_length} _head)
        if(_head STREQUAL _prefix)
            string(SUBSTRING "${_version}" ${_length} -1 _version)
            break()
        endif()
    endforeach()
    # Dashes separate the parts only in a tag without dots. After a dotted version they start a suffix.
    string(FIND "${_version}" "." _dot)
    if(_dot EQUAL -1)
        string(REPLACE "-" "." _version "${_version}")
    endif()

    string(LENGTH "${_version}" _length)
    set(_digits FALSE)
    set(_dots 0)
    set(_index 0)
    while(_index LESS _length)
        string(SUBSTRING "${_version}" ${_index} 1 _char)
        string(FIND "0123456789" "${_char}" _digit)
        if(_char STREQUAL ".")
            if(NOT _digits)
                set(${out} "" PARENT_SCOPE)
                return()
            endif()
            set(_digits FALSE)
            math(EXPR _dots "${_dots} + 1")
        elseif(NOT _digit EQUAL -1)
            set(_digits TRUE)
        else()
            set(${out} "" PARENT_SCOPE)
            return()
        endif()
        math(EXPR _index "${_index} + 1")
    endwhile()

    # An all-digit string could be a commit, so a version needs a dot.
    if(NOT _digits OR _dots EQUAL 0)
        set(_version "")
    endif()
    set(${out} "${_version}" PARENT_SCOPE)
endfunction()

# find_package arguments that accept a system copy only at the pinned version. Empty when the pin names no version.
function(azoth_pinned_find_args out tag)
    set(_version "${ARGN}")
    if(NOT _version)
        azoth_pinned_version("${tag}" _version)
    endif()

    set(_args "")
    if(_version)
        set(_args ${_version} EXACT)
    endif()
    set(${out} "${_args}" PARENT_SCOPE)
endfunction()
