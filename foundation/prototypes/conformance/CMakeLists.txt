# SPDX-License-Identifier: Apache-2.0
# foundation.prototypes.conformance (CTX-CUDA-PROTO): the two conformance
# prototypes of ADR 0012 item 7 on foundation.runtime, written in upper/ as
# code of a layer above foundation, and the test that they agree with their
# oracles and between the memory spaces within the tolerance that
# research/interfaces/parity-proto.json declares. tests/*_test.cc are added
# by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003)
#   parity_declared.h     generated into the build tree from
#                         parity-proto.json (memory_spaces, tolerance,
#                         oracles, within_tolerance); the configuration is
#                         repeated when the file changes and fails when it
#                         lacks one of these entries
#   CUDA build            with IMCE_RUNTIME_CUDA (foundation.runtime's
#                         option), each test target is built instead from
#                         tests/cuda/<name>_test.cu, which includes the same
#                         <name>_test.cc, compiled by nvcc; it requires the
#                         device, and the test is registered again as
#                         imce.foundation.prototypes.conformance.<name>.cuda;
#                         both are labelled gpu (CODING_STANDARD 3.11)
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

# The declaration the tests read: parity-proto.json as constants.
set(_json "${PROJECT_SOURCE_DIR}/research/interfaces/parity-proto.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_json}")
file(READ "${_json}" _parity)

# Reads one entry; a missing entry or one of another JSON type stops the
# configuration.
function(_imce_parity_get out type)
  string(JSON _type ERROR_VARIABLE _error TYPE "${_parity}" ${ARGN})
  if(_error OR NOT _type STREQUAL type)
    list(JOIN ARGN "/" _path)
    message(FATAL_ERROR "parity-proto.json: /${_path} must be a ${type}")
  endif()
  string(JSON _value GET "${_parity}" ${ARGN})
  set("${out}" "${_value}" PARENT_SCOPE)
endfunction()

# The elements of a JSON array of the given element type, as a C++
# initializer list (strings quoted).
function(_imce_parity_list out type)
  _imce_parity_get(_unused ARRAY ${ARGN})
  string(JSON _length LENGTH "${_parity}" ${ARGN})
  set(_items "")
  if(_length GREATER 0)
    math(EXPR _last "${_length} - 1")
    foreach(_i RANGE ${_last})
      _imce_parity_get(_item "${type}" ${ARGN} ${_i})
      if(type STREQUAL "STRING")
        list(APPEND _items "\"${_item}\"")
      else()
        list(APPEND _items "${_item}")
      endif()
    endforeach()
  endif()
  list(JOIN _items ", " _joined)
  set("${out}" "${_joined}" PARENT_SCOPE)
endfunction()

_imce_parity_list(IMCE_PARITY_SPACES STRING memory_spaces)
_imce_parity_get(IMCE_PARITY_TOLERANCE NUMBER tolerance absolute)
_imce_parity_get(IMCE_PARITY_WITHIN BOOLEAN within_tolerance)
_imce_parity_get(_id_a STRING prototypes 0 id)
_imce_parity_get(_id_b STRING prototypes 1 id)
if(NOT _id_a STREQUAL "A" OR NOT _id_b STREQUAL "B")
  message(FATAL_ERROR "parity-proto.json: /prototypes must list A, then B")
endif()
_imce_parity_list(IMCE_PARITY_ORACLE_A NUMBER prototypes 0 oracle)
_imce_parity_list(IMCE_PARITY_ORACLE_B NUMBER prototypes 1 oracle)
if(IMCE_PARITY_WITHIN)
  set(IMCE_PARITY_WITHIN true)
else()
  set(IMCE_PARITY_WITHIN false)
endif()
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/parity_declared.h.in"
               "${CMAKE_CURRENT_BINARY_DIR}/generated/parity_declared.h" @ONLY)

if(IMCE_RUNTIME_CUDA)
  # This directory is configured before foundation/runtime, which enables
  # CUDA for its own directory.
  if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES)
    set(CMAKE_CUDA_ARCHITECTURES 86)
  endif()
  enable_language(CUDA)
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES
     "^imce\\.foundation\\.prototypes\\.conformance\\.([A-Za-z0-9_+-]+)_test$")
    set(_name "${CMAKE_MATCH_1}")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/upper" "${CMAKE_CURRENT_SOURCE_DIR}/tests"
      "${CMAKE_CURRENT_BINARY_DIR}/generated")
    if(IMCE_RUNTIME_CUDA)
      set_property(TARGET "${_target}" PROPERTY SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/cuda/${_name}_test.cu")
      set_target_properties("${_target}" PROPERTIES
        CUDA_STANDARD 20 CUDA_STANDARD_REQUIRED ON CUDA_EXTENSIONS OFF
        CUDA_ARCHITECTURES "${CMAKE_CUDA_ARCHITECTURES}")
      target_compile_definitions("${_target}" PRIVATE
        IMCE_CONFORMANCE_REQUIRE_DEVICE=1)
      target_compile_options("${_target}" PRIVATE
        $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=-Wall,-Wextra>)
      if(IMCE_WARNINGS_AS_ERRORS)
        target_compile_options("${_target}" PRIVATE
          $<$<COMPILE_LANGUAGE:CUDA>:-Werror=all-warnings -Xcompiler=-Werror>)
      endif()
      add_test(NAME "imce.foundation.prototypes.conformance.${_name}.cuda"
               COMMAND "${_target}")
      set_tests_properties("imce.foundation.prototypes.conformance.${_name}"
        "imce.foundation.prototypes.conformance.${_name}.cuda"
        PROPERTIES LABELS "foundation;gpu")
    endif()
  endif()
endforeach()
