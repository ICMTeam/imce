# SPDX-License-Identifier: Apache-2.0
# The number of parallel clang-tidy processes of imce.build.tidy (P10).
# Several worktrees on one machine each start one clang-tidy per logical
# core by default, which can exhaust its memory; the environment variable
# IMCE_TIDY_JOBS sets one limit for every build tree configured on the
# machine.
#
# imce_tidy_jobs_default(<out>): $ENV{IMCE_TIDY_JOBS} when it is set, else
# the logical cores. A set value must be a decimal integer from 1 to 9999
# without sign, leading zero or blank; anything else (the empty string
# included) stops CMake with a message naming the variable. Usable in
# script mode (ImceCheckTidy.cmake) and in a project.
#
# imce_tidy_jobs(): defines the cache variable IMCE_TIDY_JOBS with that
# default and checks the cached value the same way. A cache entry already
# set (an existing build tree, or -DIMCE_TIDY_JOBS=<n>) is kept: the
# environment variable only gives the default of a new entry, so change it
# in an existing tree with -DIMCE_TIDY_JOBS=<n> or configure with --fresh.

include_guard(GLOBAL)

# Stops with a message unless value is a decimal integer from 1 to 9999.
function(imce_tidy_jobs_check what value)
  if(NOT value MATCHES "^[1-9][0-9]?[0-9]?[0-9]?$")
    message(FATAL_ERROR "${what} is '${value}'; it must be a whole number "
                        "of parallel clang-tidy processes from 1 to 9999")
  endif()
endfunction()

function(imce_tidy_jobs_default out)
  if(DEFINED ENV{IMCE_TIDY_JOBS})
    set(_jobs "$ENV{IMCE_TIDY_JOBS}")
    imce_tidy_jobs_check("The environment variable IMCE_TIDY_JOBS" "${_jobs}")
  else()
    cmake_host_system_information(RESULT _jobs QUERY NUMBER_OF_LOGICAL_CORES)
  endif()
  set(${out} "${_jobs}" PARENT_SCOPE)
endfunction()

macro(imce_tidy_jobs)
  imce_tidy_jobs_default(_imce_tidy_jobs_default)
  set(IMCE_TIDY_JOBS "${_imce_tidy_jobs_default}" CACHE STRING
      "Parallel clang-tidy processes of imce.build.tidy (default: \$ENV{IMCE_TIDY_JOBS}, else the logical cores)")
  imce_tidy_jobs_check("IMCE_TIDY_JOBS" "${IMCE_TIDY_JOBS}")
endmacro()
