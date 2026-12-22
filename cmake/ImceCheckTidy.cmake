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
# process; NINJA runs them in parallel (JOBS, default: the logical cores).
# A pass is cached in TIDY_CACHE (default <BUILD>/imce_tidy_cache) under a key
# made of the clang-tidy version, the .clang-tidy file, the file's compile
# command and directory, and the path and SHA-256 of the file and of every
# header Ninja recorded for its object. The cache is used for a file only
# when its object is newer than compile_commands.json and than every one of
# those files (so the recorded headers are the ones it includes); otherwise
# the file is analysed. A failure is never cached.
# With FILES it checks those files as C++20 without a database, in one
# process and without a cache.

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
if(NOT JOBS)
  cmake_host_system_information(RESULT JOBS QUERY NUMBER_OF_LOGICAL_CORES)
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
    string(MAKE_C_IDENTIFIER "${_file}" _file_id)
    list(APPEND _file_entries_${_file_id} ${_i})
    string(JSON _dir GET "${_json}" ${_i} directory)
    string(JSON _out ERROR_VARIABLE _err GET "${_json}" ${_i} output)
    if(_err)
      set(_out "")
    endif()
    string(JSON _cmd ERROR_VARIABLE _err GET "${_json}" ${_i} command)
    if(_err)
      string(JSON _cmd GET "${_json}" ${_i} arguments)
    endif()
    set(_entry_dir_${_i} "${_dir}")
    set(_entry_out_${_i} "${_out}")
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
  string(MAKE_C_IDENTIFIER "${_real}" _file_id)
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

# The headers Ninja recorded for each object.
set(_objects "")
set(_indices "")
foreach(_file_id IN LISTS _ids)
  list(APPEND _indices ${_file_entries_${_file_id}})
endforeach()
foreach(_i IN LISTS _indices)
  if(_entry_out_${_i})
    if(IS_ABSOLUTE "${_entry_out_${_i}}")
      set(_object "${_entry_out_${_i}}")
    else()
      set(_object "${_entry_dir_${_i}}/${_entry_out_${_i}}")
    endif()
    file(RELATIVE_PATH _object_rel "${BUILD}" "${_object}")
    set(_object_${_i} "${_object}")
    list(APPEND _objects "${_object_rel}")
  endif()
endforeach()
set(_deps_file "${TIDY_CACHE}/deps.txt")
file(MAKE_DIRECTORY "${TIDY_CACHE}")
set(_deps_ok FALSE)
if(_objects)
  execute_process(
    COMMAND "${NINJA}" -C "${BUILD}" -t deps ${_objects}
    OUTPUT_FILE "${_deps_file}"
    RESULT_VARIABLE _rc
    ERROR_QUIET
  )
  if(_rc EQUAL 0)
    set(_deps_ok TRUE)
  endif()
endif()
if(_deps_ok)
  file(STRINGS "${_deps_file}" _lines)
  set(_current "")
  foreach(_line IN LISTS _lines)
    if(_line MATCHES "^([^ ].*): #deps [0-9]+, deps mtime [0-9]+ \\((VALID|STALE)\\)$")
      string(MAKE_C_IDENTIFIER "${CMAKE_MATCH_1}" _current)
      set(_valid_${_current} "${CMAKE_MATCH_2}")
      set(_deps_${_current} "")
    elseif(_line MATCHES "^    (.+)$" AND _current)
      list(APPEND _deps_${_current} "${CMAKE_MATCH_1}")
    endif()
  endforeach()
endif()

# Modification times with nanoseconds (GNU stat), as <seconds>.<9 digits>,
# compared with VERSION_GREATER (component by component, as integers).
set(_stat_list "${_database}")
foreach(_i IN LISTS _indices)
  if(DEFINED _object_${_i})
    list(APPEND _stat_list "${_object_${_i}}")
    file(RELATIVE_PATH _object_rel "${BUILD}" "${_object_${_i}}")
    string(MAKE_C_IDENTIFIER "${_object_rel}" _id)
    foreach(_dep IN LISTS _deps_${_id})
      if(NOT IS_ABSOLUTE "${_dep}")
        set(_dep "${BUILD}/${_dep}")
      endif()
      list(APPEND _stat_list "${_dep}")
    endforeach()
  endif()
endforeach()
list(REMOVE_DUPLICATES _stat_list)
list(JOIN _stat_list "\n" _stat_text)
file(WRITE "${TIDY_CACHE}/stat-input.txt" "${_stat_text}\n")
execute_process(
  COMMAND xargs -d "\n" stat -c "%.9Y %n"
  INPUT_FILE "${TIDY_CACHE}/stat-input.txt"
  OUTPUT_FILE "${TIDY_CACHE}/stat.txt"
  ERROR_QUIET
)
file(STRINGS "${TIDY_CACHE}/stat.txt" _stats)
foreach(_line IN LISTS _stats)
  if(_line MATCHES "^([0-9]+\\.[0-9]+) (.+)$")
    string(MAKE_C_IDENTIFIER "${CMAKE_MATCH_2}" _stat_id)
    set(_mtime_${_stat_id} "${CMAKE_MATCH_1}")
  endif()
endforeach()
function(_imce_mtime out path)
  string(MAKE_C_IDENTIFIER "${path}" _stat_id)
  set(${out} "${_mtime_${_stat_id}}" PARENT_SCOPE)
endfunction()
_imce_mtime(_database_time "${_database}")

execute_process(COMMAND "${CMAKE_COMMAND}" -E sha256sum "${ROOT}/.clang-tidy"
                OUTPUT_VARIABLE _config_hash)
string(REGEX REPLACE " .*" "" _config_hash "${_config_hash}")
string(STRIP "${_version}" _version_line)

# One key per file, or none (analysed without the cache): every compile
# entry of the file must have a built, up-to-date object with recorded headers.
set(_n 0)
foreach(_source _file_id IN ZIP_LISTS FILES _ids)
  set(_key_${_n} "")
  set(_fresh TRUE)
  set(_material "tidy ${_version_line}\nconfig ${_config_hash}\n")
  foreach(_i IN LISTS _file_entries_${_file_id})
    if(NOT DEFINED _object_${_i} OR NOT EXISTS "${_object_${_i}}")
      set(_fresh FALSE)
      break()
    endif()
    file(RELATIVE_PATH _object_rel "${BUILD}" "${_object_${_i}}")
    string(MAKE_C_IDENTIFIER "${_object_rel}" _id)
    if(NOT _valid_${_id} STREQUAL "VALID" OR NOT _deps_${_id})
      set(_fresh FALSE)
      break()
    endif()
    _imce_mtime(_object_time "${_object_${_i}}")
    if(NOT _object_time OR NOT _database_time OR
       NOT _object_time VERSION_GREATER _database_time)
      set(_fresh FALSE)
      break()
    endif()
    string(APPEND _material "directory ${_entry_dir_${_i}}\n"
                            "command ${_entry_cmd_${_i}}\n")
    foreach(_dep IN LISTS _deps_${_id})
      if(NOT IS_ABSOLUTE "${_dep}")
        set(_dep "${BUILD}/${_dep}")
      endif()
      if(NOT EXISTS "${_dep}")
        set(_fresh FALSE)
        break()
      endif()
      _imce_mtime(_dep_time "${_dep}")
      if(NOT _dep_time OR NOT _object_time VERSION_GREATER _dep_time)
        set(_fresh FALSE)
        break()
      endif()
      string(MAKE_C_IDENTIFIER "${_dep}" _dep_id)
      if(NOT DEFINED _sha_${_dep_id})
        file(SHA256 "${_dep}" _sha_${_dep_id})
      endif()
      string(APPEND _material "file ${_dep} ${_sha_${_dep_id}}\n")
    endforeach()
    if(NOT _fresh)
      break()
    endif()
  endforeach()
  if(_fresh)
    # The analysed file itself is part of the key even if Ninja did not
    # list it.
    file(SHA256 "${_source}" _source_sha)
    string(APPEND _material "source ${_source} ${_source_sha}\n")
    string(SHA256 _key_${_n} "${_material}")
  endif()
  math(EXPR _n "${_n} + 1")
endforeach()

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
string(REPLACE "$" "$$" _q_build "${BUILD}")
set(_ninja "rule tidy\n  command = '${_q_tidy}' --quiet '${_q_config}' -p '${_q_build}' '$file' > '$log' 2>&1 && touch '$out'\n  description = clang-tidy $file\n")
set(_n 0)
set(_cached 0)
set(_analysed 0)
foreach(_source IN LISTS FILES)
  if(_key_${_n})
    set(_stamp_${_n} "${TIDY_CACHE}/pass/${_key_${_n}}")
  else()
    set(_stamp_${_n} "${_run}/uncached-${_n}")
  endif()
  if(EXISTS "${_stamp_${_n}}")
    math(EXPR _cached "${_cached} + 1")
  else()
    math(EXPR _analysed "${_analysed} + 1")
    _imce_ninja_path(_out "${_stamp_${_n}}")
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
set(_failed "")
set(_output "")
set(_n 0)
foreach(_source IN LISTS FILES)
  if(NOT EXISTS "${_stamp_${_n}}")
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
