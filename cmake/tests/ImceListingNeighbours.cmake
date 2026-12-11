# SPDX-License-Identifier: Apache-2.0
# Runs one ImceUnsafeNameTree case beside files that only share its name and
# checks, independently of the fixture's own cleanup, that the case removed
# what it made and nothing else. Everything lives in a fresh private
# directory (mktemp -d under PARENT; under /tmp for not_git, whose tree
# must lie outside every Git work tree), so no existing file is touched.
#   FIXTURE, CHECK, CASE, EXPECT, REGEX: as for ImceUnsafeNameTree
#   PARENT: where the private directory is made
#   OWN: suffixes of DIR the case itself creates (for example "-link")
# Neighbours: DIR + each of "-git.sh", "-link", "-docs-link", " " and "["
# that the case does not own. Each must keep its contents; DIR and every
# owned path must be gone (a dangling link counts as present). not_git
# makes its tree at NOT_GIT_DIR instead, and the DIR it is given holds a
# file that must survive too.
cmake_minimum_required(VERSION 3.25)

if(CASE STREQUAL "not_git")
  set(PARENT "/tmp")
endif()
execute_process(COMMAND mktemp -d "${PARENT}/imce-neighbours.XXXXXX"
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _private
                OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT _rc EQUAL 0 OR NOT IS_DIRECTORY "${_private}")
  message(FATAL_ERROR "ImceListingNeighbours: mktemp -d failed")
endif()
set(DIR "${_private}/tree")
set(_case_args "")
set(_given "")
if(CASE STREQUAL "not_git")
  set(_given "${_private}/given")
  set(_case_args "-DNOT_GIT_DIR=${DIR}")
endif()
set(_content "a developer's file\n")
string(SHA256 _content_sha "${_content}")
set(_neighbours "")
foreach(_suffix IN ITEMS "-git.sh" "-link" "-docs-link" " ")
  if(NOT _suffix IN_LIST OWN)
    list(APPEND _neighbours "${DIR}${_suffix}")
  endif()
endforeach()
# "<DIR>[" stays out of the list: an unbalanced "[" joins later items.
set(_bracket "${DIR}[")
if(NOT _given STREQUAL "")
  list(APPEND _neighbours "${_given}")
endif()
foreach(_path IN LISTS _neighbours ITEMS "${_bracket}")
  file(WRITE "${_path}" "${_content}")
endforeach()

if(_given STREQUAL "")
  set(_dir_arg "${DIR}")
else()
  set(_dir_arg "${_given}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" "-DDIR=${_dir_arg}" ${_case_args} "-DCASE=${CASE}"
                "-DCHECK=${CHECK}" "-DEXPECT=${EXPECT}" "-DREGEX=${REGEX}"
                -P "${FIXTURE}"
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)

set(_problems "")
foreach(_path IN LISTS _neighbours ITEMS "${_bracket}")
  if(IS_SYMLINK "${_path}" OR NOT EXISTS "${_path}")
    string(APPEND _problems "\n  removed or replaced: ${_path}")
  else()
    file(SHA256 "${_path}" _now)  # the bytes: a CRLF counts
    if(NOT _now STREQUAL _content_sha)
      string(APPEND _problems "\n  rewritten: ${_path}")
    endif()
  endif()
endforeach()
set(_owned "${DIR}")
foreach(_suffix IN LISTS OWN)
  list(APPEND _owned "${DIR}${_suffix}")
endforeach()
foreach(_path IN LISTS _owned)
  if(EXISTS "${_path}" OR IS_SYMLINK "${_path}")
    string(APPEND _problems "\n  left behind: ${_path}")
  endif()
endforeach()
execute_process(COMMAND chmod -R u+rwx "${_private}" OUTPUT_QUIET ERROR_QUIET)
file(REMOVE_RECURSE "${_private}")

if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "ImceListingNeighbours: the case failed (${_rc}):\n${_out}")
elseif(NOT _problems STREQUAL "")
  message(FATAL_ERROR "ImceListingNeighbours: ${CASE}:${_problems}")
endif()
message("ImceListingNeighbours: neighbours kept")
