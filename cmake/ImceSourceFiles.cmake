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
function(imce_list_files root out)
  set(_relative "")
  find_package(Git QUIET)
  set(_in_git FALSE)
  if(GIT_EXECUTABLE)
    execute_process(
      COMMAND "${GIT_EXECUTABLE}" -C "${root}" rev-parse --show-toplevel
      RESULT_VARIABLE _rc
      OUTPUT_VARIABLE _toplevel
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET
    )
    if(_rc EQUAL 0 AND _toplevel)
      file(REAL_PATH "${_toplevel}" _top_real)
      file(REAL_PATH "${root}" _root_real)
      if(_top_real STREQUAL _root_real)
        set(_in_git TRUE)
      endif()
    endif()
  endif()

  if(_in_git)
    set(_pathspecs ${ARGN})
    foreach(_bookkeeping IN LISTS IMCE_CHECK_BOOKKEEPING)
      list(APPEND _pathspecs ":(exclude,top,literal)${_bookkeeping}")
    endforeach()
    # Names in the index whose file is gone from the work tree are left out
    # before any name is examined: only files on disk are checked (a result
    # binds the work tree, not the index). sh(1) and grep(1) filter the
    # listing line by line, before it becomes a CMake list.
    # The pathspec magic above needs Git's default pathspec semantics, which
    # the environment can change (GIT_LITERAL_PATHSPECS and the like).
    find_program(_sh NAMES sh REQUIRED)
    execute_process(
      COMMAND "${_sh}" -c [=[
unset GIT_LITERAL_PATHSPECS GIT_GLOB_PATHSPECS GIT_NOGLOB_PATHSPECS \
      GIT_ICASE_PATHSPECS
g=$1; r=$2; shift 2
d=$("$g" -c core.quotePath=false -C "$r" ls-files --deleted) || exit 2
l=$("$g" -c core.quotePath=false -C "$r" ls-files --cached --others \
      --exclude-standard -- "$@") || exit 2
printf '%s\n' "$l" | grep -vxF -f /dev/fd/3 3<<EOF
$d
EOF
[ $? -le 1 ]
]=] imce-list "${GIT_EXECUTABLE}" "${root}" ${_pathspecs}
      RESULT_VARIABLE _rc
      OUTPUT_VARIABLE _listing
      ERROR_VARIABLE _error
    )
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "imce_list_files: git ls-files failed: ${_error}")
    endif()
  else()
    # A CMake list cannot hold a name with ";" (it is split, possibly into
    # names that exist), so such names are found with find(1) first.
    find_program(_find NAMES find REQUIRED)
    # Resolve the physical root once (a symbolic link, a trailing "/", a
    # ".." after a link, resolved as the file system does, not lexically),
    # so find(1) descends into it, the pruned paths match what it prints and
    # the files listed are the ones read.
    find_program(_sh NAMES sh REQUIRED)
    execute_process(
      COMMAND "${_sh}" -c [=[cd -P -- "$1" && pwd -P]=] imce-root "${root}"
      RESULT_VARIABLE _rc
      OUTPUT_VARIABLE _root_real
      ERROR_VARIABLE _error
      OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(NOT _rc EQUAL 0 OR NOT IS_DIRECTORY "${_root_real}")
      message(FATAL_ERROR "imce_list_files: cannot resolve ${root}: ${_error}")
    endif()
    set(root "${_root_real}")
    # find(1) -path takes a glob: escape the root's glob characters so the
    # pruned paths are taken literally.
    string(REGEX REPLACE "([][*?\\\\])" "\\\\\\1" _root_glob "${_root_real}")
    # build/, out/ and .git/ are pruned as directories only: a regular file
    # of that name is still checked.
    set(_prune -type d ( -path "${_root_glob}/build" -o -path "${_root_glob}/out"
               -o -path "${_root_glob}/.git" ))
    foreach(_bookkeeping IN LISTS IMCE_CHECK_BOOKKEEPING)
      string(REGEX REPLACE "/$" "" _bookkeeping "${_bookkeeping}")
      list(APPEND _prune -o -path "${_root_glob}/${_bookkeeping}")
    endforeach()
    execute_process(
      COMMAND "${_find}" "${_root_real}"
              ( ${_prune} ) -prune
              -o ( -name "*;*" -o -name "*[[]*" -o -name "*[]]*"
                   -o -name "*\\\\*" -o -name "*\"*" -o -name "*\t*"
                   -o -name "*\r*" -o -name "*\n*" ) -print
      RESULT_VARIABLE _rc
      OUTPUT_VARIABLE _unsafe
      ERROR_VARIABLE _error
    )
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "imce_list_files: find failed: ${_error}")
    endif()
    if(_unsafe)
      message(FATAL_ERROR "imce_list_files: unsupported file names under "
                          "${root}:\n${_unsafe}")
    endif()
    # The listing comes from the same pruned traversal, so the bookkeeping
    # never enters a CMake list (where an unmatched bracket in its names
    # could join neighbouring names).
    execute_process(
      COMMAND "${_find}" "${_root_real}"
              ( ${_prune} ) -prune
              -o ( -type f -o -type l ) -printf "%P\\n"
      RESULT_VARIABLE _rc
      OUTPUT_VARIABLE _listing
      ERROR_VARIABLE _error
    )
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "imce_list_files: find failed: ${_error}")
    endif()
  endif()

  string(FIND "${_listing}" "[" _open)
  string(FIND "${_listing}" "]" _close)
  string(FIND "${_listing}" ";" _semicolon)
  if(NOT _open EQUAL -1 OR NOT _close EQUAL -1 OR NOT _semicolon EQUAL -1)
    message(FATAL_ERROR "imce_list_files: a file name under ${root} "
                        "contains [, ] or ;, which the checks cannot list")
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
    if(_path MATCHES "[\\\\\"\t\r\n]")
      message(FATAL_ERROR "imce_list_files: unsupported file name "
                          "'${_path}' under ${root}")
    endif()
    if(NOT EXISTS "${root}/${_path}")
      continue()  # tracked, but deleted in the work tree
    endif()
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
