# SPDX-License-Identifier: Apache-2.0
# foundation.metering profiling (CTX-F-PERF): scoped regions, counters,
# host and device memory per request and trace export (profiler.h), and the
# harness of the performance benchmarks (benchmark.h). The sources, headers
# and tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003)
#   imce_benchmarks       the benchmark suite of benchmarks/performance, one
#                         case per kernel family of the foundation layer;
#                         built with the tests, not installed
#   imce.foundation.metering.profile.benchmarks
#                         runs every case of the suite once on small
#                         problems (--size=small --repetitions=1
#                         --warmup=0) and checks each result against its
#                         independent value; it measures nothing
#   imce.foundation.metering.profile.locales
#                         a fixture of .benchmark: builds the de_DE locale
#                         (decimal separator ',') with foundation.io's
#                         script, for the test that the result file ignores
#                         the numeric locale
#   imce.foundation.metering.profile.no_exceptions
#                         the public headers compile with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.foundation.metering.profile.docs
#                         Doxygen reports no warning for the public headers
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES
     "^imce\\.foundation\\.metering\\.profile\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
  endif()
endforeach()

# The locale of the test that the result file ignores the numeric locale:
# de_DE (decimal separator ','), built into the build tree with localedef
# by foundation.io's script, as foundation.io does for its JSON test;
# without localedef or the locale sources the test skips itself.
find_program(IMCE_LOCALEDEF NAMES localedef)
set(_locale_sources /usr/share/i18n/locales)
if(IMCE_LOCALEDEF AND EXISTS "${_locale_sources}/de_DE")
  set(_locales "${CMAKE_CURRENT_BINARY_DIR}/locales")
  add_test(NAME imce.foundation.metering.profile.locales
    COMMAND "${CMAKE_COMMAND}" "-DLOCALEDEF=${IMCE_LOCALEDEF}"
            "-DDIR=${_locales}" -DNAMES=de_DE
            -P "${PROJECT_SOURCE_DIR}/foundation/io/cmake/make_locales.cmake")
  set_tests_properties(imce.foundation.metering.profile.locales PROPERTIES
    FIXTURES_SETUP imce_foundation_metering_profile_locales
    LABELS foundation)
  set_tests_properties(imce.foundation.metering.profile.benchmark PROPERTIES
    FIXTURES_REQUIRED imce_foundation_metering_profile_locales
    ENVIRONMENT "LOCPATH=${_locales};IMCE_PROFILE_TEST_LOCALE=de_DE.UTF-8")
endif()

# The replaced operator new of the profiler test, which counts allocations,
# is a translation unit of its own (tests/support).
target_sources(imce.foundation.metering.profile.profiler_test PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/support/allocation_counter.cc")

set(_suite "${PROJECT_SOURCE_DIR}/benchmarks/performance")
file(GLOB _suite_sources CONFIGURE_DEPENDS "${_suite}/*.cc")
add_executable(imce_benchmarks ${_suite_sources})
target_link_libraries(imce_benchmarks PRIVATE IMCE::foundation)
asc_target_enable_cxx20(TARGET imce_benchmarks)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_benchmarks AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_benchmarks)
endif()
get_property(_multi GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(_multi)
  set(_build_type "$<CONFIG>")
else()
  set(_build_type "${CMAKE_BUILD_TYPE}")
endif()
target_compile_definitions(imce_benchmarks PRIVATE
  "IMCE_BENCHMARK_BUILD_TYPE=\"${_build_type}\""
  "IMCE_BENCHMARK_CXX_FLAGS=\"${CMAKE_CXX_FLAGS}\"")
add_test(NAME imce.foundation.metering.profile.benchmarks
  COMMAND imce_benchmarks --size=small --repetitions=1 --warmup=0)
set_tests_properties(imce.foundation.metering.profile.benchmarks PROPERTIES
  LABELS foundation TIMEOUT 300)

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_foundation_metering_profile_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_foundation_metering_profile_no_exceptions PRIVATE
  IMCE::foundation)
asc_target_enable_cxx20(TARGET imce_foundation_metering_profile_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(
    TARGET imce_foundation_metering_profile_no_exceptions AS_ERRORS)
else()
  asc_target_enable_warnings(
    TARGET imce_foundation_metering_profile_no_exceptions)
endif()
target_compile_options(imce_foundation_metering_profile_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_foundation_metering_profile_no_exceptions
  PROPERTIES EXCLUDE_FROM_ALL ON)
add_test(NAME imce.foundation.metering.profile.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_foundation_metering_profile_no_exceptions)
set_tests_properties(imce.foundation.metering.profile.no_exceptions
  PROPERTIES LABELS foundation)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.foundation.metering.profile.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs" -DEXPECT=pass
            -P "${PROJECT_SOURCE_DIR}/foundation/core/cmake/check_docs.cmake")
  set_tests_properties(imce.foundation.metering.profile.docs PROPERTIES
    LABELS "foundation;docs")
endif()
