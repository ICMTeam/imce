# SPDX-License-Identifier: Apache-2.0
# foundation/linalg/factor (CTX-F-FACTOR): the dense factorisations of
# foundation.linalg (dense_factor.h) for float and double: LU, Cholesky,
# LDLT, QR and pivoted QR, least squares, the singular value decomposition,
# symmetric and general eigenvalues, the determinant and the inverse. The
# IMCE implementation (src/factor_kernels.h, src/dense_factor.cc) runs on
# the host and is always built; src/factor_lapack.cc and
# src/factor_cusolver.cc hold the optional providers (ADR 0016). The module
# is found by the layer (cmake/ImceBuild.cmake); headers, src/*.cc and
# tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   IMCE_WITH_LAPACK      option, OFF by default (ADR 0016): the LAPACK
#                         provider of host calls, found with
#                         find_package(LAPACK) (LAPACK::LAPACK, linked by
#                         imce_foundation; a user may point LAPACK_LIBRARIES
#                         and BLAS_LIBRARIES at any conforming LP64 build);
#                         src/ is compiled with IMCE_WITH_LAPACK=1
#   IMCE_WITH_CUSOLVER    option, OFF by default (ADR 0016): the cuSOLVER
#                         provider of device calls, which needs the CUDA
#                         build (IMCE_RUNTIME_CUDA); cuSOLVER is found in the
#                         CUDA Toolkit (find_package(CUDAToolkit),
#                         CUDA::cusolver, linked dynamically) and src/ is
#                         compiled with IMCE_WITH_CUSOLVER=1
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with tests/ on the include path; the tests are
#                         host code. In a CUDA build they are compiled with
#                         IMCE_FACTOR_REQUIRE_DEVICE (and, with the
#                         providers, IMCE_FACTOR_REQUIRE_LAPACK and
#                         IMCE_FACTOR_REQUIRE_CUSOLVER), so that a provider
#                         or device that is missing fails the test, and they
#                         are labelled gpu (CODING_STANDARD 3.11)
#   TIMEOUT               600 s for each test of the module (the Jacobi and
#                         Francis iterations of the debug builds)
#   imce.foundation.linalg.factor.no_exceptions
#                         the public header compiles with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.foundation.linalg.factor.docs
#                         Doxygen reports no warning for the public header,
#                         with foundation.core's check (registered when
#                         Doxygen is found, as there)
#
# The expected values of the tests come from exact factors of small
# integers and dyadic numbers, closed-form eigenvalues and singular values,
# and backward-error bounds evaluated in long double.
imce_add_module()

option(IMCE_WITH_LAPACK
       "Build the LAPACK provider of the dense factorisations (ADR 0016)" OFF)
if(IMCE_WITH_LAPACK)
  find_package(LAPACK REQUIRED)
  target_link_libraries(imce_foundation PRIVATE LAPACK::LAPACK)
  target_compile_definitions(imce_foundation PRIVATE IMCE_WITH_LAPACK=1)
endif()

option(IMCE_WITH_CUSOLVER
       "Build the cuSOLVER provider of the dense factorisations (ADR 0016)"
       OFF)
if(IMCE_WITH_CUSOLVER)
  if(NOT IMCE_RUNTIME_CUDA)
    message(FATAL_ERROR "IMCE_WITH_CUSOLVER needs IMCE_RUNTIME_CUDA=ON")
  endif()
  find_package(CUDAToolkit 12.0 REQUIRED)
  target_link_libraries(imce_foundation PRIVATE CUDA::cusolver)
  target_compile_definitions(imce_foundation PRIVATE IMCE_WITH_CUSOLVER=1)
endif()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES
     "^imce\\.foundation\\.linalg\\.factor\\.([A-Za-z0-9_+-]+)_test$")
    set(_name "${CMAKE_MATCH_1}")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_compile_definitions("${_target}" PRIVATE
      $<$<BOOL:${IMCE_RUNTIME_CUDA}>:IMCE_FACTOR_REQUIRE_DEVICE=1>
      $<$<BOOL:${IMCE_WITH_LAPACK}>:IMCE_FACTOR_REQUIRE_LAPACK=1>
      $<$<BOOL:${IMCE_WITH_CUSOLVER}>:IMCE_FACTOR_REQUIRE_CUSOLVER=1>)
    set_tests_properties("imce.foundation.linalg.factor.${_name}"
      PROPERTIES TIMEOUT 600)
    if(IMCE_RUNTIME_CUDA)
      set_tests_properties("imce.foundation.linalg.factor.${_name}"
        PROPERTIES LABELS "foundation;gpu")
    endif()
  endif()
endforeach()

# Compiles a translation unit that includes the public header and calls
# each public function with exceptions disabled; building it is the test.
add_library(imce_foundation_linalg_factor_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_foundation_linalg_factor_no_exceptions PRIVATE
  IMCE::foundation)
asc_target_enable_cxx20(TARGET imce_foundation_linalg_factor_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_foundation_linalg_factor_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_foundation_linalg_factor_no_exceptions)
endif()
target_compile_options(imce_foundation_linalg_factor_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_foundation_linalg_factor_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.foundation.linalg.factor.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_foundation_linalg_factor_no_exceptions)
set_tests_properties(imce.foundation.linalg.factor.no_exceptions PROPERTIES
  LABELS foundation)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.foundation.linalg.factor.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs" -DEXPECT=pass
            -P "${PROJECT_SOURCE_DIR}/foundation/core/cmake/check_docs.cmake")
  set_tests_properties(imce.foundation.linalg.factor.docs PROPERTIES
    LABELS "foundation;docs")
endif()
