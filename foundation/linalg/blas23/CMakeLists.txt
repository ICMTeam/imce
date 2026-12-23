# SPDX-License-Identifier: Apache-2.0
# foundation/linalg/blas23 (CTX-F-BLAS23): BLAS levels 2 and 3 of
# foundation.linalg for float, double, Complex<float> and Complex<double>
# on matrices and vectors of foundation.array, in the memory spaces of
# foundation.runtime (blas2.h, blas3.h). The IMCE implementation is
# header-only and runs through ParallelFor; src/blas23_cublas.cc holds the
# provider selection and the optional cuBLAS provider (ADR 0016). The module
# is found by the layer (cmake/ImceBuild.cmake); headers, src/*.cc and
# tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   IMCE_WITH_CUBLAS      option, OFF by default (ADR 0016): the cuBLAS
#                         provider, which needs the CUDA build
#                         (IMCE_RUNTIME_CUDA). cuBLAS is found in the CUDA
#                         Toolkit (find_package(CUDAToolkit), CUDA::cublas,
#                         linked by imce_foundation) and src/ is compiled
#                         with IMCE_WITH_CUBLAS=1
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with tests/ on the include path
#   CUDA build            with IMCE_RUNTIME_CUDA (foundation.runtime's
#                         option), each test target is built instead from
#                         tests/cuda/<name>_test.cu, which includes the same
#                         <name>_test.cc, compiled by nvcc; it requires the
#                         device (and, with IMCE_WITH_CUBLAS, the provider),
#                         and the test is registered again as
#                         imce.foundation.linalg.blas23.<name>.cuda; both
#                         are labelled gpu (CODING_STANDARD 3.11)
#   imce.foundation.linalg.blas23.no_exceptions
#                         the public headers compile with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.foundation.linalg.blas23.docs
#                         Doxygen reports no warning for the public headers,
#                         with foundation.core's check (registered when
#                         Doxygen is found, as there)
#
# The expected values of the tests are exact: tests/blas23_reference.h
# defines each routine on dense logical matrices of small integers
# (Gaussian integers for the complex types); the parity tests compare
# every path with the same definitions evaluated in long double.
imce_add_module()

option(IMCE_WITH_CUBLAS
       "Build the cuBLAS provider of BLAS levels 2 and 3 (ADR 0016)" OFF)
if(IMCE_WITH_CUBLAS)
  if(NOT IMCE_RUNTIME_CUDA)
    message(FATAL_ERROR "IMCE_WITH_CUBLAS needs IMCE_RUNTIME_CUDA=ON")
  endif()
  find_package(CUDAToolkit 12.0 REQUIRED)
  target_link_libraries(imce_foundation PRIVATE CUDA::cublas)
  target_compile_definitions(imce_foundation PRIVATE IMCE_WITH_CUBLAS=1)
endif()

if(NOT BUILD_TESTING)
  return()
endif()

if(IMCE_RUNTIME_CUDA)
  # This directory is configured before foundation/runtime, which enables
  # CUDA for its own directory.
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
     "^imce\\.foundation\\.linalg\\.blas23\\.([A-Za-z0-9_+-]+)_test$")
    set(_name "${CMAKE_MATCH_1}")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    if(IMCE_RUNTIME_CUDA)
      set_property(TARGET "${_target}" PROPERTY SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/cuda/${_name}_test.cu")
      set_target_properties("${_target}" PROPERTIES
        CUDA_STANDARD 20 CUDA_STANDARD_REQUIRED ON CUDA_EXTENSIONS OFF
        CUDA_ARCHITECTURES "${CMAKE_CUDA_ARCHITECTURES}")
      target_compile_definitions("${_target}" PRIVATE
        IMCE_LINALG_REQUIRE_DEVICE=1
        $<$<BOOL:${IMCE_WITH_CUBLAS}>:IMCE_LINALG_REQUIRE_CUBLAS=1>)
      target_compile_options("${_target}" PRIVATE
        $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=-Wall,-Wextra>)
      if(IMCE_WARNINGS_AS_ERRORS)
        target_compile_options("${_target}" PRIVATE
          $<$<COMPILE_LANGUAGE:CUDA>:-Werror=all-warnings -Xcompiler=-Werror>)
      endif()
      add_test(NAME "imce.foundation.linalg.blas23.${_name}.cuda"
               COMMAND "${_target}")
      set_tests_properties("imce.foundation.linalg.blas23.${_name}"
        "imce.foundation.linalg.blas23.${_name}.cuda"
        PROPERTIES LABELS "foundation;gpu")
    endif()
  endif()
endforeach()

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_foundation_linalg_blas23_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_foundation_linalg_blas23_no_exceptions PRIVATE
  IMCE::foundation)
asc_target_enable_cxx20(TARGET imce_foundation_linalg_blas23_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_foundation_linalg_blas23_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_foundation_linalg_blas23_no_exceptions)
endif()
target_compile_options(imce_foundation_linalg_blas23_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_foundation_linalg_blas23_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.foundation.linalg.blas23.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_foundation_linalg_blas23_no_exceptions)
set_tests_properties(imce.foundation.linalg.blas23.no_exceptions PROPERTIES
  LABELS foundation)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.foundation.linalg.blas23.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs" -DEXPECT=pass
            -P "${PROJECT_SOURCE_DIR}/foundation/core/cmake/check_docs.cmake")
  set_tests_properties(imce.foundation.linalg.blas23.docs PROPERTIES
    LABELS "foundation;docs")
endif()
