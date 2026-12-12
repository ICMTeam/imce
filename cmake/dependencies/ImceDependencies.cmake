# SPDX-License-Identifier: Apache-2.0
# The third-party libraries of ADR 0003, fetched exactly as pinned in
# docs/dependencies.json (its "engine" list).
#
#   list(PREPEND CMAKE_MODULE_PATH "<repository>/cmake")
#   include(dependencies/ImceDependencies)
#   imce_dependency(GoogleTest)        # GTest::gtest, GTest::gtest_main
#   imce_dependency(nlohmann_json)     # nlohmann_json::nlohmann_json
#
# A library is built from the archive at its pinned URL, and only when the
# archive's SHA-256 equals the pin. The archive is kept in the dependency
# cache, so every later configure, in any build tree, reads it from there
# and needs no network:
#
#   IMCE_DEPENDENCY_CACHE    the cache directory; default: the environment
#                            variable of the same name, else
#                            <repository>/.imce/dependencies (Git-ignored)
#   IMCE_DEPENDENCY_OFFLINE  ON: never download; a library whose archive is
#                            not in the cache is an error
#
# To prepare an offline machine, configure once with network access, or copy
# the cache (one file per library, named <name>-<version>-<archive>). An
# archive in the cache whose SHA-256 differs from the pin is an error, never
# replaced silently. A local source override (FETCHCONTENT_SOURCE_DIR_<NAME>)
# and find_package() are refused or bypassed, because either would build a
# version other than the pinned one.

include_guard(GLOBAL)
include(FetchContent)

cmake_path(GET CMAKE_CURRENT_LIST_DIR PARENT_PATH _IMCE_DEPENDENCY_ROOT)
cmake_path(GET _IMCE_DEPENDENCY_ROOT PARENT_PATH _IMCE_DEPENDENCY_ROOT)
# The manifest; a test may point it at a copy.
if(NOT IMCE_DEPENDENCY_MANIFEST)
  set(IMCE_DEPENDENCY_MANIFEST
      "${_IMCE_DEPENDENCY_ROOT}/docs/dependencies.json")
endif()

if(DEFINED ENV{IMCE_DEPENDENCY_CACHE} AND
   NOT "$ENV{IMCE_DEPENDENCY_CACHE}" STREQUAL "")
  set(_imce_cache_default "$ENV{IMCE_DEPENDENCY_CACHE}")
else()
  set(_imce_cache_default "${_IMCE_DEPENDENCY_ROOT}/.imce/dependencies")
endif()
set(IMCE_DEPENDENCY_CACHE "${_imce_cache_default}" CACHE PATH
    "Directory of the pinned third-party archives (ADR 0003)")
option(IMCE_DEPENDENCY_OFFLINE
       "Never download third-party archives; use only the cache" OFF)

# _imce_dependency_entry(<name>)
#
# Sets _version, _licence, _url and _sha256 in the caller from the entry of
# docs/dependencies.json whose "name" is <name>. Fails when there is no such
# entry, when there are two, or when a field is missing or malformed.
macro(_imce_dependency_entry name)
  file(READ "${IMCE_DEPENDENCY_MANIFEST}" _manifest)
  string(JSON _count ERROR_VARIABLE _error LENGTH "${_manifest}" engine)
  if(_error)
    message(FATAL_ERROR "imce_dependency: ${IMCE_DEPENDENCY_MANIFEST} has no "
                        "\"engine\" list: ${_error}")
  endif()
  set(_found "")
  if(_count GREATER 0)
    math(EXPR _last "${_count} - 1")
    foreach(_i RANGE ${_last})
      string(JSON _entry_name GET "${_manifest}" engine ${_i} name)
      if(_entry_name STREQUAL "${name}")
        list(APPEND _found ${_i})
      endif()
    endforeach()
  endif()
  list(LENGTH _found _matches)
  if(NOT _matches EQUAL 1)
    message(FATAL_ERROR "imce_dependency: ${name} must be listed exactly once "
                        "in the \"engine\" list of ${IMCE_DEPENDENCY_MANIFEST} "
                        "(ADR 0003), found ${_matches} entries")
  endif()
  foreach(_field IN ITEMS version licence url sha256)
    string(JSON "_${_field}" ERROR_VARIABLE _error
           GET "${_manifest}" engine ${_found} ${_field})
    if(_error OR "${_${_field}}" STREQUAL "")
      message(FATAL_ERROR "imce_dependency: ${name} has no \"${_field}\" in "
                          "${IMCE_DEPENDENCY_MANIFEST}")
    endif()
  endforeach()
  if(NOT _sha256 MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "imce_dependency: the sha256 of ${name} is not "
                        "lower-case hexadecimal: ${_sha256}")
  endif()
  string(LENGTH "${_sha256}" _length)
  if(NOT _length EQUAL 64)
    message(FATAL_ERROR "imce_dependency: the sha256 of ${name} has "
                        "${_length} digits, not 64")
  endif()
  if(NOT _url MATCHES "^https://")
    message(FATAL_ERROR "imce_dependency: the url of ${name} is not https: "
                        "${_url}")
  endif()
endmacro()

# _imce_dependency_archive(<name> <out>)
#
# The path of <name>'s archive in the cache, verified against the pin;
# downloads it first when it is missing and the build is not offline.
function(_imce_dependency_archive name out)
  cmake_path(GET _url FILENAME _file)
  set(_archive "${IMCE_DEPENDENCY_CACHE}/${name}-${_version}-${_file}")
  if(EXISTS "${_archive}")
    file(SHA256 "${_archive}" _actual)
    if(NOT _actual STREQUAL _sha256)
      message(FATAL_ERROR
        "imce_dependency: ${_archive} has SHA-256 ${_actual}, but ${name} "
        "${_version} is pinned to ${_sha256} in ${IMCE_DEPENDENCY_MANIFEST}. "
        "Delete the file to fetch it again.")
    endif()
    message(STATUS "IMCE dependency ${name} ${_version}: cached archive, "
                   "SHA-256 ${_sha256}")
  elseif(IMCE_DEPENDENCY_OFFLINE)
    message(FATAL_ERROR
      "imce_dependency: ${name} ${_version} is not in the dependency cache "
      "${IMCE_DEPENDENCY_CACHE} and IMCE_DEPENDENCY_OFFLINE is ON. Copy "
      "${name}-${_version}-${_file} (SHA-256 ${_sha256}, from ${_url}) "
      "there.")
  else()
    message(STATUS "IMCE dependency ${name} ${_version}: downloading ${_url}")
    file(MAKE_DIRECTORY "${IMCE_DEPENDENCY_CACHE}")
    string(RANDOM LENGTH 8 _tag)
    set(_partial "${_archive}.${_tag}.part")
    file(DOWNLOAD "${_url}" "${_partial}" TLS_VERIFY ON STATUS _status)
    list(GET _status 0 _code)
    if(NOT _code EQUAL 0)
      file(REMOVE "${_partial}")
      list(GET _status 1 _reason)
      message(FATAL_ERROR "imce_dependency: downloading ${name} ${_version} "
                          "from ${_url} failed: ${_reason}")
    endif()
    file(SHA256 "${_partial}" _actual)
    if(NOT _actual STREQUAL _sha256)
      file(REMOVE "${_partial}")
      message(FATAL_ERROR
        "imce_dependency: the archive downloaded from ${_url} has SHA-256 "
        "${_actual}, but ${name} ${_version} is pinned to ${_sha256} in "
        "${IMCE_DEPENDENCY_MANIFEST}. Nothing was kept.")
    endif()
    file(RENAME "${_partial}" "${_archive}")
  endif()
  set("${out}" "${_archive}" PARENT_SCOPE)
endfunction()

# imce_dependency(<name>)
#
# Makes the pinned library <name> of docs/dependencies.json available to the
# build, once per build. Its targets are those of the library's own CMake
# project; the library is configured for use inside this build only (no
# install rules, no tests, no optional components).
function(imce_dependency name)
  if(NOT ARGC EQUAL 1)
    message(FATAL_ERROR "imce_dependency: takes one library name")
  endif()
  get_property(_done GLOBAL PROPERTY "IMCE_DEPENDENCY_${name}" SET)
  if(_done)
    return()
  endif()
  string(TOUPPER "${name}" _upper)
  if(FETCHCONTENT_SOURCE_DIR_${_upper})
    message(FATAL_ERROR "imce_dependency: FETCHCONTENT_SOURCE_DIR_${_upper} "
                        "would replace the pinned ${name}; unset it")
  endif()
  _imce_dependency_entry("${name}")
  _imce_dependency_archive("${name}" _archive)

  # Settings for the library's own project. They are variables of this
  # function, which the library's directory inherits, so they do not leak
  # into the caller.
  set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
  set(FETCHCONTENT_TRY_FIND_PACKAGE_MODE NEVER)
  if(name STREQUAL "GoogleTest")
    set(BUILD_GMOCK OFF)
    set(INSTALL_GTEST OFF)
  elseif(name STREQUAL "nlohmann_json")
    set(JSON_BuildTests OFF)
    set(JSON_Install OFF)
  endif()

  FetchContent_Declare("${name}" URL "${_archive}"
                       URL_HASH "SHA256=${_sha256}"
                       DOWNLOAD_EXTRACT_TIMESTAMP ON SYSTEM)
  FetchContent_MakeAvailable("${name}")
  set_property(GLOBAL PROPERTY "IMCE_DEPENDENCY_${name}" "${_version}")
endfunction()
