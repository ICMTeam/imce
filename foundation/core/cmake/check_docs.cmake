# SPDX-License-Identifier: Apache-2.0
# Runs Doxygen on the headers below INPUT, with every warning an error and
# undocumented declarations reported (DOCUMENTATION_STANDARD 2.4), and checks
# the outcome against EXPECT:
#
#   pass  Doxygen succeeds and writes no warning
#   fail  Doxygen fails and reports an undocumented declaration
#
#   cmake -DDOXYGEN=<doxygen> -DINPUT=<directory> -DSTRIP=<repository>
#         -DWORK=<scratch directory> -DEXPECT=pass|fail -P check_docs.cmake
#
# The groups the headers name (@ingroup imce_foundation) are defined in a
# generated file, as docs/api/groups.dox will define them.
cmake_minimum_required(VERSION 3.25)
foreach(_var IN ITEMS DOXYGEN INPUT STRIP WORK EXPECT)
  if(NOT ${_var})
    message(FATAL_ERROR "check_docs: set ${_var}")
  endif()
endforeach()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/groups.dox" "/**
 * @defgroup imce_foundation foundation
 * @brief The foundation layer.
 */
")
file(WRITE "${WORK}/Doxyfile" "PROJECT_NAME = IMCE
OUTPUT_DIRECTORY = \"${WORK}/out\"
INPUT = \"${INPUT}\" \"${WORK}/groups.dox\"
FILE_PATTERNS = *.h *.dox
RECURSIVE = YES
EXTRACT_ALL = NO
EXTRACT_PRIVATE = NO
EXTRACT_STATIC = NO
HIDE_UNDOC_MEMBERS = NO
WARNINGS = YES
WARN_IF_UNDOCUMENTED = YES
WARN_IF_DOC_ERROR = YES
WARN_IF_INCOMPLETE_DOC = YES
WARN_NO_PARAMDOC = YES
WARN_AS_ERROR = FAIL_ON_WARNINGS
WARN_LOGFILE = \"${WORK}/warnings.log\"
FULL_PATH_NAMES = YES
STRIP_FROM_PATH = \"${STRIP}\"
ENABLE_PREPROCESSING = YES
PREDEFINED = NDEBUG
GENERATE_HTML = NO
GENERATE_LATEX = NO
GENERATE_XML = YES
QUIET = YES
")
execute_process(COMMAND "${DOXYGEN}" "${WORK}/Doxyfile"
  WORKING_DIRECTORY "${WORK}"
  RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
set(_log "")
if(EXISTS "${WORK}/warnings.log")
  file(READ "${WORK}/warnings.log" _log)
endif()
message("doxygen exit: ${_rc}\n${_out}${_log}")
if(EXPECT STREQUAL "pass")
  if(NOT _rc EQUAL 0 OR NOT _log STREQUAL "")
    message(FATAL_ERROR "check_docs: Doxygen reported warnings")
  endif()
  message("check_docs: no warning")
elseif(EXPECT STREQUAL "fail")
  if(_rc EQUAL 0 OR NOT _log MATCHES "is not documented")
    message(FATAL_ERROR "check_docs: Doxygen did not report the "
                        "undocumented declaration")
  endif()
  message("check_docs: the undocumented declaration is reported")
else()
  message(FATAL_ERROR "check_docs: EXPECT must be pass or fail")
endif()
