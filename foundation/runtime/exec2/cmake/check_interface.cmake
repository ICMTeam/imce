# SPDX-License-Identifier: Apache-2.0
# Checks research/interfaces/execution-2.json against acceptance item A1 of
# CTX-F-EXEC-2, research/interfaces/runtime.json and the public headers of
# execution model 2:
#   - reducers are exactly SumReducer, MinReducer, MaxReducer, ArgMinReducer, ArgMaxReducer and JoinReducer,
#     ranks exactly 1, 2 and 3, primitives exactly ParallelFor,
#     ParallelReduce and Fence; determinism lists kReproducible,
#     host_backends kOpenMP, context_fields device, native_stream and
#     determinism (what A1 names);
#   - memory_spaces holds the names of runtime.json's memory_spaces;
#   - list entries have their JSON types (ranks, reduce_lanes and
#     reduce_chunk are numbers written without a leading zero);
# then it compiles a probe generated from the JSON in which
#   - each reducer, instantiated for double (JoinReducer with a join of two
#     doubles), satisfies imce::Reducer;
#   - imce::RangeRank holds for each rank and not for 0 or 4;
#   - each determinism and host backend is an enumerator, each context
#     field a nonstatic member function of imce::ExecutionContext called
#     with no argument;
#   - each primitive is called with an imce::ExecutionContext;
#   - imce::kReduceLanes and imce::kReduceChunk equal reduce_lanes and
#     reduce_chunk.
#
#   cmake -DJSON=<execution-2.json> -DRUNTIME=<runtime.json>
#         -DINCLUDES=<dir|dir> -DCXX=<compiler>
#         -DWORK=<scratch directory> -P check_interface.cmake
cmake_minimum_required(VERSION 3.25)
foreach(_var IN ITEMS JSON RUNTIME INCLUDES CXX WORK)
  if(NOT ${_var})
    message(FATAL_ERROR "check_interface: set ${_var}")
  endif()
endforeach()

# Reads the array `key` of the JSON text `json` into `out`; each entry must
# be of JSON type `type` (STRING or NUMBER), match `pattern` and not repeat.
function(imce_exec2_read_list json key type pattern out)
  string(JSON _type ERROR_VARIABLE _error TYPE "${json}" "${key}")
  if(_error OR NOT _type STREQUAL "ARRAY")
    message(FATAL_ERROR "check_interface: ${key} is not an array")
  endif()
  string(JSON _count LENGTH "${json}" "${key}")
  set(_names "")
  if(_count GREATER 0)
    math(EXPR _last "${_count} - 1")
    foreach(_i RANGE ${_last})
      string(JSON _name GET "${json}" "${key}" ${_i})
      string(JSON _entry_type TYPE "${json}" "${key}" ${_i})
      if(NOT _entry_type STREQUAL type OR NOT _name MATCHES "${pattern}")
        message(FATAL_ERROR
          "check_interface: ${key}.${_i} '${_name}' is not well formed")
      endif()
      if(_name IN_LIST _names)
        message(FATAL_ERROR "check_interface: ${key} repeats '${_name}'")
      endif()
      list(APPEND _names "${_name}")
    endforeach()
  endif()
  set(${out} "${_names}" PARENT_SCOPE)
endfunction()

# Fails unless `actual` holds exactly the names `expected` (any order).
function(imce_exec2_require_equal key actual expected source)
  set(_a ${actual})
  set(_e ${expected})
  list(SORT _a)
  list(SORT _e)
  if(NOT _a STREQUAL _e)
    string(REPLACE ";" ", " _a_text "${_a}")
    string(REPLACE ";" ", " _e_text "${_e}")
    message(FATAL_ERROR "check_interface: ${key} of execution-2.json "
                        "(${_a_text}) differ from ${source} (${_e_text})")
  endif()
endfunction()

# Fails unless `actual` holds each of `required`.
function(imce_exec2_require_all key actual required)
  foreach(_name IN LISTS required)
    if(NOT _name IN_LIST actual)
      message(FATAL_ERROR "check_interface: ${key} of execution-2.json "
                          "lacks '${_name}', which A1 names")
    endif()
  endforeach()
endfunction()

set(_identifier "^[A-Za-z_][A-Za-z0-9_]*$")
# A count is a JSON number written as a decimal integer without a leading
# zero (so the probe cannot read it as octal).
set(_count "^[1-9][0-9]*$")
file(READ "${JSON}" _json)
imce_exec2_read_list("${_json}" memory_spaces STRING "${_identifier}" _spaces)
imce_exec2_read_list("${_json}" primitives STRING "${_identifier}"
  _primitives)
imce_exec2_read_list("${_json}" reducers STRING "${_identifier}" _reducers)
imce_exec2_read_list("${_json}" ranks NUMBER "${_count}" _ranks)
imce_exec2_read_list("${_json}" determinism STRING "${_identifier}"
  _determinism)
imce_exec2_read_list("${_json}" host_backends STRING "${_identifier}"
  _backends)
imce_exec2_read_list("${_json}" context_fields STRING "${_identifier}"
  _fields)
foreach(_key IN ITEMS reduce_lanes reduce_chunk)
  string(JSON _value ERROR_VARIABLE _error GET "${_json}" ${_key})
  string(JSON _type ERROR_VARIABLE _type_error TYPE "${_json}" ${_key})
  if(_error OR _type_error OR NOT _type STREQUAL "NUMBER" OR
     NOT _value MATCHES "${_count}")
    message(FATAL_ERROR "check_interface: ${_key} is not a count")
  endif()
  set(_${_key} "${_value}")
endforeach()

imce_exec2_require_equal(reducers "${_reducers}"
  "SumReducer;MinReducer;MaxReducer;ArgMinReducer;ArgMaxReducer;JoinReducer" "A1")
imce_exec2_require_equal(ranks "${_ranks}" "1;2;3" "A1")
imce_exec2_require_equal(primitives "${_primitives}"
  "ParallelFor;ParallelReduce;Fence" "A1")
imce_exec2_require_all(determinism "${_determinism}" "kReproducible")
imce_exec2_require_all(host_backends "${_backends}" "kOpenMP")
imce_exec2_require_all(context_fields "${_fields}"
  "device;native_stream;determinism")
file(READ "${RUNTIME}" _runtime)
imce_exec2_read_list("${_runtime}" memory_spaces STRING "${_identifier}"
  _runtime_spaces)
imce_exec2_require_equal(memory_spaces "${_spaces}" "${_runtime_spaces}"
  "runtime.json")

set(_probe "#include <type_traits>

#include \"imce/foundation.h\"
namespace {
struct ProbeJoin {
  double operator()(double a, double b) const { return a + b; }
};
}  // namespace
")
foreach(_reducer IN LISTS _reducers)
  if(_reducer STREQUAL "JoinReducer")
    string(APPEND _probe "static_assert(imce::Reducer<
    imce::JoinReducer<double, ProbeJoin>>);\n")
  else()
    string(APPEND _probe
      "static_assert(imce::Reducer<imce::${_reducer}<double>>);\n")
  endif()
endforeach()
foreach(_rank IN LISTS _ranks)
  string(APPEND _probe "static_assert(imce::RangeRank<${_rank}>);\n")
endforeach()
string(APPEND _probe
  "static_assert(!imce::RangeRank<0> && !imce::RangeRank<4>);\n")
foreach(_name IN LISTS _determinism)
  string(APPEND _probe
    "static_assert(imce::Determinism::${_name} == imce::Determinism::${_name});\n")
endforeach()
foreach(_name IN LISTS _backends)
  string(APPEND _probe
    "static_assert(imce::HostBackend::${_name} == imce::HostBackend::${_name});\n")
endforeach()
string(APPEND _probe
  "static_assert(imce::kReduceLanes == ${_reduce_lanes});
static_assert(imce::kReduceChunk == ${_reduce_chunk});
void Probe() {
  const imce::ExecutionContext context = imce::ExecutionContext::Host();
")
# A field is a nonstatic member function called with no argument.
foreach(_field IN LISTS _fields)
  string(APPEND _probe "  static_assert(std::is_member_function_pointer_v<
      decltype(&imce::ExecutionContext::${_field})>);
  static_cast<void>(context.${_field}());\n")
endforeach()
foreach(_primitive IN LISTS _primitives)
  if(_primitive STREQUAL "ParallelFor")
    string(APPEND _probe "  static_cast<void>(imce::ParallelFor(context,
      imce::Range<1>(1), {}, [](imce::index_t) {}));\n")
  elseif(_primitive STREQUAL "ParallelReduce")
    string(APPEND _probe "  static_cast<void>(imce::ParallelReduce(context,
      imce::Range<1>(1), {}, imce::SumReducer<double>{},
      [](imce::index_t) { return 1.0; }));\n")
  else()
    string(APPEND _probe "  static_cast<void>(imce::${_primitive}(context));\n")
  endif()
endforeach()
string(APPEND _probe "}\n")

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
                      "execution-2.json:\n${_out}")
endif()
message("check_interface: reducers ${_reducers}, ranks ${_ranks}, "
        "primitives ${_primitives}, determinism ${_determinism}, "
        "host backends ${_backends}, context fields ${_fields}, "
        "${_reduce_lanes} lanes, chunks of ${_reduce_chunk}")
