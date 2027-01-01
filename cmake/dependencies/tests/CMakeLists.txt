# SPDX-License-Identifier: Apache-2.0
# Acceptance tests of CTX-DEPS (ADR 0003), a stand-alone project that uses
# cmake/dependencies as a consumer does:
#
#   cmake -S cmake/dependencies/tests -B build/dependencies -G Ninja \
#     -DCMAKE_CXX_COMPILER=g++-15
#   cmake --build build/dependencies && ctest --test-dir build/dependencies
#
# With -DIMCE_DEPENDENCIES_CUDA=ON -DCMAKE_CUDA_HOST_COMPILER=g++-14 the
# consumer test is compiled by nvcc (CUDA build), with the CUDA toolchain of
# the IMCE CUDA build (cmake/cuda, ADR 0002 as amended on 2027-01-01): a
# CUDA compiler of another major than the pinned one is refused, and the
# glibc compatibility header is force-included. Tests:
#
#   imce.dependencies.consumer          the pinned libraries build, link and
#                                       report their pinned versions (A2)
#   imce.dependencies.manifest          ADR 0003 and docs/dependencies.json
#                                       list the same libraries (A1)
#   imce.dependencies.manifest_mutants  that check refuses each mutant
#   imce.dependencies.cache             offline and cache behaviour (A2)
#   imce.dependencies.tidy              clang-tidy 21 under the repository's
#                                       .clang-tidy accepts the consumer test,
#                                       which the IMCE presets do not compile
#   imce.dependencies.tidy_mutant       and reports a seeded violation
#                                       (CPU builds only)
cmake_minimum_required(VERSION 3.25)
project(imce_dependencies_tests LANGUAGES CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(IMCE_DEPENDENCIES_CUDA "Compile the consumer test with nvcc" OFF)
if(IMCE_DEPENDENCIES_CUDA)
  if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES)
    set(CMAKE_CUDA_ARCHITECTURES 86)
  endif()
  include("${CMAKE_CURRENT_SOURCE_DIR}/../../cuda/ImceCudaToolchain.cmake")
  imce_cuda_setup()
  enable_language(CUDA)
endif()
enable_testing()

cmake_path(GET CMAKE_CURRENT_SOURCE_DIR PARENT_PATH _module_dir)
cmake_path(GET _module_dir PARENT_PATH _cmake_dir)
cmake_path(GET _cmake_dir PARENT_PATH _root)
list(PREPEND CMAKE_MODULE_PATH "${_cmake_dir}")
include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
imce_dependency(nlohmann_json)

# The pins, read here from the checked-in manifest, independently of what
# imce_dependency() selected and reports.
file(READ "${_root}/docs/dependencies.json" _manifest)
string(JSON _count LENGTH "${_manifest}" engine)
math(EXPR _last "${_count} - 1")
foreach(_i RANGE ${_last})
  string(JSON _name GET "${_manifest}" engine ${_i} name)
  string(JSON _version GET "${_manifest}" engine ${_i} version)
  string(TOUPPER "${_name}" _upper)
  set("_pinned_${_upper}" "${_version}")
endforeach()
foreach(_upper IN ITEMS GOOGLETEST NLOHMANN_JSON)
  if(NOT _pinned_${_upper})
    message(FATAL_ERROR "docs/dependencies.json has no engine pin for ${_upper}")
  endif()
endforeach()
# The compiler CMake configured, which the test compares with the one the
# preprocessor reports (family and major version). Under nvcc the
# preprocessor reports the CUDA host compiler (g++-14 with g++-15 as the C++
# compiler, ADR 0002), which CMake identifies on its own.
set(_cxx_id "${CMAKE_CXX_COMPILER_ID}")
set(_cxx_version "${CMAKE_CXX_COMPILER_VERSION}")
if(IMCE_DEPENDENCIES_CUDA)
  set(_cxx_id "${CMAKE_CUDA_HOST_COMPILER_ID}")
  set(_cxx_version "${CMAKE_CUDA_HOST_COMPILER_VERSION}")
  if(NOT _cxx_id OR NOT _cxx_version)
    message(FATAL_ERROR "CMake did not identify the CUDA host compiler")
  endif()
endif()
string(REGEX MATCH "^[0-9]+" _cxx_major "${_cxx_version}")
# The version GoogleTest's own source declares.
FetchContent_GetProperties(GoogleTest SOURCE_DIR _gtest_source)
file(STRINGS "${_gtest_source}/CMakeLists.txt" _line
     REGEX "^set\\(GOOGLETEST_VERSION [0-9.]+\\)$")
string(REGEX REPLACE "^set\\(GOOGLETEST_VERSION ([0-9.]+)\\)$" "\\1"
       _gtest_source_version "${_line}")

set(_test "${CMAKE_CURRENT_SOURCE_DIR}/consumer_test.cc")
add_executable(imce_dependencies_consumer "${_test}")
target_link_libraries(imce_dependencies_consumer PRIVATE
  GTest::gtest_main nlohmann_json::nlohmann_json)
target_compile_features(imce_dependencies_consumer PRIVATE cxx_std_20)
set_target_properties(imce_dependencies_consumer PROPERTIES
  CXX_EXTENSIONS OFF)
target_compile_definitions(imce_dependencies_consumer PRIVATE
  "IMCE_PINNED_GOOGLETEST=\"${_pinned_GOOGLETEST}\""
  "IMCE_PINNED_NLOHMANN_JSON=\"${_pinned_NLOHMANN_JSON}\""
  "IMCE_SOURCE_GOOGLETEST=\"${_gtest_source_version}\""
  "IMCE_EXPECT_CXX_ID=\"${_cxx_id}\""
  "IMCE_EXPECT_CXX_MAJOR=${_cxx_major}")
target_compile_options(imce_dependencies_consumer PRIVATE
  $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wpedantic -Werror>)
if(IMCE_DEPENDENCIES_CUDA)
  set_source_files_properties("${_test}" PROPERTIES LANGUAGE CUDA)
  set_target_properties(imce_dependencies_consumer PROPERTIES
    CUDA_STANDARD 20 CUDA_STANDARD_REQUIRED ON CUDA_EXTENSIONS OFF)
  target_compile_definitions(imce_dependencies_consumer PRIVATE
    IMCE_EXPECT_NVCC=1)
  target_compile_options(imce_dependencies_consumer PRIVATE
    $<$<COMPILE_LANGUAGE:CUDA>:-Werror=all-warnings
    -Xcompiler=-Wall,-Wextra>)
else()
  target_compile_definitions(imce_dependencies_consumer PRIVATE
    IMCE_EXPECT_NVCC=0)
endif()
add_test(NAME imce.dependencies.consumer COMMAND imce_dependencies_consumer)

# The IMCE presets' tidy check analyses only the sources they compile; this
# project's source is analysed here, with this project's compile commands.
# nvcc's commands are not clang's, so the CUDA build leaves this out.
if(NOT IMCE_DEPENDENCIES_CUDA)
  find_program(IMCE_CLANG_TIDY NAMES clang-tidy-21 REQUIRED)
  set(_tidy "${IMCE_CLANG_TIDY}" --quiet "--config-file=${_root}/.clang-tidy"
            -p "${CMAKE_BINARY_DIR}" "${_test}")
  add_test(NAME imce.dependencies.tidy COMMAND ${_tidy})
  add_test(NAME imce.dependencies.tidy_mutant
           COMMAND ${_tidy} --extra-arg=-DIMCE_TIDY_MUTANT)
  set_tests_properties(imce.dependencies.tidy_mutant PROPERTIES
    PASS_REGULAR_EXPRESSION
    "consumer_test\\.cc:[0-9]+:[0-9]+: error: implicit conversion 'int' -> 'bool' \\[readability-implicit-bool-conversion")
endif()

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
set(_check "${CMAKE_CURRENT_SOURCE_DIR}/check_manifest.py")
set(_adr "${_root}/docs/decisions/0003-third-party-libraries.md")
add_test(NAME imce.dependencies.manifest
         COMMAND Python3::Interpreter -I "${_check}"
                 "${_adr}" "${IMCE_DEPENDENCY_MANIFEST}")
add_test(NAME imce.dependencies.manifest_mutants
         COMMAND Python3::Interpreter -I "${_check}" --mutants
                 "${_adr}" "${IMCE_DEPENDENCY_MANIFEST}")

add_test(NAME imce.dependencies.cache
         COMMAND "${CMAKE_COMMAND}"
                 "-DMODULE_DIR=${_cmake_dir}"
                 "-DMANIFEST=${IMCE_DEPENDENCY_MANIFEST}"
                 "-DCACHE=${IMCE_DEPENDENCY_CACHE}"
                 "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/cache-checks"
                 "-DGENERATOR=${CMAKE_GENERATOR}"
                 "-DCXX=${CMAKE_CXX_COMPILER}"
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/check_cache.cmake")
set_tests_properties(imce.dependencies.cache PROPERTIES LABELS network)
