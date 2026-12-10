# SPDX-License-Identifier: Apache-2.0
# Fails when a file in DIR (the prototype's upper-layer code) could reach
# vendor code: ADR 0012 item 1 keeps vendor headers, APIs and launches in
# foundation's execution interface. The scan is conservative and textual:
#   - includes: only standard headers (<name>, no extension), imce/ headers
#     and files that sit in DIR itself;
#   - identifiers: none of the CUDA families (cuda*, the driver API cu[A-Z]*,
#     the toolkit libraries cublas*, cufft*, curand*, cusparse*, cusolver*,
#     nccl*, nvrtc*, nvtx*), comments included;
#   - launch syntax (<<<) and CUDA qualifiers (__global__, __device__,
#     __host__, __shared__, __constant__, __managed__, __launch_bounds__).
#
#   cmake -DDIR=<directory> -P check_upper.cmake
if(NOT DIR OR NOT IS_DIRECTORY "${DIR}")
  message(FATAL_ERROR "check_upper: DIR is not a directory: ${DIR}")
endif()
file(GLOB _files "${DIR}/*")
list(LENGTH _files _count)
if(_count EQUAL 0)
  message(FATAL_ERROR "check_upper: no files in ${DIR}")
endif()

set(_families "cuda|cu[A-Z]|cublas|cufft|curand|cusparse|cusolver|nccl|nvrtc|nvtx")
set(_qualifiers "global|device|host|shared|constant|managed|launch_bounds")
set(_problems "")
foreach(_file IN LISTS _files)
  file(STRINGS "${_file}" _lines)
  foreach(_line IN LISTS _lines)
    set(_bad FALSE)
    # A MATCHES test clears CMAKE_MATCH_<n> first, so the name is copied.
    if(_line MATCHES "^[ \t]*#[ \t]*include[ \t]*<([^>]*)>")
      set(_name "${CMAKE_MATCH_1}")
      if(NOT _name MATCHES "^([a-z_0-9]+|imce/.+)$")
        set(_bad TRUE)
      endif()
    elseif(_line MATCHES "^[ \t]*#[ \t]*include[ \t]*\"([^\"]*)\"")
      set(_name "${CMAKE_MATCH_1}")
      if(NOT _name MATCHES "^imce/"
         AND NOT (_name MATCHES "^[^/]+$" AND EXISTS "${DIR}/${_name}"))
        set(_bad TRUE)
      endif()
    elseif(_line MATCHES "^[ \t]*#[ \t]*include")
      set(_bad TRUE)  # a computed include cannot be checked
    endif()
    if(_line MATCHES "(^|[^A-Za-z0-9_])(${_families})[A-Za-z0-9_]*"
       OR _line MATCHES "<<<"
       OR _line MATCHES "__(${_qualifiers})__")
      set(_bad TRUE)
    endif()
    if(_bad)
      string(APPEND _problems "\n  ${_file}: ${_line}")
    endif()
  endforeach()
endforeach()
if(_problems)
  message(FATAL_ERROR "check_upper: vendor code outside foundation's "
                      "execution interface:${_problems}")
endif()
message(STATUS "check_upper: ${_count} file(s) without vendor code")
