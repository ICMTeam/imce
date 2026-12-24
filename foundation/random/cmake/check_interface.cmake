# SPDX-License-Identifier: Apache-2.0
# Checks research/interfaces/random.json against the public headers of
# foundation.random (CTX-F-RANDOM): module and context name this module;
# providers is empty (no vendor library); reals are exactly float and
# double; and a probe generated from the JSON compiles, in which
#   - each listed header is included;
#   - each real satisfies imce::RandomReal and int does not;
#   - each engine satisfies imce::RandomEngine;
#   - each distribution is a class template taking float and double, or
#     (UniformIntDistribution, PoissonDistribution) a class;
#   - each sequence, host_and_device function and concept is named with a
#     using-declaration from namespace imce.
#
#   cmake -DJSON=<random.json> -DINCLUDES=<dir|dir> -DCXX=<compiler>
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
if(NOT _module STREQUAL "foundation.random" OR
   NOT _context STREQUAL "CTX-F-RANDOM")
  message(FATAL_ERROR "check_interface: module and context must be "
                      "foundation.random and CTX-F-RANDOM")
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
imce_read_interface_names(reals "^[a-z]+$" _reals)
if(NOT _reals STREQUAL "float;double")
  message(FATAL_ERROR "check_interface: reals must be float;double, not "
                      "${_reals}")
endif()
set(_identifier "^[A-Za-z_][A-Za-z0-9_]*$")
imce_read_interface_names(headers "^imce/foundation/random/[a-z0-9_]+\\.h$"
                          _headers)
imce_read_interface_names(engines "${_identifier}" _engines)
imce_read_interface_names(distributions "${_identifier}" _distributions)
imce_read_interface_names(sequences "${_identifier}" _sequences)
imce_read_interface_names(host_and_device "${_identifier}" _device)
imce_read_interface_names(concepts "${_identifier}" _concepts)

set(_probe "")
foreach(_header IN LISTS _headers)
  string(APPEND _probe "#include \"${_header}\"\n")
endforeach()
foreach(_real IN LISTS _reals)
  string(APPEND _probe "static_assert(imce::RandomReal<${_real}>);\n")
endforeach()
string(APPEND _probe "static_assert(!imce::RandomReal<int>);\n")
foreach(_engine IN LISTS _engines)
  string(APPEND _probe
    "static_assert(imce::RandomEngine<imce::${_engine}>);\n")
endforeach()
foreach(_name IN LISTS _distributions)
  if(_name STREQUAL "UniformIntDistribution" OR
     _name STREQUAL "PoissonDistribution")
    string(APPEND _probe "static_assert(sizeof(imce::${_name}) > 0);\n")
  else()
    string(APPEND _probe "static_assert(sizeof(imce::${_name}<float>) > 0 &&
              sizeof(imce::${_name}<double>) > 0);\n")
  endif()
endforeach()
foreach(_name IN LISTS _sequences _device _concepts)
  string(APPEND _probe "namespace probe_${_name} {
using imce::${_name};
}\n")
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
                      "random.json:\n${_out}")
endif()
message("check_interface: engines ${_engines}, reals ${_reals}, "
        "host and device ${_device}, headers ${_headers}")
