# SPDX-License-Identifier: Apache-2.0
# Shows that check_interface.cmake refuses one kind of mismatch: copies the
# real JSON, include directory and ADR to WORK/<MUTATION>, applies
# MUTATION, runs the check and requires it to fail with REGEX in its
# output. MUTATION=none requires the unchanged copy to pass, so the copies
# themselves are sound.
#   detail_primitive    JSON names CheckSpaces, declared only in detail
#   nested_primitive    JSON names detail::CheckSpaces (not one identifier)
#   type_primitive      JSON names Buffer, a type
#   object_primitive    JSON names BlockSize, an inline constexpr variable
#                       added to imce::adr0012
#   value_template_primitive
#                       JSON names Tile, a class template with an int
#                       parameter added to imce::adr0012
#   object_list         the primitives value is an object with keys "0".."4"
#   empty_space, empty_primitive, empty_annotation
#                       that JSON array is [""]
#   comment_annotation  JSON names IMCE_FAKE, defined only in a comment
#   disabled_annotation the CUDA definition of IMCE_HOST_DEVICE is under
#                       #if 0, so only the empty host one is active
#   typo_annotation     the CUDA definition reads __host__ __device__typo
#   decision_history    a "## Decision history" section holding the original
#                       items precedes the accepted one, whose item 3 is
#                       changed
#   fenced_history      the original items 1-3 and an item 4 sit in a fenced
#                       code block inside the Decision section, before a
#                       changed item 3
#   tilde_history, indented_history
#                       as fenced_history, with ~~~ fences, or with ```
#                       fences indented by two spaces
#   eof_heading         a second "## Decision" heading is the file's last
#                       line, with no newline after it
#   spaced_heading      a second heading "  ## Decision  " (leading and
#                       trailing spaces) is appended
#   semicolon_heading   the accepted heading becomes "## Decision (accepted;
#                       option C)" and item 3 is changed: one section, so
#                       the check must report the changed item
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
elseif(MUTATION STREQUAL "nested_primitive")
  string(JSON _n LENGTH "${_json}" primitives)
  string(JSON _json SET "${_json}" primitives ${_n} "\"detail::CheckSpaces\"")
elseif(MUTATION MATCHES "^(object|value_template)_primitive$")
  if(MUTATION STREQUAL "object_primitive")
    set(_name BlockSize)
    set(_decl "inline constexpr int BlockSize = 128;")
  else()
    set(_name Tile)
    set(_decl "template <int N> struct Tile {};")
  endif()
  file(APPEND "${_dir}/include/imce/adr0012/exec.h"
       "namespace imce::adr0012 {\n${_decl}\n}  // namespace imce::adr0012\n")
  string(JSON _n LENGTH "${_json}" primitives)
  string(JSON _json SET "${_json}" primitives ${_n} "\"${_name}\"")
elseif(MUTATION STREQUAL "object_list")
  string(JSON _json SET "${_json}" primitives
         "{\"0\": \"ParallelFor\", \"1\": \"ParallelReduce\", \"2\": \"LinearCombination\", \"3\": \"Copy\", \"4\": \"Fence\"}")
elseif(MUTATION STREQUAL "type_primitive")
  string(JSON _n LENGTH "${_json}" primitives)
  string(JSON _json SET "${_json}" primitives ${_n} "\"Buffer\"")
elseif(MUTATION MATCHES "^empty_(space|primitive|annotation)$")
  set(_key "${CMAKE_MATCH_1}s")
  if(_key STREQUAL "spaces")
    set(_key memory_spaces)
  endif()
  string(JSON _json SET "${_json}" ${_key} "[\"\"]")
elseif(MUTATION MATCHES "^(disabled|typo)_annotation$")
  set(_h "${_dir}/include/imce/adr0012/exec.h")
  file(READ "${_h}" _text)
  if(MUTATION STREQUAL "disabled_annotation")
    string(REPLACE "#ifdef __CUDACC__\n#define IMCE_HOST_DEVICE"
           "#if 0\n#define IMCE_HOST_DEVICE" _changed "${_text}")
  else()
    string(REPLACE "#define IMCE_HOST_DEVICE __host__ __device__"
           "#define IMCE_HOST_DEVICE __host__ __device__typo" _changed "${_text}")
  endif()
  if(_changed STREQUAL _text)
    message(FATAL_ERROR "check_interface_mutant: the annotation's CUDA "
                        "definition was not found")
  endif()
  file(WRITE "${_h}" "${_changed}")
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
elseif(MUTATION MATCHES "^(fenced|tilde|indented)_history$")
  string(FIND "${_adr}" "\n## Decision (" _at)
  string(SUBSTRING "${_adr}" ${_at} -1 _accepted)
  string(FIND "${_accepted}" "\n1. " _first)
  string(FIND "${_accepted}" "\n4. " _end)
  if(_at LESS 0 OR _first LESS 0 OR _end LESS _first)
    message(FATAL_ERROR "check_interface_mutant: Decision items 1-4 not found")
  endif()
  math(EXPR _length "${_end} - ${_first}")
  string(SUBSTRING "${_accepted}" ${_first} ${_length} _items)
  string(SUBSTRING "${_adr}" 0 ${_at} _before)
  math(EXPR _split "${_at} + ${_first}")
  string(SUBSTRING "${_adr}" ${_at} ${_first} _head)
  string(SUBSTRING "${_adr}" ${_split} -1 _tail)
  string(REPLACE "\n3. A CPU-only build" "\n3. Optionally, a CPU-only build"
         _changed "${_tail}")
  if(_changed STREQUAL _tail)
    message(FATAL_ERROR "check_interface_mutant: ADR item 3 not found")
  endif()
  # Item 4 inside the fence too, so a reader that does not skip fences
  # stops there and compares only the example.
  if(MUTATION STREQUAL "tilde_history")
    set(_open "~~~text")
    set(_close "~~~")
  elseif(MUTATION STREQUAL "indented_history")
    set(_open "  ```text")
    set(_close "  ```")
  else()
    set(_open "```text")
    set(_close "```")
  endif()
  set(_adr "${_before}${_head}\n\n${_open}${_items}\n4. Example.\n${_close}\n${_changed}")
elseif(MUTATION STREQUAL "spaced_heading")
  set(_adr "${_adr}\n  ## Decision  \n")
elseif(MUTATION STREQUAL "semicolon_heading")
  string(REGEX REPLACE "\n## Decision \\([^)\n]*\\)\n"
         "\n## Decision (accepted; option C)\n" _changed "${_adr}")
  string(REPLACE "\n3. A CPU-only build" "\n3. Optionally, a CPU-only build"
         _changed "${_changed}")
  if(_changed STREQUAL _adr)
    message(FATAL_ERROR "check_interface_mutant: heading or item 3 not found")
  endif()
  set(_adr "${_changed}")
elseif(MUTATION STREQUAL "eof_heading")
  string(STRIP "${_adr}" _adr)
  set(_adr "${_adr}\n\n## Decision")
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
