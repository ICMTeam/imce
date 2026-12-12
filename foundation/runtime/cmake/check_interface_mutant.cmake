# SPDX-License-Identifier: Apache-2.0
# Runs check_interface.cmake on a changed copy of runtime.json and requires
# it to fail with each "&"-separated text of EXPECT in its output, or, for MUTANT=none, to pass on the
# unchanged copy. The mutants:
#   none               the copy unchanged
#   extra_space        memory_spaces gains "managed"
#   missing_space      memory_spaces loses "device"
#   repeated_space     memory_spaces is ["host", "host"]
#   unknown_primitive  primitives gains "Launch"
#   missing_annotation annotations is [] (the headers still pass)
#
#   cmake -DJSON=<runtime.json> -DEXECUTION=<execution.json>
#         -DINCLUDES=<dir|dir> -DCXX=<compiler>
#         -DWORK=<scratch> -DMUTANT=<name> -DEXPECT=<text>
#         -P check_interface_mutant.cmake
cmake_minimum_required(VERSION 3.25)
foreach(_var IN ITEMS JSON EXECUTION INCLUDES CXX WORK MUTANT)
  if(NOT ${_var})
    message(FATAL_ERROR "check_interface_mutant: set ${_var}")
  endif()
endforeach()
file(READ "${JSON}" _json)
if(MUTANT STREQUAL "extra_space")
  string(JSON _json SET "${_json}" memory_spaces 2 "\"managed\"")
elseif(MUTANT STREQUAL "missing_space")
  string(JSON _json SET "${_json}" memory_spaces "[\"host\"]")
elseif(MUTANT STREQUAL "repeated_space")
  string(JSON _json SET "${_json}" memory_spaces "[\"host\", \"host\"]")
elseif(MUTANT STREQUAL "unknown_primitive")
  string(JSON _count LENGTH "${_json}" primitives)
  string(JSON _json SET "${_json}" primitives ${_count} "\"Launch\"")
elseif(MUTANT STREQUAL "missing_annotation")
  string(JSON _json SET "${_json}" annotations "[]")
elseif(NOT MUTANT STREQUAL "none")
  message(FATAL_ERROR "check_interface_mutant: unknown mutant ${MUTANT}")
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/runtime.json" "${_json}")
execute_process(
  COMMAND "${CMAKE_COMMAND}" "-DJSON=${WORK}/runtime.json"
          "-DEXECUTION=${EXECUTION}"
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
  # EXPECT lists the texts the report must all hold, separated by "&".
  string(REPLACE "&" ";" _expected "${EXPECT}")
  foreach(_text IN LISTS _expected)
    string(FIND "${_flat}" "${_text}" _at)
    if(_at EQUAL -1)
      message(FATAL_ERROR
        "check_interface_mutant: ${MUTANT} refused without '${_text}'")
    endif()
  endforeach()
endif()
