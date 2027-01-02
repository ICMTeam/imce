# SPDX-License-Identifier: Apache-2.0
# Check of CTX-DEPS A2: the dependency cache makes a build offline, and
# nothing but the pinned archive is ever built. Configures the probe project
# (probe/CMakeLists.txt) once per case and compares the outcome with the
# expected one:
#
#   offline        OFFLINE=ON, the filled cache, every proxy pointing at a
#                  closed port: passes, each library from the cache
#   cache_from_env as offline, the cache named only by the environment
#                  (in both, every library by name from the cache, no
#                  download)
#   empty_cache    OFFLINE=ON, an empty cache: refused, nothing downloaded
#   tampered       a cached archive with one byte appended: refused
#   source_override FETCHCONTENT_SOURCE_DIR_GOOGLETEST set: refused
#   wrong_pin      a manifest whose first SHA-256 is altered, an empty
#                  cache, online: the downloaded archive is refused and
#                  nothing is kept in the cache (needs the network)
#
# With a loopback source (loopback_source.py: CAINFO names its certificate
# authority, TRUNCATED its manifest whose first url serves the pinned
# archive without its last byte), wrong_pin downloads from it with CAINFO
# as CMAKE_TLS_CAINFO, and two more cases run, each online with an empty
# cache:
#
#   no_ca          the loopback manifest without CAINFO: the download is
#                  refused by TLS verification and nothing is kept
#   truncated      the truncated manifest with CAINFO: the downloaded
#                  archive is refused by its digest and nothing is kept
#
#   cmake -DMODULE_DIR=<repository>/cmake -DMANIFEST=<dependencies.json>
#         -DCACHE=<filled cache> -DWORK=<scratch directory>
#         -DGENERATOR=<generator> -DCXX=<C++ compiler>
#         [-DCAINFO=<authority> -DTRUNCATED=<manifest>]
#         -P check_cache.cmake

cmake_minimum_required(VERSION 3.25)

foreach(_var IN ITEMS MODULE_DIR MANIFEST CACHE WORK GENERATOR CXX)
  if(NOT ${_var})
    message(FATAL_ERROR "check_cache: set ${_var}")
  endif()
endforeach()
if((CAINFO AND NOT TRUNCATED) OR (TRUNCATED AND NOT CAINFO))
  message(FATAL_ERROR "check_cache: set both CAINFO and TRUNCATED, or neither")
endif()
set(_tls "")
if(CAINFO)
  set(_tls "-DCMAKE_TLS_CAINFO=${CAINFO}")
endif()
set(_probe "${CMAKE_CURRENT_LIST_DIR}/probe")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

file(READ "${MANIFEST}" _manifest)
string(JSON _count LENGTH "${_manifest}" engine)
math(EXPR _last "${_count} - 1")
set(_archives "")
set(_names "")
foreach(_i RANGE ${_last})
  string(JSON _name GET "${_manifest}" engine ${_i} name)
  string(JSON _version GET "${_manifest}" engine ${_i} version)
  string(JSON _url GET "${_manifest}" engine ${_i} url)
  cmake_path(GET _url FILENAME _file)
  list(APPEND _archives "${_name}-${_version}-${_file}")
  list(APPEND _names "${_name}")
  if(_i EQUAL 0)
    set(_first_name "${_name}")
    set(_first_version "${_version}")
    string(JSON _first_sha GET "${_manifest}" engine ${_i} sha256)
  endif()
endforeach()
foreach(_archive IN LISTS _archives)
  if(NOT EXISTS "${CACHE}/${_archive}")
    message(FATAL_ERROR "check_cache: ${CACHE}/${_archive} is missing; "
                        "configure the test project first")
  endif()
endforeach()

# Every proxy variable points at a closed port, so any download fails.
set(_no_network
  "http_proxy=http://127.0.0.1:9" "https_proxy=http://127.0.0.1:9"
  "HTTP_PROXY=http://127.0.0.1:9" "HTTPS_PROXY=http://127.0.0.1:9"
  "ALL_PROXY=http://127.0.0.1:9" "all_proxy=http://127.0.0.1:9"
  --unset=no_proxy --unset=NO_PROXY)

set(_failures 0)

# _case(<name> PASS|FAIL <regex> [ENV <assignment>...] [ARGS <arg>...])
#
# Configures the probe in <WORK>/<name> and checks that it passes or fails
# as expected and that its output matches <regex>. The environment variable
# IMCE_DEPENDENCY_CACHE is unset unless ENV sets it.
function(_case name expect regex)
  cmake_parse_arguments(PARSE_ARGV 3 ARG "" "" "ENV;ARGS")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env --unset=IMCE_DEPENDENCY_CACHE
            ${ARG_ENV}
            "${CMAKE_COMMAND}" -S "${_probe}" -B "${WORK}/${name}"
            -G "${GENERATOR}" "-DCMAKE_CXX_COMPILER=${CXX}"
            "-DIMCE_MODULE_DIR=${MODULE_DIR}" ${ARG_ARGS}
    OUTPUT_VARIABLE _out ERROR_VARIABLE _out RESULT_VARIABLE _rc)
  string(REGEX REPLACE "\n+" "\n  " _shown "${_out}")
  # CMake wraps long messages; compare with white space runs as one space.
  string(REGEX REPLACE "[ \t\r\n]+" " " _out "${_out}")
  if(expect STREQUAL "PASS" AND NOT _rc EQUAL 0)
    message("FAIL ${name}: configure failed (${_rc}):\n  ${_shown}")
  elseif(expect STREQUAL "FAIL" AND _rc EQUAL 0)
    message("FAIL ${name}: configure passed but must be refused:\n  ${_shown}")
  elseif(NOT _out MATCHES "${regex}")
    message("FAIL ${name}: output does not match ${regex}:\n  ${_shown}")
  else()
    message("PASS ${name}: ${expect} as expected, output matches ${regex}")
    set(_case_out "${_out}" PARENT_SCOPE)
    return()
  endif()
  set(_case_out "" PARENT_SCOPE)
  math(EXPR _failures "${_failures} + 1")
  set(_failures "${_failures}" PARENT_SCOPE)
endfunction()

set(_offline "-DIMCE_DEPENDENCY_OFFLINE=ON" "-DIMCE_DEPENDENCY_MANIFEST=${MANIFEST}")

# _all_cached(<name>): the last case took every library of the manifest from
# the cache, each by name, and downloaded nothing.
function(_all_cached name)
  if(NOT _case_out)
    return()
  endif()
  set(_missing "")
  foreach(_archive_name IN LISTS _names)
    if(NOT _case_out MATCHES "IMCE dependency ${_archive_name} [^:]*: cached archive")
      list(APPEND _missing "${_archive_name}")
    endif()
  endforeach()
  if(_missing OR _case_out MATCHES "downloading")
    message("FAIL ${name}: not every library from the cache (missing: "
            "${_missing}) or a download was attempted")
    math(EXPR _failures "${_failures} + 1")
    set(_failures "${_failures}" PARENT_SCOPE)
  endif()
endfunction()

_case(offline PASS "cached archive" ENV ${_no_network}
      ARGS ${_offline} "-DIMCE_DEPENDENCY_CACHE=${CACHE}")
_all_cached(offline)

_case(cache_from_env PASS "cached archive"
      ENV ${_no_network} "IMCE_DEPENDENCY_CACHE=${CACHE}" ARGS ${_offline})
_all_cached(cache_from_env)

file(MAKE_DIRECTORY "${WORK}/empty")
_case(empty_cache FAIL
      "${_first_name} ${_first_version} is not in the dependency cache"
      ENV ${_no_network} ARGS ${_offline} "-DIMCE_DEPENDENCY_CACHE=${WORK}/empty")
file(GLOB _left "${WORK}/empty/*")
if(_left)
  message("FAIL empty_cache: files appeared in the cache: ${_left}")
  math(EXPR _failures "${_failures} + 1")
endif()

file(MAKE_DIRECTORY "${WORK}/tampered")
foreach(_archive IN LISTS _archives)
  file(COPY_FILE "${CACHE}/${_archive}" "${WORK}/tampered/${_archive}")
endforeach()
list(GET _archives 0 _first_archive)
file(APPEND "${WORK}/tampered/${_first_archive}" "x")
_case(tampered FAIL "but ${_first_name} ${_first_version} is pinned to"
      ENV ${_no_network}
      ARGS ${_offline} "-DIMCE_DEPENDENCY_CACHE=${WORK}/tampered")

_case(source_override FAIL "FETCHCONTENT_SOURCE_DIR_GOOGLETEST would replace"
      ENV ${_no_network}
      ARGS ${_offline} "-DIMCE_DEPENDENCY_CACHE=${CACHE}"
      "-DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=${WORK}")

# A pin the published archive does not have: flip the last hex digit.
string(REGEX MATCH ".$" _digit "${_first_sha}")
if(_digit STREQUAL "0")
  set(_other "1")
else()
  set(_other "0")
endif()
string(REGEX REPLACE ".$" "${_other}" _wrong_sha "${_first_sha}")
string(REPLACE "${_first_sha}" "${_wrong_sha}" _wrong "${_manifest}")
file(WRITE "${WORK}/wrong-pin.json" "${_wrong}")
file(MAKE_DIRECTORY "${WORK}/wrong-cache")
_case(wrong_pin FAIL
      "has SHA-256 [0-9a-f]+, but ${_first_name} ${_first_version} is pinned to ${_wrong_sha}"
      ARGS "-DIMCE_DEPENDENCY_MANIFEST=${WORK}/wrong-pin.json"
      "-DIMCE_DEPENDENCY_CACHE=${WORK}/wrong-cache" ${_tls})
file(GLOB _left "${WORK}/wrong-cache/*")
if(_left)
  message("FAIL wrong_pin: files kept in the cache: ${_left}")
  math(EXPR _failures "${_failures} + 1")
endif()

if(CAINFO)
  file(MAKE_DIRECTORY "${WORK}/no-ca-cache")
  _case(no_ca FAIL
        "downloading ${_first_name} ${_first_version} from https://127[.]0[.]0[.]1:[0-9]+/[^ ]+ failed: \"?SSL peer certificate"
        ARGS "-DIMCE_DEPENDENCY_MANIFEST=${MANIFEST}"
        "-DIMCE_DEPENDENCY_CACHE=${WORK}/no-ca-cache")
  file(GLOB _left "${WORK}/no-ca-cache/*")
  if(_left)
    message("FAIL no_ca: files kept in the cache: ${_left}")
    math(EXPR _failures "${_failures} + 1")
  endif()

  file(MAKE_DIRECTORY "${WORK}/truncated-cache")
  _case(truncated FAIL
        "downloaded from https://127[.]0[.]0[.]1:[0-9]+/truncated/[^ ]+ has SHA-256 [0-9a-f]+, but ${_first_name} ${_first_version} is pinned to ${_first_sha}"
        ARGS "-DIMCE_DEPENDENCY_MANIFEST=${TRUNCATED}"
        "-DIMCE_DEPENDENCY_CACHE=${WORK}/truncated-cache" ${_tls})
  file(GLOB _left "${WORK}/truncated-cache/*")
  if(_left)
    message("FAIL truncated: files kept in the cache: ${_left}")
    math(EXPR _failures "${_failures} + 1")
  endif()
else()
  message("NOT RUN no_ca, truncated: no loopback source (CAINFO, TRUNCATED)")
endif()

if(_failures GREATER 0)
  message(FATAL_ERROR "check_cache: ${_failures} case(s) failed")
endif()
message("check_cache: all cases behave as expected")
