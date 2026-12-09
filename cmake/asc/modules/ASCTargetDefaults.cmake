include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/internal/ASCArgumentValidation.cmake")

function(asc_target_enable_cxx20)
  set(options PUBLIC)
  set(one_value_args TARGET)
  cmake_parse_arguments(PARSE_ARGV 0 ARG "${options}" "${one_value_args}" "")
  _asc_reject_unknown_arguments(asc_target_enable_cxx20 ARG)
  _asc_require_value(asc_target_enable_cxx20 TARGET "${ARG_TARGET}")
  _asc_reject_missing_keyword_values(asc_target_enable_cxx20 ARG)
  _asc_require_cxx_enabled(asc_target_enable_cxx20)
  _asc_validate_target(asc_target_enable_cxx20 "${ARG_TARGET}")

  get_target_property(_type "${ARG_TARGET}" TYPE)
  if(_type STREQUAL "OBJECT_LIBRARY")
    message(FATAL_ERROR
      "asc_target_enable_cxx20: TARGET '${ARG_TARGET}' is an object library, "
      "which this operation does not support."
    )
  endif()

  if(ARG_PUBLIC)
    set(_signature PUBLIC)
  else()
    set(_signature PRIVATE)
  endif()
  get_target_property(
    _existing_signature "${ARG_TARGET}" ASC_CMAKE_CXX20_SIGNATURE
  )
  if(_existing_signature)
    if(_existing_signature STREQUAL _signature)
      return()
    endif()
    message(FATAL_ERROR
      "asc_target_enable_cxx20: TARGET '${ARG_TARGET}' already has a "
      "conflicting C++20 configuration ('${_existing_signature}')."
    )
  endif()

  target_compile_features("${ARG_TARGET}" ${_signature} cxx_std_20)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    target_compile_options(
      "${ARG_TARGET}"
      ${_signature}
      "$<$<COMPILE_LANGUAGE:CXX>:/permissive->"
    )
  endif()
  set_target_properties(
    "${ARG_TARGET}"
    PROPERTIES
      CXX_STANDARD 20
      CXX_STANDARD_REQUIRED ON
      CXX_EXTENSIONS OFF
      ASC_CMAKE_CXX20_SIGNATURE "${_signature}"
  )
endfunction()
