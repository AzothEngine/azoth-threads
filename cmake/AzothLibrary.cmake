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

# Before the guard so every scope that includes this gets the link flag.
include("${CMAKE_CURRENT_LIST_DIR}/AzothAppleLink.cmake")

include_guard(GLOBAL)
include(FetchContent)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
option(AZOTH_LIBRARIES_INSTALL "Install the standalone Azoth libraries" ${PROJECT_IS_TOP_LEVEL})

function(azoth_library_linkage out_var)
    if(DEFINED AZOTH_STATIC_BUILD)
        if(AZOTH_STATIC_BUILD)
            set(_linkage STATIC)
        else()
            set(_linkage SHARED)
        endif()
    elseif(DEFINED BUILD_SHARED_LIBS AND NOT BUILD_SHARED_LIBS)
        set(_linkage STATIC)
    else()
        set(_linkage SHARED)
    endif()
    set(${out_var} "${_linkage}" PARENT_SCOPE)
endfunction()

function(azoth_library_layout package_root)
    if(EXISTS "${package_root}/lib/include")
        set(AZOTH_LIBRARY_SOURCE_ROOT "${package_root}" PARENT_SCOPE)
        return()
    endif()

    if(NOT AZOTH_LIBRARY_TREE)
        message(FATAL_ERROR "${package_root} has no lib/include. "
                "Set AZOTH_LIBRARY_TREE to the folder that holds lib and tests and AZOTH_LIBRARY_LICENSES_DIR to its licenses.")
    endif()

    set(AZOTH_LIBRARY_SOURCE_ROOT "${AZOTH_LIBRARY_TREE}" PARENT_SCOPE)
endfunction()

# The path of a file in the library tree. An exported package holds lib beside this file's folder.
function(azoth_library_pin relative out_var)
    get_filename_component(_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    if(NOT EXISTS "${_root}/lib/include")
        if(NOT AZOTH_LIBRARY_TREE)
            message(FATAL_ERROR "${_root} has no lib/include. Set AZOTH_LIBRARY_TREE to the folder that holds lib and tests.")
        endif()

        set(_root "${AZOTH_LIBRARY_TREE}")
    endif()
    set(${out_var} "${_root}/${relative}" PARENT_SCOPE)
endfunction()

function(azoth_library_fetch name repository)
    cmake_parse_arguments(PARSE_ARGV 2 _fetch "" "" "PATCHES")
    string(TOUPPER "${name}" _upper)
    set(_tag origin/main)
    if(_fetch_UNPARSED_ARGUMENTS)
        set(_tag "${_fetch_UNPARSED_ARGUMENTS}")
    elseif(NOT FETCHCONTENT_SOURCE_DIR_${_upper} AND NOT FETCHCONTENT_FULLY_DISCONNECTED
            AND NOT FETCHCONTENT_UPDATES_DISCONNECTED AND NOT FETCHCONTENT_UPDATES_DISCONNECTED_${_upper})
        find_package(Git QUIET REQUIRED)
        execute_process(COMMAND "${GIT_EXECUTABLE}" ls-remote "${repository}" refs/heads/main
                RESULT_VARIABLE _status OUTPUT_VARIABLE _refs ERROR_VARIABLE _error)
        string(FIND "${_refs}" "\t" _end)
        if(NOT _status EQUAL 0 OR _end LESS 1)
            message(FATAL_ERROR "${name}: cannot read main from ${repository}. "
                    "Set FETCHCONTENT_UPDATES_DISCONNECTED to ON to build with what was already fetched.\n${_error}")
        endif()

        string(SUBSTRING "${_refs}" 0 ${_end} _tag)
    endif()
    set(_patch_step "")
    if(_fetch_PATCHES)
        list(JOIN _fetch_PATCHES "|" _patch_list)
        set(_patch_step PATCH_COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=<SOURCE_DIR>" "-DPATCH_FILES=${_patch_list}"
                -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/AzothApplyPatches.cmake")
    endif()
    FetchContent_Declare(${name} GIT_REPOSITORY "${repository}" GIT_TAG ${_tag} ${_patch_step})
    FetchContent_MakeAvailable(${name})
endfunction()

function(azoth_library_dependency module package target)
    if(TARGET ${target})
        return()
    endif()

    string(TOUPPER "${module}" _upper)
    string(REPLACE "-" "_" _upper "${_upper}")
    set(_override "AZOTH_${_upper}_SOURCE_DIR")
    set(${_override} "${${_override}}" CACHE PATH "Local source for ${package}")
    set(_selected "")
    if(${_override})
        set(_selected "${${_override}}")
    else()
        set(_candidates "")
        if(AZOTH_LIBRARY_DIR)
            list(APPEND _candidates "${AZOTH_LIBRARY_DIR}/${module}" "${AZOTH_LIBRARY_DIR}/azoth-${module}")
        endif()

        if(AZOTH_OSS_DIR)
            list(APPEND _candidates "${AZOTH_OSS_DIR}/azoth-${module}" "${AZOTH_OSS_DIR}/${module}")
        endif()

        foreach(_candidate IN LISTS _candidates)
            if(EXISTS "${_candidate}" OR IS_SYMLINK "${_candidate}")
                set(_selected "${_candidate}")
                break()
            endif()
        endforeach()
    endif()

    if(AZOTH_LIBRARIES_INSTALL)
        set(AZOTH_${_upper}_INSTALL ON)
    endif()

    if(_selected)
        if(NOT EXISTS "${_selected}/CMakeLists.txt")
            message(FATAL_ERROR "${package}: local module has no CMakeLists.txt: ${_selected}")
        endif()

        get_filename_component(_selected "${_selected}" REALPATH)
        get_property(_adding GLOBAL PROPERTY "AZOTH_LIBRARY_ADDING_${_selected}")
        if(_adding)
            message(FATAL_ERROR "${package}: circular library dependency before ${target} was declared")
        endif()

        set_property(GLOBAL PROPERTY "AZOTH_LIBRARY_ADDING_${_selected}" ON)
        add_subdirectory("${_selected}" "${CMAKE_BINARY_DIR}/libraries/${module}")
        set_property(GLOBAL PROPERTY "AZOTH_LIBRARY_ADDING_${_selected}" OFF)
    else()
        azoth_library_fetch(azoth-${module} "https://github.com/AzothEngine/azoth-${module}.git")
    endif()

    if(NOT TARGET ${target})
        message(FATAL_ERROR "${package}: dependency did not provide ${target}")
    endif()
endfunction()

function(azoth_library_headers target source_root)
    get_target_property(_type ${target} TYPE)
    if(_type STREQUAL "INTERFACE_LIBRARY")
        set(_usage INTERFACE)
    else()
        set(_usage PUBLIC)
    endif()
    get_target_property(_binary ${target} BINARY_DIR)
    set(_tree "${_binary}/include/${target}")
    foreach(_header IN LISTS ARGN)
        set(_original "${source_root}/lib/include/${_header}")
        if(NOT EXISTS "${_original}")
            message(FATAL_ERROR "${target}: missing public header ${_original}")
        endif()

        # include-cleaner reads always_keep from the included forwarder.
        file(READ "${_original}" _text)
        string(FIND "${_text}" "IWYU pragma: always_keep" _keep)
        set(_pragma "")
        if(NOT _keep EQUAL -1)
            set(_pragma "// IWYU pragma: always_keep\n")
        endif()
        file(CONFIGURE OUTPUT "${_tree}/${_header}" CONTENT "#pragma once\n${_pragma}#include \"${_original}\" // IWYU pragma: export\n")
        get_filename_component(_directory "${_header}" DIRECTORY)
        if(AZOTH_LIBRARIES_INSTALL)
            install(FILES "${_original}" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${_directory}")
        endif()
        if(_type STREQUAL "INTERFACE_LIBRARY")
            target_sources(${target} PUBLIC "$<BUILD_INTERFACE:${_original}>")
            target_sources(${target} INTERFACE "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/${_header}>")
        else()
            target_sources(${target} PRIVATE "${_original}")
        endif()
    endforeach()
    set_property(TARGET ${target} APPEND PROPERTY AZOTH_LIBRARY_FORWARDERS ${ARGN})
    get_property(_pruning TARGET ${target} PROPERTY AZOTH_LIBRARY_FORWARDERS_PRUNED SET)
    if(NOT _pruning)
        set_property(TARGET ${target} PROPERTY AZOTH_LIBRARY_FORWARDERS_PRUNED ON)

        # A target can list its headers over several calls. So prune once the whole project has configured.
        cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL _azoth_library_prune_forwarders [[${target}]] [[${_tree}]])")
    endif()
    target_include_directories(${target} ${_usage}
            "$<BUILD_INTERFACE:${_tree}>"
            "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
    target_compile_features(${target} ${_usage} cxx_std_23)
endfunction()

function(_azoth_library_prune_forwarders target tree)
    file(GLOB_RECURSE _forwarders RELATIVE "${tree}" "${tree}/*")
    get_property(_listed TARGET ${target} PROPERTY AZOTH_LIBRARY_FORWARDERS)
    if(_listed)
        list(REMOVE_ITEM _forwarders ${_listed})
    endif()
    list(TRANSFORM _forwarders PREPEND "${tree}/")
    file(REMOVE ${_forwarders})
endfunction()

function(azoth_library_options target prefix)
    set_target_properties(${target} PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON INSTALL_RPATH_USE_LINK_PATH ON)
    get_target_property(_type ${target} TYPE)
    string(FIND "${prefix}" "AZOTH_" _at)
    string(LENGTH "AZOTH_" _length)
    set(_name "")
    if(_at EQUAL 0)
        string(SUBSTRING "${prefix}" ${_length} -1 _name)
    endif()

    if(_name STREQUAL "")
        message(FATAL_ERROR "azoth_library_options: prefix '${prefix}' of ${target} must be AZOTH_ followed by the module name")
    endif()

    set(_api "AZO_${_name}_API")

    if(_type STREQUAL "STATIC_LIBRARY")
        target_compile_definitions(${target} PUBLIC ${prefix}_STATIC "${_api}=")
    else()
        target_compile_definitions(${target} PRIVATE ${prefix}_EXPORTS)
    endif()

    if(_type STREQUAL "SHARED_LIBRARY" OR _type STREQUAL "MODULE_LIBRARY")
        target_compile_definitions(${target} PRIVATE "${_api}=AZO_ATTR_EXPORT" INTERFACE "${_api}=AZO_ATTR_IMPORT")
    endif()

    if(AZOTH_LIBRARIES_NO_EXCEPTIONS)
        if(MSVC)
            target_compile_options(${target} PUBLIC /EHs-c-)
            target_compile_definitions(${target} PUBLIC _HAS_EXCEPTIONS=0)
        else()
            target_compile_options(${target} PUBLIC -fno-exceptions)
        endif()
    endif()

    if(AZOTH_LIBRARIES_SANITIZER)
        if(MSVC)
            message(FATAL_ERROR "Azoth library sanitizer builds require Clang or GCC")
        endif()

        target_compile_options(${target} PUBLIC "-fsanitize=${AZOTH_LIBRARIES_SANITIZER}" -fno-omit-frame-pointer)
        target_link_options(${target} PUBLIC "-fsanitize=${AZOTH_LIBRARIES_SANITIZER}")
    endif()
endfunction()

function(azoth_library_install target package export_name)
    if(NOT AZOTH_LIBRARIES_INSTALL)
        return()
    endif()

    set_target_properties(${target} PROPERTIES EXPORT_NAME "${export_name}")
    install(TARGETS ${target} EXPORT ${package}Targets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(EXPORT ${package}Targets FILE ${package}Targets.cmake NAMESPACE azoth:: DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${package}")
    set(_dependencies "")
    foreach(_dependency IN LISTS ARGN)
        string(APPEND _dependencies "find_dependency(${_dependency})\n")
    endforeach()
    set(_config "${CMAKE_CURRENT_BINARY_DIR}/${package}Config.cmake.in")
    file(WRITE "${_config}" "@PACKAGE_INIT@\ninclude(CMakeFindDependencyMacro)\n${_dependencies}include(\"\${CMAKE_CURRENT_LIST_DIR}/${package}Targets.cmake\")\n")
    configure_package_config_file("${_config}" "${CMAKE_CURRENT_BINARY_DIR}/${package}Config.cmake" INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${package}")
    write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/${package}ConfigVersion.cmake" VERSION 1.0.0 COMPATIBILITY SameMajorVersion)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${package}Config.cmake" "${CMAKE_CURRENT_BINARY_DIR}/${package}ConfigVersion.cmake" DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${package}")
endfunction()

function(azoth_library_test_dependency)
    if(TARGET GTest::gtest_main)
        return()
    endif()

    set(INSTALL_GTEST OFF)
    if(AZOTH_GTEST_SOURCE_DIR)
        set(FETCHCONTENT_SOURCE_DIR_GOOGLETEST "${AZOTH_GTEST_SOURCE_DIR}")
    endif()
    azoth_library_pin(lib/pins/googletest.cmake _pin)
    include("${_pin}")
    azoth_library_fetch(googletest ${AZOTH_GOOGLETEST_REPOSITORY} ${AZOTH_GOOGLETEST_TAG})
endfunction()

function(azoth_library_notices package source_root definition_root)
    if(NOT AZOTH_LIBRARIES_INSTALL)
        return()
    endif()

    set(_exported FALSE)
    if(EXISTS "${definition_root}/LICENSE")
        set(_exported TRUE)
        set(_license "${definition_root}/LICENSE")
    else()
        set(_licenses "${AZOTH_LIBRARY_LICENSES_DIR}")
        set(_license "${_licenses}/LicenseRef-Azoth-Public-1.0.txt")
    endif()
    install(FILES "${_license}" DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/licenses/${package}" RENAME LICENSE)
    foreach(_notice IN LISTS ARGN)
        string(FIND "${_notice}" ":" _colon)
        if(_colon EQUAL -1)
            set(_name "${_notice}")
            set(_placed "LICENSES/${_notice}")
        else()
            string(SUBSTRING "${_notice}" 0 ${_colon} _name)
            math(EXPR _after "${_colon} + 1")
            string(SUBSTRING "${_notice}" ${_after} -1 _placed)
        endif()

        if(_exported)
            set(_file "${definition_root}/${_placed}")
        else()
            set(_file "${_licenses}/${_name}")
        endif()
        install(FILES "${_file}" DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/licenses/${package}" RENAME "${_name}")
    endforeach()
endfunction()
