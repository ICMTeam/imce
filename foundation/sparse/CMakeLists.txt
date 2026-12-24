# SPDX-License-Identifier: Apache-2.0
# foundation/sparse (CTX-F-SPARSE): the module foundation.sparse, sparse
# matrices in COO, CSR and CSC format with their conversions
# (sparse_formats.h, sparse_conversions.h) and Sparse BLAS (sparse_blas.h)
# for float, double, Complex<float> and Complex<double>. The module is
# header-only; its kernels run through ParallelFor on the host and on the
# device. It calls no vendor library: SpMV, SpMM and the triangular solve
# run on the device through the IMCE kernels, and a cuSPARSE provider is
# not part of this module. The module is found by the layer
# (cmake/ImceBuild.cmake); headers and tests/*_test.cc are added by
# imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with tests/ on the include path
#   CUDA build            with IMCE_RUNTIME_CUDA (foundation.runtime's
#                         option), each test target is built instead from
#                         tests/cuda/<name>_test.cu, which includes the same
#                         <name>_test.cc, compiled by nvcc; it requires the
#                         device (IMCE_SPARSE_REQUIRE_DEVICE), and the test
#                         is registered again as
#                         imce.foundation.sparse.<name>.cuda; both are
#                         labelled gpu (CODING_STANDARD 3.11)
#   imce.foundation.sparse.no_exceptions
#                         the public headers compile with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.foundation.sparse.docs
#                         Doxygen reports no warning for the public headers,
#                         with foundation.core's check (registered when
#                         Doxygen is found, as there)
#   imce.foundation.sparse.interface
#                         research/interfaces/sparse.json names this module,
#                         no provider, its scalar types, and headers,
#                         formats, policies and routines that a probe
#                         compiled from it finds (cmake/check_interface.cmake);
#                         the interface_mutant_* tests show that the check
#                         refuses seven altered copies and passes the
#                         unchanged one (cmake/check_interface_mutant.cmake)
#
# The expected values of the tests are exact or bounded independently:
# tests/sparse_test_support.h defines the matrices and routines on dense
# matrices of small integers (Gaussian integers for the complex types),
# and tests/device_parity_test.cc evaluates the products and residuals in
# long double.
imce_add_module()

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
  if(_target MATCHES "^imce\\.foundation\\.sparse\\.([A-Za-z0-9_+-]+)_test$")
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
        IMCE_SPARSE_REQUIRE_DEVICE=1)
      target_compile_options("${_target}" PRIVATE
        $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=-Wall,-Wextra>)
      if(IMCE_WARNINGS_AS_ERRORS)
        target_compile_options("${_target}" PRIVATE
          $<$<COMPILE_LANGUAGE:CUDA>:-Werror=all-warnings -Xcompiler=-Werror>)
      endif()
      add_test(NAME "imce.foundation.sparse.${_name}.cuda"
               COMMAND "${_target}")
      set_tests_properties("imce.foundation.sparse.${_name}"
        "imce.foundation.sparse.${_name}.cuda"
        PROPERTIES LABELS "foundation;gpu")
    endif()
  endif()
endforeach()

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_foundation_sparse_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_foundation_sparse_no_exceptions PRIVATE
  IMCE::foundation)
asc_target_enable_cxx20(TARGET imce_foundation_sparse_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_foundation_sparse_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_foundation_sparse_no_exceptions)
endif()
target_compile_options(imce_foundation_sparse_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_foundation_sparse_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.foundation.sparse.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_foundation_sparse_no_exceptions)
set_tests_properties(imce.foundation.sparse.no_exceptions PROPERTIES
  LABELS foundation)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.foundation.sparse.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs" -DEXPECT=pass
            -P "${PROJECT_SOURCE_DIR}/foundation/core/cmake/check_docs.cmake")
  set_tests_properties(imce.foundation.sparse.docs PROPERTIES
    LABELS "foundation;docs")
endif()

# sparse.json against the headers, and the mutants the check refuses.
set(_interface_inputs
  "-DJSON=${PROJECT_SOURCE_DIR}/research/interfaces/sparse.json"
  "-DINCLUDES=$<JOIN:$<TARGET_PROPERTY:imce_foundation,INTERFACE_INCLUDE_DIRECTORIES>,|>"
  "-DCXX=${CMAKE_CXX_COMPILER}")
add_test(NAME imce.foundation.sparse.interface
  COMMAND "${CMAKE_COMMAND}" ${_interface_inputs}
          "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/interface"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_interface.cmake")
set_tests_properties(imce.foundation.sparse.interface PROPERTIES
  LABELS foundation)
# Each mutant names the texts its refusal must hold, separated by "&".
foreach(_mutant IN ITEMS
        "none|"
        "unknown_routine|headers do not match&SparseQr"
        "unknown_format|headers do not match&EllMatrix"
        "missing_header|headers do not match&imce/foundation/sparse/missing.h"
        "scalar_differs|scalars must be"
        "provider_listed|providers must be empty"
        "provider_off|providers must be empty"
        "wrong_context|module and context")
  string(REPLACE "|" ";" _parts "${_mutant}")
  list(GET _parts 0 _name)
  list(GET _parts 1 _expect)
  add_test(NAME "imce.foundation.sparse.interface_mutant_${_name}"
    COMMAND "${CMAKE_COMMAND}" ${_interface_inputs}
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/interface_${_name}"
            "-DMUTANT=${_name}" "-DEXPECT=${_expect}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_interface_mutant.cmake")
  set_tests_properties("imce.foundation.sparse.interface_mutant_${_name}"
    PROPERTIES LABELS foundation)
endforeach()
