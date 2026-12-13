# SPDX-License-Identifier: Apache-2.0
# Checks research/interfaces/runtime.json against the public headers of
# foundation.runtime (CTX-F-RUNTIME A3): it compiles a probe generated from
# the JSON in which
#   - each memory space "<name>" is the enumerator imce::MemorySpace::k<Name>
#     whose MemorySpaceName() is "<name>", and the JSON lists exactly
#     kMemorySpaceCount spaces, all different;
#   - each primitive is declared in namespace imce (a using-declaration);
#   - each annotation is a defined macro;
# and then that the three lists hold the same names as those of
# research/interfaces/execution.json (ADR 0012), in any order.
#
#   cmake -DJSON=<runtime.json> -DEXECUTION=<execution.json>
#         -DINCLUDES=<dir|dir> -DCXX=<compiler>
#         -DWORK=<scratch directory> -P check_interface.cmake
cmake_minimum_required(VERSION 3.25)
foreach(_var IN ITEMS JSON EXECUTION INCLUDES CXX WORK)
  if(NOT ${_var})
    message(FATAL_ERROR "check_interface: set ${_var}")
  endif()
endforeach()
file(READ "${JSON}" _json)

# Reads the array `key` of the JSON text in variable `_json` into `out`.
function(imce_read_interface_names key out)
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
      if(NOT _name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
        message(FATAL_ERROR
          "check_interface: ${key}.${_i} '${_name}' is not an identifier")
      endif()
      if(_name IN_LIST _names)
        message(FATAL_ERROR "check_interface: ${key} repeats '${_name}'")
      endif()
      list(APPEND _names "${_name}")
    endforeach()
  endif()
  set(${out} "${_names}" PARENT_SCOPE)
endfunction()

imce_read_interface_names(memory_spaces _spaces)
imce_read_interface_names(primitives _primitives)
imce_read_interface_names(annotations _annotations)
list(LENGTH _spaces _space_count)

set(_probe "#include \"imce/foundation.h\"\n")
string(APPEND _probe "static_assert(imce::kMemorySpaceCount == ${_space_count},
              \"runtime.json lists a different number of memory spaces\");\n")
foreach(_space IN LISTS _spaces)
  string(SUBSTRING "${_space}" 0 1 _first)
  string(SUBSTRING "${_space}" 1 -1 _rest)
  string(TOUPPER "${_first}" _first)
  string(APPEND _probe "static_assert(imce::MemorySpaceName(
    imce::MemorySpace::k${_first}${_rest}) == \"${_space}\");\n")
endforeach()
foreach(_primitive IN LISTS _primitives)
  string(APPEND _probe "namespace probe_${_primitive} {
using imce::${_primitive};
}\n")
endforeach()
foreach(_annotation IN LISTS _annotations)
  string(APPEND _probe "#ifndef ${_annotation}
#error \"${_annotation} is not defined\"
#endif\n")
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
                      "runtime.json:\n${_out}")
endif()
file(READ "${EXECUTION}" _json)
foreach(_key IN ITEMS memory_spaces primitives annotations)
  imce_read_interface_names(${_key} _expected)
  if(_key STREQUAL "memory_spaces")
    set(_actual "${_spaces}")
  elseif(_key STREQUAL "primitives")
    set(_actual "${_primitives}")
  else()
    set(_actual "${_annotations}")
  endif()
  list(SORT _expected)
  list(SORT _actual)
  if(NOT _expected STREQUAL _actual)
    message(FATAL_ERROR "check_interface: ${_key} of runtime.json "
                        "(${_actual}) differ from execution.json "
                        "(${_expected})")
  endif()
endforeach()
message("check_interface: ${_space_count} memory spaces (${_spaces}), "
        "primitives ${_primitives}, annotations ${_annotations}")
