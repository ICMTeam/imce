# SPDX-License-Identifier: Apache-2.0
# Configures and builds a fixture project with the given compiler, and runs
# its tests when RUN_TESTS is set. Fails on the first failing step.
#
#   cmake -DSOURCE=<dir> -DBINARY=<dir> -DCXX=<compiler> -DGENERATOR=<name>
#         -DIMCE_CMAKE_DIR=<dir of ImceBuild.cmake> [-DMAKE=<program>]
#         [-DOPTIONS=<-Dx=y>] [-DRUN_TESTS=ON] [-DLATE_MODULE=<dir>]
#         [-DLATE_HEADER=<dir>] [-DNO_BUILD=ON] [-DTEST_REGEX=<regex>]
#         [-DWARNINGS_AS_ERRORS=ON|OFF] [-DBUILD_TYPE=<type>]
#         [-DCXX_FLAGS=<flags>] [-DCXX_FLAGS_CONFIG=<flags>]
#         [-DLINKED_BINARY=ON] -P ImceBuildFixture.cmake
#
# LINKED_BINARY builds in <BINARY>/link, a symbolic link to <BINARY>/real:
# a build root reached through a symbolic link.
#
# WARNINGS_AS_ERRORS, BUILD_TYPE, CXX_FLAGS and CXX_FLAGS_CONFIG, when
# given, set IMCE_WARNINGS_AS_ERRORS, CMAKE_BUILD_TYPE, CMAKE_CXX_FLAGS and
# CMAKE_CXX_FLAGS_<BUILD_TYPE> of the fixture: the calling build passes its
# own, so the fixture compiles with the active preset's warning policy.
#
# NO_BUILD skips the builds (for a fixture whose build would fail for a
# reason other than the one under test); TEST_REGEX selects the tests.
#
# With LATE_MODULE the fixture is copied to <BINARY>/src and built once.
# Then, each followed by a build without configuring: LATE_HEADER (if set)
# is copied into <BINARY>/src/foundation/group/nested and the generated
# umbrella and compile commands must show it; LATE_MODULE is copied to
# <BINARY>/src/kernels/late. The tests run last.

cmake_minimum_required(VERSION 3.25)

foreach(_required SOURCE BINARY CXX GENERATOR IMCE_CMAKE_DIR)
  if(NOT ${_required})
    message(FATAL_ERROR "ImceBuildFixture: ${_required} is not set")
  endif()
endforeach()

file(REMOVE_RECURSE "${BINARY}")
set(_source "${SOURCE}")
set(_binary "${BINARY}")
if(LINKED_BINARY)
  file(MAKE_DIRECTORY "${BINARY}/real")
  file(CREATE_LINK "real" "${BINARY}/link" SYMBOLIC)
  set(_binary "${BINARY}/link")
endif()
if(LATE_MODULE)
  file(COPY "${SOURCE}/" DESTINATION "${BINARY}/src")
  set(_source "${BINARY}/src")
  set(_binary "${BINARY}/build")
endif()
set(_configure "${CMAKE_COMMAND}" -S "${_source}" -B "${_binary}"
               -G "${GENERATOR}" "-DCMAKE_CXX_COMPILER=${CXX}"
               -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
               "-DIMCE_CMAKE_DIR=${IMCE_CMAKE_DIR}")
if(MAKE)
  list(APPEND _configure "-DCMAKE_MAKE_PROGRAM=${MAKE}")
endif()
if(DEFINED WARNINGS_AS_ERRORS)
  list(APPEND _configure "-DIMCE_WARNINGS_AS_ERRORS=${WARNINGS_AS_ERRORS}")
endif()
if(DEFINED BUILD_TYPE)
  list(APPEND _configure "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}")
  if(DEFINED CXX_FLAGS_CONFIG AND NOT BUILD_TYPE STREQUAL "")
    string(TOUPPER "${BUILD_TYPE}" _config)
    list(APPEND _configure "-DCMAKE_CXX_FLAGS_${_config}=${CXX_FLAGS_CONFIG}")
  endif()
endif()
if(DEFINED CXX_FLAGS)
  list(APPEND _configure "-DCMAKE_CXX_FLAGS=${CXX_FLAGS}")
endif()
if(OPTIONS)
  list(APPEND _configure ${OPTIONS})
endif()

set(_steps configure)
if(NOT NO_BUILD)
  list(APPEND _steps build)
endif()
if(LATE_MODULE)
  if(LATE_HEADER)
    list(APPEND _steps header build verify)
  endif()
  list(APPEND _steps module build)
endif()
if(RUN_TESTS)
  list(APPEND _steps test)
endif()
foreach(_step IN LISTS _steps)
  if(_step STREQUAL "configure")
    set(_command ${_configure})
  elseif(_step STREQUAL "header")
    file(COPY "${LATE_HEADER}/"
         DESTINATION "${_source}/foundation/group/nested")
    message("ImceBuildFixture: added a header to foundation/group/nested")
    continue()
  elseif(_step STREQUAL "verify")
    file(READ "${_binary}/imce_umbrella/foundation/imce/foundation.h" _umbrella)
    file(READ "${_binary}/compile_commands.json" _commands)
    if(NOT _umbrella MATCHES "#include \"imce/foundation/nested\\.h\""
       OR NOT _commands MATCHES "foundation/group/nested/include")
      message(FATAL_ERROR "ImceBuildFixture: the build did not pick up the "
                          "header added to foundation/group/nested")
    endif()
    message("ImceBuildFixture: umbrella includes imce/foundation/nested.h")
    continue()
  elseif(_step STREQUAL "module")
    file(COPY "${LATE_MODULE}/" DESTINATION "${_source}/kernels/late")
    message("ImceBuildFixture: added kernels/late")
    continue()
  elseif(_step STREQUAL "build")
    set(_command "${CMAKE_COMMAND}" --build "${_binary}")
  else()
    set(_command "${CMAKE_CTEST_COMMAND}" --test-dir "${_binary}"
                 --output-on-failure --no-tests=error -V)
    if(TEST_REGEX)
      list(APPEND _command -R "${TEST_REGEX}")
    endif()
  endif()
  execute_process(
    COMMAND ${_command}
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _output
    ERROR_VARIABLE _output
  )
  message("${_output}")
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "ImceBuildFixture: ${_step} failed (${_rc})")
  endif()
endforeach()
