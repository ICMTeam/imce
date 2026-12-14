# SPDX-License-Identifier: Apache-2.0
# Builds the locales of imce.foundation.io.json's locale test into DIR with
# localedef: each of NAMES (locale sources separated by commas, such as
# de_DE,ps_AF) as <name>.UTF-8. Run as the fixture imce.foundation.io.locales:
#
#   cmake -DLOCALEDEF=<localedef> -DDIR=<dir> -DNAMES=de_DE,ps_AF
#         -P make_locales.cmake
#
# localedef may exit non-zero for warnings in a locale source, so success is
# judged by the locale it leaves behind.
foreach(_var IN ITEMS LOCALEDEF DIR NAMES)
  if(NOT DEFINED ${_var})
    message(FATAL_ERROR "make_locales.cmake: ${_var} is not set")
  endif()
endforeach()
file(MAKE_DIRECTORY "${DIR}")
string(REPLACE "," ";" _names "${NAMES}")
foreach(_name IN LISTS _names)
  set(_locale "${DIR}/${_name}.UTF-8")
  file(REMOVE_RECURSE "${_locale}")
  execute_process(
    COMMAND "${LOCALEDEF}" -i "${_name}" -f UTF-8 "${_locale}"
    RESULT_VARIABLE _result OUTPUT_VARIABLE _output ERROR_VARIABLE _output)
  if(NOT EXISTS "${_locale}/LC_NUMERIC")
    message(FATAL_ERROR "localedef did not build ${_name}.UTF-8 "
                        "(exit ${_result}): ${_output}")
  endif()
  message(STATUS "built ${_locale}")
endforeach()
