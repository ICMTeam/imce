# SPDX-License-Identifier: Apache-2.0
# Runs Doxygen on the headers below INPUT, with every warning an error and
# undocumented declarations reported (DOCUMENTATION_STANDARD 2.4), and checks
# the outcome against EXPECT:
#
#   pass  Doxygen succeeds and writes no warning
#   fail  Doxygen fails and reports an undocumented declaration and an
#         undocumented enumerator
#
#   cmake -DDOXYGEN=<doxygen> -DINPUT=<directory> -DSTRIP=<repository>
#         -DBUILD=<build tree>
#         -DWORK=<scratch directory> -DEXPECT=pass|fail -P check_docs.cmake
#
# Doxygen needs one output format; it writes XML into WORK, a scratch
# directory of the build tree. The configuration names every path relative
# to WORK, and with EXPECT=pass the check fails if the XML (the Doxyfile.xml
# it writes included) contains the checkout, the build tree or the home
# directory (DOCUMENTATION_STANDARD 2.4: no machine path in the output). The group the
# headers name (@ingroup imce_foundation) is defined in a generated file:
# docs/api/groups.dox, which DOCUMENTATION_STANDARD 2.2 names for the
# definitions, does not exist yet and is not an output of this node.
cmake_minimum_required(VERSION 3.25)
foreach(_var IN ITEMS DOXYGEN INPUT STRIP BUILD WORK EXPECT)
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
file(RELATIVE_PATH _input "${WORK}" "${INPUT}")
file(RELATIVE_PATH _strip "${WORK}" "${STRIP}")
file(WRITE "${WORK}/Doxyfile" "PROJECT_NAME = IMCE
INPUT = \"${_input}\" groups.dox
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
WARN_IF_UNDOC_ENUM_VAL = YES
WARN_NO_PARAMDOC = YES
WARN_AS_ERROR = FAIL_ON_WARNINGS
WARN_LOGFILE = warnings.log
FULL_PATH_NAMES = YES
STRIP_FROM_PATH = \"${_strip}\"
ENABLE_PREPROCESSING = YES
PREDEFINED = NDEBUG
GENERATE_HTML = NO
GENERATE_LATEX = NO
GENERATE_XML = YES
OUTPUT_DIRECTORY = out
XML_PROGRAMLISTING = NO
GENERATE_MAN = NO
GENERATE_RTF = NO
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
  file(GLOB_RECURSE _xml "${WORK}/out/*")
  if(NOT _xml)
    message(FATAL_ERROR "check_docs: Doxygen wrote no XML")
  endif()
  foreach(_file IN LISTS _xml)
    file(READ "${_file}" _text)
    foreach(_path IN ITEMS "${STRIP}" "${BUILD}" "${WORK}" "$ENV{HOME}")
      if(NOT _path STREQUAL "")
        string(FIND "${_text}" "${_path}" _at)
        if(NOT _at EQUAL -1)
          message(FATAL_ERROR "check_docs: ${_file} contains ${_path}")
        endif()
      endif()
    endforeach()
  endforeach()
  message("check_docs: no warning and no machine path in the XML")
elseif(EXPECT STREQUAL "fail")
  if(_rc EQUAL 0 OR NOT _log MATCHES "Undocumented\\(\\)[^\n]*is not documented"
     OR NOT _log MATCHES "kUndocumented[^\n]*(is not documented|is missing)")
    message(FATAL_ERROR "check_docs: Doxygen did not report the "
                        "undocumented function and enumerator")
  endif()
  message("check_docs: the undocumented function and enumerator are reported")
else()
  message(FATAL_ERROR "check_docs: EXPECT must be pass or fail")
endif()
