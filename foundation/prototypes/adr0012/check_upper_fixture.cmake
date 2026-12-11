# SPDX-License-Identifier: Apache-2.0
# Shows that check_upper.cmake refuses a fixture for the intended reason:
# the check must fail and list exactly the lines of DIR/bad.cc that end
# with "// refused" (each kind's violation, nothing else).
#
#   cmake -DDIR=<fixture directory> -DCHECK=<check_upper.cmake>
#         -P check_upper_fixture.cmake
execute_process(COMMAND "${CMAKE_COMMAND}" "-DDIR=${DIR}" -P "${CHECK}"
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
if(_rc EQUAL 0)
  message(FATAL_ERROR "check_upper_fixture: ${DIR} was accepted")
endif()
# A ";" in a line would split a CMake list: hold it as the ASCII unit
# separator on both sides.
string(ASCII 31 _semicolon)
string(REPLACE ";" "${_semicolon}" _out "${_out}")
string(REGEX MATCHALL "bad\\.cc: [^\n]*" _listed "${_out}")
list(TRANSFORM _listed REPLACE "^bad\\.cc: " "")
file(READ "${DIR}/bad.cc" _text)
string(REPLACE ";" "${_semicolon}" _text "${_text}")
string(REGEX MATCHALL "[^\n]*// refused\n" _marked "${_text}")
list(TRANSFORM _marked REPLACE "\n$" "")
if(NOT _marked)
  message(FATAL_ERROR "check_upper_fixture: ${DIR}/bad.cc marks no line")
endif()
if(NOT _listed STREQUAL _marked)
  message(FATAL_ERROR "check_upper_fixture: ${DIR}: refused lines\n"
                      "  ${_listed}\nbut marked\n  ${_marked}")
endif()
message(STATUS "check_upper_fixture: ${DIR} refused for its marked lines")
