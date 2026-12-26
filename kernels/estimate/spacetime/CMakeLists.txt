# SPDX-License-Identifier: Apache-2.0
# kernels.estimate.spacetime (CTX-K-ESTIMATE-SPACETIME): the coupled
# space-time error estimate under independent refinement of space and time,
# and its control (include/imce/kernels/estimate/spacetime.h). Its tests
# report the effectivity of the estimate and count the false successes and
# failures of the control on benchmark C.
# The module is header-only and is found by the layer (cmake/ImceBuild.cmake);
# headers and tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with IMCE_SPACETIME_REPOSITORY, the repository
#                         root, for the frozen references of
#                         benchmarks/references/C
#   TIMEOUT 1200          for the benchmark C test
#   imce.kernels.estimate.spacetime.no_exceptions
#                         the public header compiles with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.kernels.estimate.spacetime.docs
#                         Doxygen reports no warning for the public header
#                         (the check of kernels.estimate,
#                         ../cmake/check_docs.cmake)
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.kernels\\.estimate\\.spacetime\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_compile_definitions("${_target}" PRIVATE
      "IMCE_SPACETIME_REPOSITORY=\"${PROJECT_SOURCE_DIR}\"")
  endif()
endforeach()

# The benchmark C test integrates on up to a few thousand cells and steps
# for many cases: seconds in cpu-release and 20 to 40 times longer in
# cpu-debug.
set_tests_properties(imce.kernels.estimate.spacetime.reference
                     PROPERTIES TIMEOUT 1200)

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_kernels_estimate_spacetime_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_kernels_estimate_spacetime_no_exceptions PRIVATE
  IMCE::kernels)
asc_target_enable_cxx20(TARGET imce_kernels_estimate_spacetime_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(
    TARGET imce_kernels_estimate_spacetime_no_exceptions AS_ERRORS)
else()
  asc_target_enable_warnings(
    TARGET imce_kernels_estimate_spacetime_no_exceptions)
endif()
target_compile_options(imce_kernels_estimate_spacetime_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_kernels_estimate_spacetime_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.kernels.estimate.spacetime.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_kernels_estimate_spacetime_no_exceptions)
set_tests_properties(imce.kernels.estimate.spacetime.no_exceptions PROPERTIES
  LABELS kernels)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.kernels.estimate.spacetime.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/check_docs.cmake")
  set_tests_properties(imce.kernels.estimate.spacetime.docs PROPERTIES
    LABELS "kernels;docs")
endif()
