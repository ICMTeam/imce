# SPDX-License-Identifier: Apache-2.0
# Checks research/interfaces/mesh.json against the public headers of
# kernels.mesh.grid and fails on the first difference:
#
#   - module is kernels.mesh and context CTX-K-MESH-GRID;
#   - headers equals the set of .h files below INCLUDE;
#   - dimensions is [1, 2, 3] and tensor_grid.h constrains its templates by
#     GeometryDimension<Dim> (1 to 3, kernels.mesh.geometry);
#   - numbering is "axis 0 fastest";
#   - boundary_kinds equals, in order, the enumerators of BoundaryKind
#     without their k prefix;
#   - types equals the set of names declared at namespace scope outside the
#     internal_* namespaces by a line that starts with "class", "struct",
#     "enum class" or "using <name> =";
#   - functions equals the set of names declared at namespace scope outside
#     the internal_* namespaces by a line that starts with "[[nodiscard]]"
#     and names the function before its first "(".
#
#   cmake -DJSON=<mesh.json> -DINCLUDE=<include directory>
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
   NOT _context STREQUAL "CTX-K-MESH-GRID")
  message(FATAL_ERROR "check_interface: module and context must be "
                      "kernels.mesh and CTX-K-MESH-GRID")
endif()

_json_list(headers _headers)
file(GLOB_RECURSE _files RELATIVE "${INCLUDE}" "${INCLUDE}/*.h")
_require_equal_sets("headers" "${_headers}" "${_files}")

_json_list(dimensions _dimensions)
if(NOT _dimensions STREQUAL "1;2;3")
  message(FATAL_ERROR "check_interface: dimensions must be [1, 2, 3]")
endif()
file(READ "${INCLUDE}/imce/kernels/mesh/tensor_grid.h" _grid)
string(FIND "${_grid}" "requires GeometryDimension<Dim>" _at)
if(_at EQUAL -1)
  message(FATAL_ERROR "check_interface: tensor_grid.h does not constrain "
                      "its templates by GeometryDimension<Dim>")
endif()

string(JSON _numbering GET "${_json}" numbering)
if(NOT _numbering STREQUAL "axis 0 fastest")
  message(FATAL_ERROR "check_interface: numbering must be axis 0 fastest")
endif()

file(READ "${INCLUDE}/imce/kernels/mesh/boundary_conditions.h" _bc)
string(REGEX MATCH "enum class BoundaryKind : std::uint8_t {[^}]*}" _enum
       "${_bc}")
if(_enum STREQUAL "")
  message(FATAL_ERROR "check_interface: BoundaryKind not found")
endif()
string(REGEX MATCHALL "\n  k[A-Za-z]+," _enumerators "${_enum}")
set(_kinds "")
foreach(_e IN LISTS _enumerators)
  string(REGEX REPLACE "^\n  k([A-Za-z]+),$" "\\1" _e "${_e}")
  list(APPEND _kinds "${_e}")
endforeach()
_json_list(boundary_kinds _listed_kinds)
if(NOT _listed_kinds STREQUAL _kinds)
  message(FATAL_ERROR "check_interface: boundary_kinds must be [${_kinds}]")
endif()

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
message("check_interface: mesh.json agrees with the headers")
