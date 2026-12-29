# SPDX-License-Identifier: Apache-2.0
# kernels.algebra preconditioners (CTX-K-PRECOND): Jacobi, block Jacobi and
# SSOR (precondition.h), ILU(0), ILUT and IC(0)
# (incomplete_factorization.h), the Chebyshev polynomial preconditioner
# (chebyshev.h) and the sparse approximate inverse (approximate_inverse.h),
# each a LinearOperator applying M ~ A^-1 for the Krylov solvers, for
# float and double in host memory. The module is header-only and is found
# by the layer (cmake/ImceBuild.cmake); headers and tests/*_test.cc are
# added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with tests/ on the include path
#   imce.kernels.algebra.precondition.cases
#                         tests/references/precondition_cases.py recomputes
#                         the exact matrices M of the fixtures in rational
#                         arithmetic (standard library only, no IMCE code)
#                         and requires tests/precondition_cases.h, the
#                         expected values of the tests, to be its output
#   imce.kernels.algebra.precondition.no_exceptions
#                         the public headers compile with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.kernels.algebra.precondition.docs
#                         Doxygen reports no warning for the public headers
#                         (the check of kernels.algebra,
#                         ../cmake/check_docs.cmake)
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES
     "^imce\\.kernels\\.algebra\\.precondition\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
  endif()
endforeach()

# The Krylov solves of the reference problems take longer in debug builds.
set_tests_properties(imce.kernels.algebra.precondition.iterations PROPERTIES
  TIMEOUT 600)

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
add_test(NAME imce.kernels.algebra.precondition.cases
  COMMAND $<TARGET_FILE:Python3::Interpreter> -I
          "${CMAKE_CURRENT_SOURCE_DIR}/tests/references/precondition_cases.py"
          --check "${CMAKE_CURRENT_SOURCE_DIR}/tests/precondition_cases.h")
set_tests_properties(imce.kernels.algebra.precondition.cases PROPERTIES
  LABELS kernels)

# Compiles a translation unit that includes the layer's umbrella header and
# instantiates every factory and Apply() with exceptions disabled; building
# it is the test.
add_library(imce_kernels_algebra_precondition_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_kernels_algebra_precondition_no_exceptions PRIVATE
  IMCE::kernels)
asc_target_enable_cxx20(TARGET imce_kernels_algebra_precondition_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(
    TARGET imce_kernels_algebra_precondition_no_exceptions AS_ERRORS)
else()
  asc_target_enable_warnings(
    TARGET imce_kernels_algebra_precondition_no_exceptions)
endif()
target_compile_options(imce_kernels_algebra_precondition_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_kernels_algebra_precondition_no_exceptions
  PROPERTIES EXCLUDE_FROM_ALL ON)
add_test(NAME imce.kernels.algebra.precondition.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_kernels_algebra_precondition_no_exceptions)
set_tests_properties(imce.kernels.algebra.precondition.no_exceptions
  PROPERTIES LABELS kernels)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.kernels.algebra.precondition.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/check_docs.cmake")
  set_tests_properties(imce.kernels.algebra.precondition.docs PROPERTIES
    LABELS "kernels;docs")
endif()
