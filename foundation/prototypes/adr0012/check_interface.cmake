# SPDX-License-Identifier: Apache-2.0
# Fails unless JSON (research/interfaces/execution.json) matches the
# prototype's execution interface and ADR 0012:
#   - every memory space, primitive and annotation JSON names is exported by
#     the header INCLUDE/imce/adr0012/exec.h: a probe translation unit
#     compiled by CXX (syntax only) refers to imce::adr0012::Space::k<Name>,
#     names each primitive with a using-declaration from imce::adr0012 (so
#     a name in a nested namespace such as detail does not count) and
#     requires each annotation to be defined; the header must also define
#     each annotation as __host__ __device__ outside comments;
#   - JSON declares vendor_code_only_in: foundation (the declared location;
#     the sources are scanned by check_upper.cmake);
#   - the JSON rule's three items are items 1-3 of the ADR's one section
#     headed "## Decision" (an optional parenthesis after it), word for word
#     (white space and backticks aside).
#
#   cmake -DJSON=<json> -DINCLUDE=<include dir> -DADR=<adr> -DCXX=<compiler>
#         -DWORK=<scratch dir> -P check_interface.cmake
foreach(_var JSON ADR)
  if(NOT EXISTS "${${_var}}")
    message(FATAL_ERROR "check_interface: ${_var} not found: ${${_var}}")
  endif()
endforeach()
set(_header "${INCLUDE}/imce/adr0012/exec.h")
if(NOT EXISTS "${_header}" OR NOT CXX OR NOT WORK)
  message(FATAL_ERROR "check_interface: set INCLUDE (holding "
                      "imce/adr0012/exec.h), CXX and WORK")
endif()
file(READ "${JSON}" _json)
file(READ "${_header}" _header_text)
file(READ "${ADR}" _adr)
set(_problems "")

# _json_list(<key> <out>): the JSON array <key> as a CMake list; a missing
# or empty array is a problem.
function(_json_list key out)
  string(JSON _n ERROR_VARIABLE _e LENGTH "${_json}" ${key})
  set(_items "")
  if(_e OR _n EQUAL 0)
    set(_problems "${_problems}\n  no ${key}" PARENT_SCOPE)
  else()
    math(EXPR _last "${_n} - 1")
    foreach(_i RANGE ${_last})
      string(JSON _item GET "${_json}" ${key} ${_i})
      list(APPEND _items "${_item}")
    endforeach()
  endif()
  set("${out}" "${_items}" PARENT_SCOPE)
endfunction()
_json_list(memory_spaces _spaces)
_json_list(primitives _primitives)
_json_list(annotations _annotations)

# The probe: one line per name, so a compiler diagnostic names the line.
set(_probe "#include \"imce/adr0012/exec.h\"\n")
foreach(_space IN LISTS _spaces)
  string(SUBSTRING "${_space}" 0 1 _first)
  string(TOUPPER "${_first}" _first)
  string(SUBSTRING "${_space}" 1 -1 _rest)
  string(APPEND _probe "[[maybe_unused]] constexpr auto kProbe_${_space} = "
                       "imce::adr0012::Space::k${_first}${_rest};  "
                       "// memory space '${_space}'\n")
endforeach()
foreach(_primitive IN LISTS _primitives)
  string(APPEND _probe "using imce::adr0012::${_primitive};  "
                       "// primitive '${_primitive}'\n")
endforeach()
foreach(_annotation IN LISTS _annotations)
  string(APPEND _probe "#ifndef ${_annotation}\n#error annotation "
                       "'${_annotation}' is not defined\n#endif\n")
endforeach()
file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/interface_probe.cc" "${_probe}")
execute_process(
  COMMAND "${CXX}" -std=c++20 -fsyntax-only "-I${INCLUDE}"
          "${WORK}/interface_probe.cc"
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _compiler
  ERROR_VARIABLE _compiler
)
if(NOT _rc EQUAL 0)
  string(APPEND _problems "\n  the header does not export every name:\n"
                          "${_compiler}")
endif()

# Each annotation means __host__ __device__ in a CUDA build: an active
# definition, not one in a comment.
string(REGEX REPLACE "/\\*([^*]|\\*+[^*/])*\\*+/" "" _code "${_header_text}")
string(REGEX REPLACE "//[^\n]*" "" _code "${_code}")
foreach(_annotation IN LISTS _annotations)
  if(NOT _code MATCHES "#[ \t]*define[ \t]+${_annotation}[ \t]+__host__[ \t]+__device__")
    string(APPEND _problems "\n  annotation '${_annotation}' is not defined "
                            "as __host__ __device__")
  endif()
endforeach()

string(JSON _only ERROR_VARIABLE _e GET "${_json}" device_code_location
       vendor_code_only_in)
if(_e OR NOT _only STREQUAL "foundation")
  string(APPEND _problems "\n  vendor_code_only_in is not foundation")
endif()

# The ADR's Decision section: exactly one heading "## Decision" (with an
# optional parenthesis), up to the next second-level heading.
function(_imce_normalise text out)
  string(REPLACE "`" "" text "${text}")
  string(REGEX REPLACE "[ \t\r\n]+" " " text "${text}")
  string(STRIP "${text}" text)
  set("${out}" "${text}" PARENT_SCOPE)
endfunction()
string(REGEX MATCHALL "\n## Decision( \\([^)\n]*\\))?\n" _headings "\n${_adr}")
list(LENGTH _headings _heading_n)
if(NOT _heading_n EQUAL 1)
  string(APPEND _problems "\n  ${_heading_n} Decision sections in ${ADR} "
                          "(expected one)")
else()
  string(FIND "\n${_adr}" "${_headings}" _at)
  string(LENGTH "${_headings}" _skip)
  math(EXPR _at "${_at} + ${_skip} - 1")
  string(SUBSTRING "\n${_adr}" ${_at} -1 _decision)
  string(FIND "${_decision}" "\n## " _end)
  string(SUBSTRING "${_decision}" 0 ${_end} _decision)
  string(FIND "${_decision}" "\n4. " _end)
  string(SUBSTRING "${_decision}" 0 ${_end} _decision)
  string(JSON _rule_n ERROR_VARIABLE _e LENGTH "${_json}"
         device_code_location rule)
  if(_e OR NOT _rule_n EQUAL 3)
    string(APPEND _problems "\n  the rule is not a list of three items")
  else()
    foreach(_item 1 2 3)
      math(EXPR _next "${_item} + 1")
      string(FIND "${_decision}" "\n${_item}. " _from)
      if(_item EQUAL 3)
        string(LENGTH "${_decision}" _to)
      else()
        string(FIND "${_decision}" "\n${_next}. " _to)
      endif()
      if(_from LESS 0 OR _to LESS 0)
        string(APPEND _problems "\n  ADR item ${_item} not found")
        continue()
      endif()
      math(EXPR _from "${_from} + 4")
      math(EXPR _length "${_to} - ${_from}")
      string(SUBSTRING "${_decision}" ${_from} ${_length} _adr_item)
      _imce_normalise("${_adr_item}" _adr_item)
      math(EXPR _index "${_item} - 1")
      string(JSON _json_item GET "${_json}" device_code_location rule
             ${_index})
      _imce_normalise("${_json_item}" _json_item)
      if(NOT _adr_item STREQUAL _json_item)
        string(APPEND _problems "\n  rule item ${_item} differs from ADR "
                                "item ${_item}: '${_json_item}' vs "
                                "'${_adr_item}'")
      endif()
    endforeach()
  endif()
endif()

if(_problems)
  message(FATAL_ERROR "check_interface: ${JSON}:${_problems}")
endif()
list(LENGTH _spaces _spaces_n)
list(LENGTH _primitives _primitives_n)
list(LENGTH _annotations _annotations_n)
message(STATUS "check_interface: ${_spaces_n} spaces, ${_primitives_n} "
               "primitives, ${_annotations_n} annotation(s) exported; rule "
               "items 1-3 match")
