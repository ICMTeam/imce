include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/internal/ASCArgumentValidation.cmake")

function(asc_register_test)
  set(one_value_args NAME TARGET TIMEOUT WORKING_DIRECTORY)
  set(multi_value_args ARGUMENTS LABELS ENVIRONMENT)
  cmake_parse_arguments(
    PARSE_ARGV 0 ARG "" "${one_value_args}" "${multi_value_args}"
  )
  _asc_reject_unknown_arguments(asc_register_test ARG)
  _asc_require_value(asc_register_test NAME "${ARG_NAME}")
  _asc_require_value(asc_register_test TARGET "${ARG_TARGET}")
  _asc_reject_missing_keyword_values(asc_register_test ARG)
  _asc_validate_target(
    asc_register_test "${ARG_TARGET}" REQUIRE_EXECUTABLE
  )

  if(NOT DEFINED BUILD_TESTING OR NOT BUILD_TESTING)
    message(FATAL_ERROR
      "asc_register_test: include(CTest) and enable BUILD_TESTING before "
      "registering tests."
    )
  endif()

  get_property(_tests DIRECTORY PROPERTY TESTS)
  if("${ARG_NAME}" IN_LIST _tests)
    message(FATAL_ERROR
      "asc_register_test: a test named '${ARG_NAME}' is already registered in this directory."
    )
  endif()

  if(NOT "${ARG_TIMEOUT}" STREQUAL "")
    _asc_validate_positive_integer(
      asc_register_test TIMEOUT "${ARG_TIMEOUT}"
    )
  endif()
  foreach(_entry IN LISTS ARG_ENVIRONMENT)
    if(NOT "${_entry}" MATCHES "^[^=]+=.*$")
      message(FATAL_ERROR
        "asc_register_test: ENVIRONMENT entry '${_entry}' must have key=value form."
      )
    endif()
  endforeach()

  add_test(
    NAME "${ARG_NAME}"
    COMMAND "$<TARGET_FILE:${ARG_TARGET}>" ${ARG_ARGUMENTS}
  )
  if(ARG_LABELS)
    set_property(TEST "${ARG_NAME}" PROPERTY LABELS "${ARG_LABELS}")
  endif()
  if(NOT "${ARG_TIMEOUT}" STREQUAL "")
    set_property(TEST "${ARG_NAME}" PROPERTY TIMEOUT "${ARG_TIMEOUT}")
  endif()
  if(NOT "${ARG_WORKING_DIRECTORY}" STREQUAL "")
    set_property(
      TEST "${ARG_NAME}"
      PROPERTY WORKING_DIRECTORY "${ARG_WORKING_DIRECTORY}"
    )
  endif()
  if(ARG_ENVIRONMENT)
    set_property(
      TEST "${ARG_NAME}" PROPERTY ENVIRONMENT "${ARG_ENVIRONMENT}"
    )
  endif()
endfunction()
