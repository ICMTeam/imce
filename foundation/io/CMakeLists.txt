# SPDX-License-Identifier: Apache-2.0
# foundation.io (CTX-F-IO): byte streams and files, little-endian scalars,
# SHA-256 and file provenance, and JSON values with canonical writing. The
# sources and tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   nlohmann_json         the pinned reader (docs/dependencies.json), linked
#                         privately into the layer library; no public header
#                         includes it
#   GoogleTest            linked into every test of the module (ADR 0003)
#   imce.foundation.io.locales
#                         a fixture of imce.foundation.io.json: builds the
#                         de_DE and ps_AF locales (decimal separators ','
#                         and U+066B) with localedef into the build tree,
#                         for the test that reading JSON ignores the
#                         locale; registered when localedef and the locale
#                         sources are present (else that test is skipped)
#   imce.foundation.io.no_exceptions
#                         the public headers compile with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.foundation.io.docs
#                         Doxygen reports no warning for the public headers,
#                         with foundation.core's check (registered when
#                         Doxygen is found, as there)
imce_add_module()

include(dependencies/ImceDependencies)
# ImceDependencies sets IMCE_DEPENDENCY_MANIFEST as a normal variable of the
# directory that first includes it (foundation/core), which this sibling
# directory does not see; GoogleTest is already fetched there, nlohmann_json
# is first fetched here. Point the variable at the same manifest.
if(NOT IMCE_DEPENDENCY_MANIFEST)
  set(IMCE_DEPENDENCY_MANIFEST "${PROJECT_SOURCE_DIR}/docs/dependencies.json")
endif()
imce_dependency(nlohmann_json)
target_link_libraries(imce_foundation PRIVATE nlohmann_json::nlohmann_json)

if(NOT BUILD_TESTING)
  return()
endif()

imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.foundation\\.io\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
  endif()
endforeach()

find_program(IMCE_LOCALEDEF NAMES localedef)
set(_locale_sources /usr/share/i18n/locales)
if(IMCE_LOCALEDEF AND EXISTS "${_locale_sources}/de_DE" AND
   EXISTS "${_locale_sources}/ps_AF")
  set(_locales "${CMAKE_CURRENT_BINARY_DIR}/locales")
  add_test(NAME imce.foundation.io.locales
    COMMAND "${CMAKE_COMMAND}" "-DLOCALEDEF=${IMCE_LOCALEDEF}"
            "-DDIR=${_locales}" -DNAMES=de_DE,ps_AF
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/make_locales.cmake")
  set_tests_properties(imce.foundation.io.locales PROPERTIES
    FIXTURES_SETUP imce_foundation_io_locales LABELS foundation)
  set_tests_properties(imce.foundation.io.json PROPERTIES
    FIXTURES_REQUIRED imce_foundation_io_locales
    ENVIRONMENT
      "LOCPATH=${_locales};IMCE_IO_TEST_LOCALES=de_DE.UTF-8,ps_AF.UTF-8")
endif()

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_foundation_io_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_foundation_io_no_exceptions PRIVATE
  IMCE::foundation)
asc_target_enable_cxx20(TARGET imce_foundation_io_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_foundation_io_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_foundation_io_no_exceptions)
endif()
target_compile_options(imce_foundation_io_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_foundation_io_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.foundation.io.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_foundation_io_no_exceptions)
set_tests_properties(imce.foundation.io.no_exceptions PROPERTIES
  LABELS foundation)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.foundation.io.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs" -DEXPECT=pass
            -P "${PROJECT_SOURCE_DIR}/foundation/core/cmake/check_docs.cmake")
  set_tests_properties(imce.foundation.io.docs PROPERTIES
    LABELS "foundation;docs")
endif()
