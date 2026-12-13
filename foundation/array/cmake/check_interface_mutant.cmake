# SPDX-License-Identifier: Apache-2.0
# Runs check_interface.cmake on a changed copy of array.json (or of
# runtime.json) and requires it to fail with each "&"-separated text of
# EXPECT in its output, or, for MUTANT=none, to pass on the unchanged
# copies. The mutants:
#   none               the copies unchanged
#   extra_space        memory_spaces gains "managed"
#   missing_space      memory_spaces loses "device"
#   repeated_space     memory_spaces is ["host", "host"]
#   unknown_layout     layouts gains "LayoutDiagonal"
#   unknown_operation  operations gains "Scatter"
#   missing_header     headers gains "imce/foundation/array/missing.h"
#   runtime_differs    runtime.json's memory_spaces gains "managed" (the
#                      headers still pass)
#
#   cmake -DJSON=<array.json> -DRUNTIME=<runtime.json>
#         -DINCLUDES=<dir|dir> -DCXX=<compiler>
#         -DWORK=<scratch> -DMUTANT=<name> -DEXPECT=<text>
#         -P check_interface_mutant.cmake
cmake_minimum_required(VERSION 3.25)
foreach(_var IN ITEMS JSON RUNTIME INCLUDES CXX WORK MUTANT)
  if(NOT ${_var})
    message(FATAL_ERROR "check_interface_mutant: set ${_var}")
  endif()
endforeach()
file(READ "${JSON}" _json)
file(READ "${RUNTIME}" _runtime)

# Appends the JSON string `value` to the array `key` of `_json`.
macro(imce_append key value)
  string(JSON _count LENGTH "${_json}" ${key})
  string(JSON _json SET "${_json}" ${key} ${_count} "\"${value}\"")
endmacro()

if(MUTANT STREQUAL "extra_space")
  imce_append(memory_spaces managed)
elseif(MUTANT STREQUAL "missing_space")
  string(JSON _json SET "${_json}" memory_spaces "[\"host\"]")
elseif(MUTANT STREQUAL "repeated_space")
  string(JSON _json SET "${_json}" memory_spaces "[\"host\", \"host\"]")
elseif(MUTANT STREQUAL "unknown_layout")
  imce_append(layouts LayoutDiagonal)
elseif(MUTANT STREQUAL "unknown_operation")
  imce_append(operations Scatter)
elseif(MUTANT STREQUAL "missing_header")
  imce_append(headers imce/foundation/array/missing.h)
elseif(MUTANT STREQUAL "runtime_differs")
  string(JSON _count LENGTH "${_runtime}" memory_spaces)
  string(JSON _runtime SET "${_runtime}" memory_spaces ${_count}
         "\"managed\"")
elseif(NOT MUTANT STREQUAL "none")
  message(FATAL_ERROR "check_interface_mutant: unknown mutant ${MUTANT}")
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/array.json" "${_json}")
file(WRITE "${WORK}/runtime.json" "${_runtime}")
execute_process(
  COMMAND "${CMAKE_COMMAND}" "-DJSON=${WORK}/array.json"
          "-DRUNTIME=${WORK}/runtime.json"
          "-DINCLUDES=${INCLUDES}" "-DCXX=${CXX}" "-DWORK=${WORK}/check"
          -P "${CMAKE_CURRENT_LIST_DIR}/check_interface.cmake"
  RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
message("${_out}")
if(MUTANT STREQUAL "none")
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "check_interface_mutant: the unchanged copy fails")
  endif()
elseif(_rc EQUAL 0)
  message(FATAL_ERROR "check_interface_mutant: ${MUTANT} was not refused")
else()
  # The child's FATAL_ERROR message is wrapped at word boundaries, so the
  # report is compared with its white space collapsed.
  string(REGEX REPLACE "[ \t\r\n]+" " " _flat "${_out}")
  string(REPLACE "&" ";" _expected "${EXPECT}")
  foreach(_text IN LISTS _expected)
    string(FIND "${_flat}" "${_text}" _at)
    if(_at EQUAL -1)
      message(FATAL_ERROR
        "check_interface_mutant: ${MUTANT} refused without '${_text}'")
    endif()
  endforeach()
endif()
