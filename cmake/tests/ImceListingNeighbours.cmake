# SPDX-License-Identifier: Apache-2.0
# Runs one ImceUnsafeNameTree case beside files that only share its name
# (<DIR>-git.sh, <DIR>-link, <DIR>-docs-link, "<DIR> ") and requires the
# case to pass and every such file to survive: a case removes only what it
# created. Parameters: FIXTURE, DIR, CASE, CHECK, EXPECT, REGEX.
set(_neighbours "${DIR}-git.sh" "${DIR}-link" "${DIR}-docs-link" "${DIR} ")
foreach(_path IN LISTS _neighbours)
  file(WRITE "${_path}" "a developer's file\n")
endforeach()
execute_process(COMMAND "${CMAKE_COMMAND}" "-DDIR=${DIR}" "-DCASE=${CASE}"
                "-DCHECK=${CHECK}" "-DEXPECT=${EXPECT}" "-DREGEX=${REGEX}"
                -P "${FIXTURE}"
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
set(_lost "")
foreach(_path IN LISTS _neighbours)
  if(NOT EXISTS "${_path}")
    list(APPEND _lost "${_path}")
  endif()
  file(REMOVE "${_path}")
endforeach()
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "ImceListingNeighbours: the case failed (${_rc}):\n${_out}")
elseif(_lost)
  message(FATAL_ERROR "ImceListingNeighbours: the case removed ${_lost}")
endif()
message("ImceListingNeighbours: neighbours kept")
