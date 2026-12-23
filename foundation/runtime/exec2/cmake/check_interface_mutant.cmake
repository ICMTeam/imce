# SPDX-License-Identifier: Apache-2.0
# Runs check_interface.cmake on a changed copy of execution-2.json and
# requires it to fail with each "&"-separated text of EXPECT in its output,
# or, for MUTANT=none, to pass on the unchanged copy. The mutants:
#   none              the copy unchanged
#   missing_reducer   reducers loses ArgMaxReducer (entry 4)
#   unknown_reducer   reducers gains Product
#   missing_rank      ranks is [1, 2]
#   repeated_rank     ranks is [1, 2, 2]
#   wrong_chunk       reduce_chunk is 1024
#   unknown_field     context_fields gains communicator
#   unknown_backend   host_backends gains kThreads
#   missing_device    context_fields loses device (the second entry)
#   runtime_differs   memory_spaces gains managed
#   static_field      context_fields gains Host (a static factory)
#   string_chunk      reduce_chunk is the string "04000"
#
#   cmake -DJSON=<execution-2.json> -DRUNTIME=<runtime.json>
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
if(MUTANT STREQUAL "missing_reducer")
  string(JSON _json REMOVE "${_json}" reducers 4)
elseif(MUTANT STREQUAL "unknown_reducer")
  string(JSON _count LENGTH "${_json}" reducers)
  string(JSON _json SET "${_json}" reducers ${_count} "\"Product\"")
elseif(MUTANT STREQUAL "missing_rank")
  string(JSON _json SET "${_json}" ranks "[1, 2]")
elseif(MUTANT STREQUAL "repeated_rank")
  string(JSON _json SET "${_json}" ranks "[1, 2, 2]")
elseif(MUTANT STREQUAL "wrong_chunk")
  string(JSON _json SET "${_json}" reduce_chunk 1024)
elseif(MUTANT STREQUAL "unknown_field")
  string(JSON _count LENGTH "${_json}" context_fields)
  string(JSON _json SET "${_json}" context_fields ${_count}
         "\"communicator\"")
elseif(MUTANT STREQUAL "unknown_backend")
  string(JSON _count LENGTH "${_json}" host_backends)
  string(JSON _json SET "${_json}" host_backends ${_count} "\"kThreads\"")
elseif(MUTANT STREQUAL "missing_device")
  string(JSON _json REMOVE "${_json}" context_fields 1)
elseif(MUTANT STREQUAL "runtime_differs")
  string(JSON _count LENGTH "${_json}" memory_spaces)
  string(JSON _json SET "${_json}" memory_spaces ${_count} "\"managed\"")
elseif(MUTANT STREQUAL "static_field")
  string(JSON _count LENGTH "${_json}" context_fields)
  string(JSON _json SET "${_json}" context_fields ${_count} "\"Host\"")
elseif(MUTANT STREQUAL "string_chunk")
  string(JSON _json SET "${_json}" reduce_chunk "\"04000\"")
elseif(NOT MUTANT STREQUAL "none")
  message(FATAL_ERROR "check_interface_mutant: unknown mutant ${MUTANT}")
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/execution-2.json" "${_json}")
execute_process(
  COMMAND "${CMAKE_COMMAND}" "-DJSON=${WORK}/execution-2.json"
          "-DRUNTIME=${RUNTIME}"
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
