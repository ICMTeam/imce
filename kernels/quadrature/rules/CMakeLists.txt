# SPDX-License-Identifier: Apache-2.0
# kernels.quadrature.rules (CTX-K-QUAD-2): the full quadrature rule set under
# include/imce/kernels/quadrature/: CubatureRule (cubature_rule.h); Gauss-
# Jacobi, -Hermite, -Laguerre, -Lobatto and -Radau rules (gauss_rules.h);
# Newton-Cotes, Clenshaw-Curtis and Gauss-Kronrod rules (interval_rules.h)
# with adaptive integration (adaptive.h); tensor and Smolyak rules
# (product_rules.h); simplex rules (simplex_rules.h); sphere rules
# (sphere_rules.h); Monte Carlo and quasi-Monte Carlo (sampling.h); and
# Richardson extrapolation with Romberg integration (richardson.h).
# The module is header-only and is found by the layer (cmake/ImceBuild.cmake);
# headers and tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003)
#   imce.kernels.quadrature.rules.reference
#                         tests/reference/make_reference.py --check: the
#                         committed reference header equals the script's
#                         output
#   imce.kernels.quadrature.rules.no_exceptions
#                         the public headers compile with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.kernels.quadrature.rules.docs
#                         Doxygen reports no warning for the public headers
#                         (the check of kernels.quadrature,
#                         ../cmake/check_docs.cmake)
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES
     "^imce\\.kernels\\.quadrature\\.rules\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
  endif()
endforeach()

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
add_test(NAME imce.kernels.quadrature.rules.reference
  COMMAND Python3::Interpreter -I
          "${CMAKE_CURRENT_SOURCE_DIR}/tests/reference/make_reference.py"
          --check)
set_tests_properties(imce.kernels.quadrature.rules.reference PROPERTIES
  LABELS kernels)

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_kernels_quadrature_rules_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_kernels_quadrature_rules_no_exceptions PRIVATE
  IMCE::kernels)
asc_target_enable_cxx20(TARGET imce_kernels_quadrature_rules_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_kernels_quadrature_rules_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_kernels_quadrature_rules_no_exceptions)
endif()
target_compile_options(imce_kernels_quadrature_rules_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_kernels_quadrature_rules_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.kernels.quadrature.rules.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_kernels_quadrature_rules_no_exceptions)
set_tests_properties(imce.kernels.quadrature.rules.no_exceptions PROPERTIES
  LABELS kernels)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.kernels.quadrature.rules.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/check_docs.cmake")
  set_tests_properties(imce.kernels.quadrature.rules.docs PROPERTIES
    LABELS "kernels;docs")
endif()
