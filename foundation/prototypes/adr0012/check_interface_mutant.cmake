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
#   type_template_primitive
#                       JSON names Box, a class template with a type
#                       parameter added to imce::adr0012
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

# _run_check(<rc> <output>): runs the check on the copies in _dir.
function(_run_check rc output)
  execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DJSON=${_dir}/execution.json"
            "-DINCLUDE=${_dir}/include" "-DADR=${_dir}/adr.md" "-DCXX=${CXX}"
            "-DWORK=${_dir}/work" -P "${CHECK}"
    RESULT_VARIABLE _code OUTPUT_VARIABLE _log ERROR_VARIABLE _log)
  set("${rc}" "${_code}" PARENT_SCOPE)
  set("${output}" "${_log}" PARENT_SCOPE)
endfunction()

# _decision_parts(<adr>): splits the ADR by the check's own line rules
# (fences skipped; a level-1 or level-2 heading with at most three spaces
# before it ends a section) into _before, _heading (the one Decision
# heading line), _body (its section) and _after, each with its newlines;
# also _items, the unfenced lines of items 1-3 as the check reads them, and
# _item3_at, the offset in _body of the unfenced line starting "3. ".
function(_decision_parts adr)
  set(_parts _before _heading _body _after _items _item3_at)
  foreach(_part IN LISTS _parts)
    set(${_part} "")
  endforeach()
  set(_state _before)
  set(_fence "")
  set(_item 0)
  set(_rest "${adr}")
  while(NOT _rest STREQUAL "")
    string(FIND "${_rest}" "\n" _eol)
    if(_eol LESS 0)
      set(_line "${_rest}")
      set(_rest "")
    else()
      math(EXPR _next "${_eol} + 1")
      string(SUBSTRING "${_rest}" 0 ${_next} _line)
      string(SUBSTRING "${_rest}" ${_next} -1 _rest)
    endif()
    set(_fenced TRUE)  # inside a fence, or a fence line
    if(NOT _fence STREQUAL "")
      if(_line MATCHES "^ ? ? ?(```+|~~~+)[ \t]*\r?\n?$")
        string(SUBSTRING "${CMAKE_MATCH_1}" 0 1 _char)
        string(LENGTH "${CMAKE_MATCH_1}" _len)
        string(SUBSTRING "${_fence}" 0 1 _open)
        string(LENGTH "${_fence}" _open_len)
        if(_char STREQUAL _open AND _len GREATER_EQUAL _open_len)
          set(_fence "")
        endif()
      endif()
    elseif(_line MATCHES "^ ? ? ?(```+|~~~+)")
      set(_fence "${CMAKE_MATCH_1}")
    else()
      set(_fenced FALSE)
    endif()
    if(_fenced)
    elseif(_line MATCHES "^ ? ? ?##?([ \t]|\r?\n?$)")
      if(_line MATCHES "^ ? ? ?## Decision( \\([^)\n]*\\))?[ \t]*\r?\n?$")
        if(NOT _state STREQUAL "_before")
          message(FATAL_ERROR "check_interface_mutant: two Decision headings")
        endif()
        set(_heading "${_line}")
        set(_state _body)
        continue()
      elseif(_state STREQUAL "_body")
        set(_state _after)
      endif()
    elseif(_state STREQUAL "_body")
      # Items 1-3 end for good at the first item 4, as in the check; a
      # later list that restarts at 1 is not part of them.
      if(_line MATCHES "^([0-9]+)\\. " AND _item LESS 4)
        set(_item "${CMAKE_MATCH_1}")
        if(_item EQUAL 3 AND _item3_at STREQUAL "")
          string(LENGTH "${_body}" _item3_at)
        endif()
      endif()
      if(_item GREATER_EQUAL 1 AND _item LESS_EQUAL 3)
        string(APPEND _items "${_line}")
      endif()
    endif()
    string(APPEND ${_state} "${_line}")
  endwhile()
  if(_heading STREQUAL "" OR _item3_at STREQUAL "" OR _items STREQUAL "")
    message(FATAL_ERROR "check_interface_mutant: no Decision heading with "
                        "items 1-3")
  endif()
  foreach(_part IN LISTS _parts)
    set(${_part} "${${_part}}" PARENT_SCOPE)
  endforeach()
endfunction()

if(MUTATION STREQUAL "detail_primitive")
  string(JSON _n LENGTH "${_json}" primitives)
  string(JSON _json SET "${_json}" primitives ${_n} "\"CheckSpaces\"")
elseif(MUTATION STREQUAL "nested_primitive")
  string(JSON _n LENGTH "${_json}" primitives)
  string(JSON _json SET "${_json}" primitives ${_n} "\"detail::CheckSpaces\"")
elseif(MUTATION MATCHES "^(object|type_template|value_template)_primitive$")
  if(MUTATION STREQUAL "object_primitive")
    set(_name BlockSize)
    set(_decl "inline constexpr int BlockSize = 128;")
  elseif(MUTATION STREQUAL "type_template_primitive")
    set(_name Box)
    set(_decl "template <class T> struct Box {};")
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
elseif(MUTATION MATCHES "^(decision|fenced|tilde|indented)_history$|^semicolon_heading$")
  _decision_parts("${_adr}")
  # Item 3 made optional: "Optionally, " after its "3. " marker, so a
  # rewrapped item still changes.
  math(EXPR _at "${_item3_at} + 3")
  string(SUBSTRING "${_body}" 0 ${_at} _head)
  string(SUBSTRING "${_body}" ${_at} -1 _tail)
  set(_changed "${_head}Optionally, ${_tail}")
  if(MUTATION STREQUAL "decision_history")
    set(_adr "${_before}## Decision history\n\n${_items}\n${_heading}${_changed}${_after}")
  elseif(MUTATION STREQUAL "semicolon_heading")
    # The semicolon heading alone must pass: one section, items unchanged.
    set(_semicolon "## Decision (accepted; option C)\n")
    file(WRITE "${_dir}/execution.json" "${_json}")
    file(WRITE "${_dir}/adr.md" "${_before}${_semicolon}${_body}${_after}")
    _run_check(_rc _output)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "check_interface_mutant: the semicolon heading "
                          "alone is refused:\n${_output}")
    endif()
    set(_adr "${_before}${_semicolon}${_changed}${_after}")
  else()
    # Items 1-3 and an item 4 in a fence before the changed items, so a
    # reader that does not skip fences compares only the example.
    if(MUTATION STREQUAL "tilde_history")
      set(_fence "~~~")
    elseif(MUTATION STREQUAL "indented_history")
      set(_fence "  ```")
    else()
      set(_fence "```")
    endif()
    # The example sits right after the heading.
    set(_adr "${_before}${_heading}\n${_fence}text\n${_items}\n4. Example.\n${_fence}\n${_changed}${_after}")
  endif()
elseif(MUTATION STREQUAL "spaced_heading")
  set(_adr "${_adr}\n  ## Decision  \n")
elseif(MUTATION STREQUAL "eof_heading")
  string(STRIP "${_adr}" _adr)
  set(_adr "${_adr}\n\n## Decision")
elseif(NOT MUTATION STREQUAL "none")
  message(FATAL_ERROR "check_interface_mutant: unknown MUTATION ${MUTATION}")
endif()
file(WRITE "${_dir}/execution.json" "${_json}")
file(WRITE "${_dir}/adr.md" "${_adr}")

_run_check(_rc _output)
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
