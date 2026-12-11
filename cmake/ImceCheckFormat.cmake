# SPDX-License-Identifier: Apache-2.0
# Fails when a C++ or CUDA file differs from what clang-format 21 produces
# with the repository's .clang-format.
#
#   cmake -DCLANG_FORMAT=<clang-format-21> -DROOT=<repository>/.
#         [-DFILES=<file;file>] -P ImceCheckFormat.cmake
#
# Without FILES it checks every file of the repository (see
# ImceSourceFiles.cmake for the excluded directories).

cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/ImceSourceFiles.cmake")

if(NOT CLANG_FORMAT OR NOT ROOT)
  message(FATAL_ERROR "ImceCheckFormat: set CLANG_FORMAT and ROOT")
endif()
execute_process(
  COMMAND "${CLANG_FORMAT}" --version
  OUTPUT_VARIABLE _version
  RESULT_VARIABLE _rc
)
if(NOT _rc EQUAL 0 OR NOT _version MATCHES "version 21\\.")
  message(FATAL_ERROR
    "ImceCheckFormat: clang-format 21 is required (CODING_STANDARD 3.7), "
    "found: ${_version}")
endif()

foreach(_file IN LISTS FILES)
  if(NOT EXISTS "${_file}" OR IS_DIRECTORY "${_file}")
    message(FATAL_ERROR "ImceCheckFormat: ${_file} does not exist")
  endif()
endforeach()
if(NOT FILES)
  imce_list_files("${ROOT}" FILES "*.h" "*.cc" "*.cu")
endif()
if(NOT FILES)
  message(STATUS "ImceCheckFormat: no files to check")
  return()
endif()

execute_process(
  COMMAND "${CLANG_FORMAT}" --dry-run --Werror "--style=file:${ROOT}/.clang-format"
          ${FILES}
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _output
  ERROR_VARIABLE _output
)
if(NOT _rc EQUAL 0)
  # The tool's output is printed as it is: FATAL_ERROR re-wraps long lines,
  # which would split "<file>:<line>:<column>: error" on a long path.
  message("ImceCheckFormat: files are not formatted:\n${_output}")
  message(FATAL_ERROR "ImceCheckFormat: clang-format exited with ${_rc}; "
                      "its diagnostics are above")
endif()
list(LENGTH FILES _count)
message(STATUS "ImceCheckFormat: ${_count} files formatted")
