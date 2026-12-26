# SPDX-License-Identifier: Apache-2.0
# Checks research/interfaces/operator.json against the public headers of
# the operator interface of kernels.algebra (CTX-K-LINOP): module and
# context name this node; scalars are exactly float and double; and a probe
# generated from the JSON compiles, in which
#   - each listed header is included;
#   - each scalar satisfies imce::OperatorScalar and int does not;
#   - the interface class and each type and function is named with a
#     using-declaration from namespace imce;
#   - methods are exactly the public members of LinearOperator (Apply,
#     Diagonal, CheckScale, SharesMemoryWith, rows, cols, space), and each
#     is a member of the interface class instantiated with double.
#
#   cmake -DJSON=<operator.json> -DINCLUDES=<dir|dir> -DCXX=<compiler>
#         -DWORK=<scratch directory> -P check_interface.cmake
cmake_minimum_required(VERSION 3.25)
foreach(_var IN ITEMS JSON INCLUDES CXX WORK)
  if(NOT ${_var})
    message(FATAL_ERROR "check_interface: set ${_var}")
  endif()
endforeach()
file(READ "${JSON}" _json)

# Reads the array `key` of the JSON text in variable `_json` into `out`;
# each entry must match `pattern` and appear once.
function(imce_read_interface_names key pattern out)
  string(JSON _type ERROR_VARIABLE _error TYPE "${_json}" "${key}")
  if(_error OR NOT _type STREQUAL "ARRAY")
    message(FATAL_ERROR "check_interface: ${key} is not an array")
  endif()
  string(JSON _count LENGTH "${_json}" "${key}")
  set(_names "")
  if(_count GREATER 0)
    math(EXPR _last "${_count} - 1")
    foreach(_i RANGE ${_last})
      string(JSON _name GET "${_json}" "${key}" ${_i})
      if(NOT _name MATCHES "${pattern}")
        message(FATAL_ERROR
          "check_interface: ${key}.${_i} '${_name}' is not a plain name")
      endif()
      if(_name IN_LIST _names)
        message(FATAL_ERROR "check_interface: ${key} repeats '${_name}'")
      endif()
      list(APPEND _names "${_name}")
    endforeach()
  endif()
  set(${out} "${_names}" PARENT_SCOPE)
endfunction()

string(JSON _module ERROR_VARIABLE _error GET "${_json}" module)
string(JSON _context ERROR_VARIABLE _error GET "${_json}" context)
if(NOT _module STREQUAL "kernels.algebra" OR
   NOT _context STREQUAL "CTX-K-LINOP")
  message(FATAL_ERROR "check_interface: module and context must be "
                      "kernels.algebra and CTX-K-LINOP")
endif()
imce_read_interface_names(scalars "^[a-z]+$" _scalars)
if(NOT _scalars STREQUAL "float;double")
  message(FATAL_ERROR "check_interface: scalars must be float;double, not "
                      "${_scalars}")
endif()
set(_identifier "^[A-Za-z_][A-Za-z0-9_]*$")
string(JSON _interface ERROR_VARIABLE _error GET "${_json}" interface)
if(_error OR NOT _interface MATCHES "${_identifier}")
  message(FATAL_ERROR "check_interface: interface is not a plain name")
endif()
imce_read_interface_names(headers "^imce/kernels/algebra/[a-z0-9_]+\\.h$"
                          _headers)
imce_read_interface_names(methods "${_identifier}" _methods)
# The inventory of public members, kept with the class: a method dropped
# from (or added to) operator.json is refused here, one missing from the
# class by the probe.
set(_inventory Apply Diagonal CheckScale SharesMemoryWith rows cols space)
set(_sorted_methods ${_methods})
set(_sorted_inventory ${_inventory})
list(SORT _sorted_methods)
list(SORT _sorted_inventory)
if(NOT _sorted_methods STREQUAL _sorted_inventory)
  message(FATAL_ERROR "check_interface: methods must be ${_inventory}, not "
                      "${_methods}")
endif()
imce_read_interface_names(types "${_identifier}" _types)
imce_read_interface_names(functions "${_identifier}" _functions)

set(_probe "")
foreach(_header IN LISTS _headers)
  string(APPEND _probe "#include \"${_header}\"\n")
endforeach()
foreach(_scalar IN LISTS _scalars)
  string(APPEND _probe "static_assert(imce::OperatorScalar<${_scalar}>);\n")
endforeach()
string(APPEND _probe "static_assert(!imce::OperatorScalar<int>);\n")
foreach(_name IN LISTS _interface _types _functions)
  string(APPEND _probe "namespace probe_${_name} {
using imce::${_name};
}\n")
endforeach()
foreach(_method IN LISTS _methods)
  string(APPEND _probe "static_assert(sizeof(&imce::${_interface}<double>::${_method}) > 0);\n")
endforeach()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/probe.cc" "${_probe}")
set(_flags -std=c++20 -fsyntax-only)
string(REPLACE "|" ";" _include_dirs "${INCLUDES}")
foreach(_dir IN LISTS _include_dirs)
  list(APPEND _flags "-I${_dir}")
endforeach()
execute_process(COMMAND "${CXX}" ${_flags} "${WORK}/probe.cc"
  RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "check_interface: the headers do not match "
                      "operator.json:\n${_out}")
endif()
message("check_interface: ${_interface} with ${_methods}, types ${_types}, "
        "functions ${_functions}, scalars ${_scalars}, headers ${_headers}")
