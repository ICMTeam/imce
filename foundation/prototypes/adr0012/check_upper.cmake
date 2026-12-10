# SPDX-License-Identifier: Apache-2.0
# Fails when a file in DIR (the prototype's upper-layer code) includes a
# vendor header, calls the CUDA runtime or uses launch syntax: ADR 0012
# item 1 keeps these in foundation's execution interface.
if(NOT DIR OR NOT IS_DIRECTORY "${DIR}")
  message(FATAL_ERROR "check_upper: DIR is not a directory: ${DIR}")
endif()
file(GLOB _files "${DIR}/*")
list(LENGTH _files _count)
if(_count EQUAL 0)
  message(FATAL_ERROR "check_upper: no files in ${DIR}")
endif()
set(_problems "")
foreach(_file IN LISTS _files)
  file(STRINGS "${_file}" _lines)
  foreach(_line IN LISTS _lines)
    if(_line MATCHES "#[ \t]*include[ \t]*[<\"](cuda|cub/|thrust/|nv|cu[a-z]+\\.h)"
       OR _line MATCHES "(^|[^A-Za-z0-9_])cuda[A-Z][A-Za-z]*[ \t]*\\("
       OR _line MATCHES "<<<"
       OR _line MATCHES "__(global|device|host)__")
      string(APPEND _problems "\n  ${_file}: ${_line}")
    endif()
  endforeach()
endforeach()
if(_problems)
  message(FATAL_ERROR "check_upper: vendor code outside foundation's "
                      "execution interface:${_problems}")
endif()
message(STATUS "check_upper: ${_count} file(s) without vendor code")
