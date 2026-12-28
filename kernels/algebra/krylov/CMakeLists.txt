# SPDX-License-Identifier: Apache-2.0
# kernels.algebra Krylov solvers (CTX-K-KRYLOV): PCG, MINRES, SYMMLQ,
# GMRES(m), flexible GMRES, BiCGSTAB, BiCGSTAB(l), CGS and TFQMR on the
# operator interface, with left and right preconditioning, relative and
# absolute criteria judged on the true residual, and breakdown reporting,
# on the host and the device (include/imce/kernels/algebra/krylov.h). The
# module is header-only and is found by the layer (cmake/ImceBuild.cmake);
# headers and tests/*_test.cc are added by imce_add_module(); this file
# adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with tests/ on the include path
#   CUDA build            with IMCE_RUNTIME_CUDA (foundation.runtime's
#                         option), the device test target is built instead
#                         from tests/cuda/device_test.cu, which includes the
#                         same device_test.cc, compiled by nvcc; it requires
#                         the device (IMCE_KRYLOV_REQUIRE_DEVICE), and the
#                         test is registered again as
#                         imce.kernels.algebra.krylov.device.cuda; both are
#                         labelled gpu (CODING_STANDARD 3.11). The other
#                         tests run on the host in every build.
#   TIMEOUT 1800          for existing_cg (conjugate gradients on meshes of
#                         up to 4096 cells and the replayed benchmark C
#                         integrations), which also reads the test helpers
#                         of kernels/time/semidiscrete (include path and
#                         IMCE_SEMIDISCRETE_REPOSITORY) and is compiled with
#                         -ffp-contract=off
#   imce.kernels.algebra.krylov.breakdown_cases
#                         tests/references/breakdown_cases.py checks the
#                         exact breakdown cases of breakdown_test.cc in
#                         rational arithmetic (no IMCE code)
#   imce.kernels.algebra.krylov.no_exceptions
#                         the public header compiles with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.kernels.algebra.krylov.docs
#                         Doxygen reports no warning for the public header
#                         (the check of kernels.algebra,
#                         ../cmake/check_docs.cmake)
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
     "^imce\\.kernels\\.algebra\\.krylov\\.([A-Za-z0-9_+-]+)_test$")
    set(_name "${CMAKE_MATCH_1}")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    if(IMCE_RUNTIME_CUDA AND _name STREQUAL "device")
      set_property(TARGET "${_target}" PROPERTY SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/cuda/${_name}_test.cu")
      set_target_properties("${_target}" PROPERTIES
        CUDA_STANDARD 20 CUDA_STANDARD_REQUIRED ON CUDA_EXTENSIONS OFF
        CUDA_ARCHITECTURES "${CMAKE_CUDA_ARCHITECTURES}")
      target_compile_definitions("${_target}" PRIVATE
        IMCE_KRYLOV_REQUIRE_DEVICE=1)
      target_compile_options("${_target}" PRIVATE
        $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=-Wall,-Wextra>)
      if(IMCE_WARNINGS_AS_ERRORS)
        target_compile_options("${_target}" PRIVATE
          $<$<COMPILE_LANGUAGE:CUDA>:-Werror=all-warnings -Xcompiler=-Werror>)
      endif()
      add_test(NAME "imce.kernels.algebra.krylov.${_name}.cuda"
               COMMAND "${_target}")
      set_tests_properties("imce.kernels.algebra.krylov.${_name}"
        "imce.kernels.algebra.krylov.${_name}.cuda"
        PROPERTIES LABELS "kernels;gpu")
    endif()
  endif()
endforeach()

set_tests_properties(imce.kernels.algebra.krylov.existing_cg PROPERTIES
  TIMEOUT 1800)
# existing_cg replays the benchmark C integrations of kernels.time.semidiscrete
# with its test helpers (tests/c_problem.h, read where they are, not
# copied), which find benchmarks/ under the repository; its replay is
# compared bit for bit with IntegrateImex(), so no contraction into fused
# multiply-adds may differ between the two (CI builds for x86-64-v3).
target_include_directories(imce.kernels.algebra.krylov.existing_cg_test PRIVATE
  "${PROJECT_SOURCE_DIR}/kernels/time/semidiscrete/tests")
target_compile_definitions(imce.kernels.algebra.krylov.existing_cg_test PRIVATE
  "IMCE_SEMIDISCRETE_REPOSITORY=\"${PROJECT_SOURCE_DIR}\"")
target_compile_options(imce.kernels.algebra.krylov.existing_cg_test PRIVATE
  -ffp-contract=off)

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
add_test(NAME imce.kernels.algebra.krylov.breakdown_cases
  COMMAND $<TARGET_FILE:Python3::Interpreter> -I
          "${CMAKE_CURRENT_SOURCE_DIR}/tests/references/breakdown_cases.py")
set_tests_properties(imce.kernels.algebra.krylov.breakdown_cases PROPERTIES
  LABELS kernels)

# Compiles a translation unit that includes the layer's umbrella header and
# instantiates SolveKrylov() with exceptions disabled; building it is the
# test.
add_library(imce_kernels_algebra_krylov_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_kernels_algebra_krylov_no_exceptions PRIVATE
  IMCE::kernels)
asc_target_enable_cxx20(TARGET imce_kernels_algebra_krylov_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(
    TARGET imce_kernels_algebra_krylov_no_exceptions AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_kernels_algebra_krylov_no_exceptions)
endif()
target_compile_options(imce_kernels_algebra_krylov_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_kernels_algebra_krylov_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.kernels.algebra.krylov.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_kernels_algebra_krylov_no_exceptions)
set_tests_properties(imce.kernels.algebra.krylov.no_exceptions PROPERTIES
  LABELS kernels)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.kernels.algebra.krylov.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/check_docs.cmake")
  set_tests_properties(imce.kernels.algebra.krylov.docs PROPERTIES
    LABELS "kernels;docs")
endif()
