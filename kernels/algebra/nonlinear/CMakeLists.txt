# SPDX-License-Identifier: Apache-2.0
# kernels.algebra nonlinear solvers (CTX-K-NONLINEAR): the fixed-point
# iteration with relaxation and Anderson acceleration (fixed_point.h),
# Newton's method with a line search or a dogleg trust region and an
# analytic or forward-difference Jacobian (nonlinear_newton.h), inexact
# Newton-Krylov with matrix-free products, forcing terms and
# preconditioning on the Krylov solvers (newton_krylov.h), and scalar
# bracketing root finders (bracketing.h), with the shared criteria of
# nonlinear.h, for double in host memory. The module is header-only and is
# found by the layer (cmake/ImceBuild.cmake); headers and tests/*_test.cc
# are added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with tests/ on the include path
#   -ffp-contract=off     for imce.kernels.algebra.nonlinear.existing_newton
#                         (see below)
#   imce.kernels.algebra.nonlinear.no_exceptions
#                         the public headers compile with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.kernels.algebra.nonlinear.docs
#                         Doxygen reports no warning for the public headers
#                         (the check of kernels.algebra,
#                         ../cmake/check_docs.cmake)
#
# The expected values of the tests are roots known in closed form,
# published constants and hand-derived iterates; existing_newton_test.cc
# calls the existing SolveNewton() of kernels.algebra (newton.h, not
# changed) on the inputs of its own tests.
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES
     "^imce\\.kernels\\.algebra\\.nonlinear\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
  endif()
endforeach()

# existing_newton_test.cc compares SolveNonlinearNewton() with the existing
# SolveNewton() bit for bit, both compiled in its translation unit; no
# contraction into fused multiply-adds may differ between the two (CI builds
# for x86-64-v3), so the test is compiled with -ffp-contract=off.
target_compile_options(imce.kernels.algebra.nonlinear.existing_newton_test
  PRIVATE -ffp-contract=off)

# Compiles a translation unit that includes the layer's umbrella header and
# instantiates each public function with exceptions disabled; building it
# is the test.
add_library(imce_kernels_algebra_nonlinear_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_kernels_algebra_nonlinear_no_exceptions PRIVATE
  IMCE::kernels)
asc_target_enable_cxx20(TARGET imce_kernels_algebra_nonlinear_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(
    TARGET imce_kernels_algebra_nonlinear_no_exceptions AS_ERRORS)
else()
  asc_target_enable_warnings(
    TARGET imce_kernels_algebra_nonlinear_no_exceptions)
endif()
target_compile_options(imce_kernels_algebra_nonlinear_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_kernels_algebra_nonlinear_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.kernels.algebra.nonlinear.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_kernels_algebra_nonlinear_no_exceptions)
set_tests_properties(imce.kernels.algebra.nonlinear.no_exceptions PROPERTIES
  LABELS kernels)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.kernels.algebra.nonlinear.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/check_docs.cmake")
  set_tests_properties(imce.kernels.algebra.nonlinear.docs PROPERTIES
    LABELS "kernels;docs")
endif()
