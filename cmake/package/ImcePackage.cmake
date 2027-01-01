# SPDX-License-Identifier: Apache-2.0
# Installation and export of IMCE (CTX-F-PACKAGE).
#
# Route. The root CMakeLists.txt includes this file (M1 layer-end change),
# so every configure of IMCE has the install and export rules:
#
#   cmake --preset gcc-release
#   cmake --build --preset gcc-release
#   cmake --install build/gcc-release --prefix <prefix>
#
# Naming the file as the project include of IMCE
# (-DCMAKE_PROJECT_IMCE_INCLUDE=<source>/cmake/package/ImcePackage.cmake,
# the route before that change) still works and changes nothing: the file
# is included once (include_guard). The file only defers its work:
# cmake_language(DEFER) (CMake 3.19) runs imce_package_install() at the end
# of the IMCE root directory, after every layer target has been created.
# The repository requires CMake 3.25.
#
# What is installed (install component IMCE), below the prefix:
#   lib/libimce_<layer>.a               the layer archives
#   include/imce/...                    every header of the layers' include
#                                       directories and the umbrella headers
#                                       imce/<layer>.h
#   lib/cmake/IMCE/IMCEConfig.cmake     package configuration
#   lib/cmake/IMCE/IMCEConfigVersion.cmake  SameMinorVersion compatibility
#   lib/cmake/IMCE/IMCETargets*.cmake   imported targets IMCE::<layer>
# (lib is CMAKE_INSTALL_LIBDIR and include CMAKE_INSTALL_INCLUDEDIR.)
#
# Components of find_package(IMCE COMPONENTS ...): the layers foundation,
# kernels, solvers and engine (always present), and the optional providers
# cuda, cublas, cusolver, cusparse, cufft, openmp, lapack and hdf5, present
# when the build had IMCE_RUNTIME_CUDA, IMCE_WITH_CUBLAS, IMCE_WITH_CUSOLVER,
# IMCE_WITH_CUSPARSE, IMCE_WITH_CUFFT, IMCE_WITH_OPENMP, IMCE_WITH_LAPACK or
# IMCE_WITH_HDF5 on. A build with IMCE_WITH_FFTW on configures, with a status line, but
# has no install rules: its archive would carry the absolute paths of the
# FFTW libraries, and cmake --install of it fails with that reason.
include_guard(GLOBAL)

if(NOT PROJECT_NAME STREQUAL "IMCE")
  message(FATAL_ERROR "ImcePackage.cmake is the project include of IMCE "
                      "(CMAKE_PROJECT_IMCE_INCLUDE), not of ${PROJECT_NAME}")
endif()

set(_IMCE_PACKAGE_DIR "${CMAKE_CURRENT_LIST_DIR}")

# The optional providers: component name, the option that builds it.
set(_IMCE_PACKAGE_PROVIDERS
  cuda IMCE_RUNTIME_CUDA
  cublas IMCE_WITH_CUBLAS
  cusolver IMCE_WITH_CUSOLVER
  cusparse IMCE_WITH_CUSPARSE
  cufft IMCE_WITH_CUFFT
  openmp IMCE_WITH_OPENMP
  lapack IMCE_WITH_LAPACK
  hdf5 IMCE_WITH_HDF5)

# Adds the install and export rules; called once, deferred to the end of the
# IMCE root directory.
function(imce_package_install)
  include(GNUInstallDirs)
  include(CMakePackageConfigHelpers)
  if(IMCE_WITH_FFTW)
    # The layer archive of foundation links the FFTW libraries found at
    # configuration, so its exported targets would name them by absolute
    # path: such a build gets no install or export rules of IMCE, says so,
    # and an install of it fails with the reason.
    set(_why "a build with IMCE_WITH_FFTW=ON cannot be installed (the archive "
             "would name the FFTW libraries by absolute path)")
    string(JOIN "" _why ${_why})
    message(STATUS "ImcePackage: no install rules: ${_why}")
    install(CODE "message(FATAL_ERROR \"ImcePackage: ${_why}\")" COMPONENT IMCE)
    return()
  endif()
  set(_layers "")
  set(_targets "")
  foreach(_layer IN LISTS IMCE_LAYER_ORDER)
    if(NOT TARGET "imce_${_layer}")
      message(FATAL_ERROR "ImcePackage: the layer target imce_${_layer} does "
                          "not exist")
    endif()
    list(APPEND _layers "${_layer}")
    list(APPEND _targets "imce_${_layer}")
    set_target_properties("imce_${_layer}" PROPERTIES EXPORT_NAME "${_layer}")
    target_include_directories("imce_${_layer}" PUBLIC
      "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
    # Every include directory of the layer (module include directories and
    # the umbrella directory) is installed below include.
    get_target_property(_dirs "imce_${_layer}" INTERFACE_INCLUDE_DIRECTORIES)
    foreach(_entry IN LISTS _dirs)
      if(_entry MATCHES "^\\$<BUILD_INTERFACE:(.+)>$")
        set(_dir "${CMAKE_MATCH_1}")
        if(IS_DIRECTORY "${_dir}" OR _dir MATCHES "/imce_umbrella/")
          install(DIRECTORY "${_dir}/"
            DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
            COMPONENT IMCE
            FILES_MATCHING PATTERN "*.h")
        endif()
      endif()
    endforeach()
  endforeach()

  # Targets the layers link that are built here and not imported (such as a
  # header-only dependency fetched with FetchContent) join the export set;
  # they are needed only as link names of the static archives.
  set(_extra "")
  foreach(_target IN LISTS _targets)
    get_target_property(_links "${_target}" LINK_LIBRARIES)
    foreach(_link IN LISTS _links)
      if(NOT _link OR _link MATCHES "^\\$<" OR NOT TARGET "${_link}")
        continue()
      endif()
      get_target_property(_aliased "${_link}" ALIASED_TARGET)
      if(_aliased)
        set(_link "${_aliased}")
      endif()
      get_target_property(_imported "${_link}" IMPORTED)
      if(NOT _imported AND NOT _link IN_LIST _targets
         AND NOT _link IN_LIST _extra)
        get_target_property(_type "${_link}" TYPE)
        if(NOT _type STREQUAL "INTERFACE_LIBRARY")
          message(FATAL_ERROR "ImcePackage: ${_target} links ${_link}, a "
                              "${_type} built here; only interface "
                              "libraries can join the export")
        endif()
        list(APPEND _extra "${_link}")
      endif()
    endforeach()
  endforeach()

  install(TARGETS ${_targets} ${_extra}
    EXPORT IMCETargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT IMCE)
  set(_config_dir "${CMAKE_INSTALL_LIBDIR}/cmake/IMCE")
  install(EXPORT IMCETargets
    NAMESPACE IMCE::
    DESTINATION "${_config_dir}"
    COMPONENT IMCE)

  # The providers this build has, and the packages their imported targets
  # come from.
  set(IMCE_PACKAGE_LAYERS "${_layers}")
  set(IMCE_PACKAGE_PROVIDERS "")
  set(_providers "${_IMCE_PACKAGE_PROVIDERS}")
  while(_providers)
    list(POP_FRONT _providers _name _option)
    if(${_option})
      list(APPEND IMCE_PACKAGE_PROVIDERS "${_name}")
    endif()
  endwhile()
  set(_out "${CMAKE_CURRENT_BINARY_DIR}/imce_package")
  configure_package_config_file(
    "${_IMCE_PACKAGE_DIR}/IMCEConfig.cmake.in"
    "${_out}/IMCEConfig.cmake"
    INSTALL_DESTINATION "${_config_dir}")
  write_basic_package_version_file("${_out}/IMCEConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}"
    COMPATIBILITY SameMinorVersion)
  install(FILES "${_out}/IMCEConfig.cmake" "${_out}/IMCEConfigVersion.cmake"
    DESTINATION "${_config_dir}"
    COMPONENT IMCE)
endfunction()

cmake_language(DEFER CALL imce_package_install)
