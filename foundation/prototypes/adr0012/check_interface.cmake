# SPDX-License-Identifier: Apache-2.0
# Fails unless JSON (research/interfaces/execution.json) matches the
# prototype's execution interface and ADR 0012:
#   - every memory space, primitive and annotation JSON names is a plain
#     identifier string in a JSON array (spaces lower case, primitives and
#     annotations upper case first) exported by the header
#     INCLUDE/imce/adr0012/exec.h, checked by compiling probes with CXX
#     (syntax only): imce::adr0012::Space::k<Name> exists; each primitive
#     is declared in imce::adr0012 itself (a using-declaration compiles; a
#     nested namespace such as detail does not count) and is not a type, a
#     class or alias template (with type or non-type arguments) or a
#     variable (probes that use it as one must not compile); each annotation
#     is defined, and the preprocessor with __CUDACC__ defined expands it
#     to exactly "__host__ __device__";
#   - JSON declares vendor_code_only_in: foundation (the declared location;
#     the sources are scanned by check_upper.cmake);
#   - the JSON rule's three items are items 1-3 of the ADR's one section
#     headed "## Decision" (an optional parenthesis after it), word for word
#     (white space and backticks aside). Fenced code blocks (``` or ~~~,
#     indented up to three spaces) are not part of the ADR's text for this.
# The check refuses at least the cases check_interface_mutant.cmake shows;
# it is a guard against drift, not a parser for C++ or Markdown.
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

# _json_list(<key> <regex> <out>): the JSON array <key> as a CMake list; a
# missing, empty or non-array value, or an item that is not a string
# matching <regex> (a plain identifier), is a problem.
function(_json_list key regex out)
  string(JSON _type ERROR_VARIABLE _e TYPE "${_json}" ${key})
  string(JSON _n ERROR_VARIABLE _e LENGTH "${_json}" ${key})
  set(_items "")
  if(_e OR NOT _type STREQUAL "ARRAY" OR _n EQUAL 0)
    string(APPEND _problems "\n  no ${key}")
  else()
    math(EXPR _last "${_n} - 1")
    foreach(_i RANGE ${_last})
      string(JSON _item_type TYPE "${_json}" ${key} ${_i})
      string(JSON _item GET "${_json}" ${key} ${_i})
      if(_item_type STREQUAL "STRING" AND _item MATCHES "${regex}")
        list(APPEND _items "${_item}")
      else()
        string(APPEND _problems "\n  ${key}[${_i}] '${_item}' is not a plain "
                                "identifier")
      endif()
    endforeach()
  endif()
  set(_problems "${_problems}" PARENT_SCOPE)
  set("${out}" "${_items}" PARENT_SCOPE)
endfunction()
_json_list(memory_spaces "^[a-z][a-z0-9_]*$" _spaces)
_json_list(primitives "^[A-Z][A-Za-z0-9_]*$" _primitives)
_json_list(annotations "^[A-Z][A-Z0-9_]*$" _annotations)

file(MAKE_DIRECTORY "${WORK}")
# _compile(<name> <code> <out>): whether <code>, after the header, compiles
# (syntax only); the compiler's output goes to _compiler.
function(_compile name code out)
  file(WRITE "${WORK}/${name}.cc" "#include \"imce/adr0012/exec.h\"\n${code}")
  execute_process(COMMAND "${CXX}" -std=c++20 -fsyntax-only "-I${INCLUDE}"
                          "${WORK}/${name}.cc"
                  RESULT_VARIABLE _rc OUTPUT_VARIABLE _log ERROR_VARIABLE _log)
  set(_compiler "${_log}" PARENT_SCOPE)
  if(_rc EQUAL 0)
    set("${out}" TRUE PARENT_SCOPE)
  else()
    set("${out}" FALSE PARENT_SCOPE)
  endif()
endfunction()

# What must compile, in one probe (one line per name, so a diagnostic
# names it).
set(_probe "")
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
_compile(interface_probe "${_probe}" _ok)
if(NOT _ok)
  string(APPEND _problems "\n  the header does not export every name:\n"
                          "${_compiler}")
endif()

# What must not compile: a primitive used as a type, as a class or alias
# template with type or non-type arguments, or as a variable (an object
# whose type is not a function type).
# _not_function(<name> <out>): whether any of these uses of
# imce::adr0012::<name> compiles.
function(_not_function name out)
  set(_q "imce::adr0012::${name}")
  _compile(type_probe_${name} "using ProbeType = ${_q};\n" _type)
  _compile(template_probe_${name}
           "template <class... A> using ProbeTemplate = ${_q}<A...>;\n"
           _template)
  _compile(value_template_probe_${name}
           "template <auto... A> using ProbeTemplate = ${_q}<A...>;\n"
           _value_template)
  _compile(object_probe_${name}
           "#include <type_traits>\nstatic_assert(!std::is_function_v<decltype(${_q})>);\n"
           _object)
  if(_type OR _template OR _value_template OR _object)
    set("${out}" TRUE PARENT_SCOPE)
  else()
    set("${out}" FALSE PARENT_SCOPE)
  endif()
endfunction()
# A control for the plain type probe: it compiles for the type Buffer.
# (The template and variable probes are shown by their mutants.)
_compile(type_probe_control "using ProbeType = imce::adr0012::Buffer;\n"
         _control)
if(NOT _control)
  string(APPEND _problems "\n  the type probe does not compile for the "
                          "type Buffer")
endif()
foreach(_primitive IN LISTS _primitives)
  _not_function("${_primitive}" _is_other)
  if(_is_other)
    string(APPEND _problems "\n  primitive '${_primitive}' is a type, a type "
                            "template or a variable, not a function")
  endif()
endforeach()

# Each annotation expands to exactly __host__ __device__ in a CUDA
# compilation (the preprocessor with __CUDACC__ defined).
set(_expand "")
foreach(_annotation IN LISTS _annotations)
  string(APPEND _expand "imce_probe_${_annotation}: ${_annotation} ;\n")
endforeach()
file(WRITE "${WORK}/annotation_probe.cc"
     "#include \"imce/adr0012/exec.h\"\n${_expand}")
execute_process(COMMAND "${CXX}" -std=c++20 -E -P -D__CUDACC__ "-I${INCLUDE}"
                        "${WORK}/annotation_probe.cc"
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _expanded ERROR_VARIABLE _log)
if(NOT _rc EQUAL 0)
  string(APPEND _problems "\n  the header does not preprocess with __CUDACC__:\n${_log}")
endif()
foreach(_annotation IN LISTS _annotations)
  if(NOT _expanded MATCHES "(^|\n)imce_probe_${_annotation}: __host__ __device__ ;(\n|$)")
    string(APPEND _problems "\n  annotation '${_annotation}' does not expand "
                            "to __host__ __device__ with __CUDACC__")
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
# The ADR is read as physical lines (string(FIND), never a CMake list, so
# a ";" or bracket cannot split or join them). Fenced code blocks are
# examples, not the ADR's text: a fence opens with at most three spaces
# and three or more ` or ~, and closes with at least as many of the same
# character and nothing else. Outside fences a heading of level 1 or 2
# (at most three spaces before it) ends a section; the Decision section
# is the one headed "## Decision", optionally followed by a parenthesis,
# and there must be exactly one.
set(_rest "${_adr}\n")
set(_fence "")
set(_heading_n 0)
set(_in_decision FALSE)
set(_decision "\n")
while(NOT _rest STREQUAL "")
  string(FIND "${_rest}" "\n" _eol)
  math(EXPR _next "${_eol} + 1")
  string(SUBSTRING "${_rest}" 0 ${_next} _line)
  string(SUBSTRING "${_rest}" ${_next} -1 _rest)
  if(NOT _fence STREQUAL "")
    if(_line MATCHES "^ ? ? ?(```+|~~~+)[ \t]*\r?\n$")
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
  elseif(_line MATCHES "^ ? ? ?##?([ \t]|\r?\n$)")
    if(_line MATCHES "^ ? ? ?## Decision( \\([^)\n]*\\))?[ \t]*\r?\n$")
      math(EXPR _heading_n "${_heading_n} + 1")
      set(_in_decision TRUE)
    else()
      set(_in_decision FALSE)
    endif()
  elseif(_in_decision)
    string(APPEND _decision "${_line}")
  endif()
endwhile()
if(NOT _fence STREQUAL "")
  string(APPEND _problems "\n  an unclosed code fence in ${ADR}")
endif()
if(NOT _heading_n EQUAL 1)
  string(APPEND _problems "\n  ${_heading_n} Decision sections in ${ADR} "
                          "(expected one)")
else()
  # Items 1-3 run up to item 4.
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
