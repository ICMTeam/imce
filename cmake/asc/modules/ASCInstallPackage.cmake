include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/internal/ASCArgumentValidation.cmake")

function(_asc_collect_build_interface_targets output_variable)
  set(_pending_targets ${ARGN})
  set(_export_targets)

  while(_pending_targets)
    list(POP_FRONT _pending_targets _target)
    if(_target IN_LIST _export_targets)
      continue()
    endif()
    list(APPEND _export_targets "${_target}")

    foreach(_property IN ITEMS LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
      get_target_property(_link_libraries "${_target}" "${_property}")
      if(NOT _link_libraries OR
         _link_libraries STREQUAL "_link_libraries-NOTFOUND")
        continue()
      endif()

      string(
        REGEX MATCHALL
        "\\$<BUILD_INTERFACE:[^>]+>"
        _build_interface_expressions
        "${_link_libraries}"
      )
      foreach(_expression IN LISTS _build_interface_expressions)
        string(
          REGEX REPLACE
          "^\\$<BUILD_INTERFACE:([^>]*)>$"
          "\\1"
          _build_interface_items
          "${_expression}"
        )
        foreach(_candidate IN LISTS _build_interface_items)
          if(NOT TARGET "${_candidate}")
            continue()
          endif()
          get_target_property(_aliased_target "${_candidate}" ALIASED_TARGET)
          if(_aliased_target AND
             NOT _aliased_target STREQUAL "_aliased_target-NOTFOUND")
            set(_candidate "${_aliased_target}")
          endif()
          get_target_property(_imported "${_candidate}" IMPORTED)
          if(NOT _imported AND
             NOT _candidate IN_LIST _export_targets AND
             NOT _candidate IN_LIST _pending_targets)
            list(APPEND _pending_targets "${_candidate}")
          endif()
        endforeach()
      endforeach()
    endforeach()
  endwhile()

  set("${output_variable}" "${_export_targets}" PARENT_SCOPE)
endfunction()

function(asc_install_package)
  set(one_value_args
    PACKAGE
    EXPORT
    NAMESPACE
    VERSION
    CONFIG_TEMPLATE
    COMPATIBILITY
    INCLUDE_DESTINATION
    RUNTIME_DESTINATION
    LIBRARY_DESTINATION
    ARCHIVE_DESTINATION
    CONFIG_DESTINATION
  )
  set(multi_value_args TARGETS)
  cmake_parse_arguments(
    PARSE_ARGV 0 ARG "" "${one_value_args}" "${multi_value_args}"
  )
  _asc_reject_unknown_arguments(asc_install_package ARG)

  foreach(_required IN ITEMS PACKAGE EXPORT NAMESPACE VERSION CONFIG_TEMPLATE)
    _asc_require_value(
      asc_install_package "${_required}" "${ARG_${_required}}"
    )
  endforeach()
  _asc_require_list(asc_install_package TARGETS ${ARG_TARGETS})
  _asc_reject_missing_keyword_values(asc_install_package ARG)
  _asc_validate_identifier(asc_install_package PACKAGE "${ARG_PACKAGE}")
  _asc_validate_identifier(asc_install_package EXPORT "${ARG_EXPORT}")
  set(_registration_property
    "ASC_CMAKE_PACKAGE_${ARG_PACKAGE}_REGISTERED"
  )
  get_property(
    _already_registered DIRECTORY PROPERTY "${_registration_property}"
  )
  if(_already_registered)
    message(FATAL_ERROR
      "asc_install_package: PACKAGE '${ARG_PACKAGE}' is already generated in "
      "binary directory '${CMAKE_CURRENT_BINARY_DIR}'; call once per package "
      "and directory."
    )
  endif()
  set_property(DIRECTORY PROPERTY "${_registration_property}" TRUE)
  _asc_validate_namespace(asc_install_package "${ARG_NAMESPACE}")
  if(NOT "${ARG_VERSION}" MATCHES
     "^[0-9]+\\.[0-9]+(\\.[0-9]+)?(\\.[0-9]+)?$")
    message(FATAL_ERROR
      "asc_install_package: VERSION must be a numeric CMake version such as "
      "1.2 or 1.2.3, got '${ARG_VERSION}'."
    )
  endif()
  if(NOT EXISTS "${ARG_CONFIG_TEMPLATE}" OR
     IS_DIRECTORY "${ARG_CONFIG_TEMPLATE}")
    message(FATAL_ERROR
      "asc_install_package: CONFIG_TEMPLATE '${ARG_CONFIG_TEMPLATE}' must name an existing file."
    )
  endif()

  include(GNUInstallDirs)
  include(CMakePackageConfigHelpers)
  if("${ARG_COMPATIBILITY}" STREQUAL "")
    string(REGEX MATCH "^[0-9]+" _version_major "${ARG_VERSION}")
    if(_version_major VERSION_EQUAL 0)
      set(ARG_COMPATIBILITY SameMinorVersion)
    else()
      set(ARG_COMPATIBILITY SameMajorVersion)
    endif()
  endif()
  set(_compatibilities
    AnyNewerVersion SameMajorVersion SameMinorVersion ExactVersion
  )
  if(NOT ARG_COMPATIBILITY IN_LIST _compatibilities)
    message(FATAL_ERROR
      "asc_install_package: COMPATIBILITY must be one of ${_compatibilities}; "
      "got '${ARG_COMPATIBILITY}'."
    )
  endif()

  if("${ARG_INCLUDE_DESTINATION}" STREQUAL "")
    set(ARG_INCLUDE_DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
  endif()
  if("${ARG_RUNTIME_DESTINATION}" STREQUAL "")
    set(ARG_RUNTIME_DESTINATION "${CMAKE_INSTALL_BINDIR}")
  endif()
  if("${ARG_LIBRARY_DESTINATION}" STREQUAL "")
    set(ARG_LIBRARY_DESTINATION "${CMAKE_INSTALL_LIBDIR}")
  endif()
  if("${ARG_ARCHIVE_DESTINATION}" STREQUAL "")
    set(ARG_ARCHIVE_DESTINATION "${CMAKE_INSTALL_LIBDIR}")
  endif()
  if("${ARG_CONFIG_DESTINATION}" STREQUAL "")
    set(ARG_CONFIG_DESTINATION
      "${CMAKE_INSTALL_LIBDIR}/cmake/${ARG_PACKAGE}"
    )
  endif()
  foreach(_destination IN ITEMS
      INCLUDE RUNTIME LIBRARY ARCHIVE CONFIG)
    _asc_validate_relative_path(
      asc_install_package
      "${_destination}_DESTINATION"
      "${ARG_${_destination}_DESTINATION}"
    )
  endforeach()

  foreach(_target IN LISTS ARG_TARGETS)
    _asc_validate_target(asc_install_package "${_target}" ALLOW_INTERFACE)
    get_target_property(_type "${_target}" TYPE)
    set(_supported_target_types
      EXECUTABLE
      STATIC_LIBRARY
      SHARED_LIBRARY
      MODULE_LIBRARY
      INTERFACE_LIBRARY
    )
    if(NOT _type IN_LIST _supported_target_types)
      message(FATAL_ERROR
        "asc_install_package: TARGETS entry '${_target}' has unsupported type "
        "'${_type}'; choose an executable, static, shared, module, or interface "
        "library target."
      )
    endif()
    get_target_property(_framework "${_target}" FRAMEWORK)
    if(_framework)
      message(FATAL_ERROR
        "asc_install_package: framework TARGETS entry '${_target}' is outside "
        "the supported v0.1 package contract."
      )
    endif()
    get_target_property(_bundle "${_target}" MACOSX_BUNDLE)
    if(_bundle)
      message(FATAL_ERROR
        "asc_install_package: bundle TARGETS entry '${_target}' is outside the "
        "supported v0.1 package contract."
      )
    endif()

    set(_file_set_args)
    get_target_property(_header_sets "${_target}" INTERFACE_HEADER_SETS)
    if(_type STREQUAL "INTERFACE_LIBRARY" AND
       (NOT _header_sets OR _header_sets STREQUAL "_header_sets-NOTFOUND"))
      message(FATAL_ERROR
        "asc_install_package: interface TARGETS entry '${_target}' must provide "
        "at least one public HEADERS file set."
      )
    endif()
    if(_header_sets AND NOT _header_sets STREQUAL "_header_sets-NOTFOUND")
      foreach(_header_set IN LISTS _header_sets)
        list(APPEND _file_set_args
          FILE_SET "${_header_set}"
          DESTINATION "${ARG_INCLUDE_DESTINATION}"
        )
      endforeach()
    endif()
    install(
      TARGETS "${_target}"
      EXPORT "${ARG_EXPORT}"
      RUNTIME DESTINATION "${ARG_RUNTIME_DESTINATION}"
      LIBRARY DESTINATION "${ARG_LIBRARY_DESTINATION}"
      ARCHIVE DESTINATION "${ARG_ARCHIVE_DESTINATION}"
      INCLUDES DESTINATION "${ARG_INCLUDE_DESTINATION}"
      ${_file_set_args}
    )
  endforeach()

  set(_build_output_directory
    "${CMAKE_CURRENT_BINARY_DIR}/asc-cmake/${ARG_PACKAGE}"
  )
  set(_install_output_directory
    "${CMAKE_CURRENT_BINARY_DIR}/asc-cmake/install/${ARG_PACKAGE}"
  )
  file(MAKE_DIRECTORY
    "${_build_output_directory}"
    "${_install_output_directory}"
  )
  set(_build_config_file
    "${_build_output_directory}/${ARG_PACKAGE}Config.cmake"
  )
  set(_build_version_file
    "${_build_output_directory}/${ARG_PACKAGE}ConfigVersion.cmake"
  )
  set(_build_targets_file
    "${_build_output_directory}/${ARG_PACKAGE}Targets.cmake"
  )
  set(_install_config_file
    "${_install_output_directory}/${ARG_PACKAGE}Config.cmake"
  )
  set(_install_version_file
    "${_install_output_directory}/${ARG_PACKAGE}ConfigVersion.cmake"
  )
  configure_package_config_file(
    "${ARG_CONFIG_TEMPLATE}"
    "${_build_config_file}"
    INSTALL_DESTINATION "${_build_output_directory}"
  )
  write_basic_package_version_file(
    "${_build_version_file}"
    VERSION "${ARG_VERSION}"
    COMPATIBILITY "${ARG_COMPATIBILITY}"
  )
  _asc_collect_build_interface_targets(
    _build_export_targets
    ${ARG_TARGETS}
  )
  export(
    TARGETS ${_build_export_targets}
    FILE "${_build_targets_file}"
    NAMESPACE "${ARG_NAMESPACE}"
  )
  configure_package_config_file(
    "${ARG_CONFIG_TEMPLATE}"
    "${_install_config_file}"
    INSTALL_DESTINATION "${ARG_CONFIG_DESTINATION}"
  )
  write_basic_package_version_file(
    "${_install_version_file}"
    VERSION "${ARG_VERSION}"
    COMPATIBILITY "${ARG_COMPATIBILITY}"
  )
  install(
    EXPORT "${ARG_EXPORT}"
    FILE "${ARG_PACKAGE}Targets.cmake"
    NAMESPACE "${ARG_NAMESPACE}"
    DESTINATION "${ARG_CONFIG_DESTINATION}"
  )
  install(
    FILES "${_install_config_file}" "${_install_version_file}"
    DESTINATION "${ARG_CONFIG_DESTINATION}"
  )
endfunction()
