# SPDX-License-Identifier: Apache-2.0
# Runs check_interface.cmake on a changed copy of operator.json and requires
# it to fail with each "&"-separated text of EXPECT in its output, or, for
# MUTANT=none, to pass on the unchanged copy. The mutants:
#   none              the copy unchanged
#   unknown_type      types gains "ChebyshevOperator"
#   unknown_function  functions gains "MakeKroneckerOperator"
#   missing_header    headers gains "imce/kernels/algebra/missing.h"
#   scalar_differs    scalars gains "int"
#   wrong_context     context is "CTX-K-ALGEBRA"
#   missing_method    methods loses "CheckScale"
#   unknown_method    methods gains "Solve"
#
#   cmake -DJSON=<operator.json> -DINCLUDES=<dir|dir> -DCXX=<compiler>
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

if(MUTANT STREQUAL "unknown_type")
  imce_append(types ChebyshevOperator)
elseif(MUTANT STREQUAL "unknown_function")
  imce_append(functions MakeKroneckerOperator)
elseif(MUTANT STREQUAL "missing_header")
  imce_append(headers imce/kernels/algebra/missing.h)
elseif(MUTANT STREQUAL "scalar_differs")
  imce_append(scalars int)
elseif(MUTANT STREQUAL "wrong_context")
  string(JSON _json SET "${_json}" context "\"CTX-K-ALGEBRA\"")
elseif(MUTANT STREQUAL "missing_method")
  string(JSON _count LENGTH "${_json}" methods)
  math(EXPR _last "${_count} - 1")
  foreach(_i RANGE ${_last})
    string(JSON _name GET "${_json}" methods ${_i})
    if(_name STREQUAL "CheckScale")
      string(JSON _json REMOVE "${_json}" methods ${_i})
      break()
    endif()
  endforeach()
elseif(MUTANT STREQUAL "unknown_method")
  imce_append(methods Solve)
elseif(NOT MUTANT STREQUAL "none")
  message(FATAL_ERROR "check_interface_mutant: unknown mutant ${MUTANT}")
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/operator.json" "${_json}")
execute_process(
  COMMAND "${CMAKE_COMMAND}" "-DJSON=${WORK}/operator.json"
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
