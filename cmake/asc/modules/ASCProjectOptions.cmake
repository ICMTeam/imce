include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/internal/ASCArgumentValidation.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ASCCompilerWarnings.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/ASCSanitizers.cmake")

function(asc_add_project_options)
  set(options WARNINGS WARNINGS_AS_ERRORS)
  set(one_value_args TARGET)
  set(multi_value_args SANITIZERS)
  cmake_parse_arguments(
    PARSE_ARGV 0 ARG "${options}" "${one_value_args}" "${multi_value_args}"
  )
  _asc_reject_unknown_arguments(asc_add_project_options ARG)
  _asc_require_value(asc_add_project_options TARGET "${ARG_TARGET}")
  _asc_reject_missing_keyword_values(asc_add_project_options ARG)
  if(TARGET "${ARG_TARGET}")
    message(FATAL_ERROR
      "asc_add_project_options: TARGET '${ARG_TARGET}' already exists; choose "
      "a new project-local target name."
    )
  endif()
  if(ARG_WARNINGS_AS_ERRORS AND NOT ARG_WARNINGS)
    message(FATAL_ERROR
      "asc_add_project_options: WARNINGS_AS_ERRORS requires WARNINGS."
    )
  endif()

  set(_supported_sanitizers ADDRESS UNDEFINED THREAD LEAK)
  foreach(_sanitizer IN LISTS ARG_SANITIZERS)
    if(NOT _sanitizer IN_LIST _supported_sanitizers)
      message(FATAL_ERROR
        "asc_add_project_options: unsupported SANITIZERS value '${_sanitizer}'; "
        "choose ADDRESS, UNDEFINED, THREAD, or LEAK."
      )
    endif()
  endforeach()
  list(REMOVE_DUPLICATES ARG_SANITIZERS)

  add_library("${ARG_TARGET}" INTERFACE)
  if(ARG_WARNINGS)
    set(_warning_args TARGET "${ARG_TARGET}")
    if(ARG_WARNINGS_AS_ERRORS)
      list(APPEND _warning_args AS_ERRORS)
    endif()
    asc_target_enable_warnings(${_warning_args})
  endif()
  if(ARG_SANITIZERS)
    asc_target_enable_sanitizers(
      TARGET "${ARG_TARGET}" ${ARG_SANITIZERS}
    )
  endif()
endfunction()
