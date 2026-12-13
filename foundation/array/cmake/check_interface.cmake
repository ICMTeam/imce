# SPDX-License-Identifier: Apache-2.0
# Checks research/interfaces/array.json against the public headers of
# foundation.array and against research/interfaces/runtime.json
# (CTX-F-ARRAY): it compiles a probe generated from the JSON that
#   - includes each listed header;
#   - requires each memory space "<name>" to be the enumerator
#     imce::MemorySpace::k<Name> whose MemorySpaceName() is "<name>", and
#     the JSON to list exactly kMemorySpaceCount spaces, all different;
#   - names each layout and each operation with a using-declaration from
#     namespace imce;
# and then requires memory_spaces to hold the same names as those of
# runtime.json, in any order.
#
#   cmake -DJSON=<array.json> -DRUNTIME=<runtime.json>
#         -DINCLUDES=<dir|dir> -DCXX=<compiler>
#         -DWORK=<scratch directory> -P check_interface.cmake
cmake_minimum_required(VERSION 3.25)
foreach(_var IN ITEMS JSON RUNTIME INCLUDES CXX WORK)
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

set(_identifier "^[A-Za-z_][A-Za-z0-9_]*$")
imce_read_interface_names(memory_spaces "${_identifier}" _spaces)
imce_read_interface_names(layouts "${_identifier}" _layouts)
imce_read_interface_names(operations "${_identifier}" _operations)
imce_read_interface_names(headers "^imce/foundation/array/[a-z0-9_]+\\.h$"
                          _headers)
list(LENGTH _spaces _space_count)

set(_probe "")
foreach(_header IN LISTS _headers)
  string(APPEND _probe "#include \"${_header}\"\n")
endforeach()
string(APPEND _probe "#include \"imce/foundation/runtime/memory_space.h\"\n")
string(APPEND _probe "static_assert(imce::kMemorySpaceCount == ${_space_count},
              \"array.json lists a different number of memory spaces\");\n")
foreach(_space IN LISTS _spaces)
  string(SUBSTRING "${_space}" 0 1 _first)
  string(SUBSTRING "${_space}" 1 -1 _rest)
  string(TOUPPER "${_first}" _first)
  string(APPEND _probe "static_assert(imce::MemorySpaceName(
    imce::MemorySpace::k${_first}${_rest}) == \"${_space}\");\n")
endforeach()
foreach(_name IN LISTS _layouts _operations)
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
                      "array.json:\n${_out}")
endif()

file(READ "${RUNTIME}" _json)
imce_read_interface_names(memory_spaces "${_identifier}" _runtime_spaces)
set(_ours "${_spaces}")
list(SORT _ours)
list(SORT _runtime_spaces)
if(NOT _ours STREQUAL _runtime_spaces)
  list(JOIN _ours ", " _ours)
  list(JOIN _runtime_spaces ", " _runtime_spaces)
  message(FATAL_ERROR "check_interface: memory_spaces of array.json "
                      "(${_ours}) differ from runtime.json "
                      "(${_runtime_spaces})")
endif()
message("check_interface: ${_space_count} memory spaces (${_spaces}), "
        "layouts ${_layouts}, operations ${_operations}, "
        "headers ${_headers}")
