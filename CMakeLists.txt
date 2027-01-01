# SPDX-License-Identifier: Apache-2.0
# IMCE: one CMake build of the four layer targets IMCE::foundation,
# IMCE::kernels, IMCE::solvers and IMCE::engine (ADR 0002, CTX-BUILD).
cmake_minimum_required(VERSION 3.25)
project(IMCE VERSION 0.1.0 LANGUAGES CXX)

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
  message(FATAL_ERROR "Build out of source, through a preset: "
                      "cmake --preset cpu-debug")
endif()

# The compilers of ADR 0002. The presets gcc-* and clang-* name the
# compiler (one build tree per preset and compiler):
#   cmake --preset gcc-debug     cmake --preset clang-release
# cpu-debug and cpu-release take it from CXX, in build/<preset>-<CXX>:
#   CXX=g++-15 cmake --preset cpu-debug     CXX=clang++-21 cmake --preset cpu-debug
# CMake reads CXX only when it first configures a build tree; a later CXX
# would be ignored silently and the old compiler kept, so a tree configured
# from CXX refuses a different CXX. A preset that names the compiler sets
# CMAKE_CXX_COMPILER, which takes precedence over CXX, and no check applies.
if(DEFINED ENV{CXX} AND NOT "$ENV{CXX}" STREQUAL "" AND NOT IMCE_PRESET_COMPILER)
  separate_arguments(_imce_env_cxx UNIX_COMMAND "$ENV{CXX}")
  list(GET _imce_env_cxx 0 _imce_env_cxx)
  find_program(_imce_env_cxx_path "${_imce_env_cxx}" NO_CACHE)
  if(NOT _imce_env_cxx_path)
    message(FATAL_ERROR "CXX is $ENV{CXX}, which is not an executable")
  endif()
  file(REAL_PATH "${_imce_env_cxx_path}" _imce_env_real)
  file(REAL_PATH "${CMAKE_CXX_COMPILER}" _imce_cached_real)
  if(NOT _imce_env_real STREQUAL _imce_cached_real)
    message(FATAL_ERROR "CXX is $ENV{CXX}, but this build tree uses "
                        "${CMAKE_CXX_COMPILER}; configure with --fresh")
  endif()
endif()
# The tidy check (ctest imce.build.tidy) runs IMCE_TIDY_JOBS clang-tidy
# processes at once. A new build tree takes its default from the
# environment variable IMCE_TIDY_JOBS (a whole number from 1 to 9999;
# anything else stops the configuration), else from the logical cores, so
# one setting limits every worktree on a machine:
#   IMCE_TIDY_JOBS=4 cmake --preset gcc-debug
# An existing tree keeps its value: change it with -DIMCE_TIDY_JOBS=<n> or
# --fresh (cmake/ImceTidyJobs.cmake). The result does not depend on it.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  set(_imce_min_major 15)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
  set(_imce_min_major 21)
else()
  message(FATAL_ERROR "ADR 0002 requires GCC 15 or Clang 21, found "
                      "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
endif()
if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS _imce_min_major)
  message(FATAL_ERROR "ADR 0002 requires ${CMAKE_CXX_COMPILER_ID} "
                      "${_imce_min_major} or later, found "
                      "${CMAKE_CXX_COMPILER_VERSION}; set CXX=g++-15 or "
                      "CXX=clang++-21 and configure with --fresh")
endif()

# A compiler cache, when one is installed (P10). It only launches the
# compiler: the command and its output are unchanged.
option(IMCE_COMPILER_CACHE "Launch the compilers through ccache or sccache when present" ON)
if(IMCE_COMPILER_CACHE AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
  find_program(IMCE_COMPILER_CACHE_PROGRAM NAMES ccache sccache)
  if(IMCE_COMPILER_CACHE_PROGRAM)
    set(CMAKE_CXX_COMPILER_LAUNCHER "${IMCE_COMPILER_CACHE_PROGRAM}")
    set(CMAKE_CUDA_COMPILER_LAUNCHER "${IMCE_COMPILER_CACHE_PROGRAM}")
  endif()
endif()

list(PREPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(ImceBuild)
include(CTest)
# The pinned CUDA toolchain of the CUDA build (cmake/cuda).
include(cuda/ImceCudaToolchain)
# Installation and export (cmake/package, CTX-F-PACKAGE), when present.
include("${PROJECT_SOURCE_DIR}/cmake/package/ImcePackage.cmake" OPTIONAL)

# The four layers of OS.md binding rule 6, stated here independently of
# IMCE_LAYER_ORDER: imce.build.layering fails unless exactly these exist in
# this order (A2), and each link probe checks its layer's index against it.
set(IMCE_REQUIRED_LAYERS foundation kernels solvers engine)
set(IMCE_LINK_PROBE_INDEX ON)
foreach(_layer IN LISTS IMCE_LAYER_ORDER)
  add_subdirectory("${_layer}")
endforeach()

if(BUILD_TESTING)
  # clang-format and clang-tidy are pinned to the compiler major of ADR 0002.
  find_program(IMCE_CLANG_FORMAT NAMES clang-format-21 REQUIRED)
  find_program(IMCE_CLANG_TIDY NAMES clang-tidy-21 REQUIRED)
  add_subdirectory(cmake/tests)
  # Test suites of later nodes, for example tests/architecture, are found by
  # their CMakeLists.txt, also when added after configuration.
  file(GLOB _suites CONFIGURE_DEPENDS RELATIVE "${PROJECT_SOURCE_DIR}"
    "${PROJECT_SOURCE_DIR}/tests/*/CMakeLists.txt")
  list(SORT _suites)
  # tests/<layer>/*_test.cc are registered by the layer itself.
  foreach(_suite IN LISTS _suites)
    get_filename_component(_dir "${_suite}" DIRECTORY)
    get_filename_component(_name "${_dir}" NAME)
    if(NOT _name IN_LIST IMCE_LAYER_ORDER)
      add_subdirectory("${_dir}")
    endif()
  endforeach()
endif()
