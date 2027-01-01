# SPDX-License-Identifier: Apache-2.0
# imce.build.presets_resolved (CTX-BUILD, M1 layer-end change): every
# configure preset named in the baseline still resolves to exactly the
# generator, binary directory and cache variables it resolved to before the
# preset files were split (the baseline was written from the preset files
# of the commit before the split, with the package presets reached through
# a CMakeUserPresets.json include as they were then), except the one change
# two changes of the M1 layer-end change: CMAKE_CUDA_HOST_COMPILER of
# cuda-gcc-debug, cuda-gcc-release and imce-cuda is g++-14, not g++-15 (the
# amendment of ADR 0002 of 2027-01-01), and the sanitizer presets imce-asan,
# imce-ubsan, imce-tsan and imce-lsan build optimised (CTX-F-PACKAGE, lead
# decision): CMAKE_BUILD_TYPE Release, not Debug, and CMAKE_CXX_FLAGS ending
# in -fno-omit-frame-pointer -g (the baseline was edited for exactly these
# three and these eight lines).
#
#   cmake -DSOURCE=<repository> -DWORK=<dir> -DBASELINE=<file> [-DWRITE=ON]
#         [-DUSER_INCLUDE=<preset file>] -P ImcePresetsResolved.cmake
#
# Each preset configures a project without languages in WORK/src, a copy of
# the preset files, whose CMakeLists.txt writes every cache variable that a
# preset file names. Paths below WORK/src are written <source>, the home
# directory <home>. CXX is set to g++-15 for cpu-debug and cpu-release. With
# WRITE=ON the result is written to BASELINE instead of compared.
cmake_minimum_required(VERSION 3.25)
set(_src "${WORK}/src")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${_src}/cmake/package")
foreach(_file IN ITEMS CMakePresets.json cmake/imce-ninja cmake/package/presets.json)
  get_filename_component(_dir "${_src}/${_file}" DIRECTORY)
  file(COPY "${SOURCE}/${_file}" DESTINATION "${_dir}")
endforeach()
if(EXISTS "${SOURCE}/cmake/presets")
  file(COPY "${SOURCE}/cmake/presets" DESTINATION "${_src}/cmake")
endif()
if(DEFINED USER_INCLUDE)
  file(WRITE "${_src}/CMakeUserPresets.json"
       "{\"version\": 6, \"include\": [\"${USER_INCLUDE}\"]}\n")
endif()
# The variables any preset file names (upper-case JSON keys: cache
# variables, and environment entries, which are no cache variables): only
# these are compared, so cache variables CMake itself adds do not count.
file(GLOB_RECURSE _files "${_src}/*.json")
set(_names_set "")
foreach(_file IN LISTS _files)
  file(READ "${_file}" _text)
  string(REGEX MATCHALL "\"[A-Z][A-Z0-9_]*\"[ \t\r\n]*:" _keys "${_text}")
  list(TRANSFORM _keys REPLACE "^\"([A-Z0-9_]+)\".*$" "\\1")
  list(APPEND _names_set ${_keys})
endforeach()
list(REMOVE_DUPLICATES _names_set)
list(SORT _names_set)
file(WRITE "${_src}/names.txt" "${_names_set}")
file(WRITE "${_src}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.25)
project(PresetsResolved NONE)
file(READ "${CMAKE_SOURCE_DIR}/names.txt" _vars)
set(_out "generator=${CMAKE_GENERATOR}\nbinary=${CMAKE_BINARY_DIR}\n")
foreach(_v IN LISTS _vars)
  if(DEFINED CACHE{${_v}})
    string(APPEND _out "${_v}=$CACHE{${_v}}\n")
  endif()
endforeach()
file(WRITE "${CMAKE_BINARY_DIR}/resolved.txt" "${_out}")
]=])

set(ENV{CXX} g++-15)
if(WRITE)
  execute_process(COMMAND "${CMAKE_COMMAND}" --list-presets=configure
                  WORKING_DIRECTORY "${_src}" OUTPUT_VARIABLE _list RESULT_VARIABLE _rc
                  ERROR_VARIABLE _err)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "the presets do not load:\n${_err}")
  endif()
  string(REGEX MATCHALL "\n  \"[^\"]+\"" _names "${_list}")
  list(TRANSFORM _names REPLACE "^\n  \"([^\"]+)\"$" "\\1")
else()
  file(STRINGS "${BASELINE}" _names REGEX "^== ")
  list(TRANSFORM _names REPLACE "^== " "")
endif()
set(_all "")
foreach(_name IN LISTS _names)
  execute_process(COMMAND "${CMAKE_COMMAND}" --preset "${_name}" WORKING_DIRECTORY "${_src}"
                  RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "preset ${_name} does not configure:\n${_out}")
  endif()
  string(REGEX MATCH "Build files have been written to: ([^\n]+)" _m "${_out}")
  file(READ "${CMAKE_MATCH_1}/resolved.txt" _resolved)
  string(REPLACE "${_src}" "<source>" _resolved "${_resolved}")
  string(REPLACE "$ENV{HOME}" "<home>" _resolved "${_resolved}")
  string(APPEND _all "== ${_name}\n${_resolved}")
endforeach()
if(WRITE)
  file(WRITE "${BASELINE}" "${_all}")
  message("baseline written: ${_names}")
  return()
endif()
file(READ "${BASELINE}" _expected)
if(NOT _all STREQUAL _expected)
  file(WRITE "${WORK}/resolved.txt" "${_all}")
  execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${BASELINE}" "${WORK}/resolved.txt")
  message(FATAL_ERROR "a preset resolves otherwise than before the split: compare "
                      "${BASELINE} with ${WORK}/resolved.txt")
endif()
list(LENGTH _names _n)
message("presets resolved as before: ${_n} presets")
