# SPDX-License-Identifier: Apache-2.0
# foundation.io config (CTX-F-CONFIG): configuration schemas with defaults,
# bounds, deprecated and sensitive keys; configuration text (a subset of
# JSON) and command lines validated before they are applied, with the
# origin of every value; redacted rendering and help from the schema. The
# module extends foundation.io in its own directory and is found by the
# layer (cmake/ImceBuild.cmake); sources, headers and tests/*_test.cc are
# added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003)
#   locales               imce.foundation.io.config.text requires
#                         foundation.io's locale fixture (when it is
#                         registered): numbers read the same in every locale
#   imce.foundation.io.config.no_exceptions
#                         the public headers compile with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.foundation.io.config.docs
#                         Doxygen reports no warning for the public headers,
#                         with foundation.core's check (registered when
#                         Doxygen is found, as there)
#
# No third-party library is used.
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.foundation\\.io\\.config\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
  endif()
endforeach()

# The text test reads numbers in the de_DE and ps_AF locales built by
# foundation.io's fixture imce.foundation.io.locales (registered there
# under the same condition, into its build directory).
find_program(IMCE_LOCALEDEF NAMES localedef)
set(_locale_sources /usr/share/i18n/locales)
if(IMCE_LOCALEDEF AND EXISTS "${_locale_sources}/de_DE" AND
   EXISTS "${_locale_sources}/ps_AF")
  set_tests_properties(imce.foundation.io.config.text PROPERTIES
    FIXTURES_REQUIRED imce_foundation_io_locales
    ENVIRONMENT
      "LOCPATH=${CMAKE_CURRENT_BINARY_DIR}/../locales;IMCE_IO_TEST_LOCALES=de_DE.UTF-8,ps_AF.UTF-8")
endif()

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_foundation_io_config_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_foundation_io_config_no_exceptions PRIVATE
  IMCE::foundation)
asc_target_enable_cxx20(TARGET imce_foundation_io_config_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_foundation_io_config_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_foundation_io_config_no_exceptions)
endif()
target_compile_options(imce_foundation_io_config_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_foundation_io_config_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.foundation.io.config.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_foundation_io_config_no_exceptions)
set_tests_properties(imce.foundation.io.config.no_exceptions PROPERTIES
  LABELS foundation)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.foundation.io.config.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs" -DEXPECT=pass
            -P "${PROJECT_SOURCE_DIR}/foundation/core/cmake/check_docs.cmake")
  set_tests_properties(imce.foundation.io.config.docs PROPERTIES
    LABELS "foundation;docs")
endif()
