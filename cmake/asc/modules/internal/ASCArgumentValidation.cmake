include_guard(GLOBAL)

function(_asc_reject_unknown_arguments function_name prefix)
  set(_unknown_arguments "${${prefix}_UNPARSED_ARGUMENTS}")
  if(NOT "${_unknown_arguments}" STREQUAL "")
    list(JOIN _unknown_arguments ", " _unknown)
    message(FATAL_ERROR
      "${function_name}: unknown argument(s): ${_unknown}. Check the function signature."
    )
  endif()
endfunction()

function(_asc_reject_missing_keyword_values function_name prefix)
  set(_missing_keywords "${${prefix}_KEYWORDS_MISSING_VALUES}")
  if(NOT "${_missing_keywords}" STREQUAL "")
    list(JOIN _missing_keywords ", " _missing)
    message(FATAL_ERROR
      "${function_name}: keyword argument(s) require values: ${_missing}."
    )
  endif()
endfunction()

function(_asc_require_value function_name argument_name argument_value)
  if("${argument_value}" STREQUAL "")
    message(FATAL_ERROR
      "${function_name}: ${argument_name} requires a non-empty value."
    )
  endif()
endfunction()

function(_asc_require_cxx_enabled function_name)
  if(NOT CMAKE_CXX_COMPILER_LOADED)
    message(FATAL_ERROR
      "${function_name}: the CXX language is not enabled; declare CXX in "
      "project(LANGUAGES ...) or call enable_language(CXX) first."
    )
  endif()
endfunction()

function(_asc_require_list function_name argument_name)
  if(NOT ARGN)
    message(FATAL_ERROR
      "${function_name}: ${argument_name} requires at least one value."
    )
  endif()
endfunction()

function(_asc_validate_target function_name target_name)
  set(options ALLOW_INTERFACE REQUIRE_EXECUTABLE)
  cmake_parse_arguments(PARSE_ARGV 2 ARG "${options}" "" "")
  _asc_reject_unknown_arguments("${function_name}" ARG)

  _asc_require_value("${function_name}" TARGET "${target_name}")
  if(NOT TARGET "${target_name}")
    message(FATAL_ERROR
      "${function_name}: TARGET '${target_name}' does not exist; create it "
      "before calling ${function_name}."
    )
  endif()

  get_target_property(_alias "${target_name}" ALIASED_TARGET)
  if(_alias)
    message(FATAL_ERROR
      "${function_name}: TARGET '${target_name}' is an alias; pass the real target '${_alias}'."
    )
  endif()

  get_target_property(_imported "${target_name}" IMPORTED)
  if(_imported)
    message(FATAL_ERROR
      "${function_name}: TARGET '${target_name}' is imported and cannot be modified."
    )
  endif()

  get_target_property(_type "${target_name}" TYPE)
  if(ARG_REQUIRE_EXECUTABLE AND NOT _type STREQUAL "EXECUTABLE")
    message(FATAL_ERROR
      "${function_name}: TARGET '${target_name}' must be an executable, not ${_type}."
    )
  endif()
  if(_type STREQUAL "INTERFACE_LIBRARY" AND NOT ARG_ALLOW_INTERFACE)
    message(FATAL_ERROR
      "${function_name}: TARGET '${target_name}' is an interface library, "
      "which this operation does not support."
    )
  endif()
  if(_type STREQUAL "UTILITY")
    message(FATAL_ERROR
      "${function_name}: TARGET '${target_name}' is a utility target and "
      "cannot receive build options."
    )
  endif()
endfunction()

function(_asc_validate_relative_path function_name argument_name path_value)
  _asc_require_value("${function_name}" "${argument_name}" "${path_value}")
  if(IS_ABSOLUTE "${path_value}")
    message(FATAL_ERROR
      "${function_name}: ${argument_name} must be a relative install path, got '${path_value}'."
    )
  endif()
  set(_normalized_path "${path_value}")
  cmake_path(NORMAL_PATH _normalized_path)
  if(_normalized_path STREQUAL ".." OR
     _normalized_path MATCHES "^\\.\\./")
    message(FATAL_ERROR
      "${function_name}: ${argument_name} must not escape the install prefix "
      "through '..', got '${path_value}'."
    )
  endif()
endfunction()

function(_asc_validate_identifier function_name argument_name value)
  _asc_require_value("${function_name}" "${argument_name}" "${value}")
  if(NOT "${value}" MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
    message(FATAL_ERROR
      "${function_name}: ${argument_name} must be a CMake identifier matching "
      "[A-Za-z_][A-Za-z0-9_]*, got '${value}'."
    )
  endif()
endfunction()

function(_asc_validate_namespace function_name namespace_value)
  _asc_require_value("${function_name}" NAMESPACE "${namespace_value}")
  if(NOT "${namespace_value}" MATCHES
     "^([A-Za-z_][A-Za-z0-9_]*::)+$")
    message(FATAL_ERROR
      "${function_name}: NAMESPACE must be a valid namespace ending in '::', "
      "got '${namespace_value}'."
    )
  endif()
endfunction()

function(_asc_validate_positive_integer function_name argument_name value)
  if(NOT "${value}" MATCHES "^[1-9][0-9]*$")
    message(FATAL_ERROR
      "${function_name}: ${argument_name} must be a positive integer, got '${value}'."
    )
  endif()
endfunction()
