# SPDX-License-Identifier: Apache-2.0
# Builds a small Git work tree (good.cc and good.m carry their SPDX line)
# with one hazard for the file listing, and runs the SPDX check on it. Every
# setup step must succeed, so a case is what it claims; permissions a case
# removes are restored whatever the outcome.
#
# Names the checks cannot list must fail the check rather than be dropped:
#   CASE=semicolon  "good.m;good.cc", which splits into the two valid names
#   CASE=backslash  "bad\name.cc"
#   CASE=bracket    "bad[1].cc"
#   CASE=quoted     docs/notes"1.md (a name Git would quote)
#   CASE=cr_name    "bad.cc<CR>"
# The OS bookkeeping (research/evidence, research/runs, docs/STATUS.md, ...)
# holds names the checks cannot list; it is left out before names are
# examined, so the check passes on the other files:
#   CASE=bookkeeping, with the root given as given, with a trailing "/"
#   (bookkeeping_slash), through a symbolic link (bookkeeping_linked) or as
#   <link to docs>/.. (bookkeeping_dotdot, resolved as the file system does)
#   CASE=bookkeeping_*_unlicensed: the same beside an unlicensed source,
#   research/evidence_tool.cc, which must still fail; bookkeeping_literal_
#   unlicensed sets GIT_LITERAL_PATHSPECS=1 as well
#   CASE=bookkeeping_status_lookalike: an unlicensed script in
#   docs/STATUSxmd/, which is not bookkeeping and must fail
# A name Git lists that is not a file on disk fails the check (the change
# must be staged or undone first):
#   CASE=bookkeeping_index_only, quoted_index_only: a name only in the
#   index (deleted from the work tree)
#   CASE=dir_replaced: an index entry whose path is now a directory
# Other hazards:
#   CASE=build_file   unlicensed scripts that are regular files named
#                     "build" and "out" (not build trees) must fail
#   CASE=dotdot_build an unlicensed script tracked under build/, root given
#                     as <link to docs>/..: must fail (dotdot_build_git_dir:
#                     with GIT_DIR naming a missing directory)
#   CASE=unreadable   a tracked unlicensed .cc with mode 000 fails the check
#                     with the read error
#   CASE=unreadable_dir an untracked file in a directory Git cannot read:
#                     Git's warning fails the check
#   CASE=unreadable_gitdir .git with mode 000: not a Git work tree Git can
#                     read, the check fails
#   CASE=unsearchable_parent an unlicensed build/tool.sh force-added under an
#                     ignored build/ that cannot be searched: the check fails
#   CASE=unsearchable_link the same for build/alias/tool.sh, where build/alias
#                     links to build/private/real and build/private cannot
#                     be searched
#   CASE=silent       git ls-files fails without a word (Git replaced by a
#                     wrapper): the check fails
#   CASE=not_git      a tree outside any Git work tree (a source archive),
#                     made in a fresh directory under /tmp, where setup
#                     requires Git's "not a git repository": the check fails
#                     with that diagnostic
#   CASE=bracket_root, trailing_newline: a root whose path holds "[" or a
#                     newline is refused
#   CASE=trailing_space the tree is "<DIR> ", given as "<DIR> /." (cmake -D
#                     drops a trailing space), beside a Git tree "<DIR>"
#                     that holds an unlicensed file: the check passes
#   CASE=cdpath       the root given relative, with CDPATH=. set
#   CASE=dash         the root is a directory named "-", given as "-"
#   CASE=tmpdir_in_tree TMPDIR inside the tree changes nothing
#
# The fixture judges the check itself: EXPECT=pass|fail and REGEX (and
# REGEX_ALSO, if given), which the check's output must match. It prints "ImceUnsafeNameTree: as expected"
# only then; a failed setup or cleanup step always fails it. Every tree and
# link a case makes is removed when it ends, so the build tree holds none
# (imce.build.layering refuses symbolic links in it).
#
#   cmake -DDIR=<scratch directory> -DCASE=<case> -DCHECK=<ImceCheckSpdx.cmake>
#         -DEXPECT=pass|fail -DREGEX=<regex> -P ImceUnsafeNameTree.cmake

cmake_minimum_required(VERSION 3.25)

if(NOT EXPECT MATCHES "^(pass|fail)$" OR REGEX STREQUAL "")
  message(FATAL_ERROR "ImceUnsafeNameTree: set EXPECT to pass or fail, and REGEX")
endif()
# Every setup command and the check run in a clean environment (only PATH,
# HOME and the C locale, plus the variables a case sets), so an inherited
# variable (Git's, a locale, TMPDIR) cannot change what a case tests.
find_program(_env NAMES env REQUIRED)
set(_clean "${_env}" -i "PATH=$ENV{PATH}" "HOME=$ENV{HOME}" LC_ALL=C)
set(_case_env "")
find_package(Git REQUIRED)

# _run(<command>...): runs a setup command, which must succeed.
function(_run)
  execute_process(COMMAND ${_clean} ${ARGN} RESULT_VARIABLE _rc
                  ERROR_VARIABLE _error)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "ImceUnsafeNameTree: ${ARGN} failed: ${_error}")
  endif()
endfunction()

# _git(<directory> <argument>...): a Git setup command, which must succeed.
function(_git directory)
  _run("${GIT_EXECUTABLE}" -C "${directory}" -c user.name=t
       -c user.email=t@t ${ARGN})
endfunction()

# _fresh(<directory>): an empty directory, opened up first if a previous
# run left parts of it unreadable.
function(_fresh directory)
  if(IS_DIRECTORY "${directory}")
    _run(chmod -R u+rwx "${directory}")
  endif()
  file(REMOVE_RECURSE "${directory}")
  file(MAKE_DIRECTORY "${directory}")
endfunction()

# _made lists each path a case creates, appended where it is created, and
# only those are removed at the end (nothing that merely shares the name).
# A name ending in "[" is kept apart in _bracket: an unbalanced "[" would
# join the list items after it.
set(_made "")
set(_bracket "")
if(CASE STREQUAL "trailing_space" OR CASE STREQUAL "trailing_newline")
  set(_sibling "${DIR}")
  if(CASE STREQUAL "trailing_space")
    set(DIR "${DIR} ")
    # The sibling is a Git tree too, holding an unlicensed file: checking
    # it instead would fail.
    _fresh("${_sibling}")
    list(APPEND _made "${_sibling}")
    file(WRITE "${_sibling}/bad.cc" "int unlicensed;\n")
    _git("${_sibling}" init -q)
  else()
    set(DIR "${DIR}\n")
  endif()
elseif(CASE STREQUAL "dash")
  set(_dash_parent "${DIR}")
  _fresh("${_dash_parent}")
  list(APPEND _made "${_dash_parent}")
  set(DIR "${DIR}/-")
elseif(CASE STREQUAL "bracket_root")
  # The tree is made under a plain name, then given one with "[".
  _fresh("${DIR}[")
  set(_bracket "${DIR}[")
elseif(CASE STREQUAL "not_git")
  # A directory under /tmp, outside the build tree (which is inside the
  # repository's work tree), in place of DIR: NOT_GIT_DIR when the caller
  # names one (ImceListingNeighbours does, to check it afterwards; it must
  # not exist yet), else a fresh mktemp directory. Git must report that it
  # is in no repository at all, or setup fails.
  if(DEFINED NOT_GIT_DIR)
    if(NOT NOT_GIT_DIR MATCHES "^/tmp/" OR EXISTS "${NOT_GIT_DIR}"
       OR IS_SYMLINK "${NOT_GIT_DIR}")
      message(FATAL_ERROR "ImceUnsafeNameTree: NOT_GIT_DIR must be a new path "
                          "under /tmp: ${NOT_GIT_DIR}")
    endif()
    set(DIR "${NOT_GIT_DIR}")
    file(MAKE_DIRECTORY "${DIR}")
  else()
    execute_process(COMMAND ${_clean} mktemp -d /tmp/imce-not-git.XXXXXX
                    RESULT_VARIABLE _rc OUTPUT_VARIABLE DIR
                    OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT _rc EQUAL 0 OR NOT DIR MATCHES "^/tmp/imce-not-git\\.[A-Za-z0-9]+$"
       OR NOT IS_DIRECTORY "${DIR}")
      message(FATAL_ERROR "ImceUnsafeNameTree: mktemp -d under /tmp failed")
    endif()
  endif()
  execute_process(COMMAND ${_clean} "${GIT_EXECUTABLE}" -C "${DIR}" rev-parse
                  --show-toplevel RESULT_VARIABLE _rc OUTPUT_QUIET
                  ERROR_VARIABLE _git_error)
  if(_rc EQUAL 0 OR NOT _git_error MATCHES "^fatal: not a git repository")
    _run(rm -rf -- "${DIR}")
    message(FATAL_ERROR "ImceUnsafeNameTree: ${DIR} is not outside every Git "
                        "work tree: ${_git_error}")
  endif()
endif()

_fresh("${DIR}")
list(APPEND _made "${DIR}")
file(WRITE "${DIR}/good.cc" "// SPDX-License-Identifier: Apache-2.0\n")
file(WRITE "${DIR}/good.m" "% SPDX-License-Identifier: Apache-2.0\n")
if(NOT CASE STREQUAL "not_git")
  _git("${DIR}" init -q)
  _git("${DIR}" add good.cc good.m)
endif()

if(CASE STREQUAL "semicolon")
  file(WRITE "${DIR}/good.m;good.cc" "int unlicensed;\n")
elseif(CASE STREQUAL "backslash")
  file(WRITE "${DIR}/bad\\name.cc" "int unlicensed;\n")
elseif(CASE STREQUAL "bracket")
  file(WRITE "${DIR}/bad[1].cc" "int unlicensed;\n")
elseif(CASE MATCHES "^quoted")
  file(WRITE "${DIR}/docs/notes\"1.md" "notes\n")
  _git("${DIR}" add -A)
  _git("${DIR}" ls-files --error-unmatch -- "docs/notes\"1.md")
  if(CASE STREQUAL "quoted_index_only")
    file(REMOVE "${DIR}/docs/notes\"1.md")
  endif()
elseif(CASE STREQUAL "cr_name")
  file(WRITE "${DIR}/bad.cc\r" "int unlicensed;\n")
elseif(CASE MATCHES "^bookkeeping")
  # Names the checks cannot list, inside the OS bookkeeping: an unmatched
  # bracket (which would join neighbouring names in a CMake list) and a ";".
  file(WRITE "${DIR}/research/evidence/files/X/run[.log" "log\n")
  file(WRITE "${DIR}/research/evidence/files/X/z.log" "log\n")
  file(WRITE "${DIR}/research/runs/a;b.jsonl" "{}\n")
  file(WRITE "${DIR}/docs/STATUS.md" "status\n")
  if(CASE MATCHES "_unlicensed")
    file(WRITE "${DIR}/research/evidence_tool.cc" "int unlicensed;\n")
  endif()
  if(CASE MATCHES "_status_lookalike")
    file(WRITE "${DIR}/docs/STATUSxmd/script.py" "print(1)\n")
  endif()
  if(CASE MATCHES "_index_only")
    file(WRITE "${DIR}/docs/notes[1].md" "notes\n")
  endif()
  _git("${DIR}" add -A)
  if(CASE MATCHES "_index_only")
    _git("${DIR}" ls-files --error-unmatch -- "docs/notes[1].md")
    file(REMOVE "${DIR}/docs/notes[1].md")
  endif()
  if(CASE MATCHES "dotdot")
    file(MAKE_DIRECTORY "${DIR}/docs")
  endif()
elseif(CASE STREQUAL "dir_replaced")
  file(WRITE "${DIR}/docs/notes[1].md" "notes\n")
  _git("${DIR}" add -A)
  _git("${DIR}" ls-files --error-unmatch -- "docs/notes[1].md")
  file(REMOVE "${DIR}/docs/notes[1].md")
  file(MAKE_DIRECTORY "${DIR}/docs/notes[1].md")
elseif(CASE STREQUAL "build_file")
  file(WRITE "${DIR}/build" "#!/bin/sh\necho unlicensed\n")
  file(WRITE "${DIR}/out" "#!/bin/sh\necho unlicensed\n")
elseif(CASE MATCHES "^dotdot_build")
  file(WRITE "${DIR}/build/tool.sh" "#!/bin/sh\necho unlicensed\n")
  file(MAKE_DIRECTORY "${DIR}/docs")
  _git("${DIR}" add -f build/tool.sh)
elseif(CASE STREQUAL "unreadable")
  file(WRITE "${DIR}/bad.cc" "int unlicensed;\n")
  _git("${DIR}" add bad.cc)
  _run(chmod 000 "${DIR}/bad.cc")
elseif(CASE STREQUAL "unreadable_dir")
  file(WRITE "${DIR}/sub/bad.cc" "int unlicensed;\n")
  _run(chmod 000 "${DIR}/sub")
elseif(CASE STREQUAL "unreadable_gitdir")
  _run(chmod 000 "${DIR}/.git")
elseif(CASE STREQUAL "unsearchable_parent")
  # Git lists the cached name without entering the ignored directory.
  file(WRITE "${DIR}/.gitignore" "build/\n")
  file(WRITE "${DIR}/build/tool.sh" "#!/bin/sh\necho unlicensed\n")
  _git("${DIR}" add .gitignore)
  _git("${DIR}" add -f build/tool.sh)
  _git("${DIR}" ls-files --error-unmatch -- build/tool.sh)
  _run(chmod u-x "${DIR}/build")
elseif(CASE STREQUAL "unsearchable_link")
  file(WRITE "${DIR}/.gitignore" "build/\n")
  file(WRITE "${DIR}/build/alias/tool.sh" "#!/bin/sh\necho unlicensed\n")
  _git("${DIR}" add .gitignore)
  _git("${DIR}" add -f build/alias/tool.sh)
  _git("${DIR}" ls-files --error-unmatch -- build/alias/tool.sh)
  file(MAKE_DIRECTORY "${DIR}/build/private")
  file(RENAME "${DIR}/build/alias" "${DIR}/build/private/real")
  file(CREATE_LINK "private/real" "${DIR}/build/alias" SYMBOLIC)
  _run(chmod u-x "${DIR}/build/private")
elseif(CASE STREQUAL "silent")
  # Git answers every command but ls-files, which fails without a word.
  file(WRITE "${DIR}-git.sh" "#!/bin/sh\nfor a; do [ \"$a\" = ls-files ] && exit 1; done\nexec '${GIT_EXECUTABLE}' \"$@\"\n")
  file(CHMOD "${DIR}-git.sh" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  list(APPEND _made "${DIR}-git.sh")
  set(_check_args "-DGIT_EXECUTABLE=${DIR}-git.sh")
elseif(CASE STREQUAL "bracket_root")
  file(WRITE "${DIR}/bad.cc" "int unlicensed;\n")
  file(WRITE "${DIR}/z.txt" "z\n")
  _git("${DIR}" add -A)
  file(REMOVE_RECURSE "${DIR}[")
  file(RENAME "${DIR}" "${DIR}[")
  set(DIR "${DIR}[")
elseif(CASE STREQUAL "tmpdir_in_tree")
  file(MAKE_DIRECTORY "${DIR}/tmp")
  list(APPEND _case_env "TMPDIR=${DIR}/tmp")
elseif(NOT CASE MATCHES "^(not_git|trailing_space|trailing_newline|cdpath|dash)$")
  message(FATAL_ERROR "ImceUnsafeNameTree: unknown CASE ${CASE}")
endif()

set(_root "${DIR}")
set(_workdir "${DIR}")
if(CASE MATCHES "_slash")
  set(_root "${DIR}/")
elseif(CASE MATCHES "_linked")
  file(REMOVE "${DIR}-link")
  file(CREATE_LINK "${DIR}" "${DIR}-link" SYMBOLIC)
  list(APPEND _made "${DIR}-link")
  set(_root "${DIR}-link")
elseif(CASE MATCHES "dotdot")
  file(REMOVE "${DIR}-docs-link")
  file(CREATE_LINK "${DIR}/docs" "${DIR}-docs-link" SYMBOLIC)
  list(APPEND _made "${DIR}-docs-link")
  set(_root "${DIR}-docs-link/..")
elseif(CASE STREQUAL "trailing_space")
  set(_root "${DIR}/.")
elseif(CASE STREQUAL "cdpath")
  get_filename_component(_workdir "${DIR}" DIRECTORY)
  get_filename_component(_root "${DIR}" NAME)
  list(APPEND _case_env "CDPATH=.")
elseif(CASE STREQUAL "dash")
  set(_root "-")
  set(_workdir "${_dash_parent}")
elseif(CASE STREQUAL "trailing_newline")
  get_filename_component(_workdir "${_sibling}" DIRECTORY)
endif()
if(CASE MATCHES "_git_dir$")
  list(APPEND _case_env "GIT_DIR=${DIR}/missing-git-dir")
endif()
if(CASE MATCHES "_literal")
  list(APPEND _case_env "GIT_LITERAL_PATHSPECS=1")
endif()

execute_process(
  WORKING_DIRECTORY "${_workdir}"
  COMMAND ${_clean} ${_case_env} "${CMAKE_COMMAND}" "-DROOT=${_root}"
          ${_check_args} -P "${CHECK}"
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _output
  ERROR_VARIABLE _output
)
# Permissions a case removed are restored whatever the outcome, so a clean
# rebuild (rm -rf of the build tree) is not stopped.
if(CASE STREQUAL "unreadable")
  _run(chmod u+rw "${DIR}/bad.cc")
elseif(CASE STREQUAL "unreadable_dir")
  _run(chmod u+rwx "${DIR}/sub")
elseif(CASE STREQUAL "unreadable_gitdir")
  _run(chmod u+rwx "${DIR}/.git")
elseif(CASE STREQUAL "unsearchable_parent")
  _run(chmod u+rwx "${DIR}/build")
elseif(CASE STREQUAL "unsearchable_link")
  _run(chmod u+rwx "${DIR}/build/private")
endif()
if(_made)
  _run(rm -rf -- ${_made})
endif()
if(NOT _bracket STREQUAL "")
  _run(rm -rf -- "${_bracket}")
endif()
foreach(_path IN LISTS _made ITEMS "${_bracket}")
  if(NOT _path STREQUAL "" AND (EXISTS "${_path}" OR IS_SYMLINK "${_path}"))
    message(FATAL_ERROR "ImceUnsafeNameTree: ${_path} was not removed")
  endif()
endforeach()
message("${_output}")
if(EXPECT STREQUAL "pass" AND NOT _rc EQUAL 0)
  message(FATAL_ERROR "ImceUnsafeNameTree: the check failed (${_rc}), "
                      "expected to pass")
elseif(EXPECT STREQUAL "fail" AND _rc EQUAL 0)
  message(FATAL_ERROR "ImceUnsafeNameTree: the check passed, expected to fail")
endif()
foreach(_regex IN ITEMS "${REGEX}" "${REGEX_ALSO}")
  if(NOT _regex STREQUAL "" AND NOT _output MATCHES "${_regex}")
    message(FATAL_ERROR "ImceUnsafeNameTree: the output does not match "
                        "'${_regex}'")
  endif()
endforeach()
message(STATUS "ImceUnsafeNameTree: as expected")
