include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/internal/ASCArgumentValidation.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/internal/ASCCompilerSupport.cmake")

function(asc_target_enable_warnings)
  set(options AS_ERRORS)
  set(one_value_args TARGET)
  cmake_parse_arguments(PARSE_ARGV 0 ARG "${options}" "${one_value_args}" "")
  _asc_reject_unknown_arguments(asc_target_enable_warnings ARG)
  _asc_require_value(asc_target_enable_warnings TARGET "${ARG_TARGET}")
  _asc_reject_missing_keyword_values(asc_target_enable_warnings ARG)
  _asc_require_cxx_enabled(asc_target_enable_warnings)
  _asc_validate_target(
    asc_target_enable_warnings "${ARG_TARGET}" ALLOW_INTERFACE
  )

  if(ARG_AS_ERRORS)
    set(_signature errors)
  else()
    set(_signature warnings)
  endif()
  get_target_property(
    _existing_signature "${ARG_TARGET}" ASC_CMAKE_WARNINGS_SIGNATURE
  )
  if(_existing_signature)
    if(_existing_signature STREQUAL _signature)
      return()
    endif()
    message(FATAL_ERROR
      "asc_target_enable_warnings: TARGET '${ARG_TARGET}' already has a "
      "conflicting warning configuration ('${_existing_signature}')."
    )
  endif()

  _asc_get_cxx_frontend(_frontend)
  _asc_target_option_scope("${ARG_TARGET}" _scope)
  if(_frontend STREQUAL "MSVC")
    set(_options "$<$<COMPILE_LANGUAGE:CXX>:/W4>")
    if(ARG_AS_ERRORS)
      list(APPEND _options "$<$<COMPILE_LANGUAGE:CXX>:/WX>")
    endif()
  elseif(_frontend STREQUAL "GNU_LIKE")
    set(_options
      "$<$<COMPILE_LANGUAGE:CXX>:-Wall>"
      "$<$<COMPILE_LANGUAGE:CXX>:-Wextra>"
      "$<$<COMPILE_LANGUAGE:CXX>:-Wpedantic>"
    )
    if(ARG_AS_ERRORS)
      list(APPEND _options "$<$<COMPILE_LANGUAGE:CXX>:-Werror>")
    endif()
  else()
    message(WARNING
      "asc_target_enable_warnings: compiler '${CMAKE_CXX_COMPILER_ID}' is not "
      "supported; no warning flags were added to '${ARG_TARGET}'."
    )
  endif()

  if(_options)
    target_compile_options("${ARG_TARGET}" ${_scope} ${_options})
  endif()
  set_property(
    TARGET "${ARG_TARGET}"
    PROPERTY ASC_CMAKE_WARNINGS_SIGNATURE "${_signature}"
  )
endfunction()
