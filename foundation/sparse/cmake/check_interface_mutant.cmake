# SPDX-License-Identifier: Apache-2.0
# Runs check_interface.cmake on a changed copy of sparse.json and requires
# it to fail with each "&"-separated text of EXPECT in its output, or, for
# MUTANT=none, to pass on the unchanged copy. The mutants:
#   none              the copy unchanged
#   unknown_routine   host_and_device gains "SparseQr"
#   unknown_format    formats gains "EllMatrix"
#   missing_header    headers gains "imce/foundation/sparse/missing.h"
#   scalar_differs    scalars gains "int"
#   provider_listed   providers gains "cuSPARSE"
#   provider_off      providers is ["OFF"] (a CMake false constant)
#   wrong_context     context is "CTX-F-BLAS23"
#
#   cmake -DJSON=<sparse.json> -DINCLUDES=<dir|dir> -DCXX=<compiler>
#         -DWORK=<scratch> -DMUTANT=<name> -DEXPECT=<text>
#         -P check_interface_mutant.cmake
cmake_minimum_required(VERSION 3.25)
foreach(_var IN ITEMS JSON INCLUDES CXX WORK MUTANT)
  if(NOT ${_var})
    message(FATAL_ERROR "check_interface_mutant: set ${_var}")
  endif()
endforeach()
file(READ "${JSON}" _json)

# Appends the JSON string `value` to the array `key` of `_json`.
macro(imce_append key value)
  string(JSON _count LENGTH "${_json}" ${key})
  string(JSON _json SET "${_json}" ${key} ${_count} "\"${value}\"")
endmacro()

if(MUTANT STREQUAL "unknown_routine")
  imce_append(host_and_device SparseQr)
elseif(MUTANT STREQUAL "unknown_format")
  imce_append(formats EllMatrix)
elseif(MUTANT STREQUAL "missing_header")
  imce_append(headers imce/foundation/sparse/missing.h)
elseif(MUTANT STREQUAL "scalar_differs")
  imce_append(scalars int)
elseif(MUTANT STREQUAL "provider_listed")
  imce_append(providers cuSPARSE)
elseif(MUTANT STREQUAL "provider_off")
  string(JSON _json SET "${_json}" providers "[\"OFF\"]")
elseif(MUTANT STREQUAL "wrong_context")
  string(JSON _json SET "${_json}" context "\"CTX-F-BLAS23\"")
elseif(NOT MUTANT STREQUAL "none")
  message(FATAL_ERROR "check_interface_mutant: unknown mutant ${MUTANT}")
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/sparse.json" "${_json}")
execute_process(
  COMMAND "${CMAKE_COMMAND}" "-DJSON=${WORK}/sparse.json"
          "-DINCLUDES=${INCLUDES}" "-DCXX=${CXX}" "-DWORK=${WORK}/check"
          -P "${CMAKE_CURRENT_LIST_DIR}/check_interface.cmake"
  RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
message("${_out}")
if(MUTANT STREQUAL "none")
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "check_interface_mutant: the unchanged copy fails")
  endif()
  return()
endif()
if(_rc EQUAL 0)
  message(FATAL_ERROR "check_interface_mutant: ${MUTANT} was not refused")
endif()
string(REPLACE "&" ";" _texts "${EXPECT}")
foreach(_text IN LISTS _texts)
  string(FIND "${_out}" "${_text}" _at)
  if(_at EQUAL -1)
    message(FATAL_ERROR "check_interface_mutant: ${MUTANT} was refused "
                        "without '${_text}'")
  endif()
endforeach()
