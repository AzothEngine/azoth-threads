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

# Applies PATCH_FILES to SOURCE_DIR. A patch that is already in the tree is left alone.
find_package(Git REQUIRED QUIET)
get_filename_component(_source_parent "${SOURCE_DIR}" DIRECTORY)
set(_git "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${_source_parent}" "${GIT_EXECUTABLE}")
string(REPLACE "|" ";" _patches "${PATCH_FILES}")
foreach(_patch IN LISTS _patches)
    execute_process(COMMAND ${_git} apply --reverse --check --whitespace=nowarn "${_patch}"
            WORKING_DIRECTORY "${SOURCE_DIR}" RESULT_VARIABLE _applied OUTPUT_QUIET ERROR_QUIET)
    if(_applied EQUAL 0)
        continue()
    endif()

    execute_process(COMMAND ${_git} apply --whitespace=nowarn "${_patch}"
            WORKING_DIRECTORY "${SOURCE_DIR}" RESULT_VARIABLE _result ERROR_VARIABLE _error)
    if(NOT _result EQUAL 0)
        message(FATAL_ERROR "${_patch} does not apply to ${SOURCE_DIR}\n${_error}")
    endif()
endforeach()
