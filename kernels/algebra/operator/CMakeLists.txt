# SPDX-License-Identifier: Apache-2.0
# kernels.algebra operator interface (CTX-K-LINOP): LinearOperator and its
# dense, banded, sparse and callback operators, sums, products, shifts and
# block operators, on the host and the device
# (include/imce/kernels/algebra/{linear,matrix,composite}_operators.h). The
# module is header-only and is found by the layer (cmake/ImceBuild.cmake);
# headers and tests/*_test.cc are added by imce_add_module(); this file
# adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with tests/ on the include path
#   CUDA build            with IMCE_RUNTIME_CUDA (foundation.runtime's
#                         option), each test target is built instead from
#                         tests/cuda/<name>_test.cu, which includes the same
#                         <name>_test.cc, compiled by nvcc; it requires the
#                         device (IMCE_OPERATOR_REQUIRE_DEVICE), and the test
#                         is registered again as
#                         imce.kernels.algebra.operator.<name>.cuda; both are
#                         labelled gpu (CODING_STANDARD 3.11)
#   imce.kernels.algebra.operator.no_exceptions
#                         the public headers compile with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.kernels.algebra.operator.docs
#                         Doxygen reports no warning for the public headers
#                         (the check of kernels.algebra,
#                         ../cmake/check_docs.cmake)
#   imce.kernels.algebra.operator.interface
#                         research/interfaces/operator.json names this
#                         module and context, and a probe compiled from it
#                         finds each header, type and function it lists
#                         (cmake/check_interface.cmake); the
#                         interface_mutant_* tests show the check refusing
#                         altered copies and passing the unchanged one
#
# The expected values of the tests are exact: tests/operator_test_support.h
# defines the matrices on small integers and evaluates every reference in
# 64-bit integer arithmetic.
imce_add_module()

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
     "^imce\\.kernels\\.algebra\\.operator\\.([A-Za-z0-9_+-]+)_test$")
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
        IMCE_OPERATOR_REQUIRE_DEVICE=1)
      target_compile_options("${_target}" PRIVATE
        $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=-Wall,-Wextra>)
      if(IMCE_WARNINGS_AS_ERRORS)
        target_compile_options("${_target}" PRIVATE
          $<$<COMPILE_LANGUAGE:CUDA>:-Werror=all-warnings -Xcompiler=-Werror>)
      endif()
      add_test(NAME "imce.kernels.algebra.operator.${_name}.cuda"
               COMMAND "${_target}")
      set_tests_properties("imce.kernels.algebra.operator.${_name}"
        "imce.kernels.algebra.operator.${_name}.cuda"
        PROPERTIES LABELS "kernels;gpu")
    endif()
  endif()
endforeach()

# Compiles a translation unit that includes the public headers and calls
# each public function with exceptions disabled; building it is the test.
add_library(imce_kernels_algebra_operator_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_kernels_algebra_operator_no_exceptions PRIVATE
  IMCE::kernels)
asc_target_enable_cxx20(TARGET imce_kernels_algebra_operator_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(
    TARGET imce_kernels_algebra_operator_no_exceptions AS_ERRORS)
else()
  asc_target_enable_warnings(
    TARGET imce_kernels_algebra_operator_no_exceptions)
endif()
target_compile_options(imce_kernels_algebra_operator_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_kernels_algebra_operator_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.kernels.algebra.operator.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_kernels_algebra_operator_no_exceptions)
set_tests_properties(imce.kernels.algebra.operator.no_exceptions PROPERTIES
  LABELS kernels)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.kernels.algebra.operator.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/check_docs.cmake")
  set_tests_properties(imce.kernels.algebra.operator.docs PROPERTIES
    LABELS "kernels;docs")
endif()

# operator.json against the headers, and the mutants the check refuses.
set(_interface_inputs
  "-DJSON=${PROJECT_SOURCE_DIR}/research/interfaces/operator.json"
  # imce_kernels carries the include directories of imce_foundation.
  "-DINCLUDES=$<JOIN:$<TARGET_PROPERTY:imce_kernels,INTERFACE_INCLUDE_DIRECTORIES>,|>"
  "-DCXX=${CMAKE_CXX_COMPILER}")
add_test(NAME imce.kernels.algebra.operator.interface
  COMMAND "${CMAKE_COMMAND}" ${_interface_inputs}
          "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/interface"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_interface.cmake")
set_tests_properties(imce.kernels.algebra.operator.interface PROPERTIES
  LABELS kernels)
# Each mutant names the texts its refusal must hold, separated by "&".
foreach(_mutant IN ITEMS
        "none|"
        "unknown_type|headers do not match&ChebyshevOperator"
        "unknown_function|headers do not match&MakeKroneckerOperator"
        "missing_header|headers do not match&imce/kernels/algebra/missing.h"
        "scalar_differs|scalars must be"
        "wrong_context|module and context"
        "missing_method|methods must be&CheckScale"
        "unknown_method|methods must be&Solve")
  string(REPLACE "|" ";" _parts "${_mutant}")
  list(GET _parts 0 _name)
  list(GET _parts 1 _expect)
  add_test(NAME "imce.kernels.algebra.operator.interface_mutant_${_name}"
    COMMAND "${CMAKE_COMMAND}" ${_interface_inputs}
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/interface_${_name}"
            "-DMUTANT=${_name}" "-DEXPECT=${_expect}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_interface_mutant.cmake")
  set_tests_properties("imce.kernels.algebra.operator.interface_mutant_${_name}"
    PROPERTIES LABELS kernels)
endforeach()
