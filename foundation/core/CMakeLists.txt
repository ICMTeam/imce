# SPDX-License-Identifier: Apache-2.0
# foundation.core (CTX-F-CORE): Status, Result<T>, named assertions and index
# types. Sources, headers and tests/*_test.cc are added by imce_add_module();
# this file adds what the module's tests need beyond that:
#
#   GoogleTest            linked into every test of the module (ADR 0003)
#   imce.foundation.core.no_exceptions
#                         the public headers compile with exceptions disabled
#                         (CODING_STANDARD 3.8), under the same C++20 and
#                         warning policy as the layer
#   imce.foundation.core.docs
#                         Doxygen reports no warning for the public headers
#                         (DOCUMENTATION_STANDARD 2.4), and
#   imce.foundation.core.docs_mutant
#                         it does report an undocumented function and an
#                         undocumented enumerator
#
# The two Doxygen tests are registered when Doxygen is found. Configure with
# -DIMCE_REQUIRE_DOXYGEN=ON to make a missing Doxygen an error. CI does not
# install Doxygen yet: that is a change of .github/workflows/build.yml,
# which CTX-BUILD's results name.
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.foundation\\.core\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
  endif()
endforeach()

# Compiles a translation unit that includes the layer's umbrella header and
# uses each public template with exceptions disabled; building it is the test.
add_library(imce_foundation_core_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_foundation_core_no_exceptions PRIVATE
  IMCE::foundation)
asc_target_enable_cxx20(TARGET imce_foundation_core_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_foundation_core_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_foundation_core_no_exceptions)
endif()
target_compile_options(imce_foundation_core_no_exceptions PRIVATE
  -fno-exceptions)
add_test(NAME imce.foundation.core.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_foundation_core_no_exceptions)
set_tests_properties(imce.foundation.core.no_exceptions PROPERTIES
  LABELS foundation)

option(IMCE_REQUIRE_DOXYGEN "Fail the configuration when Doxygen is missing"
       OFF)
if(IMCE_REQUIRE_DOXYGEN)
  find_program(IMCE_DOXYGEN NAMES doxygen REQUIRED)
else()
  find_program(IMCE_DOXYGEN NAMES doxygen)
endif()
if(IMCE_DOXYGEN)
  set(_check "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_docs.cmake")
  add_test(NAME imce.foundation.core.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs" -DEXPECT=pass
            -P "${_check}")
  add_test(NAME imce.foundation.core.docs_mutant
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/undocumented"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs_mutant" -DEXPECT=fail
            -P "${_check}")
  set_tests_properties(imce.foundation.core.docs
    imce.foundation.core.docs_mutant PROPERTIES LABELS "foundation;docs")
else()
  message(STATUS "foundation.core: Doxygen not found; the documentation "
                 "tests are not registered")
endif()
