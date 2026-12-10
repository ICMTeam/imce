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
#   CASE=git_dotdot_build: in Git, an unlicensed script tracked under build/
#                   with the root given as <link to docs>/..: must fail
#   CASE=git_dir_replaced: in Git, an index entry docs/notes[1].md whose
#                   path is now a directory is not examined
#   CASE=git_dotdot_build_git_dir: the same, with GIT_DIR naming a missing
#                   directory: must still fail on build/tool.sh
#   CASE=git_bracket_root: in Git, a root whose name holds "[" (DIR ends
#                   in "[") with an unlicensed file: refused
#   CASE=git_unreadable_dir: in Git, an untracked unlicensed file in a
#                   directory Git cannot read: the check fails
#   CASE=tmpdir_in_tree: TMPDIR inside the tree does not change the outcome
#   CASE=git_unreadable / unreadable: an unlicensed .cc with mode 000 must
#                   fail the check, in Git and outside it
#   CASE=git_quoted_index_only: in Git, an index entry docs/notes"1.md
#                   gone from the work tree is not examined
#   CASE=git_quoted: the same name on disk must fail
#   CASE=dash:      the root is a directory named "-", given as "-" with
#                   OLDPWD naming another tree that holds an unlicensed file
#   CASE=trailing_newline: as trailing_space, with a newline
#   CASE=cr_name / git_cr_name: an unlicensed file whose name ends
#                   in a carriage return must fail, outside Git and in Git
#   CASE=silent_find / git_silent: the listing tool fails without a word
#                   (find(1), or git ls-files, replaced): the check fails
#   CASE=cdpath:    the root given relative, with CDPATH=. set
#   CASE=trailing_space: the tree is "<DIR> " (its name ends in a space),
#                   reached through the link "<DIR>-link", beside a sibling
#                   "<DIR>" that holds an unlicensed file
#   CASE=bookkeeping_git_index_only: a bracket name only in the Git index
#                   (deleted from the work tree) is not examined
#   CASE=bookkeeping[_git]_status_lookalike: an unlicensed script in
#                   docs/STATUSxmd/, which is not bookkeeping and must fail
#
#   cmake -DDIR=<scratch directory> -DCASE=<case> -DCHECK=<ImceCheckSpdx.cmake>
#         -P ImceUnsafeNameTree.cmake

cmake_minimum_required(VERSION 3.25)

if(CASE STREQUAL "trailing_space" OR CASE STREQUAL "trailing_newline")
  # cmake -D drops a trailing space, so it is added here: the tree is
  # "<DIR> " (or "<DIR>\n") and its sibling "<DIR>" holds the unlicensed
  # file.
  set(_sibling "${DIR}")
  if(CASE STREQUAL "trailing_space")
    set(DIR "${DIR} ")
  else()
    set(DIR "${DIR}\n")
  endif()
elseif(CASE STREQUAL "dash")
  # The tree is "<DIR>/-"; OLDPWD names "<DIR>/other", which holds an
  # unlicensed file.
  file(REMOVE_RECURSE "${DIR}")
  file(WRITE "${DIR}/other/bad.cc" "int unlicensed;\n")
  set(_dash_parent "${DIR}")
  set(DIR "${DIR}/-")
endif()
# A directory a previous run left unreadable is opened up first.
if(IS_DIRECTORY "${DIR}")
  execute_process(COMMAND chmod -R u+rwx "${DIR}")
endif()
file(REMOVE_RECURSE "${DIR}")
file(WRITE "${DIR}/good.cc" "// SPDX-License-Identifier: Apache-2.0\n")
file(WRITE "${DIR}/good.m" "% SPDX-License-Identifier: Apache-2.0\n")
if(CASE STREQUAL "semicolon")
  file(WRITE "${DIR}/good.m;good.cc" "int unlicensed;\n")
elseif(CASE STREQUAL "backslash")
  file(WRITE "${DIR}/bad\\name.cc" "int unlicensed;\n")
elseif(CASE STREQUAL "bracket")
  file(WRITE "${DIR}/bad[1].cc" "int unlicensed;\n")
elseif(CASE MATCHES "^git_")
  find_package(Git REQUIRED)
  # Every Git setup command must succeed, so a case is what it claims.
  function(_git_run)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${DIR}" ${ARGN}
                    RESULT_VARIABLE _git_rc ERROR_VARIABLE _git_error)
    if(NOT _git_rc EQUAL 0)
      message(FATAL_ERROR "ImceUnsafeNameTree: git ${ARGN}: ${_git_error}")
    endif()
  endfunction()
  _git_run(init -q)
  file(MAKE_DIRECTORY "${DIR}/docs")
  if(CASE MATCHES "^git_dotdot_build")
    file(WRITE "${DIR}/build/tool.sh" "#!/bin/sh\necho unlicensed\n")
    _git_run(add -f build/tool.sh)
  elseif(CASE MATCHES "^git_quoted")
    file(WRITE "${DIR}/docs/notes\"1.md" "notes\n")
    _git_run(add -A)
    if(CASE STREQUAL "git_quoted_index_only")
      file(REMOVE "${DIR}/docs/notes\"1.md")
    endif()
  elseif(CASE STREQUAL "git_cr_name")
    file(WRITE "${DIR}/bad.cc\r" "int unlicensed;\n")
    _git_run(add -A)
  elseif(CASE STREQUAL "git_silent")
    # Git answers every command but ls-files, which fails without a word.
    file(WRITE "${DIR}-git.sh" "#!/bin/sh\nfor a; do [ \"$a\" = ls-files ] && exit 1; done\nexec '${GIT_EXECUTABLE}' \"$@\"\n")
    file(CHMOD "${DIR}-git.sh" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
    set(_check_args "-DGIT_EXECUTABLE=${DIR}-git.sh")
  elseif(CASE STREQUAL "git_bracket_root")
    file(WRITE "${DIR}/bad.cc" "int unlicensed;\n")
    file(WRITE "${DIR}/z.txt" "z\n")
    _git_run(add -A)
  elseif(CASE STREQUAL "git_unreadable")
    file(WRITE "${DIR}/bad.cc" "int unlicensed;\n")
    _git_run(add -A)
    execute_process(COMMAND chmod 000 "${DIR}/bad.cc")
  elseif(CASE STREQUAL "git_unreadable_dir")
    # An untracked file in a directory Git cannot read: Git warns and
    # lists nothing there.
    file(WRITE "${DIR}/sub/bad.cc" "int unlicensed;\n")
  elseif(CASE STREQUAL "git_dir_replaced")
    file(WRITE "${DIR}/docs/notes[1].md" "notes\n")
    _git_run(add -A)
    file(REMOVE "${DIR}/docs/notes[1].md")
    file(MAKE_DIRECTORY "${DIR}/docs/notes[1].md")
  endif()
  _git_run(add good.cc good.m)
  if(CASE STREQUAL "git_unreadable_dir")
    execute_process(COMMAND chmod 000 "${DIR}/sub")
  elseif(CASE STREQUAL "git_bracket_root")
    # The checkout is made under a plain name, then given one with "[".
    file(REMOVE_RECURSE "${DIR}[")
    file(RENAME "${DIR}" "${DIR}[")
    set(DIR "${DIR}[")
  endif()
elseif(CASE MATCHES "^(cdpath|dash|trailing_space|trailing_newline)$")
  if(CASE MATCHES "^trailing_")
    file(REMOVE_RECURSE "${_sibling}")
    file(WRITE "${_sibling}/bad.cc" "int unlicensed;\n")
  endif()
elseif(CASE STREQUAL "tmpdir_in_tree")
  # TMPDIR inside the tree: the listing makes no temporary files there.
  file(MAKE_DIRECTORY "${DIR}/tmp")
  set(ENV{TMPDIR} "${DIR}/tmp")
elseif(CASE STREQUAL "unreadable")
  file(WRITE "${DIR}/bad.cc" "int unlicensed;\n")
  execute_process(COMMAND chmod 000 "${DIR}/bad.cc")
elseif(CASE STREQUAL "cr_name" OR CASE STREQUAL "silent_find")
  if(CASE STREQUAL "cr_name")
    file(WRITE "${DIR}/bad.cc\r" "int unlicensed;\n")
  else()
    set(_check_args "-D_find=${CMAKE_CURRENT_LIST_DIR}/false.sh")
  endif()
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
elseif(CASE STREQUAL "dash")
  set(_root "-")
  set(_workdir "${_dash_parent}")
  set(ENV{OLDPWD} "${_dash_parent}/other")
elseif(CASE MATCHES "^trailing_")
  # cmake -D drops a trailing space from ROOT, so the root is given through
  # a symbolic link whose target's name ends in the space.
  file(REMOVE "${_sibling}-link")
  file(CREATE_LINK "${DIR}" "${_sibling}-link" SYMBOLIC)
  set(_root "${_sibling}-link")
elseif(CASE STREQUAL "cdpath")
  get_filename_component(_parent "${DIR}" DIRECTORY)
  get_filename_component(_root "${DIR}" NAME)
  set(ENV{CDPATH} .)
  set(_workdir "${_parent}")
elseif(CASE MATCHES "dotdot")
  file(MAKE_DIRECTORY "${DIR}/docs")
  file(REMOVE "${DIR}-docs-link")
  file(CREATE_LINK "${DIR}/docs" "${DIR}-docs-link" SYMBOLIC)
  set(_root "${DIR}-docs-link/..")
elseif(CASE MATCHES "_linked")
  file(REMOVE "${DIR}-link")
  file(CREATE_LINK "${DIR}" "${DIR}-link" SYMBOLIC)
  set(_root "${DIR}-link")
endif()
if(CASE MATCHES "_git_dir$")
  set(ENV{GIT_DIR} "${DIR}/missing-git-dir")
endif()
if(CASE MATCHES "_literal")
  set(ENV{GIT_LITERAL_PATHSPECS} 1)
endif()
if(NOT DEFINED _workdir)
  set(_workdir "${DIR}")
endif()
execute_process(
  WORKING_DIRECTORY "${_workdir}"
  COMMAND "${CMAKE_COMMAND}" "-DROOT=${_root}" ${_check_args} -P "${CHECK}"
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _output
  ERROR_VARIABLE _output
)
# The tree is made removable again whatever the outcome, so a clean
# rebuild (rm -rf of the build tree) is not stopped by it.
if(CASE STREQUAL "git_unreadable_dir")
  execute_process(COMMAND chmod u+rwx "${DIR}/sub")
endif()
if(CASE MATCHES "unreadable$")
  execute_process(COMMAND chmod u+rw "${DIR}/bad.cc")
endif()
message("${_output}")
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "ImceUnsafeNameTree: the check failed (${_rc})")
endif()
