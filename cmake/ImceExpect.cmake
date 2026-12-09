# SPDX-License-Identifier: Apache-2.0
# Runs COMMAND (arguments separated by "|") and checks its outcome.
#
#   cmake -DEXPECT=pass|fail [-DREGEX=<regex>] [-DREQUIRE=<a|b>]
#         -DCOMMAND=<a|b|c> -P ImceExpect.cmake
#
# REQUIRE names files that must exist, so a missing fixture is an error.
# EXPECT=fail passes only when the command fails and its output matches
# REGEX, so a fixture that fails for an unrelated reason does not count.

cmake_minimum_required(VERSION 3.25)

if(NOT EXPECT MATCHES "^(pass|fail)$" OR NOT COMMAND)
  message(FATAL_ERROR "ImceExpect: set EXPECT to pass or fail and COMMAND")
endif()
string(REPLACE "|" ";" _required "${REQUIRE}")
foreach(_file IN LISTS _required)
  if(NOT EXISTS "${_file}")
    message(FATAL_ERROR "ImceExpect: fixture ${_file} does not exist")
  endif()
endforeach()
string(REPLACE "|" ";" _command "${COMMAND}")
execute_process(
  COMMAND ${_command}
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _output
  ERROR_VARIABLE _output
)
message("${_output}")
if(EXPECT STREQUAL "pass" AND NOT _rc EQUAL 0)
  message(FATAL_ERROR "ImceExpect: expected success, got exit status ${_rc}")
endif()
if(EXPECT STREQUAL "fail" AND _rc EQUAL 0)
  message(FATAL_ERROR "ImceExpect: expected a failure, the command succeeded")
endif()
if(REGEX AND NOT _output MATCHES "${REGEX}")
  message(FATAL_ERROR "ImceExpect: the output does not match '${REGEX}'")
endif()
