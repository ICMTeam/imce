# SPDX-License-Identifier: Apache-2.0
# Fails when clang-tidy 21 reports anything for a C++ source under the
# repository's .clang-tidy, which sets WarningsAsErrors '*'
# (CODING_STANDARD 3.7).
#
#   cmake -DCLANG_TIDY=<clang-tidy-21> -DROOT=<repository>/.
#         -DBUILD=<build directory with compile_commands.json>
#         -DNINJA=<ninja> [-DJOBS=<n>] [-DTIDY_CACHE=<directory>]
#         -P ImceCheckTidy.cmake
#   cmake -DCLANG_TIDY=<clang-tidy-21> -DROOT=<repository>/.
#         -DFILES=<file;file> -P ImceCheckTidy.cmake
#
# With BUILD it checks every .cc file of the compilation database that is a
# repository file (see ImceSourceFiles.cmake for the excluded directories),
# and the generated link probes <BUILD>/imce_umbrella/<layer>_link.cc, which
# include each layer's umbrella: a header reached by no repository source
# is analysed through them. Each file is analysed by its own clang-tidy
# process; NINJA runs at most JOBS of them at once (JOBS, a whole number from
# 1 to 9999, default: $ENV{IMCE_TIDY_JOBS} when set, else the logical cores;
# see ImceTidyJobs.cmake), and clang-scan-deps scans with as many jobs.
# A pass is cached in TIDY_CACHE (default <BUILD>/imce_tidy_cache) under a key
# made of the clang-tidy version, the .clang-tidy file, every compile command
# and directory of the file, the file's path and SHA-256, and the path and
# SHA-256 of every file its compile entries read as Clang's preprocessor
# finds them at the time of the run (clang-scan-deps of the same LLVM
# installation and release as clang-tidy, run on each check, so the build's
# own dependency records are not used). clang-tidy analyses copies of
# .clang-tidy and of the file's database entries taken for the key. Without that tool, when a scan
# fails, or when a scanned path cannot be read back exactly, every file is
# analysed. A pass is stored only if a scan after the analysis gives the same
# key, and a failure is never stored.
# With FILES it checks those files as C++20 without a database, in one
# process and without a cache.

cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/ImceSourceFiles.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ImceTidyJobs.cmake")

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
  list(JOIN FILES " " _listed)
  message(STATUS "ImceCheckTidy: checks ${_listed}")
  execute_process(
    COMMAND "${CLANG_TIDY}" --quiet "${_config}" ${FILES} -- -std=c++20
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _output
    ERROR_VARIABLE _output
  )
  if(NOT _rc EQUAL 0)
    # The tool's output is printed as it is: FATAL_ERROR re-wraps long
    # lines, which would split "<file>:<line>:<column>: error" on a long path.
    message("ImceCheckTidy: clang-tidy failed:\n${_output}")
    message(FATAL_ERROR "ImceCheckTidy: clang-tidy exited with ${_rc}; "
                        "its diagnostics are above")
  endif()
  list(LENGTH FILES _count)
  message(STATUS "ImceCheckTidy: ${_count} files pass clang-tidy")
  return()
endif()

if(NOT NINJA)
  message(FATAL_ERROR "ImceCheckTidy: set NINJA to run the files in parallel")
endif()
if(DEFINED JOBS)
  imce_tidy_jobs_check("JOBS" "${JOBS}")
else()
  imce_tidy_jobs_default(JOBS)
endif()
if(NOT TIDY_CACHE)
  set(TIDY_CACHE "${BUILD}/imce_tidy_cache")
endif()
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
    # Every entry of each compiled file (clang-tidy analyses each one).
    string(SHA1 _file_id "${_file}")
    list(APPEND _file_entries_${_file_id} ${_i})
    string(JSON _dir GET "${_json}" ${_i} directory)
    string(JSON _cmd ERROR_VARIABLE _err GET "${_json}" ${_i} command)
    if(_err)
      string(JSON _cmd GET "${_json}" ${_i} arguments)
    endif()
    set(_entry_dir_${_i} "${_dir}")
    set(_entry_cmd_${_i} "${_cmd}")
  endforeach()
endif()
imce_list_files("${ROOT}" _sources "*.cc")
file(GLOB _probes "${BUILD}/imce_umbrella/*_link.cc")
list(APPEND _sources ${_probes})
set(FILES "")
set(_ids "")
foreach(_source IN LISTS _sources)
  file(REAL_PATH "${_source}" _real)
  string(SHA1 _file_id "${_real}")
  if(DEFINED _file_entries_${_file_id})
    list(APPEND FILES "${_source}")
    list(APPEND _ids ${_file_id})
  endif()
endforeach()
if(NOT FILES)
  message(STATUS "ImceCheckTidy: no files to check")
  return()
endif()
list(JOIN FILES " " _listed)
message(STATUS "ImceCheckTidy: checks ${_listed}")

# The files each compile entry reads, as Clang's preprocessor finds them now:
# clang-scan-deps of the clang-tidy installation over a database of the
# entries of FILES (its version must be clang-tidy's). Without it, or when a
# scan fails or a path cannot be read back exactly, nothing is taken from the
# cache.
file(MAKE_DIRECTORY "${TIDY_CACHE}")
string(REGEX MATCH "version [0-9]+\\.[0-9]+\\.[0-9]+" _tidy_release "${_version}")
file(REAL_PATH "${CLANG_TIDY}" _tidy_real)
get_filename_component(_tidy_dir "${_tidy_real}" DIRECTORY)
set(_scan_deps "${_tidy_dir}/clang-scan-deps")
set(_scan_ok FALSE)
if(_tidy_release AND EXISTS "${_scan_deps}")
  execute_process(COMMAND "${_scan_deps}" --version OUTPUT_VARIABLE _scan_version
                  RESULT_VARIABLE _rc ERROR_QUIET)
  string(REGEX MATCH "version [0-9]+\\.[0-9]+\\.[0-9]+" _scan_release "${_scan_version}")
  if(_rc EQUAL 0 AND _scan_release STREQUAL _tidy_release)
    set(_scan_ok TRUE)
  endif()
endif()
if(NOT _scan_ok)
  message(STATUS "ImceCheckTidy: no clang-scan-deps of clang-tidy's release "
                 "beside it; every file is analysed")
endif()
set(_indices "")
foreach(_file_id IN LISTS _ids)
  list(APPEND _indices ${_file_entries_${_file_id}})
endforeach()
list(LENGTH _indices _scan_count)
set(_scan_db "[")
set(_sep "")
foreach(_i IN LISTS _indices)
  string(JSON _entry GET "${_json}" ${_i})
  string(APPEND _scan_db "${_sep}${_entry}")
  set(_sep ",")
endforeach()
string(APPEND _scan_db "]")
# clang-tidy analyses these copies, from which the keys are made, and not
# the live .clang-tidy and database, which may change while it runs.
file(MAKE_DIRECTORY "${TIDY_CACHE}/scan")
file(WRITE "${TIDY_CACHE}/scan/compile_commands.json" "${_scan_db}")
file(COPY_FILE "${ROOT}/.clang-tidy" "${TIDY_CACHE}/scan/clang-tidy.yaml")
set(_config "--config-file=${TIDY_CACHE}/scan/clang-tidy.yaml")

execute_process(COMMAND "${CMAKE_COMMAND}" -E sha256sum
                        "${TIDY_CACHE}/scan/clang-tidy.yaml"
                OUTPUT_VARIABLE _config_hash)
string(REGEX REPLACE " .*" "" _config_hash "${_config_hash}")
string(STRIP "${_version}" _version_line)

# Sets <prefix><n> to the key of the n-th file of FILES, or to "" (analysed
# without the cache). Map names are SHA-1 digests of the exact paths.
function(_imce_tidy_keys prefix)
  set(_n 0)
  foreach(_source IN LISTS FILES)
    set(${prefix}${_n} "" PARENT_SCOPE)
    math(EXPR _n "${_n} + 1")
  endforeach()
  if(NOT _scan_ok)
    return()
  endif()
  execute_process(
    COMMAND "${_scan_deps}" "-compilation-database=${TIDY_CACHE}/scan/compile_commands.json"
            -format=make -j "${JOBS}"
    OUTPUT_FILE "${TIDY_CACHE}/scan/deps.txt"
    ERROR_FILE "${TIDY_CACHE}/scan/errors.txt"
    RESULT_VARIABLE _rc
  )
  if(NOT _rc EQUAL 0)
    message(STATUS "ImceCheckTidy: clang-scan-deps failed; every file is analysed")
    return()
  endif()
  file(READ "${TIDY_CACHE}/scan/deps.txt" _text)
  # Make syntax escapes '$', '#', spaces and some backslashes; a path that
  # needs it, or that CMake cannot carry in a list, is not read back.
  if(_text MATCHES "[$#;]|\\[|\\]|\\\\[^\n]")
    message(STATUS "ImceCheckTidy: a scanned path cannot be read exactly; "
                   "every file is analysed")
    return()
  endif()
  string(REPLACE "\\\n" " " _text "${_text}")
  string(REPLACE "\n" ";" _rules "${_text}")
  set(_rule_count 0)
  foreach(_rule IN LISTS _rules)
    if(NOT _rule MATCHES "^[^ :]+: +(.+)$")
      continue()
    endif()
    string(REGEX REPLACE " +" ";" _deps "${CMAKE_MATCH_1}")
    list(GET _deps 0 _main)
    file(REAL_PATH "${_main}" _main)
    string(SHA1 _main_id "${_main}")
    list(APPEND _scanned_${_main_id} ${_deps})
    math(EXPR _rule_count "${_rule_count} + 1")
  endforeach()
  if(NOT _rule_count EQUAL _scan_count)
    message(STATUS "ImceCheckTidy: clang-scan-deps gave ${_rule_count} of "
                   "${_scan_count} entries; every file is analysed")
    return()
  endif()
  set(_n 0)
  foreach(_source _file_id IN ZIP_LISTS FILES _ids)
    file(REAL_PATH "${_source}" _real)
    string(SHA1 _main_id "${_real}")
    set(_material "tidy ${_version_line}\nconfig ${_config_hash}\n")
    foreach(_i IN LISTS _file_entries_${_file_id})
      string(APPEND _material "directory ${_entry_dir_${_i}}\n"
                              "command ${_entry_cmd_${_i}}\n")
    endforeach()
    set(_fresh TRUE)
    if(NOT _scanned_${_main_id})
      set(_fresh FALSE)
    endif()
    foreach(_dep IN LISTS _scanned_${_main_id})
      if(NOT IS_ABSOLUTE "${_dep}" OR NOT EXISTS "${_dep}" OR IS_DIRECTORY "${_dep}")
        set(_fresh FALSE)
        break()
      endif()
      string(SHA1 _dep_id "${_dep}")
      if(NOT DEFINED _sha_${_dep_id})
        file(SHA256 "${_dep}" _sha_${_dep_id})
      endif()
      string(APPEND _material "file ${_dep} ${_sha_${_dep_id}}\n")
    endforeach()
    if(_fresh)
      file(SHA256 "${_source}" _source_sha)
      string(APPEND _material "source ${_source} ${_source_sha}\n")
      string(SHA256 _key "${_material}")
      set(${prefix}${_n} "${_key}" PARENT_SCOPE)
    endif()
    math(EXPR _n "${_n} + 1")
  endforeach()
endfunction()
_imce_tidy_keys(_key_)

# A Ninja file with one edge per file: a cached pass has no edge.
set(_run "${TIDY_CACHE}/run")
file(REMOVE_RECURSE "${_run}")
file(MAKE_DIRECTORY "${_run}" "${TIDY_CACHE}/pass")
function(_imce_ninja_path out value)
  string(REPLACE "$" "$$" value "${value}")
  string(REPLACE ":" "$:" value "${value}")
  string(REPLACE " " "$ " value "${value}")
  set(${out} "${value}" PARENT_SCOPE)
endfunction()
foreach(_path IN ITEMS "${CLANG_TIDY}" "${ROOT}" "${BUILD}" "${TIDY_CACHE}" ${FILES})
  if(_path MATCHES "['\n]")
    message(FATAL_ERROR "ImceCheckTidy: cannot quote the path '${_path}'")
  endif()
endforeach()
string(REPLACE "$" "$$" _q_tidy "${CLANG_TIDY}")
string(REPLACE "$" "$$" _q_config "${_config}")
string(REPLACE "$" "$$" _q_build "${TIDY_CACHE}/scan")
set(_ninja "rule tidy\n  command = '${_q_tidy}' --quiet '${_q_config}' -p '${_q_build}' '$file' > '$log' 2>&1 && touch '$out'\n  description = clang-tidy $file\n")
set(_n 0)
set(_cached 0)
set(_analysed 0)
foreach(_source IN LISTS FILES)
  set(_ok_${_n} "${_run}/ok-${_n}")
  if(_key_${_n} AND EXISTS "${TIDY_CACHE}/pass/${_key_${_n}}")
    math(EXPR _cached "${_cached} + 1")
    file(TOUCH "${_ok_${_n}}")
  else()
    math(EXPR _analysed "${_analysed} + 1")
    _imce_ninja_path(_out "${_ok_${_n}}")
    string(REPLACE "$" "$$" _q_file "${_source}")
    string(REPLACE "$" "$$" _q_log "${_run}/log-${_n}.txt")
    string(APPEND _ninja "build ${_out}: tidy\n  file = ${_q_file}\n  log = ${_q_log}\n")
  endif()
  math(EXPR _n "${_n} + 1")
endforeach()
file(WRITE "${_run}/build.ninja" "${_ninja}")
message(STATUS "ImceCheckTidy: ${_analysed} to analyse with ${JOBS} jobs, "
               "${_cached} passed before with the same inputs")
set(_rc 0)
if(_analysed GREATER 0)
  execute_process(
    COMMAND "${NINJA}" -C "${_run}" -k 0 -j "${JOBS}"
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _ninja_output
    ERROR_VARIABLE _ninja_output
  )
endif()
# A pass is kept only under a key that a second scan, after the analysis,
# gives again (no input changed while clang-tidy ran).
if(_analysed GREATER 0)
  _imce_tidy_keys(_after_)
endif()
set(_failed "")
set(_output "")
set(_n 0)
foreach(_source IN LISTS FILES)
  if(EXISTS "${_ok_${_n}}" AND _key_${_n} AND _after_${_n} STREQUAL _key_${_n}
     AND NOT EXISTS "${TIDY_CACHE}/pass/${_key_${_n}}")
    file(TOUCH "${TIDY_CACHE}/pass/${_key_${_n}}")
  endif()
  if(NOT EXISTS "${_ok_${_n}}")
    list(APPEND _failed "${_source}")
    if(EXISTS "${_run}/log-${_n}.txt")
      file(READ "${_run}/log-${_n}.txt" _log)
      string(APPEND _output "${_log}")
    endif()
  endif()
  math(EXPR _n "${_n} + 1")
endforeach()
if(_failed OR NOT _rc EQUAL 0)
  # The tool's output is printed as it is: FATAL_ERROR re-wraps long lines,
  # which would split "<file>:<line>:<column>: error" on a long path.
  message("ImceCheckTidy: clang-tidy failed:\n${_output}")
  if(NOT _failed)
    message("ImceCheckTidy: ninja failed:\n${_ninja_output}")
  endif()
  list(JOIN _failed " " _failed)
  message(FATAL_ERROR "ImceCheckTidy: clang-tidy failed on ${_failed}; "
                      "its diagnostics are above")
endif()
list(LENGTH FILES _count)
message(STATUS "ImceCheckTidy: ${_count} files pass clang-tidy "
               "(${_cached} from the cache)")
