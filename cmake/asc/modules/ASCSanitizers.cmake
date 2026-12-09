include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/internal/ASCArgumentValidation.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/internal/ASCCompilerSupport.cmake")

function(asc_target_enable_sanitizers)
  set(options ADDRESS UNDEFINED THREAD LEAK)
  set(one_value_args TARGET)
  cmake_parse_arguments(PARSE_ARGV 0 ARG "${options}" "${one_value_args}" "")
  _asc_reject_unknown_arguments(asc_target_enable_sanitizers ARG)
  _asc_require_value(asc_target_enable_sanitizers TARGET "${ARG_TARGET}")
  _asc_reject_missing_keyword_values(asc_target_enable_sanitizers ARG)
  _asc_require_cxx_enabled(asc_target_enable_sanitizers)
  _asc_validate_target(
    asc_target_enable_sanitizers "${ARG_TARGET}" ALLOW_INTERFACE
  )

  set(_selected)
  foreach(_name IN ITEMS ADDRESS UNDEFINED THREAD LEAK)
    if(ARG_${_name})
      list(APPEND _selected "${_name}")
    endif()
  endforeach()
  if(NOT _selected)
    message(FATAL_ERROR
      "asc_target_enable_sanitizers: select at least one of ADDRESS, UNDEFINED, THREAD, or LEAK."
    )
  endif()
  if(ARG_THREAD AND (ARG_ADDRESS OR ARG_LEAK))
    message(FATAL_ERROR
      "asc_target_enable_sanitizers: THREAD cannot be combined with ADDRESS or LEAK."
    )
  endif()

  list(JOIN _selected "," _signature)
  get_target_property(
    _existing_signature "${ARG_TARGET}" ASC_CMAKE_SANITIZERS_SIGNATURE
  )
  if(_existing_signature)
    if(_existing_signature STREQUAL _signature)
      return()
    endif()
    message(FATAL_ERROR
      "asc_target_enable_sanitizers: TARGET '${ARG_TARGET}' already has a "
      "conflicting sanitizer configuration ('${_existing_signature}')."
    )
  endif()

  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$" OR
     CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    message(FATAL_ERROR
      "asc_target_enable_sanitizers: compiler '${CMAKE_CXX_COMPILER_ID}' "
      "with frontend '${CMAKE_CXX_COMPILER_FRONTEND_VARIANT}' is unsupported. "
      "Use GCC or a GNU-like Clang frontend."
    )
  endif()

  set(_sanitizer_names)
  if(ARG_ADDRESS)
    list(APPEND _sanitizer_names address)
  endif()
  if(ARG_UNDEFINED)
    list(APPEND _sanitizer_names undefined)
  endif()
  if(ARG_THREAD)
    list(APPEND _sanitizer_names thread)
  endif()
  if(ARG_LEAK)
    list(APPEND _sanitizer_names leak)
  endif()
  list(JOIN _sanitizer_names "," _sanitizer_list)
  set(_flag "-fsanitize=${_sanitizer_list}")

  include(CheckCXXCompilerFlag)
  include(CheckLinkerFlag)
  string(MAKE_C_IDENTIFIER "${_signature}" _probe_id)
  set(_compile_probe "ASC_CMAKE_SANITIZER_COMPILE_${_probe_id}")
  set(_link_probe "ASC_CMAKE_SANITIZER_LINK_${_probe_id}")
  list(APPEND CMAKE_REQUIRED_LINK_OPTIONS "${_flag}")
  check_cxx_compiler_flag("${_flag}" "${_compile_probe}")
  check_linker_flag(CXX "${_flag}" "${_link_probe}")
  if(NOT ${_compile_probe} OR NOT ${_link_probe})
    message(FATAL_ERROR
      "asc_target_enable_sanitizers: compiler/linker does not support '${_flag}' on this platform."
    )
  endif()

  _asc_target_option_scope("${ARG_TARGET}" _scope)
  target_compile_options(
    "${ARG_TARGET}" ${_scope} "$<$<COMPILE_LANGUAGE:CXX>:${_flag}>"
  )
  target_link_options(
    "${ARG_TARGET}" ${_scope} "$<$<LINK_LANGUAGE:CXX>:${_flag}>"
  )
  set_property(
    TARGET "${ARG_TARGET}"
    PROPERTY ASC_CMAKE_SANITIZERS_SIGNATURE "${_signature}"
  )
endfunction()
