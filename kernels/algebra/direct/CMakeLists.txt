# SPDX-License-Identifier: Apache-2.0
# kernels.algebra direct solves (CTX-K-DIRECT): structure analysis with an
# automatic choice among the diagonal, triangular, banded, Cholesky, LDLT,
# LU and QR solves of dense matrices (include/imce/kernels/algebra/
# direct_solve.h), and sparse Cholesky and LU with a minimum-degree
# ordering (sparse_direct.h), as reusable factorisations of double in host
# memory. The module is found by the layer (cmake/ImceBuild.cmake);
# headers, src/*.cc and tests/*_test.cc are added by imce_add_module();
# this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with tests/ and src/ on the include path (the
#                         tests also check the refinement of
#                         src/direct_common.h)
#   imce.kernels.algebra.direct.no_exceptions
#                         the public headers compile with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.kernels.algebra.direct.docs
#                         Doxygen reports no warning for the public headers
#                         (the check of kernels.algebra,
#                         ../cmake/check_docs.cmake)
#
# The expected values of the tests are exact solutions of systems whose
# right-hand sides are integer products (tests/direct_test_support.h), fill
# counts worked out by hand, and tolerances from the condition numbers of
# tests/references/condition_numbers.py.
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.kernels\\.algebra\\.direct\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests" "${CMAKE_CURRENT_SOURCE_DIR}/src")
  endif()
endforeach()

# Compiles a translation unit that includes the public headers and calls
# each public function with exceptions disabled; building it is the test.
add_library(imce_kernels_algebra_direct_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_kernels_algebra_direct_no_exceptions PRIVATE
  IMCE::kernels)
asc_target_enable_cxx20(TARGET imce_kernels_algebra_direct_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(
    TARGET imce_kernels_algebra_direct_no_exceptions AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_kernels_algebra_direct_no_exceptions)
endif()
target_compile_options(imce_kernels_algebra_direct_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_kernels_algebra_direct_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.kernels.algebra.direct.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_kernels_algebra_direct_no_exceptions)
set_tests_properties(imce.kernels.algebra.direct.no_exceptions PROPERTIES
  LABELS kernels)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.kernels.algebra.direct.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/check_docs.cmake")
  set_tests_properties(imce.kernels.algebra.direct.docs PROPERTIES
    LABELS "kernels;docs")
endif()
