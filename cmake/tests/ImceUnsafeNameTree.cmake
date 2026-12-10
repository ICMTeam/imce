# SPDX-License-Identifier: Apache-2.0
# Builds, outside Git, a tree with an unlicensed file whose name a CMake
# list cannot hold, and runs the SPDX check on it. The check must fail
# rather than drop that file.
#   CASE=semicolon: "good.m;good.cc", which splits into the two other,
#                   valid names
#   CASE=backslash: "bad\name.cc"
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
else()
  message(FATAL_ERROR "ImceUnsafeNameTree: CASE is semicolon or backslash")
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
