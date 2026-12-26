# SPDX-License-Identifier: Apache-2.0
# solvers.evolution (CTX-S-EVOLUTION): the reaction-diffusion problem of
# benchmark C and SolveReactionDiffusion(), with its time integration on the
# host (kernels.time) or resident on the device (foundation.runtime's
# ParallelFor), every copy between the spaces counted. The module is
# header-only; headers and tests/*_test.cc are added by imce_add_module();
# this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with IMCE_EVOLUTION_REPOSITORY, the repository
#                         root, for the frozen references of
#                         benchmarks/references/B and C and the declaration
#                         research/interfaces/parity-evolution.json
#   CUDA build            with IMCE_RUNTIME_CUDA (foundation.runtime's
#                         option), each test target is built instead from
#                         tests/cuda/<name>_test.cu, which includes the same
#                         <name>_test.cc, compiled by nvcc; it requires the
#                         device (IMCE_EVOLUTION_REQUIRE_DEVICE), and the
#                         test is registered again as
#                         imce.solvers.evolution.<name>.cuda; both are
#                         labelled gpu (CODING_STANDARD 3.11)
#   imce.solvers.evolution.no_exceptions
#                         the public headers compile with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.solvers.evolution.docs
#                         Doxygen reports no warning for the public headers
#                         (cmake/check_docs.cmake; registered when Doxygen is
#                         found, as foundation.core's check)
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
  if(_target MATCHES "^imce\\.solvers\\.evolution\\.([A-Za-z0-9_+-]+)_test$")
    set(_name "${CMAKE_MATCH_1}")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_compile_definitions("${_target}" PRIVATE
      "IMCE_EVOLUTION_REPOSITORY=\"${PROJECT_SOURCE_DIR}\"")
    if(IMCE_RUNTIME_CUDA)
      set_property(TARGET "${_target}" PROPERTY SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/cuda/${_name}_test.cu")
      set_target_properties("${_target}" PROPERTIES
        CUDA_STANDARD 20 CUDA_STANDARD_REQUIRED ON CUDA_EXTENSIONS OFF
        CUDA_ARCHITECTURES "${CMAKE_CUDA_ARCHITECTURES}")
      target_compile_definitions("${_target}" PRIVATE
        IMCE_EVOLUTION_REQUIRE_DEVICE=1)
      # nvcc reports #2810 ("ignoring return value type with nodiscard
      # attribute") for an assignment to a Status, whose class is
      # [[nodiscard]], as in kernels.space's elliptic.h, which this module
      # includes; host compilers do not warn there. Only that diagnostic is
      # suppressed, so that -Werror=all-warnings keeps every other one.
      target_compile_options("${_target}" PRIVATE
        $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=-Wall,-Wextra>
        $<$<COMPILE_LANGUAGE:CUDA>:-diag-suppress=2810>)
      if(IMCE_WARNINGS_AS_ERRORS)
        target_compile_options("${_target}" PRIVATE
          $<$<COMPILE_LANGUAGE:CUDA>:-Werror=all-warnings -Xcompiler=-Werror>)
      endif()
      add_test(NAME "imce.solvers.evolution.${_name}.cuda"
               COMMAND "${_target}")
      set_tests_properties("imce.solvers.evolution.${_name}"
        "imce.solvers.evolution.${_name}.cuda"
        PROPERTIES LABELS "solvers;gpu")
    endif()
  endif()
endforeach()

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_solvers_evolution_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_solvers_evolution_no_exceptions PRIVATE
  IMCE::solvers)
asc_target_enable_cxx20(TARGET imce_solvers_evolution_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_solvers_evolution_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_solvers_evolution_no_exceptions)
endif()
target_compile_options(imce_solvers_evolution_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_solvers_evolution_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.solvers.evolution.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_solvers_evolution_no_exceptions)
set_tests_properties(imce.solvers.evolution.no_exceptions PROPERTIES
  LABELS solvers)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.solvers.evolution.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_docs.cmake")
  set_tests_properties(imce.solvers.evolution.docs PROPERTIES
    LABELS "solvers;docs")
endif()
