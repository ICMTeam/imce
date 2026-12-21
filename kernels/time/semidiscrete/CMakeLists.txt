# SPDX-License-Identifier: Apache-2.0
# kernels.time.semidiscrete (CTX-K-SEMIDISCRETE): IMEX Euler and ARS(2,2,2)
# for u' = -A u + g(t) + E(t, u) with A symmetric tridiagonal, direct or
# conjugate-gradient stage solves and the record of their residuals
# (include/imce/kernels/time/imex.h). Its tests include the observed
# orders and the algebraic residual control on benchmark C, with the
# operator of kernels.space.semidiscrete.
# The module is header-only and is found by the layer (cmake/ImceBuild.cmake);
# headers and tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with IMCE_SEMIDISCRETE_REPOSITORY, the repository
#                         root, for the frozen references of
#                         benchmarks/references/C
#   TIMEOUT 900           for the two benchmark C tests
#   imce.kernels.time.semidiscrete.no_exceptions
#                         the public header compiles with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.kernels.time.semidiscrete.docs
#                         Doxygen reports no warning for the public header
#                         (the check of kernels.time, ../cmake/check_docs.cmake)
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.kernels\\.time\\.semidiscrete\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_compile_definitions("${_target}" PRIVATE
      "IMCE_SEMIDISCRETE_REPOSITORY=\"${PROJECT_SOURCE_DIR}\"")
  endif()
endforeach()

# The benchmark C tests integrate meshes of up to 32768 cells and run
# conjugate gradients to tight tolerances: about 5 s in a release build and
# 110 s in a debug build on the development host, above the default 60 s.
set_tests_properties(imce.kernels.time.semidiscrete.c_orders
                     imce.kernels.time.semidiscrete.c_algebra
                     PROPERTIES TIMEOUT 900)

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_kernels_time_semidiscrete_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_kernels_time_semidiscrete_no_exceptions PRIVATE
  IMCE::kernels)
asc_target_enable_cxx20(TARGET imce_kernels_time_semidiscrete_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_kernels_time_semidiscrete_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_kernels_time_semidiscrete_no_exceptions)
endif()
target_compile_options(imce_kernels_time_semidiscrete_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_kernels_time_semidiscrete_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.kernels.time.semidiscrete.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_kernels_time_semidiscrete_no_exceptions)
set_tests_properties(imce.kernels.time.semidiscrete.no_exceptions PROPERTIES
  LABELS kernels)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.kernels.time.semidiscrete.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/check_docs.cmake")
  set_tests_properties(imce.kernels.time.semidiscrete.docs PROPERTIES
    LABELS "kernels;docs")
endif()
