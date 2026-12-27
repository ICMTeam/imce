# SPDX-License-Identifier: Apache-2.0
# engine.run adapter (CTX-E-ADAPTER): the solver family adapter, RunFamily()
# driving any family through four operations and one work-count type, and
# the relaxation ODE registered through it (include/imce/engine/run/
# adapter.h). It is a module below engine.run, found by the layer
# (cmake/ImceBuild.cmake); src/*.cc, headers and tests/*_test.cc are added
# by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with IMCE_ADAPTER_REPOSITORY, the repository root,
#                         for the method cards, benchmark A and the frozen
#                         rule
#   TIMEOUT 900           for the parity test, which runs every request
#                         twice (RunOde() and RunFamily())
#   imce.engine.run.adapter.no_exceptions
#                         the public header compiles with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.engine.run.adapter.docs
#                         Doxygen reports no warning for the public header
#                         (the check of engine.run, ../cmake/check_docs.cmake)
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.engine\\.run\\.adapter\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_compile_definitions("${_target}" PRIVATE
      "IMCE_ADAPTER_REPOSITORY=\"${PROJECT_SOURCE_DIR}\"")
  endif()
endforeach()

# The parity test runs about 700 requests twice; about 20 s in a release
# build, several times more in a debug build, above the default 60 s.
set_tests_properties(imce.engine.run.adapter.ode_parity PROPERTIES
                     TIMEOUT 900)

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_engine_run_adapter_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_engine_run_adapter_no_exceptions PRIVATE
  IMCE::engine)
asc_target_enable_cxx20(TARGET imce_engine_run_adapter_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_engine_run_adapter_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_engine_run_adapter_no_exceptions)
endif()
target_compile_options(imce_engine_run_adapter_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_engine_run_adapter_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.engine.run.adapter.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_engine_run_adapter_no_exceptions)
set_tests_properties(imce.engine.run.adapter.no_exceptions PROPERTIES
  LABELS engine)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.engine.run.adapter.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/check_docs.cmake")
  set_tests_properties(imce.engine.run.adapter.docs PROPERTIES
    LABELS "engine;docs")
endif()
