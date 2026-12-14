# SPDX-License-Identifier: Apache-2.0
# foundation.metering (CTX-F-METERING): monotonic clocks (the steady clock
# and a manual clock for tests), timers and time budgets, work-count
# helpers, and measured host and device memory kept apart from estimates.
# The sources and tests/*_test.cc are added by imce_add_module(); this file
# adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003)
#   CUDA build            with IMCE_RUNTIME_CUDA (foundation.runtime's
#                         option), imce.foundation.metering.resources must
#                         find the device (IMCE_METERING_REQUIRE_DEVICE) and
#                         is labelled gpu; the sources measure the device
#                         through the CUDA runtime API, which
#                         foundation.runtime links into the layer library
#   imce.foundation.metering.no_exceptions
#                         the public headers compile with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.foundation.metering.docs
#                         Doxygen reports no warning for the public headers,
#                         with foundation.core's check (registered when
#                         Doxygen is found, as there)
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.foundation\\.metering\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
  endif()
endforeach()

if(IMCE_RUNTIME_CUDA)
  target_compile_definitions(imce.foundation.metering.resources_test PRIVATE
    IMCE_METERING_REQUIRE_DEVICE=1)
  set_tests_properties(imce.foundation.metering.resources PROPERTIES
    LABELS "foundation;gpu")
endif()

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_foundation_metering_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_foundation_metering_no_exceptions PRIVATE
  IMCE::foundation)
asc_target_enable_cxx20(TARGET imce_foundation_metering_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_foundation_metering_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_foundation_metering_no_exceptions)
endif()
target_compile_options(imce_foundation_metering_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_foundation_metering_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.foundation.metering.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_foundation_metering_no_exceptions)
set_tests_properties(imce.foundation.metering.no_exceptions PROPERTIES
  LABELS foundation)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.foundation.metering.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs" -DEXPECT=pass
            -P "${PROJECT_SOURCE_DIR}/foundation/core/cmake/check_docs.cmake")
  set_tests_properties(imce.foundation.metering.docs PROPERTIES
    LABELS "foundation;docs")
endif()
