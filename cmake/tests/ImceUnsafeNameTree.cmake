# SPDX-License-Identifier: Apache-2.0
# Builds, outside Git, a tree with an unlicensed file whose name a CMake
# list cannot hold, and runs the SPDX check on it. The check must fail
# rather than drop that file.
#   CASE=semicolon: "good.m;good.cc", which splits into the two other,
#                   valid names
#   CASE=backslash: "bad\name.cc"
#   CASE=bracket:   "bad[1].cc" (fails: outside the OS bookkeeping)
#   CASE=bookkeeping[_git]: names the checks cannot list, but inside the OS
#                   bookkeeping, outside Git (or in a Git work tree): the
#                   check passes on the other files
#   CASE=bookkeeping[_git]_unlicensed: the same, beside an unlicensed
#                   source, which must still fail
#   CASE=bookkeeping_slash / bookkeeping_linked[_unlicensed]: the root is
#                   given with a trailing "/" or through a symbolic link
#   CASE=bookkeeping_dotdot[_unlicensed]: the root is given as
#                   <link to docs>/.., which the file system resolves to
#                   the tree (a lexical ".." would not)
#   CASE=bookkeeping_git_literal_unlicensed: GIT_LITERAL_PATHSPECS=1 in the
#                   environment
#   CASE=build_file / build_file_git: an unlicensed shebang script named
#                   "build" (a regular file, not a build tree) must fail
#   CASE=bookkeeping_git_index_only: a bracket name only in the Git index
#                   (deleted from the work tree) is not examined
#   CASE=bookkeeping[_git]_status_lookalike: an unlicensed script in
#                   docs/STATUSxmd/, which is not bookkeeping and must fail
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
elseif(CASE MATCHES "^build_file")
  file(WRITE "${DIR}/build" "#!/bin/sh\necho unlicensed\n")
  file(WRITE "${DIR}/out" "#!/bin/sh\necho unlicensed\n")
  if(CASE MATCHES "_git")
    find_package(Git REQUIRED)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${DIR}" init -q)
  endif()
elseif(CASE MATCHES "^bookkeeping")
  # Names the checks cannot list, inside the OS bookkeeping: an unmatched
  # bracket (which would join neighbouring names in a CMake list) and a ";".
  file(WRITE "${DIR}/research/evidence/files/X/run[.log" "log\n")
  file(WRITE "${DIR}/research/evidence/files/X/z.log" "log\n")
  file(WRITE "${DIR}/research/runs/a;b.jsonl" "{}\n")
  file(WRITE "${DIR}/docs/STATUS.md" "status\n")
  if(CASE MATCHES "_unlicensed")
    # An unlicensed source beside them must still fail the check.
    file(WRITE "${DIR}/research/evidence_tool.cc" "int unlicensed;\n")
  endif()
  if(CASE MATCHES "_status_lookalike")
    # Only docs/STATUS.md itself is bookkeeping, not a path like it.
    file(WRITE "${DIR}/docs/STATUSxmd/script.py" "print(1)\n")
  endif()
  if(CASE MATCHES "_index_only")
    file(WRITE "${DIR}/docs/notes[1].md" "notes\n")
  endif()
  if(CASE MATCHES "_git")
    find_package(Git REQUIRED)
    foreach(_args IN ITEMS "init;-q" "add;-A")
      execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${DIR}" ${_args}
                      RESULT_VARIABLE _git_rc ERROR_VARIABLE _git_error)
      if(NOT _git_rc EQUAL 0)
        message(FATAL_ERROR "ImceUnsafeNameTree: git ${_args}: ${_git_error}")
      endif()
    endforeach()
  endif()
  if(CASE MATCHES "_index_only")
    file(REMOVE "${DIR}/docs/notes[1].md")
  endif()
else()
  message(FATAL_ERROR "ImceUnsafeNameTree: unknown CASE ${CASE}")
endif()
set(_root "${DIR}")
if(CASE MATCHES "_slash")
  set(_root "${DIR}/")
elseif(CASE MATCHES "_dotdot")
  file(REMOVE "${DIR}-docs-link")
  file(CREATE_LINK "${DIR}/docs" "${DIR}-docs-link" SYMBOLIC)
  set(_root "${DIR}-docs-link/..")
elseif(CASE MATCHES "_linked")
  file(REMOVE "${DIR}-link")
  file(CREATE_LINK "${DIR}" "${DIR}-link" SYMBOLIC)
  set(_root "${DIR}-link")
endif()
if(CASE MATCHES "_literal")
  set(ENV{GIT_LITERAL_PATHSPECS} 1)
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}" "-DROOT=${_root}" -P "${CHECK}"
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _output
  ERROR_VARIABLE _output
)
message("${_output}")
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "ImceUnsafeNameTree: the check failed (${_rc})")
endif()
