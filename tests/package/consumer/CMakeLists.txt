# SPDX-License-Identifier: Apache-2.0
# Consumer of an IMCE installation or source tree (CTX-F-PACKAGE A1). Its
# executable includes the four umbrella headers, links IMCE::engine and
# calls a function of each layer and the JSON reader and writer of
# foundation.io.
#
#   find_package: cmake -S consumer -B <dir> -DIMCE_CONSUMER_MODE=find_package
#                       -DCMAKE_PREFIX_PATH=<prefix>
#   subdirectory: cmake -S consumer -B <dir> -DIMCE_CONSUMER_MODE=subdirectory
#                       -DIMCE_SOURCE_DIR=<repository>
#                       [-DCMAKE_PROJECT_IMCE_INCLUDE=<ImcePackage.cmake>]
cmake_minimum_required(VERSION 3.25)
project(imce_package_consumer LANGUAGES CXX)

if(IMCE_CONSUMER_MODE STREQUAL "find_package")
  find_package(IMCE 0.1 REQUIRED COMPONENTS foundation kernels solvers engine)
elseif(IMCE_CONSUMER_MODE STREQUAL "subdirectory")
  add_subdirectory("${IMCE_SOURCE_DIR}" imce EXCLUDE_FROM_ALL)
else()
  message(FATAL_ERROR "Set IMCE_CONSUMER_MODE to find_package or subdirectory")
endif()

add_executable(imce_package_consumer consumer.cc)
target_compile_features(imce_package_consumer PRIVATE cxx_std_20)
set_target_properties(imce_package_consumer PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(imce_package_consumer PRIVATE -Wall -Wextra -Werror)
target_link_libraries(imce_package_consumer PRIVATE IMCE::engine)
install(TARGETS imce_package_consumer RUNTIME DESTINATION bin)
