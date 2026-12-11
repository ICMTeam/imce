# SPDX-License-Identifier: Apache-2.0
# Fails when a file in DIR (the prototype's upper-layer code) could reach
# vendor code: ADR 0012 item 1 keeps vendor headers, APIs and launches in
# foundation's execution interface. The scan is conservative and textual,
# line by line, and covers exactly these spellings:
#   - includes: the only one accepted is a whole line "#include <h>" or
#     "#include "h"" (a trailing // comment aside) naming one of the C++
#     standard headers listed below, an imce/ header or a file that sits in
#     DIR itself; any other line holding "#" then "include" is refused;
#   - identifiers, comments included: none starting with the CUDA families
#     cuda, cu<capital> (the driver API), cublas, cufft, curand, cusparse,
#     cusolver, cupti, cudnn, nccl, nvrtc, nvtx or nvml, and none starting
#     with "__" (reserved: __global__, __grid_constant__ and every other
#     CUDA qualifier) except __cplusplus, __FILE__, __LINE__, __DATE__,
#     __TIME__, __func__, __VA_ARGS__, __VA_OPT__, __has_include and
#     __has_cpp_attribute;
#   - launch syntax (<<<).
# It prints each refused line as "<file>: <line>".
#
#   cmake -DDIR=<directory> -P check_upper.cmake
cmake_minimum_required(VERSION 3.25)
if(NOT DIR OR NOT IS_DIRECTORY "${DIR}")
  message(FATAL_ERROR "check_upper: DIR is not a directory: ${DIR}")
endif()
file(GLOB _files "${DIR}/*")
list(LENGTH _files _count)
if(_count EQUAL 0)
  message(FATAL_ERROR "check_upper: no files in ${DIR}")
endif()

set(_standard
    algorithm any array atomic barrier bit bitset cassert cctype cerrno cfenv
    cfloat charconv chrono cinttypes climits clocale cmath compare complex
    concepts condition_variable coroutine csetjmp csignal cstdarg cstddef
    cstdint cstdio cstdlib cstring ctime cuchar cwchar cwctype deque exception
    execution expected filesystem format forward_list fstream functional future
    initializer_list iomanip ios iosfwd iostream istream iterator latch limits
    list locale map mdspan memory memory_resource mutex new numbers numeric
    optional ostream print queue random ranges ratio regex scoped_allocator
    semaphore set shared_mutex source_location span spanstream sstream stack
    stacktrace stdexcept stop_token streambuf string string_view syncstream
    system_error thread tuple type_traits typeindex typeinfo unordered_map
    unordered_set utility valarray variant vector version)
set(_reserved_ok __cplusplus __FILE__ __LINE__ __DATE__ __TIME__ __func__
                 __VA_ARGS__ __VA_OPT__ __has_include __has_cpp_attribute)
set(_families
    "cuda|cu[A-Z]|cublas|cufft|curand|cusparse|cusolver|cupti|cudnn|nccl|nvrtc|nvtx|nvml")
# Each physical line is taken with string(FIND), never through a CMake
# list, so ";", "[" or "]" in a line cannot split or join lines.
set(_problems "")
foreach(_file IN LISTS _files)
  file(READ "${_file}" _text)
  string(APPEND _text "\n")
  while(NOT _text STREQUAL "")
    string(FIND "${_text}" "\n" _eol)
    string(SUBSTRING "${_text}" 0 ${_eol} _line)
    math(EXPR _eol "${_eol} + 1")
    string(SUBSTRING "${_text}" ${_eol} -1 _text)
    string(REGEX REPLACE "\r$" "" _line "${_line}")
    set(_bad FALSE)
    # The only include accepted is a whole line "#include <h>" or
    # "#include "h"" naming an allowed header (a trailing // comment
    # aside). Any other line holding "#" then "include" (after a comment
    # or in a string, say) is refused.
    if(_line MATCHES "^[ \t]*#[ \t]*include[ \t]*<([^>]*)>[ \t]*(//.*)?$")
      set(_name "${CMAKE_MATCH_1}")
      if(NOT _name IN_LIST _standard AND NOT _name MATCHES "^imce/")
        set(_bad TRUE)
      endif()
    elseif(_line MATCHES "^[ \t]*#[ \t]*include[ \t]*\"([^\"]*)\"[ \t]*(//.*)?$")
      set(_name "${CMAKE_MATCH_1}")
      if(NOT _name MATCHES "^imce/"
         AND NOT (_name MATCHES "^[^/]+$" AND EXISTS "${DIR}/${_name}"))
        set(_bad TRUE)
      endif()
    elseif(_line MATCHES "#[ \t]*include")
      set(_bad TRUE)
    endif()
    if(_line MATCHES "(^|[^A-Za-z0-9_])(${_families})[A-Za-z0-9_]*"
       OR _line MATCHES "<<<")
      set(_bad TRUE)
    endif()
    string(REGEX MATCHALL "(^|[^A-Za-z0-9_])__[A-Za-z0-9_]*" _underscored
           "${_line}")
    foreach(_word IN LISTS _underscored)
      string(REGEX REPLACE "^[^_]" "" _word "${_word}")
      if(NOT _word IN_LIST _reserved_ok)
        set(_bad TRUE)
      endif()
    endforeach()
    if(_bad)
      string(APPEND _problems "\n  ${_file}: ${_line}")
    endif()
  endwhile()
endforeach()
if(_problems)
  message(FATAL_ERROR "check_upper: vendor code outside foundation's "
                      "execution interface:${_problems}")
endif()
message(STATUS "check_upper: ${_count} file(s) without vendor code")
