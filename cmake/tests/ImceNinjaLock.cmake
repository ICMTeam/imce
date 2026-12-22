# SPDX-License-Identifier: Apache-2.0
# imce.build.ninja_lock: cmake/imce-ninja (P10) runs Ninja under an exclusive
# lock per build directory, so two builds of one tree never overlap, and a
# command Ninja runs under the lock may call it again for the same tree
# without waiting for itself (CMake regenerating a tree does).
#
#   cmake -DWORK=<empty directory> -DWRAPPER=<cmake/imce-ninja>
#         -DNINJA=<the real ninja> -P ImceNinjaLock.cmake

cmake_minimum_required(VERSION 3.25)

foreach(_var IN ITEMS WORK WRAPPER NINJA)
  if(NOT ${_var})
    message(FATAL_ERROR "ImceNinjaLock: set ${_var}")
  endif()
endforeach()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

# Two edges, each writing "start" and, a second later, "end" to one log; the
# second calls the wrapper again for the same directory first.
string(CONCAT _ninja
  "rule slow\n"
  "  command = $pre echo start >> events.txt && sleep 1 && "
  "echo end >> events.txt && touch $out\n"
  "build one: slow\n"
  "  pre =\n"
  "build two: slow\n"
  "  pre = '${WRAPPER}' --version > nested.txt &&\n")
file(WRITE "${WORK}/build.ninja" "${_ninja}")

# execute_process runs its commands at the same time (as a pipeline); each
# writes to its own file, so neither depends on the other reading a pipe.
foreach(_t IN ITEMS one two)
  set(_run_${_t} sh -c "IMCE_NINJA='${NINJA}' exec '${WRAPPER}' -C '${WORK}' ${_t} > '${WORK}/${_t}.log' 2>&1")
endforeach()
execute_process(
  COMMAND ${_run_one}
  COMMAND ${_run_two}
  RESULTS_VARIABLE _rcs
  OUTPUT_QUIET
  ERROR_VARIABLE _err
  TIMEOUT 60
)
if(NOT _rcs STREQUAL "0;0")
  file(READ "${WORK}/one.log" _one)
  file(READ "${WORK}/two.log" _two)
  message(FATAL_ERROR "ImceNinjaLock: the builds failed (${_rcs}; a "
                      "nested call waiting for its own lock times out):\n"
                      "${_err}\none:\n${_one}\ntwo:\n${_two}")
endif()
file(STRINGS "${WORK}/events.txt" _events)
if(NOT _events STREQUAL "start;end;start;end")
  message(FATAL_ERROR "ImceNinjaLock: the two builds overlapped: ${_events}")
endif()
file(READ "${WORK}/nested.txt" _nested)
if(NOT _nested MATCHES "^[0-9]+\\.[0-9]+")
  message(FATAL_ERROR "ImceNinjaLock: the nested call printed '${_nested}'")
endif()
message(STATUS "ImceNinjaLock: builds of one tree run one at a time")
