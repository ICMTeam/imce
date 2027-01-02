# SPDX-License-Identifier: Apache-2.0
# Acceptance tests of CTX-DEPS (ADR 0003), a stand-alone project that uses
# cmake/dependencies as a consumer does:
#
#   cmake -S cmake/dependencies/tests -B build/dependencies -G Ninja \
#     -DCMAKE_CXX_COMPILER=g++-15
#   cmake --build build/dependencies && ctest --test-dir build/dependencies
#
# On a host without Internet access the tests take the pinned archives from
# a loopback HTTPS source (loopback_source.py; test harness only, lead
# decision of 2027-01-03), which runs the whole command:
#
#   python3 -I cmake/dependencies/tests/loopback_source.py \
#     --manifest docs/dependencies.json --source <archives> --work <new dir> -- \
#     sh -c 'cmake -S cmake/dependencies/tests -B build/dependencies ... \
#       -DIMCE_DEPENDENCY_MANIFEST="$IMCE_LOOPBACK_MANIFEST" \
#       -DCMAKE_TLS_CAINFO="$IMCE_LOOPBACK_CA" \
#       -DIMCE_DEPENDENCY_TRUNCATED_MANIFEST="$IMCE_LOOPBACK_TRUNCATED" && ...'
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
#   imce.dependencies.loopback          the loopback source itself (with it only)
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
# ADR 0003 against the checked-in manifest, also when the build takes its
# archives from a manifest copy (the loopback source below).
add_test(NAME imce.dependencies.manifest
         COMMAND Python3::Interpreter -I "${_check}"
                 "${_adr}" "${_root}/docs/dependencies.json")
add_test(NAME imce.dependencies.manifest_mutants
         COMMAND Python3::Interpreter -I "${_check}" --mutants
                 "${_adr}" "${_root}/docs/dependencies.json")

# With the loopback source (loopback_source.py: no Internet on the test
# host, lead decision of 2027-01-03) the configure names its manifest copy as
# IMCE_DEPENDENCY_MANIFEST, its certificate authority as CMAKE_TLS_CAINFO
# and its truncated manifest as IMCE_DEPENDENCY_TRUNCATED_MANIFEST; the copy
# must carry the pins of the checked-in manifest.
set(_loopback "")
if(IMCE_DEPENDENCY_TRUNCATED_MANIFEST OR CMAKE_TLS_CAINFO)
  if(NOT IMCE_DEPENDENCY_TRUNCATED_MANIFEST OR NOT CMAKE_TLS_CAINFO)
    message(FATAL_ERROR "set both CMAKE_TLS_CAINFO and "
                        "IMCE_DEPENDENCY_TRUNCATED_MANIFEST (loopback source), or neither")
  endif()
  file(READ "${IMCE_DEPENDENCY_MANIFEST}" _copy)
  string(JSON _copy_count LENGTH "${_copy}" engine)
  if(NOT _copy_count EQUAL _count)
    message(FATAL_ERROR "${IMCE_DEPENDENCY_MANIFEST}: ${_copy_count} engine entries, not "
                        "${_count} as in docs/dependencies.json")
  endif()
  foreach(_i RANGE ${_last})
    string(JSON _pin GET "${_manifest}" engine ${_i} sha256)
    string(JSON _copy_pin GET "${_copy}" engine ${_i} sha256)
    if(NOT _pin STREQUAL _copy_pin)
      message(FATAL_ERROR "${IMCE_DEPENDENCY_MANIFEST}: entry ${_i} is not pinned as in "
                          "docs/dependencies.json")
    endif()
  endforeach()
  set(_loopback "-DCAINFO=${CMAKE_TLS_CAINFO}"
                "-DTRUNCATED=${IMCE_DEPENDENCY_TRUNCATED_MANIFEST}")
endif()

add_test(NAME imce.dependencies.cache
         COMMAND "${CMAKE_COMMAND}"
                 "-DMODULE_DIR=${_cmake_dir}"
                 "-DMANIFEST=${IMCE_DEPENDENCY_MANIFEST}"
                 "-DCACHE=${IMCE_DEPENDENCY_CACHE}"
                 "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/cache-checks"
                 "-DGENERATOR=${CMAKE_GENERATOR}"
                 "-DCXX=${CMAKE_CXX_COMPILER}" ${_loopback}
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/check_cache.cmake")
set_tests_properties(imce.dependencies.cache PROPERTIES LABELS network)

# The loopback source's own guarantees: staged bytes served exactly, TLS
# refused without its authority, a request for any other file fails the run,
# the command's status passed on and the server stopped (check_loopback.py).
if(_loopback)
  add_test(NAME imce.dependencies.loopback
           COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/check_loopback.py"
                   "${CMAKE_CURRENT_SOURCE_DIR}/loopback_source.py"
                   "${_root}/docs/dependencies.json" "${IMCE_DEPENDENCY_CACHE}"
                   "${CMAKE_CURRENT_BINARY_DIR}/loopback-checks")
endif()
