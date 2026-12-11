# SPDX-License-Identifier: Apache-2.0
# Fails when a code file does not start with the licence line of
# CODING_STANDARD 3.3: "// SPDX-License-Identifier: Apache-2.0" in C++ and
# CUDA, "#" in CMake, Python, shell and extensionless scripts, "%" in
# MATLAB. It is line 1, or line 2 after a "#!" line.
#
#   cmake -DROOT=<repository>/. [-DFILES=<file;file>] -P ImceCheckSpdx.cmake
#
# Without FILES it checks every code file of the repository, including
# extensionless files that start with "#!" (see ImceSourceFiles.cmake for
# the excluded directories).

cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/ImceSourceFiles.cmake")

if(NOT ROOT)
  message(FATAL_ERROR "ImceCheckSpdx: set ROOT")
endif()

# Comment prefix of a file, or "" when the file is not a code file.
function(_imce_spdx_prefix file out)
  get_filename_component(_name "${file}" NAME)
  get_filename_component(_ext "${file}" LAST_EXT)
  set(_prefix "")
  if(_ext MATCHES "^\\.(h|cc|cu)$")
    set(_prefix "//")
  elseif(_ext MATCHES "^\\.(cmake|py|sh)$" OR _name STREQUAL "CMakeLists.txt")
    set(_prefix "#")
  elseif(_ext STREQUAL ".m")
    set(_prefix "%")
  elseif(_ext STREQUAL "")
    file(STRINGS "${file}" _first LIMIT_COUNT 1)
    if(_first MATCHES "^#!")
      set(_prefix "#")
    endif()
  endif()
  set("${out}" "${_prefix}" PARENT_SCOPE)
endfunction()

if(FILES)
  foreach(_file IN LISTS FILES)
    if(NOT EXISTS "${_file}" OR IS_DIRECTORY "${_file}")
      message(FATAL_ERROR "ImceCheckSpdx: ${_file} does not exist")
    endif()
  endforeach()
  set(_candidates "${FILES}")
else()
  # Every listed file; the prefix function picks the code files.
  imce_list_files("${ROOT}" _candidates)
endif()

set(_checked 0)
set(_missing "")
foreach(_file IN LISTS _candidates)
  _imce_spdx_prefix("${_file}" _prefix)
  if(_prefix STREQUAL "")
    if(FILES)
      message(FATAL_ERROR "ImceCheckSpdx: ${_file} is not a code file")
    endif()
    continue()
  endif()
  math(EXPR _checked "${_checked} + 1")
  file(STRINGS "${_file}" _lines LIMIT_COUNT 2)
  set(_line "")
  list(LENGTH _lines _count)
  if(_count GREATER 0)
    list(GET _lines 0 _line)
    if(_line MATCHES "^#!" AND _count GREATER 1)
      list(GET _lines 1 _line)
    endif()
  endif()
  if(NOT _line STREQUAL "${_prefix} SPDX-License-Identifier: Apache-2.0")
    list(APPEND _missing "${_file}")
  endif()
endforeach()

if(_missing)
  list(JOIN _missing "\n  " _list)
  message(FATAL_ERROR "ImceCheckSpdx: no SPDX licence line in:\n  ${_list}")
endif()
message(STATUS "ImceCheckSpdx: ${_checked} files have their SPDX line")
