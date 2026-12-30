# SPDX-License-Identifier: Apache-2.0
# kernels.optimize (CTX-K-OPTIMIZE): smooth optimisation for double in host
# memory: gradient descent, Polak-Ribiere+ conjugate gradients and L-BFGS
# with a strong Wolfe line search (unconstrained.h); Newton's method with a
# modified-Hessian line search or a Steihaug-Toint trust region
# (newton_optimize.h); Gauss-Newton and Levenberg-Marquardt
# (least_squares.h); bounds by projected gradients (bound_constrained.h);
# equality constraints by an augmented Lagrangian (equality_constrained.h)
# and by SQP (sqp.h); derivative-free Nelder-Mead (nelder_mead.h); the
# common criteria, report and line search in optimize.h. The module is
# header-only and is found by the layer (cmake/ImceBuild.cmake); headers
# and tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with tests/ on the include path
#   imce.kernels.optimize.no_exceptions
#                         the public headers compile with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.kernels.optimize.docs
#                         Doxygen reports no warning for the public headers
#                         (cmake/check_docs.cmake)
#
# The expected values of the tests are minimisers known in closed form and
# conditions checked by the tests' own evaluation of the problem, never
# values taken from the code under test.
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.kernels\\.optimize\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    # Tests that compare a reported value bit for bit with the test's own
    # evaluation of the same formula need the same rounding on both sides:
    # no contraction into fused multiply-adds (x86-64-v3 has FMA).
    target_compile_options("${_target}" PRIVATE -ffp-contract=off)
  endif()
endforeach()

# Compiles a translation unit that includes the layer's umbrella header and
# instantiates each public function with exceptions disabled; building it
# is the test.
add_library(imce_kernels_optimize_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_kernels_optimize_no_exceptions PRIVATE
  IMCE::kernels)
asc_target_enable_cxx20(TARGET imce_kernels_optimize_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_kernels_optimize_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_kernels_optimize_no_exceptions)
endif()
target_compile_options(imce_kernels_optimize_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_kernels_optimize_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.kernels.optimize.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_kernels_optimize_no_exceptions)
set_tests_properties(imce.kernels.optimize.no_exceptions PROPERTIES
  LABELS kernels)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.kernels.optimize.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_docs.cmake")
  set_tests_properties(imce.kernels.optimize.docs PROPERTIES
    LABELS "kernels;docs")
endif()
