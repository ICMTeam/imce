# SPDX-License-Identifier: Apache-2.0
# imce.build.tidy.jobs: the limit on parallel clang-tidy processes of
# imce.build.tidy (P10, cmake/ImceTidyJobs.cmake).
#
#   cmake -DWORK=<empty directory> -DCMAKE_DIR=<repository>/cmake
#         -DCLANG_TIDY=<clang-tidy-21> -DCONFIG=<.clang-tidy> -DCXX=<compiler>
#         -DNINJA=<ninja> -DTREE=<configured IMCE build tree>
#         -DCTEST=<ctest> -P ImceTidyJobs.cmake
#
# 1. The default. A project calling imce_tidy_jobs() is configured in fresh
#    build trees: without IMCE_TIDY_JOBS in the environment the cache entry
#    is the logical cores (as CMake counts them); with IMCE_TIDY_JOBS=1, 3
#    or 9999 it is that value; an existing entry is kept when the variable
#    changes, and -DIMCE_TIDY_JOBS=2 wins over it. The empty string, 0, -2,
#    +3, 03, 3.0, ' 3', '3 ', abc, 1e3, 3,4 and 10000 in the environment,
#    and -DIMCE_TIDY_JOBS=abc or 0, each stop the configuration with the
#    message naming the variable.
# 2. The limit. In a Git work tree with six sources (two with a clang-tidy
#    finding, B.cc and E.cc) ImceCheckTidy.cmake runs clang-tidy through a
#    wrapper that counts the analyses running at once (each holds for a
#    second), with a fresh cache in each run. With
#    JOBS=1 at most one runs; with JOBS=3, and with JOBS unset and
#    IMCE_TIDY_JOBS=2, the most at once equals the limit (so the limit is
#    used and reached); the exit status and the diagnostics are the same
#    in every run. JOBS=0 and, with JOBS unset, IMCE_TIDY_JOBS=x are
#    refused.
# 3. The tree. TREE's imce.build.tidy (ctest --show-only=json-v1) passes
#    -DJOBS=<n> once (inside ImceExpect.cmake's -DCOMMAND) and reserves
#    PROCESSORS n, n being TREE's cached IMCE_TIDY_JOBS. The same holds in a
#    tree of TREE's source configured with -DIMCE_TIDY_JOBS=1, whose JSON
#    leaves PROCESSORS out (CTest's default, 1).

cmake_minimum_required(VERSION 3.25)

foreach(_var IN ITEMS WORK CMAKE_DIR CLANG_TIDY CONFIG CXX NINJA TREE CTEST)
  if(NOT ${_var})
    message(FATAL_ERROR "ImceTidyJobs: set ${_var}")
  endif()
endforeach()
include("${CMAKE_DIR}/ImceTidyJobs.cmake")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

# ---- 1. The default ---------------------------------------------------------
set(_project "${WORK}/project")
file(MAKE_DIRECTORY "${_project}")
file(WRITE "${_project}/CMakeLists.txt"
  "cmake_minimum_required(VERSION 3.25)\n"
  "project(TidyJobs NONE)\n"
  "include(\"${CMAKE_DIR}/ImceTidyJobs.cmake\")\n"
  "imce_tidy_jobs()\n")
cmake_host_system_information(RESULT _cores QUERY NUMBER_OF_LOGICAL_CORES)

# _configure(<tree> <env> [<cmake argument>...]): env is "-" for no
# IMCE_TIDY_JOBS, else its value. Sets _rc and _out.
function(_configure tree env)
  if(env STREQUAL "-")
    set(_env env -u IMCE_TIDY_JOBS)
  else()
    set(_env env "IMCE_TIDY_JOBS=${env}")
  endif()
  execute_process(
    COMMAND ${_env} "${CMAKE_COMMAND}" -S "${_project}" -B "${WORK}/${tree}"
            ${ARGN}
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
  set(_rc "${_rc}" PARENT_SCOPE)
  set(_out "${_out}" PARENT_SCOPE)
endfunction()
function(_expect_value tree env expected)
  _configure("${tree}" "${env}" ${ARGN})
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "ImceTidyJobs: configuring ${tree} with "
                        "IMCE_TIDY_JOBS '${env}' failed:\n${_out}")
  endif()
  load_cache("${WORK}/${tree}" READ_WITH_PREFIX _cached_ IMCE_TIDY_JOBS)
  if(NOT _cached_IMCE_TIDY_JOBS STREQUAL expected)
    message(FATAL_ERROR "ImceTidyJobs: ${tree} with IMCE_TIDY_JOBS '${env}' "
                        "${ARGN}: expected ${expected}, cached "
                        "'${_cached_IMCE_TIDY_JOBS}'")
  endif()
  message(STATUS "ImceTidyJobs: ${tree}: IMCE_TIDY_JOBS '${env}' ${ARGN} "
                 "gives ${expected} as expected")
endfunction()
function(_expect_refused tree env what)
  _configure("${tree}" "${env}" ${ARGN})
  string(FIND "${_out}" "${what} is '" _at)
  if(_rc EQUAL 0 OR _at LESS 0 OR NOT _out MATCHES "from 1 to 9999")
    message(FATAL_ERROR "ImceTidyJobs: ${tree} with IMCE_TIDY_JOBS '${env}' "
                        "${ARGN}: expected a refusal naming ${what}, got "
                        "(${_rc}):\n${_out}")
  endif()
  message(STATUS "ImceTidyJobs: ${tree}: IMCE_TIDY_JOBS '${env}' ${ARGN} "
                 "refused as expected")
endfunction()

_expect_value(unset - "${_cores}")
_expect_value(one 1 1)
_expect_value(three 3 3)
_expect_value(max 9999 9999)
_expect_value(three 5 3)
_expect_value(explicit 5 2 -DIMCE_TIDY_JOBS=2)
set(_env_word "The environment variable IMCE_TIDY_JOBS")
_expect_refused(bad_empty "" "${_env_word}")
set(_n 0)
foreach(_bad IN ITEMS 0 -2 +3 03 3.0 " 3" "3 " abc 1e3 3,4 10000)
  _expect_refused("bad${_n}" "${_bad}" "${_env_word}")
  math(EXPR _n "${_n} + 1")
endforeach()
_expect_refused(bad_cache_word - "IMCE_TIDY_JOBS" -DIMCE_TIDY_JOBS=abc)
_expect_refused(bad_cache_zero - "IMCE_TIDY_JOBS" -DIMCE_TIDY_JOBS=0)

# ---- 2. The limit -----------------------------------------------------------
set(_src "${WORK}/src")
file(MAKE_DIRECTORY "${_src}/src")
file(COPY_FILE "${CONFIG}" "${_src}/.clang-tidy")
set(_names A B C D E F)
set(_sources "")
foreach(_name IN LISTS _names)
  if(_name STREQUAL "B" OR _name STREQUAL "E")
    set(_body "bool Is${_name}(int flags) { return flags; }")
  else()
    set(_body "bool Is${_name}(int flags) { return flags != 0; }")
  endif()
  file(WRITE "${_src}/src/${_name}.cc"
       "// SPDX-License-Identifier: Apache-2.0\n${_body}\n")
  list(APPEND _sources "src/${_name}.cc")
endforeach()
list(JOIN _sources " " _sources)
file(WRITE "${_src}/CMakeLists.txt"
  "cmake_minimum_required(VERSION 3.25)\n"
  "project(TidyJobsLimit LANGUAGES CXX)\n"
  "add_library(limit STATIC ${_sources})\n")
function(_run what)
  execute_process(COMMAND ${ARGN} WORKING_DIRECTORY "${_src}"
                  RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "ImceTidyJobs: ${what} failed:\n${_out}")
  endif()
endfunction()
_run("git init" git init -q)
_run("git add" git add -A)
set(_build "${_src}/build")
_run("configuring" "${CMAKE_COMMAND}" -S "${_src}" -B "${_build}" -G Ninja
     "-DCMAKE_MAKE_PROGRAM=${NINJA}" "-DCMAKE_CXX_COMPILER=${CXX}"
     -DCMAKE_EXPORT_COMPILE_COMMANDS=ON)

# The wrapper: --version goes to clang-tidy; an analysis counts itself in
# <WORK>/active under a lock, logs the count, holds for a second, runs
# clang-tidy and counts itself out. clang-scan-deps of clang-tidy's
# installation stands beside it, as the check expects.
file(REAL_PATH "${CLANG_TIDY}" _real_tidy)
get_filename_component(_llvm_bin "${_real_tidy}" DIRECTORY)
set(_wrap "${WORK}/wrap")
file(MAKE_DIRECTORY "${_wrap}")
file(CREATE_LINK "${_llvm_bin}/clang-scan-deps" "${_wrap}/clang-scan-deps"
     SYMBOLIC)
string(CONCAT _script
  "#!/bin/sh\n"
  "[ \"$1\" = --version ] && exec '${_real_tidy}' \"$@\"\n"
  "count() {\n"
  "  flock '${WORK}/lock' sh -c 'n=$(($(cat \"$1\") + $2)); echo $n > \"$1\"; "
  "echo $n >> \"$3\"' sh '${WORK}/active' \"$1\" '${WORK}/counts'\n"
  "}\n"
  "count 1 || exit 90\n"
  "sleep 1\n"
  "'${_real_tidy}' \"$@\"\n"
  "rc=$?\n"
  "count -1 || exit 91\n"
  "exit $rc\n")
file(WRITE "${_wrap}/clang-tidy" "${_script}")
file(CHMOD "${_wrap}/clang-tidy" PERMISSIONS OWNER_READ OWNER_WRITE
     OWNER_EXECUTE)

# _limit(<run> <env> <expected most> [-DJOBS=<n>]): runs the check with a
# fresh cache; sets _rc, _out, _diagnostics (sorted) and _most.
function(_limit run env)
  file(WRITE "${WORK}/active" "0\n")
  file(WRITE "${WORK}/counts" "")
  if(env STREQUAL "-")
    set(_env env -u IMCE_TIDY_JOBS)
  else()
    set(_env env "IMCE_TIDY_JOBS=${env}")
  endif()
  execute_process(
    COMMAND ${_env} "${CMAKE_COMMAND}" "-DCLANG_TIDY=${_wrap}/clang-tidy"
            "-DROOT=${_src}/." "-DBUILD=${_build}" "-DNINJA=${NINJA}"
            "-DTIDY_CACHE=${WORK}/cache-${run}" ${ARGN}
            -P "${CMAKE_DIR}/ImceCheckTidy.cmake"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
  string(REGEX MATCHALL "[^\n]*: (error|warning): [^\n]*" _diagnostics "${_out}")
  list(SORT _diagnostics)
  file(STRINGS "${WORK}/counts" _counts)
  set(_most 0)
  set(_starts 0)
  set(_previous 0)
  foreach(_count IN LISTS _counts)
    if(_count GREATER _previous)
      math(EXPR _starts "${_starts} + 1")
    endif()
    if(_count GREATER _most)
      set(_most ${_count})
    endif()
    set(_previous ${_count})
  endforeach()
  file(READ "${WORK}/active" _active)
  string(STRIP "${_active}" _active)
  if(NOT _active STREQUAL "0")
    message(FATAL_ERROR "ImceTidyJobs: ${run}: ${_active} analyses never "
                        "ended:\n${_out}")
  endif()
  set(_rc "${_rc}" PARENT_SCOPE)
  set(_out "${_out}" PARENT_SCOPE)
  set(_diagnostics "${_diagnostics}" PARENT_SCOPE)
  set(_most "${_most}" PARENT_SCOPE)
  set(_starts "${_starts}" PARENT_SCOPE)
endfunction()
function(_expect_limit run env limit)
  _limit("${run}" "${env}" ${ARGN})
  if(_rc EQUAL 0 OR NOT _out MATCHES "6 to analyse with ${limit} jobs")
    message(FATAL_ERROR "ImceTidyJobs: ${run}: expected a failing check of "
                        "6 files with ${limit} jobs, got (${_rc}):\n${_out}")
  endif()
  if(NOT _starts EQUAL 6 OR NOT _most EQUAL limit)
    message(FATAL_ERROR "ImceTidyJobs: ${run}: expected 6 analyses, at most "
                        "${limit} at once; got ${_starts}, at most ${_most}")
  endif()
  list(LENGTH _diagnostics _found)
  if(NOT _diagnostics MATCHES "src/B\\.cc:[0-9]+:[0-9]+: error"
     OR NOT _diagnostics MATCHES "src/E\\.cc:[0-9]+:[0-9]+: error"
     OR NOT _found EQUAL 2)
    message(FATAL_ERROR "ImceTidyJobs: ${run}: expected the findings of "
                        "src/B.cc and src/E.cc, got:\n${_out}")
  endif()
  message(STATUS "ImceTidyJobs: ${run}: 6 analyses, at most ${_most} at "
                 "once with the limit ${limit}")
  set(_rc "${_rc}" PARENT_SCOPE)
  set(_diagnostics "${_diagnostics}" PARENT_SCOPE)
endfunction()

_expect_limit(jobs1 - 1 -DJOBS=1)
set(_reference_rc "${_rc}")
set(_reference "${_diagnostics}")
_expect_limit(jobs3 7 3 -DJOBS=3)
set(_runs_rc "${_rc}")
set(_runs "${_diagnostics}")
_expect_limit(env2 2 2)
foreach(_other IN ITEMS "${_runs}" "${_diagnostics}")
  if(NOT _other STREQUAL _reference)
    message(FATAL_ERROR "ImceTidyJobs: the diagnostics depend on the job "
                        "count:\n${_reference}\n---\n${_other}")
  endif()
endforeach()
if(NOT _runs_rc STREQUAL _reference_rc OR NOT _rc STREQUAL _reference_rc)
  message(FATAL_ERROR "ImceTidyJobs: the exit status depends on the job "
                      "count: ${_reference_rc}, ${_runs_rc}, ${_rc}")
endif()
_limit(jobs0 - -DJOBS=0)
if(_rc EQUAL 0 OR NOT _out MATCHES "JOBS is '0'" OR NOT _starts EQUAL 0)
  message(FATAL_ERROR "ImceTidyJobs: JOBS=0 was not refused:\n${_out}")
endif()
_limit(envx x)
if(_rc EQUAL 0 OR NOT _out MATCHES "variable IMCE_TIDY_JOBS is 'x'"
   OR NOT _starts EQUAL 0)
  message(FATAL_ERROR "ImceTidyJobs: IMCE_TIDY_JOBS=x was not refused:\n${_out}")
endif()
message(STATUS "ImceTidyJobs: JOBS=0 and IMCE_TIDY_JOBS=x refused as expected")

# ---- 3. The tree ------------------------------------------------------------
# _tree(<tree> <expected>): the tree's cached IMCE_TIDY_JOBS is <expected>,
# and its imce.build.tidy passes -DJOBS=<expected> once and reserves that
# many PROCESSORS.
function(_tree tree expected)
  load_cache("${tree}" READ_WITH_PREFIX _tree_ IMCE_TIDY_JOBS)
  imce_tidy_jobs_check("the tree's IMCE_TIDY_JOBS" "${_tree_IMCE_TIDY_JOBS}")
  execute_process(COMMAND "${CTEST}" --test-dir "${tree}" --show-only=json-v1
                  RESULT_VARIABLE _rc OUTPUT_VARIABLE _json ERROR_VARIABLE _err)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "ImceTidyJobs: ctest --show-only failed:\n${_err}")
  endif()
  string(JSON _tests LENGTH "${_json}" tests)
  set(_found FALSE)
  math(EXPR _last "${_tests} - 1")
  foreach(_i RANGE ${_last})
    string(JSON _name GET "${_json}" tests ${_i} name)
    if(NOT _name STREQUAL "imce.build.tidy")
      continue()
    endif()
    set(_found TRUE)
    string(JSON _arguments LENGTH "${_json}" tests ${_i} command)
    set(_jobs_arguments "")
    math(EXPR _last_argument "${_arguments} - 1")
    foreach(_a RANGE ${_last_argument})
      # ImceExpect.cmake receives the check's command as -DCOMMAND=<a|b|...>.
      string(JSON _argument GET "${_json}" tests ${_i} command ${_a})
      if(_argument MATCHES "^-DCOMMAND=")
        string(REGEX REPLACE "^-DCOMMAND=" "" _argument "${_argument}")
        string(REPLACE "|" ";" _argument "${_argument}")
      endif()
      foreach(_part IN LISTS _argument)
        if(_part MATCHES "^-DJOBS=")
          list(APPEND _jobs_arguments "${_part}")
        endif()
      endforeach()
    endforeach()
    # CTest leaves PROCESSORS out of its JSON when it is 1, its default.
    set(_processors 1)
    string(JSON _properties LENGTH "${_json}" tests ${_i} properties)
    math(EXPR _last_property "${_properties} - 1")
    foreach(_p RANGE ${_last_property})
      string(JSON _property GET "${_json}" tests ${_i} properties ${_p} name)
      if(_property STREQUAL "PROCESSORS")
        string(JSON _processors GET "${_json}" tests ${_i} properties ${_p} value)
      endif()
    endforeach()
    if(NOT _jobs_arguments STREQUAL "-DJOBS=${_tree_IMCE_TIDY_JOBS}"
       OR NOT _processors STREQUAL _tree_IMCE_TIDY_JOBS)
      message(FATAL_ERROR "ImceTidyJobs: the tree's imce.build.tidy runs with "
                          "'${_jobs_arguments}' and PROCESSORS '${_processors}', "
                          "its IMCE_TIDY_JOBS is ${_tree_IMCE_TIDY_JOBS}")
    endif()
  endforeach()
  if(NOT _found)
    message(FATAL_ERROR "ImceTidyJobs: ${tree} has no imce.build.tidy")
  endif()
  message(STATUS "ImceTidyJobs: the tree's imce.build.tidy runs with "
                 "${_tree_IMCE_TIDY_JOBS} jobs")
  if(NOT _tree_IMCE_TIDY_JOBS STREQUAL expected)
    message(FATAL_ERROR "ImceTidyJobs: ${tree} caches IMCE_TIDY_JOBS "
                        "${_tree_IMCE_TIDY_JOBS}, expected ${expected}")
  endif()
endfunction()

load_cache("${TREE}" READ_WITH_PREFIX _given_ IMCE_TIDY_JOBS)
_tree("${TREE}" "${_given_IMCE_TIDY_JOBS}")
# A tree of the same source configured with a limit of 1, the value CTest
# leaves out of its JSON.
load_cache("${TREE}" READ_WITH_PREFIX _given_ CMAKE_HOME_DIRECTORY
           CMAKE_CXX_COMPILER IMCE_DEPENDENCY_CACHE)
set(_one "${WORK}/tree-one")
execute_process(
  COMMAND env -u IMCE_TIDY_JOBS -u CXX "${CMAKE_COMMAND}"
          -S "${_given_CMAKE_HOME_DIRECTORY}" -B "${_one}" -G Ninja
          "-DCMAKE_MAKE_PROGRAM=${NINJA}"
          "-DCMAKE_CXX_COMPILER=${_given_CMAKE_CXX_COMPILER}"
          "-DIMCE_DEPENDENCY_CACHE=${_given_IMCE_DEPENDENCY_CACHE}"
          -DIMCE_TIDY_JOBS=1
  RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "ImceTidyJobs: configuring ${_one} failed:\n${_out}")
endif()
_tree("${_one}" 1)
message(STATUS "ImceTidyJobs: the job limit holds")
