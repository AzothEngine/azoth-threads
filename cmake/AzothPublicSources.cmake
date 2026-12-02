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

function(azoth_public_sources name)
    set(_packages algorithms base console core imgui_system mutex random rhi threads window)
    if(NOT name IN_LIST _packages)
        message(FATAL_ERROR "Azoth sources: unknown package ${name}")
    endif()

    get_filename_component(_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    set(_manifest "${_root}/source-manifest.json")
    if(NOT EXISTS "${_manifest}")
        message(FATAL_ERROR "Azoth sources: missing ${_manifest}")
    endif()
    file(READ "${_manifest}" _json)
    string(JSON _version ERROR_VARIABLE _error GET "${_json}" version)
    if(_error OR NOT _version EQUAL 2)
        message(FATAL_ERROR "Azoth sources: invalid version in ${_manifest}")
    endif()
    string(JSON _type ERROR_VARIABLE _error TYPE "${_json}" build)
    if(_error OR NOT _type STREQUAL "OBJECT")
        message(FATAL_ERROR "Azoth sources: missing build object in ${_manifest}")
    endif()

    set(_expected HEADERS SOURCES PRIVATE_HEADERS TESTS)
    if(name STREQUAL "rhi")
        list(APPEND _expected HEADER_NAMES IMGUI_HEADER_NAMES UTILS_HEADER_NAMES
                COMMON_SOURCES VULKAN_SOURCES D3D12_SOURCES METAL_COMMON_SOURCES
                METAL_SOURCES METAL4_SOURCES NULL_SOURCES TRACY_SOURCES
                TRACY_METAL_SOURCES TRACY_METAL4_SOURCES IMGUI_SOURCES UTILS_SOURCES)
    endif()
    string(JSON _count LENGTH "${_json}" build)
    list(LENGTH _expected _expected_count)
    if(NOT _count EQUAL _expected_count)
        message(FATAL_ERROR "Azoth sources: unexpected build keys in ${_manifest}")
    endif()
    math(EXPR _last "${_count} - 1")
    foreach(_index RANGE 0 ${_last})
        string(JSON _key MEMBER "${_json}" build ${_index})
        if(NOT _key IN_LIST _expected)
            message(FATAL_ERROR "Azoth sources: unexpected build key ${_key} in ${_manifest}")
        endif()
    endforeach()

    string(TOUPPER "${name}" _upper)
    foreach(_key IN LISTS _expected)
        string(JSON _type ERROR_VARIABLE _error TYPE "${_json}" build ${_key})
        if(_error OR NOT _type STREQUAL "ARRAY")
            message(FATAL_ERROR "Azoth sources: build.${_key} must be an array in ${_manifest}")
        endif()
        string(JSON _length LENGTH "${_json}" build ${_key})
        set(_entries "")
        if(_length GREATER 0)
            math(EXPR _last_entry "${_length} - 1")
            foreach(_index RANGE 0 ${_last_entry})
                string(JSON _entry_type TYPE "${_json}" build ${_key} ${_index})
                if(NOT _entry_type STREQUAL "STRING")
                    message(FATAL_ERROR "Azoth sources: build.${_key} contains a non-string entry")
                endif()
                string(JSON _entry GET "${_json}" build ${_key} ${_index})
                if(_entry STREQUAL "" OR IS_ABSOLUTE "${_entry}" OR _entry MATCHES "[\\\\;$]" OR _entry MATCHES "^[A-Za-z]:")
                    message(FATAL_ERROR "Azoth sources: unsafe build.${_key} path ${_entry}")
                endif()
                string(REPLACE "/" ";" _parts "${_entry}")
                foreach(_part IN LISTS _parts)
                    if(_part STREQUAL "" OR _part STREQUAL "." OR _part STREQUAL "..")
                        message(FATAL_ERROR "Azoth sources: unsafe build.${_key} path ${_entry}")
                    endif()
                endforeach()
                if(_key STREQUAL "HEADERS" OR _key MATCHES "HEADER_NAMES$")
                    if(_key STREQUAL "HEADERS")
                        set(_path "${_root}/lib/include/${_entry}")
                    else()
                        set(_path "${_root}/lib/include/azoth/rhi/${_entry}")
                    endif()
                elseif(_key STREQUAL "TESTS")
                    set(_path "${_root}/tests/${_entry}")
                elseif(_key MATCHES "_SOURCES$" AND NOT _key STREQUAL "SOURCES" AND NOT _key STREQUAL "PRIVATE_HEADERS")
                    set(_path "${_root}/lib/src/rhi/${_entry}")
                else()
                    set(_path "${_root}/lib/src/${_entry}")
                endif()
                if(NOT EXISTS "${_path}" OR IS_DIRECTORY "${_path}")
                    message(FATAL_ERROR "Azoth sources: build.${_key} file missing: ${_entry}")
                endif()
                list(APPEND _entries "${_entry}")
            endforeach()
        endif()
        set(AZOTH_${_upper}_${_key} "${_entries}" PARENT_SCOPE)
    endforeach()
endfunction()
