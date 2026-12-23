# SPDX-License-Identifier: Apache-2.0
# foundation.array scalars (CTX-F-SCALARS): the complex element type
# Complex<T> for float and double, read-only views, rank-reducing slices,
# permutation and reshape of views, and the wrap, edge, reflect and
# symmetric padding maps. The module extends foundation.array in its own
# directory, is header-only and is found by the layer
# (cmake/ImceBuild.cmake); headers and tests/*_test.cc are added by
# imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003)
#   imce.foundation.array.scalars.no_exceptions
#                         the public headers compile with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.foundation.array.scalars.docs
#                         Doxygen reports no warning for the public headers,
#                         with foundation.core's check (registered when
#                         Doxygen is found, as there)
#
# The tests run on the host; the module's capability lists the cpu backend
# only (docs/capabilities.yaml).
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.foundation\\.array\\.scalars\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
  endif()
endforeach()

# Compiles a translation unit that includes the layer's umbrella header and
# uses each public template with exceptions disabled; building it is the test.
add_library(imce_foundation_array_scalars_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_foundation_array_scalars_no_exceptions PRIVATE
  IMCE::foundation)
asc_target_enable_cxx20(TARGET imce_foundation_array_scalars_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_foundation_array_scalars_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_foundation_array_scalars_no_exceptions)
endif()
target_compile_options(imce_foundation_array_scalars_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_foundation_array_scalars_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.foundation.array.scalars.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_foundation_array_scalars_no_exceptions)
set_tests_properties(imce.foundation.array.scalars.no_exceptions PROPERTIES
  LABELS foundation)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.foundation.array.scalars.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs" -DEXPECT=pass
            -P "${PROJECT_SOURCE_DIR}/foundation/core/cmake/check_docs.cmake")
  set_tests_properties(imce.foundation.array.scalars.docs PROPERTIES
    LABELS "foundation;docs")
endif()
