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

# Directories never listed when <root> is not a Git work tree (a source
# archive): build trees and version-control metadata.
set(IMCE_CHECK_UNTRACKED "build/" "out/" ".git/")

# imce_list_files(<root> <out> [<glob>...])
#
# Files under <root> as absolute paths, without the excluded directories.
# In a Git work tree: the tracked and the untracked, not ignored files that
# match the Git pathspecs (all files when none is given). Outside one, for
# example in a `git archive` tarball: every file below <root> whose name
# matches one of the globs. A name that a CMake list or Git's quoting would
# change (control characters, quotes, backslashes, semicolons, brackets)
# fails the check instead of escaping it.
# _imce_physical_path(<path> <out>)
#
# <path> resolved as the file system does (symbolic links first, then "..",
# never lexically) by the shell. A relative path is taken literally (as
# ./<path>, so "-" is not $OLDPWD) with CDPATH unset, and the name is kept
# exactly (trailing spaces and newlines included).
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

function(imce_list_files root out)
  set(_relative "")
  # The physical root is resolved before anything else, so the listing mode,
  # the listing and the files read all follow the same tree.
  _imce_physical_path("${root}" root)
  # Git finds the repository from the root alone: variables that point it
  # elsewhere are cleared for the commands below.
  foreach(_variable IN ITEMS GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE
                             GIT_OBJECT_DIRECTORY GIT_COMMON_DIR
                             GIT_CEILING_DIRECTORIES
                             GIT_DISCOVERY_ACROSS_FILESYSTEM)
    unset(ENV{${_variable}})
  endforeach()
  find_package(Git QUIET)
  set(_in_git FALSE)
  if(GIT_EXECUTABLE)
    execute_process(
      COMMAND "${GIT_EXECUTABLE}" -C "${root}" rev-parse --show-toplevel
      RESULT_VARIABLE _rc
      OUTPUT_VARIABLE _toplevel
      ERROR_QUIET
    )
    string(REGEX REPLACE "\n$" "" _toplevel "${_toplevel}")
    if(_rc EQUAL 0 AND _toplevel)
      _imce_physical_path("${_toplevel}" _top_real)
      if(_top_real STREQUAL root)
        set(_in_git TRUE)
      endif()
    endif()
  endif()
  # A root holding checkout metadata is listed by Git or not at all: if Git
  # cannot list it, the check fails rather than fall back to archive mode.
  if(NOT _in_git AND (EXISTS "${root}/.git" OR IS_SYMLINK "${root}/.git"))
    message(FATAL_ERROR "imce_list_files: ${root} holds .git but Git cannot "
                        "list it (git ${GIT_EXECUTABLE}, rev-parse exit "
                        "${_rc}): refusing to fall back to archive mode")
  endif()

  # Both modes list NUL-separated names (no quoting), keep only those that
  # are files or symbolic links on disk (an index entry whose path is gone
  # or is now a directory is not checked: a result binds the work tree, not
  # the index), and turn them into lines, in one pipe of three commands
  # whose exit statuses are each checked; anything a stage writes to
  # standard error (a directory it could not read, a failed write) fails
  # the check too. No temporary file is made. A newline in a name becomes
  # \001 and a carriage return \002 (CMake would fold a CR before a line
  # end), both refused below with the other names a list cannot hold.
  find_program(_sh NAMES sh REQUIRED)
  find_program(_xargs NAMES xargs REQUIRED)
  find_program(_tr NAMES tr REQUIRED)
  set(_keep [=[
r=$1; shift
for f; do
  if [ -L "$r/$f" ] || [ -f "$r/$f" ]; then
    printf '%s\0' "$f" || exit 255
  fi
done
]=])
  if(_in_git)
    set(_pathspecs ${ARGN})
    foreach(_bookkeeping IN LISTS IMCE_CHECK_BOOKKEEPING)
      list(APPEND _pathspecs ":(exclude,top,literal)${_bookkeeping}")
    endforeach()
    # The pathspec magic needs Git's default pathspec semantics, and its
    # standard error must hold only problems: variables that change either
    # are cleared.
    foreach(_variable IN ITEMS GIT_LITERAL_PATHSPECS GIT_GLOB_PATHSPECS
                               GIT_NOGLOB_PATHSPECS GIT_ICASE_PATHSPECS
                               GIT_TRACE GIT_TRACE2 GIT_TRACE2_EVENT
                               GIT_TRACE2_PERF GIT_TRACE_PACKET
                               GIT_TRACE_PERFORMANCE GIT_TRACE_SETUP
                               GIT_TRACE_SHALLOW GIT_TRACE_CURL
                               GIT_TRACE_PACK_ACCESS GIT_TRACE_FSMONITOR
                               GIT_REDIRECT_STDERR)
      unset(ENV{${_variable}})
    endforeach()
    set(_what "git ls-files")
    set(_producer "${GIT_EXECUTABLE}" -C "${root}" ls-files -z --cached
                  --others --exclude-standard -- ${_pathspecs})
  else()
    # One find(1) traversal lists the files: build/, out/ and .git/ are
    # pruned as directories only (a regular file of that name is checked),
    # and the OS bookkeeping is pruned before any name is examined.
    find_program(_find NAMES find REQUIRED)
    # find(1) -path takes a glob: escape the root's glob characters so the
    # pruned paths are taken literally.
    string(REGEX REPLACE "([][*?\\\\])" "\\\\\\1" _root_glob "${root}")
    set(_prune -type d ( -path "${_root_glob}/build" -o -path "${_root_glob}/out"
               -o -path "${_root_glob}/.git" ))
    foreach(_bookkeeping IN LISTS IMCE_CHECK_BOOKKEEPING)
      string(REGEX REPLACE "/$" "" _bookkeeping "${_bookkeeping}")
      list(APPEND _prune -o -path "${_root_glob}/${_bookkeeping}")
    endforeach()
    set(_what "find")
    set(_producer "${_find}" "${root}" ( ${_prune} ) -prune
                  -o ( -type f -o -type l ) -printf "%P\\0")
  endif()
  execute_process(
    COMMAND ${_producer}
    COMMAND "${_xargs}" -0 "${_sh}" -c "${_keep}" imce-keep "${root}"
    COMMAND "${_tr}" "\\000\\n\\r" "\\n\\001\\002"
    RESULTS_VARIABLE _rcs
    OUTPUT_VARIABLE _listing
    ERROR_VARIABLE _error
  )
  if(NOT _rcs STREQUAL "0;0;0" OR NOT _error STREQUAL "")
    message(FATAL_ERROR "imce_list_files: ${_what} failed (exit statuses "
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

  # Outside Git: keep the names matching the globs.
  set(_patterns "")
  foreach(_glob IN LISTS ARGN)
    string(REPLACE "." "\\." _pattern "${_glob}")
    string(REPLACE "*" ".*" _pattern "${_pattern}")
    list(APPEND _patterns "^${_pattern}$")
  endforeach()

  set(_result "")
  foreach(_path IN LISTS _relative)
    if(_path STREQUAL "")
      continue()
    endif()
    # The shell kept only files and links present on disk; none is dropped
    # here (an unreadable file reaches the check and fails it there).
    set(_skip FALSE)
    set(_prefixes ${IMCE_CHECK_EXCLUDED})
    if(NOT _in_git)
      list(APPEND _prefixes ${IMCE_CHECK_UNTRACKED})
    endif()
    foreach(_prefix IN LISTS _prefixes)
      string(FIND "${_path}" "${_prefix}" _at)
      if(_at EQUAL 0)
        set(_skip TRUE)
      endif()
    endforeach()
    if(NOT _in_git AND _patterns AND NOT _skip)
      get_filename_component(_name "${_path}" NAME)
      set(_skip TRUE)
      foreach(_pattern IN LISTS _patterns)
        if(_name MATCHES "${_pattern}")
          set(_skip FALSE)
        endif()
      endforeach()
    endif()
    if(NOT _skip)
      list(APPEND _result "${root}/${_path}")
    endif()
  endforeach()
  list(REMOVE_DUPLICATES _result)
  list(SORT _result)
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()
