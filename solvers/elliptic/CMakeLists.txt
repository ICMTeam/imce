# SPDX-License-Identifier: Apache-2.0
# solvers.elliptic (CTX-S-ELLIPTIC): the 1D periodic diffusion problem of
# benchmark B and its Solve(model, strategy, context, solution) with a fine
# and a homogenised strategy, each reporting the error evidence of every
# quantity of interest. The module is header-only; headers and
# tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with IMCE_ELLIPTIC_REPOSITORY, the repository
#                         root, for the frozen references of
#                         benchmarks/references/B
#   -ffp-contract=off     for imce.solvers.elliptic.solve_test (see below)
#   imce.solvers.elliptic.no_exceptions
#                         the public headers compile with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.solvers.elliptic.docs
#                         Doxygen reports no warning for the public headers
#                         (cmake/check_docs.cmake; registered when Doxygen is
#                         found, as foundation.core's check)
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.solvers\\.elliptic\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_compile_definitions("${_target}" PRIVATE
      "IMCE_ELLIPTIC_REPOSITORY=\"${PROJECT_SOURCE_DIR}\"")
  endif()
endforeach()

# The reference test solves benchmark B on meshes of up to 16384 cells for
# three periods and both strategies: about 1 s in cpu-release and 20 to 40
# times longer in cpu-debug.
set_tests_properties(imce.solvers.elliptic.reference
                     PROPERTIES TIMEOUT 600)

# solve_test compares Solve() with SolveElliptic() and its recovery called
# directly, bit for bit: the same arithmetic, inlined into two contexts.
# Where the target has FMA (the GCC of the CI image targets x86-64-v3) the
# compiler may contract a multiply and add into one rounding in one context
# and not in the other, so this test compiles without contraction; it is
# not a fast-math flag and changes no rounding of a single operation.
target_compile_options(imce.solvers.elliptic.solve_test PRIVATE
  -ffp-contract=off)

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_solvers_elliptic_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_solvers_elliptic_no_exceptions PRIVATE
  IMCE::solvers)
asc_target_enable_cxx20(TARGET imce_solvers_elliptic_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_solvers_elliptic_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_solvers_elliptic_no_exceptions)
endif()
target_compile_options(imce_solvers_elliptic_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_solvers_elliptic_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.solvers.elliptic.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_solvers_elliptic_no_exceptions)
set_tests_properties(imce.solvers.elliptic.no_exceptions PROPERTIES
  LABELS solvers)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.solvers.elliptic.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_docs.cmake")
  set_tests_properties(imce.solvers.elliptic.docs PROPERTIES
    LABELS "solvers;docs")
endif()
