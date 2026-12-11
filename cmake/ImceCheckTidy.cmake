# SPDX-License-Identifier: Apache-2.0
# Fails when clang-tidy 21 reports anything for a C++ source under the
# repository's .clang-tidy, which sets WarningsAsErrors '*'
# (CODING_STANDARD 3.7).
#
#   cmake -DCLANG_TIDY=<clang-tidy-21> -DROOT=<repository>/.
#         -DBUILD=<build directory with compile_commands.json>
#         -P ImceCheckTidy.cmake
#   cmake -DCLANG_TIDY=<clang-tidy-21> -DROOT=<repository>/.
#         -DFILES=<file;file> -P ImceCheckTidy.cmake
#
# With BUILD it checks every .cc file of the compilation database that is a
# repository file (see ImceSourceFiles.cmake for the excluded directories),
# and the generated link probes <BUILD>/imce_umbrella/<layer>_link.cc, which
# include each layer's umbrella: a header reached by no repository source
# is analysed through them.
# With FILES it checks those files as C++20 without a database.

cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/ImceSourceFiles.cmake")

if(NOT CLANG_TIDY OR NOT ROOT OR (NOT BUILD AND NOT FILES))
  message(FATAL_ERROR "ImceCheckTidy: set CLANG_TIDY, ROOT and BUILD or FILES")
endif()
execute_process(
  COMMAND "${CLANG_TIDY}" --version
  OUTPUT_VARIABLE _version
  RESULT_VARIABLE _rc
)
if(NOT _rc EQUAL 0 OR NOT _version MATCHES "version 21\\.")
  message(FATAL_ERROR
    "ImceCheckTidy: clang-tidy 21 is required (CODING_STANDARD 3.7), "
    "found: ${_version}")
endif()

set(_config "--config-file=${ROOT}/.clang-tidy")
if(FILES)
  foreach(_file IN LISTS FILES)
    if(NOT EXISTS "${_file}" OR IS_DIRECTORY "${_file}")
      message(FATAL_ERROR "ImceCheckTidy: ${_file} does not exist")
    endif()
  endforeach()
  set(_command "${CLANG_TIDY}" --quiet "${_config}" ${FILES} -- -std=c++20)
else()
  set(_database "${BUILD}/compile_commands.json")
  if(NOT EXISTS "${_database}")
    message(FATAL_ERROR "ImceCheckTidy: no ${_database}; configure with "
                        "CMAKE_EXPORT_COMPILE_COMMANDS=ON")
  endif()
  file(READ "${_database}" _json)
  string(JSON _entries LENGTH "${_json}")
  set(_compiled "")
  if(_entries GREATER 0)
    math(EXPR _last "${_entries} - 1")
    foreach(_i RANGE ${_last})
      string(JSON _file GET "${_json}" ${_i} file)
      file(REAL_PATH "${_file}" _file)
      list(APPEND _compiled "${_file}")
    endforeach()
  endif()
  imce_list_files("${ROOT}" _sources "*.cc")
  file(GLOB _probes "${BUILD}/imce_umbrella/*_link.cc")
  list(APPEND _sources ${_probes})
  set(FILES "")
  foreach(_source IN LISTS _sources)
    file(REAL_PATH "${_source}" _real)
    if(_real IN_LIST _compiled)
      list(APPEND FILES "${_source}")
    endif()
  endforeach()
  if(NOT FILES)
    message(STATUS "ImceCheckTidy: no files to check")
    return()
  endif()
  set(_command "${CLANG_TIDY}" --quiet "${_config}" -p "${BUILD}" ${FILES})
endif()
list(JOIN FILES " " _listed)
message(STATUS "ImceCheckTidy: checks ${_listed}")

execute_process(
  COMMAND ${_command}
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _output
  ERROR_VARIABLE _output
)
if(NOT _rc EQUAL 0)
  # The tool's output is printed as it is: FATAL_ERROR re-wraps long lines,
  # which would split "<file>:<line>:<column>: error" on a long path.
  message("ImceCheckTidy: clang-tidy failed:\n${_output}")
  message(FATAL_ERROR "ImceCheckTidy: clang-tidy exited with ${_rc}; "
                      "its diagnostics are above")
endif()
list(LENGTH FILES _count)
message(STATUS "ImceCheckTidy: ${_count} files pass clang-tidy")
