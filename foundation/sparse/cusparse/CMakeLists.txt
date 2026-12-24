# SPDX-License-Identifier: Apache-2.0
# foundation/sparse/cusparse (CTX-F-FACTOR, A3): the optional cuSPARSE
# provider of foundation.sparse (sparse_cusparse.h, ADR 0016): CSR SpMV,
# SpMM and triangular solve on the device through the generic API of
# cuSPARSE, as routines beside those of sparse_blas.h, which is unchanged.
# The source src/sparse_cusparse.cc is always compiled (its checks, and
# kUnavailable without the provider). The module is found by the layer
# (cmake/ImceBuild.cmake) as a module inside foundation/sparse; headers,
# src/*.cc and tests/*_test.cc are added by imce_add_module(); this file
# adds:
#
#   IMCE_WITH_CUSPARSE    option, OFF by default (ADR 0016): the provider,
#                         which needs the CUDA build (IMCE_RUNTIME_CUDA);
#                         cuSPARSE is found in the CUDA Toolkit
#                         (find_package(CUDAToolkit), CUDA::cusparse and
#                         CUDA::cudart, linked dynamically by
#                         imce_foundation) and src/ is compiled with
#                         IMCE_WITH_CUSPARSE=1
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with tests/ and foundation/sparse/tests (whose
#                         sparse_test_support.h the tests use) on the
#                         include path
#   CUDA build            with IMCE_RUNTIME_CUDA each test target is built
#                         instead from tests/cuda/<name>_test.cu, which
#                         includes the same <name>_test.cc, compiled by nvcc
#                         (the tests run the IMCE device kernels of
#                         sparse_blas.h they compare with); it requires the
#                         device (IMCE_SPARSE_REQUIRE_DEVICE) and, with the
#                         provider, cuSPARSE (IMCE_SPARSE_REQUIRE_CUSPARSE),
#                         and the tests are labelled gpu (CODING_STANDARD
#                         3.11)
#   imce.foundation.sparse.cusparse.no_exceptions
#                         the public header compiles with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.foundation.sparse.cusparse.docs
#                         Doxygen reports no warning for the public header,
#                         with foundation.core's check (registered when
#                         Doxygen is found, as there)
#
# The expected values of the tests are exact (small integers) or bounded
# independently in long double (tests/cusparse_parity_test.cc).
imce_add_module()

option(IMCE_WITH_CUSPARSE
       "Build the cuSPARSE provider of foundation.sparse (ADR 0016)" OFF)
if(IMCE_WITH_CUSPARSE)
  if(NOT IMCE_RUNTIME_CUDA)
    message(FATAL_ERROR "IMCE_WITH_CUSPARSE needs IMCE_RUNTIME_CUDA=ON")
  endif()
  find_package(CUDAToolkit 12.0 REQUIRED)
  target_link_libraries(imce_foundation PRIVATE CUDA::cusparse CUDA::cudart)
  target_compile_definitions(imce_foundation PRIVATE IMCE_WITH_CUSPARSE=1)
endif()

if(NOT BUILD_TESTING)
  return()
endif()

if(IMCE_RUNTIME_CUDA)
  # This directory may be configured before foundation/runtime, which
  # enables CUDA for its own directory.
  if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES)
    set(CMAKE_CUDA_ARCHITECTURES 86)
  endif()
  enable_language(CUDA)
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES
     "^imce\\.foundation\\.sparse\\.cusparse\\.([A-Za-z0-9_+-]+)_test$")
    set(_name "${CMAKE_MATCH_1}")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests"
      "${CMAKE_CURRENT_SOURCE_DIR}/../tests")
    if(IMCE_RUNTIME_CUDA)
      set_property(TARGET "${_target}" PROPERTY SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/cuda/${_name}_test.cu")
      set_target_properties("${_target}" PROPERTIES
        CUDA_STANDARD 20 CUDA_STANDARD_REQUIRED ON CUDA_EXTENSIONS OFF
        CUDA_ARCHITECTURES "${CMAKE_CUDA_ARCHITECTURES}")
      target_compile_definitions("${_target}" PRIVATE
        IMCE_SPARSE_REQUIRE_DEVICE=1
        $<$<BOOL:${IMCE_WITH_CUSPARSE}>:IMCE_SPARSE_REQUIRE_CUSPARSE=1>)
      target_compile_options("${_target}" PRIVATE
        $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=-Wall,-Wextra>)
      if(IMCE_WARNINGS_AS_ERRORS)
        target_compile_options("${_target}" PRIVATE
          $<$<COMPILE_LANGUAGE:CUDA>:-Werror=all-warnings -Xcompiler=-Werror>)
      endif()
      set_tests_properties("imce.foundation.sparse.cusparse.${_name}"
        PROPERTIES LABELS "foundation;gpu")
    endif()
  endif()
endforeach()

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_foundation_sparse_cusparse_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_foundation_sparse_cusparse_no_exceptions PRIVATE
  IMCE::foundation)
asc_target_enable_cxx20(TARGET imce_foundation_sparse_cusparse_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(
    TARGET imce_foundation_sparse_cusparse_no_exceptions AS_ERRORS)
else()
  asc_target_enable_warnings(
    TARGET imce_foundation_sparse_cusparse_no_exceptions)
endif()
target_compile_options(imce_foundation_sparse_cusparse_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_foundation_sparse_cusparse_no_exceptions
  PROPERTIES EXCLUDE_FROM_ALL ON)
add_test(NAME imce.foundation.sparse.cusparse.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_foundation_sparse_cusparse_no_exceptions)
set_tests_properties(imce.foundation.sparse.cusparse.no_exceptions
  PROPERTIES LABELS foundation)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.foundation.sparse.cusparse.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs" -DEXPECT=pass
            -P "${PROJECT_SOURCE_DIR}/foundation/core/cmake/check_docs.cmake")
  set_tests_properties(imce.foundation.sparse.cusparse.docs PROPERTIES
    LABELS "foundation;docs")
endif()
