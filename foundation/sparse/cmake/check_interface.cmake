# SPDX-License-Identifier: Apache-2.0
# Checks research/interfaces/sparse.json against the public headers of
# foundation.sparse (CTX-F-SPARSE): module and context name this module;
# providers is empty (no vendor library); scalars are exactly float,
# double, Complex<float> and Complex<double>; and a probe generated from
# the JSON compiles, in which
#   - each listed header is included;
#   - each scalar satisfies imce::SparseScalar and int does not;
#   - each format, policy and routine (factories, conversions,
#     host_and_device, host_only) is named with a using-declaration from
#     namespace imce;
#   - each format is a class template of one SparseScalar parameter.
#
#   cmake -DJSON=<sparse.json> -DINCLUDES=<dir|dir> -DCXX=<compiler>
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
if(NOT _module STREQUAL "foundation.sparse" OR
   NOT _context STREQUAL "CTX-F-SPARSE")
  message(FATAL_ERROR "check_interface: module and context must be "
                      "foundation.sparse and CTX-F-SPARSE")
endif()
string(JSON _type ERROR_VARIABLE _error TYPE "${_json}" providers)
if(_error OR NOT _type STREQUAL "ARRAY")
  message(FATAL_ERROR "check_interface: providers is not an array")
endif()
string(JSON _provider_count LENGTH "${_json}" providers)
if(NOT _provider_count EQUAL 0)
  message(FATAL_ERROR "check_interface: providers must be empty, not "
                      "${_provider_count} entries")
endif()
imce_read_interface_names(scalars "^[A-Za-z<>]+$" _scalars)
set(_expected_scalars "float;double;Complex<float>;Complex<double>")
if(NOT _scalars STREQUAL _expected_scalars)
  message(FATAL_ERROR "check_interface: scalars must be "
                      "${_expected_scalars}, not ${_scalars}")
endif()
set(_identifier "^[A-Za-z_][A-Za-z0-9_]*$")
imce_read_interface_names(headers "^imce/foundation/sparse/[a-z0-9_]+\\.h$"
                          _headers)
imce_read_interface_names(formats "${_identifier}" _formats)
imce_read_interface_names(policies "${_identifier}" _policies)
imce_read_interface_names(factories "${_identifier}" _factories)
imce_read_interface_names(conversions "${_identifier}" _conversions)
imce_read_interface_names(host_and_device "${_identifier}" _device)
imce_read_interface_names(host_only "${_identifier}" _host)

set(_probe "")
foreach(_header IN LISTS _headers)
  string(APPEND _probe "#include \"${_header}\"\n")
endforeach()
string(APPEND _probe "#include \"imce/foundation/array/scalars/complex.h\"\n")
foreach(_scalar IN LISTS _scalars)
  string(APPEND _probe
    "static_assert(imce::SparseScalar<imce::${_scalar}>);\n")
endforeach()
string(REPLACE "imce::float" "float" _probe "${_probe}")
string(REPLACE "imce::double" "double" _probe "${_probe}")
string(APPEND _probe "static_assert(!imce::SparseScalar<int>);\n")
foreach(_name IN LISTS _formats _policies _factories _conversions _device
                       _host)
  string(APPEND _probe "namespace probe_${_name} {
using imce::${_name};
}\n")
endforeach()
foreach(_format IN LISTS _formats)
  string(APPEND _probe "static_assert(sizeof(imce::${_format}<double>) > 0);\n")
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
                      "sparse.json:\n${_out}")
endif()
message("check_interface: formats ${_formats}, scalars ${_scalars}, "
        "host and device ${_device}, host only ${_host}, headers ${_headers}")
