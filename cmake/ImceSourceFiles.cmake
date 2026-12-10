# SPDX-License-Identifier: Apache-2.0
# Lists the repository files a check covers, for the check scripts.

include_guard(GLOBAL)

# Directories whose files are not checked: vendored code kept byte for byte
# (cmake/asc) and the deliberately failing fixtures (cmake/fixtures).
set(IMCE_CHECK_EXCLUDED "cmake/asc/" "cmake/fixtures/")

# Records the OS tool writes and checks itself (tools/imce-os validate):
# results, the run log, glue manifests, lifecycle, claims and the status
# page. They hold no code, and their names are the tool's to validate, so
# they are left out of the listing before any name is examined: a name the
# checks cannot list there does not change a check's outcome. A result
# binds every tracked path but these.
set(IMCE_CHECK_BOOKKEEPING "research/evidence/" "research/runs/"
    "research/glue/" "research/lifecycle/" "research/claims/"
    "docs/STATUS.md")

# _imce_physical_path(<path> <out>)
#
# <path> resolved as the file system does (symbolic links first, then "..",
# never lexically) by the shell. A relative path is taken literally (as
# ./<path>, so "-" is not $OLDPWD) with CDPATH unset, and the name is kept
# exactly (trailing spaces included). cmake -D drops trailing spaces from a
# value, so callers pass a root as "<directory>/.".
function(_imce_physical_path path out)
  find_program(_sh NAMES sh REQUIRED)
  execute_process(
    COMMAND "${_sh}" -c [=[
unset CDPATH
case $1 in
  /*) d=$1 ;;
  *) d=./$1 ;;
esac
cd -P -- "$d" >/dev/null 2>&1 || exit 1
p=$(pwd -P && printf x) || exit 1
p=${p%x}
p=${p%?}
printf '%s' "$p"
]=] imce-root "${path}"
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _physical
    ERROR_VARIABLE _error
  )
  if(NOT _rc EQUAL 0 OR NOT IS_DIRECTORY "${_physical}")
    message(FATAL_ERROR "imce_list_files: cannot resolve ${path}: ${_error}")
  endif()
  # The root prefixes every name in the result list, so it must hold none
  # of the characters refused in names: CMake folds CR-LF in captured
  # output, and a list cannot carry [, ] or ; exactly.
  if(_physical MATCHES "[][;\\\\\"\t\r\n]")
    message(FATAL_ERROR "imce_list_files: unsupported root ${path} (its "
                        "path contains [, ], ;, backslash, quote, tab, CR or "
                        "a newline)")
  endif()
  set("${out}" "${_physical}" PARENT_SCOPE)
endfunction()

# imce_list_files(<root> <out> [<pathspec>...])
#
# Files under <root> as absolute paths, without the excluded directories and
# the OS bookkeeping. <root> must be the top level of a Git work tree: the
# names are Git's tracked and untracked, not ignored files that match the
# pathspecs (all files when none is given). Any other root (a source
# archive, a subdirectory, a tree Git cannot read) fails the check. A name
# that a CMake list would change (control characters, quotes, backslashes,
# semicolons, brackets) fails the check instead of escaping it. The listing
# relies on sh, xargs, ls, tr and git behaving as documented.
function(imce_list_files root out)
  # The physical root is resolved before anything else, so Git is asked
  # about, and the files are read from, the same tree.
  _imce_physical_path("${root}" root)
  # Git finds the repository from the root alone, with its default pathspec
  # semantics, and its standard error holds only problems: variables that
  # change any of that are cleared for the commands below.
  foreach(_variable IN ITEMS GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE
                             GIT_OBJECT_DIRECTORY GIT_COMMON_DIR
                             GIT_CEILING_DIRECTORIES
                             GIT_DISCOVERY_ACROSS_FILESYSTEM
                             GIT_LITERAL_PATHSPECS GIT_GLOB_PATHSPECS
                             GIT_NOGLOB_PATHSPECS GIT_ICASE_PATHSPECS
                             GIT_TRACE GIT_TRACE2 GIT_TRACE2_EVENT
                             GIT_TRACE2_PERF GIT_TRACE_PACKET
                             GIT_TRACE_PERFORMANCE GIT_TRACE_SETUP
                             GIT_TRACE_SHALLOW GIT_TRACE_CURL
                             GIT_TRACE_PACK_ACCESS GIT_TRACE_FSMONITOR
                             GIT_REDIRECT_STDERR)
    unset(ENV{${_variable}})
  endforeach()
  find_package(Git QUIET)
  if(NOT GIT_EXECUTABLE)
    message(FATAL_ERROR "imce_list_files: the checks need Git to list the "
                        "files of ${root}")
  endif()
  execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${root}" rev-parse --show-toplevel
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _toplevel
    ERROR_VARIABLE _error
  )
  string(REGEX REPLACE "\n$" "" _toplevel "${_toplevel}")
  set(_top_real "")
  if(_rc EQUAL 0 AND NOT _toplevel STREQUAL "")
    _imce_physical_path("${_toplevel}" _top_real)
  endif()
  if(NOT _top_real STREQUAL root)
    message(FATAL_ERROR "imce_list_files: no Git work tree at ${root} (it "
                        "is not the top level of one Git can read; rev-parse "
                        "exit ${_rc}, top level '${_toplevel}'): ${_error}")
  endif()

  # Git lists NUL-separated names (no quoting) with the OS bookkeeping left
  # out by literal pathspecs; an xargs filter keeps only names that are
  # files or symbolic links on disk (an index entry whose path is gone or is
  # now a directory is not checked: a result binds the work tree, not the
  # index), and fails when a name cannot be looked up (other than "no such file"
  # or "not a directory"); tr turns them into lines. The three commands form one pipe whose
  # exit statuses are each checked, and anything a stage writes to standard
  # error (a directory Git could not read, a failed write) fails the check
  # too. No temporary file is made. A newline in a name becomes \001 and a
  # carriage return \002 (CMake would fold a CR before a line end), both
  # refused below with the other names a list cannot hold.
  find_program(_sh NAMES sh REQUIRED)
  find_program(_xargs NAMES xargs REQUIRED)
  find_program(_tr NAMES tr REQUIRED)
  set(_keep [=[
r=$1; shift
for f; do
  if [ -L "$r/$f" ] || [ -f "$r/$f" ]; then
    printf '%s\0' "$f" || exit 255
    continue
  fi
  # Not a file: taken as gone only when the lookup says so (no such file,
  # or a component that is not a directory); a directory now is skipped;
  # any other failure (a directory on the path, or a link's target, that
  # cannot be searched) fails the listing instead of dropping the name.
  if err=$(LC_ALL=C ls -d -- "$r/$f" 2>&1 >/dev/null); then
    continue
  fi
  case $err in
    *": No such file or directory"|*": Not a directory") continue ;;
  esac
  printf 'cannot look up %s: %s\n' "$f" "$err" >&2
  exit 255
done
]=])
  set(_pathspecs ${ARGN})
  foreach(_bookkeeping IN LISTS IMCE_CHECK_BOOKKEEPING)
    list(APPEND _pathspecs ":(exclude,top,literal)${_bookkeeping}")
  endforeach()
  execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${root}" ls-files -z --cached --others
            --exclude-standard -- ${_pathspecs}
    COMMAND "${_xargs}" -0 "${_sh}" -c "${_keep}" imce-keep "${root}"
    COMMAND "${_tr}" "\\000\\n\\r" "\\n\\001\\002"
    RESULTS_VARIABLE _rcs
    OUTPUT_VARIABLE _listing
    ERROR_VARIABLE _error
  )
  if(NOT _rcs STREQUAL "0;0;0" OR NOT _error STREQUAL "")
    message(FATAL_ERROR "imce_list_files: git ls-files failed (exit statuses "
                        "${_rcs}): ${_error}")
  endif()

  # Names a CMake list cannot hold, or that a check could misread, fail the
  # check instead of being dropped or split: [, ], ;, backslash, quote, tab,
  # CR (\002 here) and newline (\001 here).
  string(ASCII 1 _newline_mark)
  string(ASCII 2 _cr_mark)
  if(_listing MATCHES "[][;\\\\\"\t\r${_newline_mark}${_cr_mark}]")
    # Each name is shown with the root, for the message only.
    string(REGEX REPLACE "([][+.*?()^$|\\\\])" "\\\\\\1" _root_re "${root}")
    string(REPLACE "\n" "\n${root}/" _shown "\n${_listing}")
    string(REGEX MATCHALL "${_root_re}/[^\n]*[][;\\\\\"\t\r${_newline_mark}${_cr_mark}][^\n]*"
           _unsafe "${_shown}")
    string(REPLACE "${_newline_mark}" "\\n" _unsafe "${_unsafe}")
    string(REPLACE "${_cr_mark}" "\\r" _unsafe "${_unsafe}")
    message(FATAL_ERROR "imce_list_files: unsupported file names under "
                        "${root}:\n${_unsafe}")
  endif()

  string(REPLACE "\n" ";" _relative "${_listing}")
  set(_result "")
  foreach(_path IN LISTS _relative)
    if(_path STREQUAL "")
      continue()
    endif()
    # Every file kept reaches the check (an unreadable one fails it there),
    # except those under the excluded directories.
    set(_skip FALSE)
    foreach(_prefix IN LISTS IMCE_CHECK_EXCLUDED)
      string(FIND "${_path}" "${_prefix}" _at)
      if(_at EQUAL 0)
        set(_skip TRUE)
      endif()
    endforeach()
    if(NOT _skip)
      list(APPEND _result "${root}/${_path}")
    endif()
  endforeach()
  list(REMOVE_DUPLICATES _result)
  list(SORT _result)
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()
