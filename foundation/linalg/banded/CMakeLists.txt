# SPDX-License-Identifier: Apache-2.0
# foundation/linalg/banded (CTX-F-BANDED): the structured direct solves of
# foundation.linalg on vectors of foundation.array, in the memory spaces of
# foundation.runtime: banded LU with partial pivoting (banded.h),
# block-tridiagonal elimination (block_tridiagonal.h), cyclic tridiagonal
# systems (cyclic_tridiagonal.h) and batches of tridiagonal systems, one
# work item per system (batched_tridiagonal.h). The module is header-only
# and is found by the layer (cmake/ImceBuild.cmake); headers and
# tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with tests/ and the tests of foundation.linalg
#                         (../tests, for linalg_test_support.h) on the
#                         include path
#   CUDA build            with IMCE_RUNTIME_CUDA (foundation.runtime's
#                         option), each test target is built instead from
#                         tests/cuda/<name>_test.cu, which includes the same
#                         <name>_test.cc, compiled by nvcc; it requires the
#                         device, and the test is registered again as
#                         imce.foundation.linalg.banded.<name>.cuda; both
#                         are labelled gpu (CODING_STANDARD 3.11)
#   imce.foundation.linalg.banded.no_exceptions
#                         the public headers compile with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.foundation.linalg.banded.docs
#                         Doxygen reports no warning for the public headers,
#                         with foundation.core's check (registered when
#                         Doxygen is found, as there)
#
# The expected values of the tests are in tests/structured_reference.h,
# written by tests/references/structured_reference.py (exact rational
# arithmetic, Python's standard library only); the build and the tests do
# not need Python.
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
  if(_target MATCHES
     "^imce\\.foundation\\.linalg\\.banded\\.([A-Za-z0-9_+-]+)_test$")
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
        IMCE_LINALG_REQUIRE_DEVICE=1)
      target_compile_options("${_target}" PRIVATE
        $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=-Wall,-Wextra>)
      if(IMCE_WARNINGS_AS_ERRORS)
        target_compile_options("${_target}" PRIVATE
          $<$<COMPILE_LANGUAGE:CUDA>:-Werror=all-warnings -Xcompiler=-Werror>)
      endif()
      add_test(NAME "imce.foundation.linalg.banded.${_name}.cuda"
               COMMAND "${_target}")
      set_tests_properties("imce.foundation.linalg.banded.${_name}"
        "imce.foundation.linalg.banded.${_name}.cuda"
        PROPERTIES LABELS "foundation;gpu")
    endif()
  endif()
endforeach()

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_foundation_linalg_banded_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_foundation_linalg_banded_no_exceptions PRIVATE
  IMCE::foundation)
asc_target_enable_cxx20(TARGET imce_foundation_linalg_banded_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_foundation_linalg_banded_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_foundation_linalg_banded_no_exceptions)
endif()
target_compile_options(imce_foundation_linalg_banded_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_foundation_linalg_banded_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.foundation.linalg.banded.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_foundation_linalg_banded_no_exceptions)
set_tests_properties(imce.foundation.linalg.banded.no_exceptions PROPERTIES
  LABELS foundation)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.foundation.linalg.banded.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs" -DEXPECT=pass
            -P "${PROJECT_SOURCE_DIR}/foundation/core/cmake/check_docs.cmake")
  set_tests_properties(imce.foundation.linalg.banded.docs PROPERTIES
    LABELS "foundation;docs")
endif()
