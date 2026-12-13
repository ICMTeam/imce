# SPDX-License-Identifier: Apache-2.0
# External consumer of one IMCE layer (CTX-ARCH-TESTS A2, R6). It adds the
# IMCE source tree as a subproject whose targets are built only on demand
# (EXCLUDE_FROM_ALL) and links its executable against the public target
# IMCE::<IMCE_CONSUMER_LAYER> alone. run_consumer.cmake configures it, builds
# only the consumer, runs it and checks that no layer above was built.
#
#   cmake -S consumer -B <dir> -DIMCE_SOURCE_DIR=<repository>
#         -DIMCE_CONSUMER_LAYER=<layer> -DBUILD_TESTING=OFF
#         [-DIMCE_CONSUMER_MUTANT=<name> -DIMCE_CONSUMER_ABOVE=<layer>]
cmake_minimum_required(VERSION 3.25)
project(imce_layer_consumer LANGUAGES CXX)

if(NOT IMCE_SOURCE_DIR OR NOT IMCE_CONSUMER_LAYER)
  message(FATAL_ERROR "Set IMCE_SOURCE_DIR and IMCE_CONSUMER_LAYER")
endif()
set(_source "${CMAKE_CURRENT_SOURCE_DIR}/${IMCE_CONSUMER_LAYER}_consumer.cc")
if(NOT EXISTS "${_source}")
  message(FATAL_ERROR "No consumer source for layer ${IMCE_CONSUMER_LAYER}")
endif()

add_subdirectory("${IMCE_SOURCE_DIR}" imce EXCLUDE_FROM_ALL)

add_executable(imce_layer_consumer "${_source}")
target_compile_features(imce_layer_consumer PRIVATE cxx_std_20)
set_target_properties(imce_layer_consumer PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(imce_layer_consumer PRIVATE -Wall -Wextra -Werror)
# The layer's public target and nothing else.
target_link_libraries(imce_layer_consumer PRIVATE
  "IMCE::${IMCE_CONSUMER_LAYER}")

# Deliberately wrong consumers, which run_consumer.cmake must reject; each
# reaches the layer above IMCE_CONSUMER_LAYER (given as IMCE_CONSUMER_ABOVE):
#   link_above   also links IMCE::<above>
#   include_above  also has <IMCE_SOURCE_DIR>/<above> as include directory
#   wp_include_above  passes it to the preprocessor as -Wp,-I<dir>
#   wl_libdir_above   passes it to the linker as -Wl,-L<dir>
if(IMCE_CONSUMER_MUTANT STREQUAL "link_above")
  target_link_libraries(imce_layer_consumer PRIVATE
    "IMCE::${IMCE_CONSUMER_ABOVE}")
elseif(IMCE_CONSUMER_MUTANT STREQUAL "include_above")
  target_include_directories(imce_layer_consumer PRIVATE
    "${IMCE_SOURCE_DIR}/${IMCE_CONSUMER_ABOVE}")
elseif(IMCE_CONSUMER_MUTANT STREQUAL "wp_include_above")
  target_compile_options(imce_layer_consumer PRIVATE
    "-Wp,-I${IMCE_SOURCE_DIR}/${IMCE_CONSUMER_ABOVE}")
elseif(IMCE_CONSUMER_MUTANT STREQUAL "wl_libdir_above")
  target_link_options(imce_layer_consumer PRIVATE
    "-Wl,-L${IMCE_SOURCE_DIR}/${IMCE_CONSUMER_ABOVE}")
elseif(IMCE_CONSUMER_MUTANT)
  message(FATAL_ERROR "Unknown IMCE_CONSUMER_MUTANT ${IMCE_CONSUMER_MUTANT}")
endif()
