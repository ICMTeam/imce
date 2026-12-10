# SPDX-License-Identifier: Apache-2.0
# Builds, outside Git, a tree with an unlicensed file whose name a CMake
# list cannot hold, and runs the SPDX check on it. The check must fail
# rather than drop that file.
#   CASE=semicolon: "good.m;good.cc", which splits into the two other,
#                   valid names
#   CASE=backslash: "bad\name.cc"
#   CASE=bracket:   "bad[1].cc" (fails: outside the OS bookkeeping)
#   CASE=bookkeeping, CASE=bookkeeping_git: the same bracket name, but in
#                   research/evidence/ (OS bookkeeping), outside Git and in
#                   a Git work tree: the check passes on the other files
#
#   cmake -DDIR=<scratch directory> -DCASE=<case> -DCHECK=<ImceCheckSpdx.cmake>
#         -P ImceUnsafeNameTree.cmake

cmake_minimum_required(VERSION 3.25)

file(REMOVE_RECURSE "${DIR}")
file(WRITE "${DIR}/good.cc" "// SPDX-License-Identifier: Apache-2.0\n")
file(WRITE "${DIR}/good.m" "% SPDX-License-Identifier: Apache-2.0\n")
if(CASE STREQUAL "semicolon")
  file(WRITE "${DIR}/good.m;good.cc" "int unlicensed;\n")
elseif(CASE STREQUAL "backslash")
  file(WRITE "${DIR}/bad\\name.cc" "int unlicensed;\n")
elseif(CASE STREQUAL "bracket")
  file(WRITE "${DIR}/bad[1].cc" "int unlicensed;\n")
elseif(CASE STREQUAL "bookkeeping" OR CASE STREQUAL "bookkeeping_git")
  file(WRITE "${DIR}/research/evidence/files/X/cpu[gcc-15].log" "log\n")
  file(WRITE "${DIR}/research/runs/a;b.jsonl" "{}\n")
  if(CASE STREQUAL "bookkeeping_git")
    find_package(Git REQUIRED)
    foreach(_args IN ITEMS "init;-q" "add;-A")
      execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${DIR}" ${_args}
                      RESULT_VARIABLE _git_rc ERROR_VARIABLE _git_error)
      if(NOT _git_rc EQUAL 0)
        message(FATAL_ERROR "ImceUnsafeNameTree: git ${_args}: ${_git_error}")
      endif()
    endforeach()
  endif()
else()
  message(FATAL_ERROR "ImceUnsafeNameTree: unknown CASE ${CASE}")
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}" "-DROOT=${DIR}" -P "${CHECK}"
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _output
  ERROR_VARIABLE _output
)
message("${_output}")
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "ImceUnsafeNameTree: the check failed (${_rc})")
endif()
