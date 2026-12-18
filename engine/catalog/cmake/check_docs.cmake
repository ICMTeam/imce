# SPDX-License-Identifier: Apache-2.0
# Runs Doxygen on the headers below INPUT, with every warning an error and
# undocumented declarations reported (DOCUMENTATION_STANDARD 2.4), and fails
# on any warning or on a machine path in the XML; the same check as
# foundation/core/cmake/check_docs.cmake with EXPECT=pass, from which it is
# adapted, for headers of the engine layer: their group
# (@ingroup imce_engine) is defined in the generated groups.dox, as
# engine/include/imce/engine/layer.h, which defines it, is not in INPUT.
#
#   cmake -DDOXYGEN=<doxygen> -DINPUT=<directory> -DSTRIP=<repository>
#         -DBUILD=<build tree> -DWORK=<scratch directory> -P check_docs.cmake
cmake_minimum_required(VERSION 3.25)
foreach(_var IN ITEMS DOXYGEN INPUT STRIP BUILD WORK)
  if(NOT ${_var})
    message(FATAL_ERROR "check_docs: set ${_var}")
  endif()
endforeach()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/groups.dox" "/**
 * @defgroup imce_engine engine
 * @brief The engine layer.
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
