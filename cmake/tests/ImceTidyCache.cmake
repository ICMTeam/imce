# SPDX-License-Identifier: Apache-2.0
# imce.build.tidy.cache: the clang-tidy cache of ImceCheckTidy.cmake (P10)
# reuses a pass only for the same file, headers and compile command, and
# never reuses a failure.
#
#   cmake -DWORK=<empty directory> -DCHECK=<ImceCheckTidy.cmake>
#         -DCLANG_TIDY=<clang-tidy-21> -DCONFIG=<.clang-tidy> -DCXX=<compiler>
#         -DNINJA=<ninja> -P ImceTidyCache.cmake
#
# In a Git work tree at WORK it builds a one-file project, src/a.cc, which
# includes foundation/a.h, foundation/x-y.h and foundation/x_y.h (names one
# lossy identifier would merge), foundation/c.h if __has_include finds it,
# and foundation/d.h only #ifdef __clang__ (CXX may be GCC, whose dependency
# records never list d.h). Each step runs the check and expects a pass or
# the faulty file's diagnostic, with a given count of cached files:
#    1. clean: analysed;                    2. again: cached;
#    3. a.h faulty: fails;                  4. the same again: fails, uncached;
#    5. a.h clean: cached;                  6. src/a.cc faulty: fails;
#    7. src/a.cc clean: cached;             8. a.h includes a new clean b.h:
#                                              analysed;
#    9. b.h faulty: fails;                 10. a.h clean, a faulty
#                                              src/foundation/a.h shadows it: fails;
#   11. the shadow removed: cached;        12. a faulty c.h appears: fails;
#   13. c.h removed: cached;               14. d.h faulty and the project
#                                              rebuilt: fails;
#   15. d.h clean: cached;                 16. x_y.h faulty: fails;
#   17. x_y.h clean: cached;               18. other compile flags, rebuilt:
#                                              analysed.
# Steps 19-22 run clang-tidy through a wrapper (with clang-scan-deps beside
# it) that changes the live inputs just before it analyses, as an edit
# during the check would; the analysis must use the inputs of the key:
#   19. a.h faulty, the wrapper empties .clang-tidy's checks: fails;
#   20. .clang-tidy restored, no wrapper: fails, uncached;
#   21. a.h faulty unless IMCE_TIDY_HIDE, the wrapper adds -DIMCE_TIDY_HIDE
#       to compile_commands.json: fails;
#   22. the database restored, no wrapper: fails, uncached.

cmake_minimum_required(VERSION 3.25)

foreach(_var IN ITEMS WORK CHECK CLANG_TIDY CONFIG CXX NINJA)
  if(NOT ${_var})
    message(FATAL_ERROR "ImceTidyCache: set ${_var}")
  endif()
endforeach()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/foundation" "${WORK}/src")
file(COPY_FILE "${CONFIG}" "${WORK}/.clang-tidy")
file(WRITE "${WORK}/CMakeLists.txt"
  "cmake_minimum_required(VERSION 3.25)\n"
  "project(TidyCache LANGUAGES CXX)\n"
  "add_library(a STATIC src/a.cc)\n"
  "target_include_directories(a PRIVATE \${CMAKE_CURRENT_SOURCE_DIR})\n")
# A header <name>.h defining the function <function>, clean or faulty (an
# implicit integer-to-bool conversion).
function(_header path guard function kind)
  if(kind STREQUAL "good")
    set(_body "inline bool ${function}(int flags) { return flags != 0; }")
  else()
    set(_body "inline bool ${function}(int flags) { return flags; }")
  endif()
  set(_include "")
  if(ARGC GREATER 4)
    set(_include "#include \"${ARGV4}\"\n")
  endif()
  string(CONCAT _text
    "// SPDX-License-Identifier: Apache-2.0\n#ifndef ${guard}\n"
    "#define ${guard}\n${_include}\n${_body}\n\n#endif  // ${guard}\n")
  file(WRITE "${WORK}/${path}" "${_text}")
endfunction()
function(_source kind)
  if(kind STREQUAL "good")
    set(_own "int Own(int flags) { return flags != 0 ? 1 : 0; }")
  else()
    set(_own "bool Own(int flags) { return flags; }")
  endif()
  string(CONCAT _text
    "// SPDX-License-Identifier: Apache-2.0\n"
    "#include \"foundation/a.h\"\n#include \"foundation/x-y.h\"\n"
    "#include \"foundation/x_y.h\"\n\n"
    "int Use() { return IsSet(0) || XDashY(0) || XUnderY(0) ? 1 : 0; }\n"
    "${_own}\n\n"
    "#if __has_include(\"foundation/c.h\")\n#include \"foundation/c.h\"\n"
    "int UseC() { return IsC(0) ? 1 : 0; }\n#endif\n\n"
    "#ifdef __clang__\n#include \"foundation/d.h\"\n"
    "int UseD() { return IsD(0) ? 1 : 0; }\n#endif\n")
  file(WRITE "${WORK}/src/a.cc" "${_text}")
endfunction()
_source(good)
_header(foundation/a.h IMCE_TIDY_CACHE_A_H_ IsSet good)
_header(foundation/x-y.h IMCE_TIDY_CACHE_X_DASH_Y_H_ XDashY good)
_header(foundation/x_y.h IMCE_TIDY_CACHE_X_UNDER_Y_H_ XUnderY good)
_header(foundation/d.h IMCE_TIDY_CACHE_D_H_ IsD good)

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
# Each step: the expected outcome, the expected count of cached files and,
# for a failure, the file whose diagnostic is expected (a path suffix).
set(_tidy "${CLANG_TIDY}")
function(_check step expect cached)
  execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCLANG_TIDY=${_tidy}" "-DROOT=${WORK}/."
            "-DBUILD=${_build}" "-DNINJA=${NINJA}" -DJOBS=2 -P "${CHECK}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
  if(expect STREQUAL "pass")
    if(NOT _rc EQUAL 0 OR
       NOT _out MATCHES "1 files pass clang-tidy \\(${cached} from the cache\\)")
      message(FATAL_ERROR "ImceTidyCache: step ${step}: expected a pass with "
                          "${cached} cached, got:\n${_out}")
    endif()
  else()
    string(REPLACE "." "\\." _file "${ARGV3}")
    if(_rc EQUAL 0 OR NOT _out MATCHES
       "/${_file}:[0-9]+:[0-9]+: error.*readability-implicit-bool-conversion"
       OR NOT _out MATCHES "${cached} passed before with the same inputs")
      message(FATAL_ERROR "ImceTidyCache: step ${step}: expected the "
                          "diagnostic of ${ARGV3} with ${cached} cached, got:\n${_out}")
    endif()
  endif()
  message(STATUS "ImceTidyCache: step ${step} as expected (${expect}, "
                 "${cached} cached)")
endfunction()

_configure("")
_build()
_check(1 pass 0)
_check(2 pass 1)
_header(foundation/a.h IMCE_TIDY_CACHE_A_H_ IsSet bad)
_check(3 fail 0 foundation/a.h)
_check(4 fail 0 foundation/a.h)
_header(foundation/a.h IMCE_TIDY_CACHE_A_H_ IsSet good)
_check(5 pass 1)
_source(bad)
_check(6 fail 0 src/a.cc)
_source(good)
_check(7 pass 1)
_header(foundation/b.h IMCE_TIDY_CACHE_B_H_ IsOn good)
_header(foundation/a.h IMCE_TIDY_CACHE_A_H_ IsSet good foundation/b.h)
_check(8 pass 0)
_header(foundation/b.h IMCE_TIDY_CACHE_B_H_ IsOn bad)
_check(9 fail 0 foundation/b.h)
_header(foundation/a.h IMCE_TIDY_CACHE_A_H_ IsSet good)
_header(src/foundation/a.h IMCE_TIDY_CACHE_A_H_ IsSet bad)
_check(10 fail 0 src/foundation/a.h)
file(REMOVE_RECURSE "${WORK}/src/foundation")
_check(11 pass 1)
_header(foundation/c.h IMCE_TIDY_CACHE_C_H_ IsC bad)
_check(12 fail 0 foundation/c.h)
file(REMOVE "${WORK}/foundation/c.h")
_check(13 pass 1)
_header(foundation/d.h IMCE_TIDY_CACHE_D_H_ IsD bad)
_build()
_check(14 fail 0 foundation/d.h)
_header(foundation/d.h IMCE_TIDY_CACHE_D_H_ IsD good)
_check(15 pass 1)
_header(foundation/x_y.h IMCE_TIDY_CACHE_X_UNDER_Y_H_ XUnderY bad)
_check(16 fail 0 foundation/x_y.h)
_header(foundation/x_y.h IMCE_TIDY_CACHE_X_UNDER_Y_H_ XUnderY good)
_check(17 pass 1)
_configure("-DIMCE_TIDY_CACHE_FLAG=1")
_build()
_check(18 pass 0)

# The wrapper: --version goes to clang-tidy; an analysis first applies the
# change named in <WORK>/mode (once), then runs clang-tidy.
file(REAL_PATH "${CLANG_TIDY}" _real_tidy)
get_filename_component(_llvm_bin "${_real_tidy}" DIRECTORY)
set(_wrap "${WORK}/wrap")
file(MAKE_DIRECTORY "${_wrap}")
file(CREATE_LINK "${_llvm_bin}/clang-scan-deps" "${_wrap}/clang-scan-deps" SYMBOLIC)
string(CONCAT _script
  "#!/bin/sh\n"
  "if [ \"$1\" != --version ] && [ -f '${WORK}/mode' ]; then\n"
  "  mode=$(cat '${WORK}/mode'); rm -f '${WORK}/mode'\n"
  "  case $mode in\n"
  "    config) printf 'Checks: \"-*,misc-misplaced-const\"\\n' > '${WORK}/.clang-tidy' ;;\n"
  "    database) sed -i 's/ -o / -DIMCE_TIDY_HIDE -o /' '${_build}/compile_commands.json' ;;\n"
  "  esac\n"
  "fi\n"
  "exec '${_real_tidy}' \"$@\"\n")
file(WRITE "${_wrap}/clang-tidy" "${_script}")
file(CHMOD "${_wrap}/clang-tidy" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
file(READ "${WORK}/.clang-tidy" _config_text)
file(READ "${_build}/compile_commands.json" _database_text)
if(NOT _database_text MATCHES " -o ")
  message(FATAL_ERROR "ImceTidyCache: no ' -o ' in the database to change")
endif()

_header(foundation/a.h IMCE_TIDY_CACHE_A_H_ IsSet bad)
file(WRITE "${WORK}/mode" "config")
set(_tidy "${_wrap}/clang-tidy")
_check(19 fail 0 foundation/a.h)
if(EXISTS "${WORK}/mode")
  message(FATAL_ERROR "ImceTidyCache: step 19: the wrapper did not run")
endif()
file(READ "${WORK}/.clang-tidy" _changed)
if(_changed STREQUAL _config_text)
  message(FATAL_ERROR "ImceTidyCache: step 19: .clang-tidy was not changed")
endif()
file(WRITE "${WORK}/.clang-tidy" "${_config_text}")
set(_tidy "${CLANG_TIDY}")
_check(20 fail 0 foundation/a.h)
string(CONCAT _hidden
  "// SPDX-License-Identifier: Apache-2.0\n#ifndef IMCE_TIDY_CACHE_A_H_\n"
  "#define IMCE_TIDY_CACHE_A_H_\n\n#ifdef IMCE_TIDY_HIDE\n"
  "inline bool IsSet(int flags) { return flags != 0; }\n#else\n"
  "inline bool IsSet(int flags) { return flags; }\n#endif\n\n"
  "#endif  // IMCE_TIDY_CACHE_A_H_\n")
file(WRITE "${WORK}/foundation/a.h" "${_hidden}")
file(WRITE "${WORK}/mode" "database")
set(_tidy "${_wrap}/clang-tidy")
_check(21 fail 0 foundation/a.h)
if(EXISTS "${WORK}/mode")
  message(FATAL_ERROR "ImceTidyCache: step 21: the wrapper did not run")
endif()
file(READ "${_build}/compile_commands.json" _changed)
if(NOT _changed MATCHES "-DIMCE_TIDY_HIDE")
  message(FATAL_ERROR "ImceTidyCache: step 21: the database was not changed")
endif()
file(WRITE "${_build}/compile_commands.json" "${_database_text}")
set(_tidy "${CLANG_TIDY}")
_check(22 fail 0 foundation/a.h)
message(STATUS "ImceTidyCache: the cache reuses only identical inputs")
