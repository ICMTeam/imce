# SPDX-License-Identifier: Apache-2.0
# Fails when a file in DIR (the prototype's upper-layer code) could reach
# vendor code: ADR 0012 item 1 keeps vendor headers, APIs and launches in
# foundation's execution interface. The scan is conservative and textual,
# line by line, and covers exactly these spellings:
#   - includes (a directive also after a /* */ comment, one that began on
#     an earlier line included; a /* inside a string or character literal
#     opens no comment): only the
#     C++ standard headers listed below, imce/ headers and files that sit in
#     DIR itself; a computed include is refused;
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
# _code_of(<line> <in comment var> <out>): the line without comments, for
# recognising directives; <in comment var> carries an open /* */ comment
# from one line to the next. Comment delimiters inside "..." or '...'
# literals (backslash escapes honoured) do not count; a literal does not
# continue to the next line.
function(_code_of line in_var out)
  set(_in "${${in_var}}")
  set(_code "")
  set(_rest "${line}")
  while(NOT _rest STREQUAL "")
    if(_in)
      string(FIND "${_rest}" "*/" _at)
      if(_at LESS 0)
        set(_rest "")
      else()
        math(EXPR _at "${_at} + 2")
        string(SUBSTRING "${_rest}" ${_at} -1 _rest)
        string(APPEND _code " ")
        set(_in FALSE)
      endif()
      continue()
    endif()
    # The first comment opener or literal quote, whichever comes first.
    if(NOT _rest MATCHES "^([^/\"']|/[^/*\"'])*")
      set(CMAKE_MATCH_0 "")
    endif()
    string(LENGTH "${CMAKE_MATCH_0}" _at)
    string(SUBSTRING "${_rest}" 0 ${_at} _before)
    string(SUBSTRING "${_rest}" ${_at} -1 _rest)
    string(APPEND _code "${_before}")
    if(_rest MATCHES "^//")
      set(_rest "")
    elseif(_rest MATCHES "^/\\*")
      string(SUBSTRING "${_rest}" 2 -1 _rest)
      set(_in TRUE)
    elseif(_rest MATCHES "^[\"']")
      # A literal up to its closing quote. Every MATCHES in one if() is
      # evaluated and resets CMAKE_MATCH_0, so each quote is tested alone.
      set(_literal "")
      if(_rest MATCHES "^\"([^\"\\]|\\\\.)*\"")
        set(_literal "${CMAKE_MATCH_0}")
      elseif(_rest MATCHES "^'([^'\\]|\\\\.)*'")
        set(_literal "${CMAKE_MATCH_0}")
      endif()
      if(_literal STREQUAL "")
        string(APPEND _code "${_rest}")  # an unclosed quote: the rest is code
        set(_rest "")
      else()
        string(LENGTH "${_literal}" _at)
        string(SUBSTRING "${_rest}" ${_at} -1 _rest)
        string(APPEND _code "${_literal}")
      endif()
    elseif(NOT _rest STREQUAL "")
      # A "/" that ends the line: the rest is code.
      string(APPEND _code "${_rest}")
      set(_rest "")
    endif()
  endwhile()
  set("${in_var}" "${_in}" PARENT_SCOPE)
  set("${out}" "${_code}" PARENT_SCOPE)
endfunction()

# Each physical line is taken with string(FIND), never through a CMake
# list, so ";", "[" or "]" in a line cannot split or join lines.
set(_problems "")
foreach(_file IN LISTS _files)
  file(READ "${_file}" _text)
  string(APPEND _text "\n")
  set(_in_comment FALSE)
  while(NOT _text STREQUAL "")
    string(FIND "${_text}" "\n" _eol)
    string(SUBSTRING "${_text}" 0 ${_eol} _line)
    math(EXPR _eol "${_eol} + 1")
    string(SUBSTRING "${_text}" ${_eol} -1 _text)
    string(REGEX REPLACE "\r$" "" _line "${_line}")
    set(_bad FALSE)
    _code_of("${_line}" _in_comment _code)
    # A MATCHES test clears CMAKE_MATCH_<n> first, so the name is copied.
    if(_code MATCHES "^[ \t]*#[ \t]*include[ \t]*<([^>]*)>")
      set(_name "${CMAKE_MATCH_1}")
      if(NOT _name IN_LIST _standard AND NOT _name MATCHES "^imce/")
        set(_bad TRUE)
      endif()
    elseif(_code MATCHES "^[ \t]*#[ \t]*include[ \t]*\"([^\"]*)\"")
      set(_name "${CMAKE_MATCH_1}")
      if(NOT _name MATCHES "^imce/"
         AND NOT (_name MATCHES "^[^/]+$" AND EXISTS "${DIR}/${_name}"))
        set(_bad TRUE)
      endif()
    elseif(_code MATCHES "^[ \t]*#[ \t]*include")
      set(_bad TRUE)  # a computed include cannot be checked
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
