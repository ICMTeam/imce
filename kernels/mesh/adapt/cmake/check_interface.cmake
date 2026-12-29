# SPDX-License-Identifier: Apache-2.0
# Checks research/interfaces/mesh_adapt.json against the public headers of
# kernels.mesh.adapt and fails on the first difference (adapted from
# kernels/mesh/simplex/cmake/check_interface.cmake):
#
#   - module is kernels.mesh and context CTX-K-MESH-ADAPT;
#   - headers equals the set of .h files below INCLUDE;
#   - types equals the set of names declared at namespace scope outside the
#     internal_* namespaces by a line that starts with "class", "struct",
#     "enum class" or "using <name> =";
#   - functions equals the set of names declared at namespace scope outside
#     the internal_* namespaces by a line that starts with "[[nodiscard]]"
#     and names the function before its first "(".
#
#   cmake -DJSON=<mesh_adapt.json> -DINCLUDE=<include directory>
#         -P check_interface.cmake
cmake_minimum_required(VERSION 3.25)
foreach(_var IN ITEMS JSON INCLUDE)
  if(NOT ${_var})
    message(FATAL_ERROR "check_interface: set ${_var}")
  endif()
endforeach()
file(READ "${JSON}" _json)

function(_json_list _key _out)
  string(JSON _n LENGTH "${_json}" ${_key})
  set(_items "")
  if(_n GREATER 0)
    math(EXPR _last "${_n} - 1")
    foreach(_i RANGE ${_last})
      string(JSON _item GET "${_json}" ${_key} ${_i})
      list(APPEND _items "${_item}")
    endforeach()
  endif()
  set(${_out} "${_items}" PARENT_SCOPE)
endfunction()

function(_require_equal_sets _what _listed _found)
  set(_a ${_listed})
  set(_b ${_found})
  list(SORT _a)
  list(SORT _b)
  if(NOT _a STREQUAL _b)
    message(FATAL_ERROR "check_interface: ${_what} do not match: "
                        "listed [${_a}], found [${_b}]")
  endif()
endfunction()

string(JSON _module GET "${_json}" module)
string(JSON _context GET "${_json}" context)
if(NOT _module STREQUAL "kernels.mesh" OR
   NOT _context STREQUAL "CTX-K-MESH-ADAPT")
  message(FATAL_ERROR "check_interface: module and context must be "
                      "kernels.mesh and CTX-K-MESH-ADAPT")
endif()

_json_list(headers _headers)
file(GLOB_RECURSE _files RELATIVE "${INCLUDE}" "${INCLUDE}/*.h")
_require_equal_sets("headers" "${_headers}" "${_files}")

set(_types "")
set(_functions "")
foreach(_header IN LISTS _files)
  # Lines as a CMake list: semicolons and brackets are replaced first, so
  # neither splits nor joins list elements.
  file(READ "${INCLUDE}/${_header}" _text)
  string(REPLACE ";" "<SC>" _text "${_text}")
  string(REPLACE "[" "<LB>" _text "${_text}")
  string(REPLACE "]" "<RB>" _text "${_text}")
  string(REPLACE "\n" ";" _lines "${_text}")
  set(_internal 0)
  foreach(_line IN LISTS _lines)
    if(_line MATCHES "^namespace internal_[a-z_]+ {")
      set(_internal 1)
    elseif(_line MATCHES "^}  // namespace internal_")
      set(_internal 0)
    elseif(_internal EQUAL 0)
      if(_line MATCHES "^(class|struct|enum class) ([A-Za-z0-9_]+)")
        list(APPEND _types "${CMAKE_MATCH_2}")
      elseif(_line MATCHES "^using ([A-Za-z0-9_]+) =")
        list(APPEND _types "${CMAKE_MATCH_1}")
      elseif(_line MATCHES "^<LB><LB>nodiscard<RB><RB> [^(]* ([A-Za-z0-9_]+)\\(")
        list(APPEND _functions "${CMAKE_MATCH_1}")
      endif()
    endif()
  endforeach()
endforeach()
list(REMOVE_DUPLICATES _types)
list(REMOVE_DUPLICATES _functions)
_json_list(types _listed_types)
_require_equal_sets("types" "${_listed_types}" "${_types}")
_json_list(functions _listed_functions)
_require_equal_sets("functions" "${_listed_functions}" "${_functions}")
message("check_interface: mesh_adapt.json agrees with the headers")
