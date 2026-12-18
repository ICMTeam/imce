# SPDX-License-Identifier: Apache-2.0
# engine.select (CTX-E-SELECT-ODE): rule-based selection of an ODE method
# and a number of steps from a frozen error rule and work weights.
# Headers, src/*.cc and tests/*_test.cc are added by imce_add_module(); this
# file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with IMCE_SELECT_REPOSITORY, the repository root,
#                         for the method cards, benchmark A,
#                         calibration/ode_rule.json and
#                         research/interfaces/select.json
#   imce.engine.select.calibration
#                         calibration/fit_ode_rule.py --check: the frozen
#                         rule and src/ode_rule.inc are what the fit of the
#                         calibration split of benchmark A gives
#   imce.engine.select.no_exceptions
#                         the public header compiles with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.engine.select.docs
#                         Doxygen reports no warning for the public header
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
  if(_target MATCHES "^imce\\.engine\\.select\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_compile_definitions("${_target}" PRIVATE
      "IMCE_SELECT_REPOSITORY=\"${PROJECT_SOURCE_DIR}\"")
  endif()
endforeach()

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
add_test(NAME imce.engine.select.calibration
  COMMAND Python3::Interpreter -I -B
          "${CMAKE_CURRENT_SOURCE_DIR}/calibration/fit_ode_rule.py" --check)
set_tests_properties(imce.engine.select.calibration PROPERTIES
  LABELS engine)

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_engine_select_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_engine_select_no_exceptions PRIVATE IMCE::engine)
asc_target_enable_cxx20(TARGET imce_engine_select_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_engine_select_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_engine_select_no_exceptions)
endif()
target_compile_options(imce_engine_select_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_engine_select_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.engine.select.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_engine_select_no_exceptions)
set_tests_properties(imce.engine.select.no_exceptions PROPERTIES
  LABELS engine)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.engine.select.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_docs.cmake")
  set_tests_properties(imce.engine.select.docs PROPERTIES
    LABELS "engine;docs")
endif()
