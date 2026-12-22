# SPDX-License-Identifier: Apache-2.0
# imce.build.tidy.cache: the clang-tidy cache of ImceCheckTidy.cmake (P10)
# reuses a pass only for the same file, headers and compile command, and
# never reuses a failure.
#
#   cmake -DWORK=<empty directory> -DCHECK=<ImceCheckTidy.cmake>
#         -DCLANG_TIDY=<clang-tidy-21> -DCONFIG=<.clang-tidy> -DCXX=<compiler>
#         -DNINJA=<ninja> -P ImceTidyCache.cmake
#
# In a Git work tree at WORK it builds a one-file project whose source
# includes foundation/a.h, then runs the check:
#   1. a clean header: analysed, passes;            2. again: from the cache;
#   3. the header made faulty and rebuilt: fails (the header is in the key);
#   4. the clean header restored and rebuilt: from the cache;
#   5. the header changed, without rebuilding, to include a new clean
#      foundation/b.h: analysed (the object is older than the header, so its
#      recorded headers may be incomplete), passes;
#   6. b.h made faulty, still without rebuilding: nothing is reused (b.h is
#      in no recorded header list, so a key could not cover it), it fails;
#   7. the clean header, rebuilt, other compile flags: analysed, passes.

cmake_minimum_required(VERSION 3.25)

foreach(_var IN ITEMS WORK CHECK CLANG_TIDY CONFIG CXX NINJA)
  if(NOT ${_var})
    message(FATAL_ERROR "ImceTidyCache: set ${_var}")
  endif()
endforeach()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/foundation")
file(COPY_FILE "${CONFIG}" "${WORK}/.clang-tidy")
file(WRITE "${WORK}/CMakeLists.txt"
  "cmake_minimum_required(VERSION 3.25)\n"
  "project(TidyCache LANGUAGES CXX)\n"
  "add_library(a STATIC a.cc)\n"
  "target_include_directories(a PRIVATE \${CMAKE_CURRENT_SOURCE_DIR})\n")
file(WRITE "${WORK}/a.cc"
  "// SPDX-License-Identifier: Apache-2.0\n"
  "#include \"foundation/a.h\"\n\n"
  "int Use() { return IsSet(0) ? 1 : 0; }\n")
string(CONCAT _good
  "// SPDX-License-Identifier: Apache-2.0\n#ifndef IMCE_TIDY_CACHE_A_H_\n"
  "#define IMCE_TIDY_CACHE_A_H_\n\n"
  "inline bool IsSet(int flags) { return flags != 0; }\n\n"
  "#endif  // IMCE_TIDY_CACHE_A_H_\n")
string(CONCAT _bad
  "// SPDX-License-Identifier: Apache-2.0\n#ifndef IMCE_TIDY_CACHE_A_H_\n"
  "#define IMCE_TIDY_CACHE_A_H_\n\n"
  "inline bool IsSet(int flags) { return flags; }\n\n"
  "#endif  // IMCE_TIDY_CACHE_A_H_\n")
file(WRITE "${WORK}/foundation/a.h" "${_good}")

function(_run what)
  execute_process(COMMAND ${ARGN} WORKING_DIRECTORY "${WORK}"
                  RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "ImceTidyCache: ${what} failed:\n${_out}")
  endif()
endfunction()
_run("git init" git init -q)
_run("git add" git add -A)

set(_build "${WORK}/build")
function(_configure flags)
  _run("configuring" "${CMAKE_COMMAND}" -S "${WORK}" -B "${_build}" -G Ninja
       "-DCMAKE_MAKE_PROGRAM=${NINJA}" "-DCMAKE_CXX_COMPILER=${CXX}"
       -DCMAKE_EXPORT_COMPILE_COMMANDS=ON "-DCMAKE_CXX_FLAGS=${flags}")
endfunction()
function(_build)
  _run("building" "${CMAKE_COMMAND}" --build "${_build}")
endfunction()
# Each step: the expected outcome and the expected count of cached files.
function(_check step expect cached)
  execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCLANG_TIDY=${CLANG_TIDY}" "-DROOT=${WORK}/."
            "-DBUILD=${_build}" "-DNINJA=${NINJA}" -DJOBS=2 -P "${CHECK}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
  if(expect STREQUAL "pass")
    if(NOT _rc EQUAL 0 OR
       NOT _out MATCHES "1 files pass clang-tidy \\(${cached} from the cache\\)")
      message(FATAL_ERROR "ImceTidyCache: step ${step}: expected a pass with "
                          "${cached} cached, got:\n${_out}")
    endif()
  else()
    if(_rc EQUAL 0 OR NOT _out MATCHES
       "foundation/${_header}\\.h:[0-9]+:[0-9]+: error.*readability-implicit-bool-conversion"
       OR NOT _out MATCHES "${cached} passed before with the same inputs")
      message(FATAL_ERROR "ImceTidyCache: step ${step}: expected the header's "
                          "diagnostic with ${cached} cached, got:\n${_out}")
    endif()
  endif()
  message(STATUS "ImceTidyCache: step ${step} as expected (${expect}, "
                 "${cached} cached)")
endfunction()

set(_header "a")
_configure("")
_build()
_check(1 pass 0)
_check(2 pass 1)
file(WRITE "${WORK}/foundation/a.h" "${_bad}")
_build()
_check(3 fail 0)
file(WRITE "${WORK}/foundation/a.h" "${_good}")
_build()
_check(4 pass 1)
string(REPLACE "#define IMCE_TIDY_CACHE_A_H_\n"
       "#define IMCE_TIDY_CACHE_A_H_\n#include \"foundation/b.h\"\n" _including "${_good}")
string(REPLACE "IMCE_TIDY_CACHE_A_H_" "IMCE_TIDY_CACHE_B_H_" _b_good "${_good}")
string(REPLACE "IsSet" "IsOn" _b_good "${_b_good}")
string(REPLACE "IMCE_TIDY_CACHE_A_H_" "IMCE_TIDY_CACHE_B_H_" _b_bad "${_bad}")
string(REPLACE "IsSet" "IsOn" _b_bad "${_b_bad}")
file(WRITE "${WORK}/foundation/b.h" "${_b_good}")
file(WRITE "${WORK}/foundation/a.h" "${_including}")
_check(5 pass 0)
file(WRITE "${WORK}/foundation/b.h" "${_b_bad}")
set(_header "b")
_check(6 fail 0)
set(_header "a")
file(WRITE "${WORK}/foundation/a.h" "${_good}")
_configure("-DIMCE_TIDY_CACHE_FLAG=1")
_build()
_check(7 pass 0)
message(STATUS "ImceTidyCache: the cache reuses only identical inputs")
