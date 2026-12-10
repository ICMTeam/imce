# SPDX-License-Identifier: Apache-2.0
# Shows that check_interface.cmake refuses one kind of mismatch: copies the
# real JSON, include directory and ADR to WORK/<MUTATION>, applies
# MUTATION, runs the check and requires it to fail with REGEX in its
# output. MUTATION=none requires the unchanged copy to pass, so the copies
# themselves are sound.
#   detail_primitive    JSON names CheckSpaces, declared only in detail
#   comment_annotation  JSON names IMCE_FAKE, defined only in a comment
#   decision_history    a "## Decision history" section holding the original
#                       items precedes the accepted one, whose item 3 is
#                       changed
#
#   cmake -DMUTATION=<m> -DREGEX=<regex> -DJSON=<json> -DINCLUDE=<dir>
#         -DADR=<adr> -DCXX=<compiler> -DWORK=<dir> -DCHECK=<check script>
#         -P check_interface_mutant.cmake
set(_dir "${WORK}/${MUTATION}")
file(REMOVE_RECURSE "${_dir}")
file(MAKE_DIRECTORY "${_dir}")
file(COPY "${INCLUDE}/" DESTINATION "${_dir}/include")
file(READ "${JSON}" _json)
file(READ "${ADR}" _adr)

if(MUTATION STREQUAL "detail_primitive")
  string(JSON _n LENGTH "${_json}" primitives)
  string(JSON _json SET "${_json}" primitives ${_n} "\"CheckSpaces\"")
elseif(MUTATION STREQUAL "comment_annotation")
  string(JSON _n LENGTH "${_json}" annotations)
  string(JSON _json SET "${_json}" annotations ${_n} "\"IMCE_FAKE\"")
  file(APPEND "${_dir}/include/imce/adr0012/exec.h"
       "// #define IMCE_FAKE __host__ __device__\n")
elseif(MUTATION STREQUAL "decision_history")
  string(FIND "${_adr}" "\n## Decision (" _at)
  if(_at LESS 0)
    message(FATAL_ERROR "check_interface_mutant: no accepted Decision section")
  endif()
  string(SUBSTRING "${_adr}" 0 ${_at} _before)
  string(SUBSTRING "${_adr}" ${_at} -1 _accepted)
  string(FIND "${_accepted}" "\n1. " _first)
  string(FIND "${_accepted}" "\n4. " _end)
  if(_first LESS 0 OR _end LESS _first)
    message(FATAL_ERROR "check_interface_mutant: Decision items 1-4 not found")
  endif()
  math(EXPR _length "${_end} - ${_first}")
  string(SUBSTRING "${_accepted}" ${_first} ${_length} _items)
  string(REPLACE "\n3. A CPU-only build" "\n3. Optionally, a CPU-only build"
         _changed "${_accepted}")
  if(_changed STREQUAL _accepted)
    message(FATAL_ERROR "check_interface_mutant: ADR item 3 not found")
  endif()
  set(_adr "${_before}\n## Decision history\n${_items}\n${_changed}")
elseif(NOT MUTATION STREQUAL "none")
  message(FATAL_ERROR "check_interface_mutant: unknown MUTATION ${MUTATION}")
endif()
file(WRITE "${_dir}/execution.json" "${_json}")
file(WRITE "${_dir}/adr.md" "${_adr}")

execute_process(
  COMMAND "${CMAKE_COMMAND}" "-DJSON=${_dir}/execution.json"
          "-DINCLUDE=${_dir}/include" "-DADR=${_dir}/adr.md" "-DCXX=${CXX}"
          "-DWORK=${_dir}/work" -P "${CHECK}"
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _output
  ERROR_VARIABLE _output
)
message("${_output}")
if(MUTATION STREQUAL "none")
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "check_interface_mutant: the unchanged copy fails")
  endif()
elseif(_rc EQUAL 0)
  message(FATAL_ERROR "check_interface_mutant: ${MUTATION} was accepted")
elseif(NOT _output MATCHES "${REGEX}")
  message(FATAL_ERROR "check_interface_mutant: ${MUTATION} failed without "
                      "matching '${REGEX}'")
endif()
message(STATUS "check_interface_mutant: ${MUTATION} as expected")
