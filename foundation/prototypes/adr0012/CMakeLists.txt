# SPDX-License-Identifier: Apache-2.0
# ADR 0012 conformance prototypes. In the IMCE build this directory is a
# foundation module that builds and tests the prototypes CPU-only, with the
# project's warning policy. Configured on its own it can also compile them
# with CUDA:
#   cmake -S foundation/prototypes/adr0012 -B <dir> -G Ninja \
#     -DIMCE_ADR0012_CUDA=ON -DCMAKE_CUDA_HOST_COMPILER=<device host compiler of cmake/toolchain.json> \
#     "-DCMAKE_CUDA_FLAGS=-Xcompiler=-include,<repository>/cmake/cuda/imce_cuda12_glibc_compat.h"
# (the compatibility header that CUDA 12 needs with glibc 2.41 or later, as the
# IMCE CUDA presets pass it).
# The sources in upper/ stand for a layer above foundation; with CUDA they
# are compiled by nvcc yet contain no vendor code (checked by
# check_upper.cmake).
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  cmake_minimum_required(VERSION 3.25)
  project(imce_adr0012 LANGUAGES CXX)
  option(IMCE_ADR0012_CUDA "Compile the prototypes with CUDA" OFF)
  if(IMCE_ADR0012_CUDA)
    if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES)
      set(CMAKE_CUDA_ARCHITECTURES 86)
    endif()
    enable_language(CUDA)
  endif()
  enable_testing()
  set(_standalone TRUE)
else()
  set(IMCE_ADR0012_CUDA OFF)
  set(_standalone FALSE)
endif()

set(_sources
  "${CMAKE_CURRENT_SOURCE_DIR}/src/exec.cc"
  "${CMAKE_CURRENT_SOURCE_DIR}/upper/forward_difference.cc"
  "${CMAKE_CURRENT_SOURCE_DIR}/upper/gather.cc"
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/prototypes_test.cc")
add_executable(imce_adr0012_prototypes ${_sources})
target_include_directories(imce_adr0012_prototypes PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/upper")
target_compile_features(imce_adr0012_prototypes PRIVATE cxx_std_20)
if(_standalone)
  target_compile_options(imce_adr0012_prototypes PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wpedantic -Werror>)
else()
  _imce_apply_policy(imce_adr0012_prototypes PRIVATE)
endif()

set(_args "")
if(IMCE_ADR0012_CUDA)
  set_source_files_properties(${_sources} PROPERTIES LANGUAGE CUDA)
  target_compile_definitions(imce_adr0012_prototypes PRIVATE
    IMCE_ADR0012_CUDA=1)
  target_compile_options(imce_adr0012_prototypes PRIVATE
    $<$<COMPILE_LANGUAGE:CUDA>:--extended-lambda -Werror=all-warnings
    -Xcompiler=-Wall,-Wextra>)
  set_target_properties(imce_adr0012_prototypes PROPERTIES
    CUDA_STANDARD 20 CUDA_STANDARD_REQUIRED ON)
  set(_args --require-device)
endif()

add_test(NAME imce.foundation.prototypes.adr0012
         COMMAND imce_adr0012_prototypes ${_args})
add_test(NAME imce.foundation.prototypes.adr0012.upper_is_vendor_free
         COMMAND "${CMAKE_COMMAND}"
                 "-DDIR=${CMAKE_CURRENT_SOURCE_DIR}/upper"
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/check_upper.cmake")
# In the IMCE build, research/interfaces/execution.json must match the
# execution interface the prototype exports (checked by compiling a probe)
# and ADR 0012's Decision items 1-3. Each mutant shows the check refuses one
# kind of mismatch; "none" shows the copied inputs pass unchanged.
if(NOT _standalone)
  set(_interface_inputs
      "-DJSON=${PROJECT_SOURCE_DIR}/research/interfaces/execution.json"
      "-DINCLUDE=${CMAKE_CURRENT_SOURCE_DIR}/include"
      "-DADR=${PROJECT_SOURCE_DIR}/docs/decisions/0012-hybrid-execution.md"
      "-DCXX=${CMAKE_CXX_COMPILER}")
  add_test(NAME imce.foundation.prototypes.adr0012.interface_matches
           COMMAND "${CMAKE_COMMAND}" ${_interface_inputs}
                   "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/interface"
                   -P "${CMAKE_CURRENT_SOURCE_DIR}/check_interface.cmake")
  foreach(_mutant IN ITEMS
          "none|"
          "detail_primitive|primitive 'CheckSpaces'"
          "nested_primitive|primitives.5. 'detail::CheckSpaces' is not a plain identifier"
          "type_primitive|primitive 'Buffer' is a type"
          "object_primitive|primitive 'BlockSize' is a type"
          "type_template_primitive|primitive 'Box' is a type"
          "value_template_primitive|primitive 'Tile' is a type"
          "object_list|no primitives"
          "empty_space|memory_spaces.0. '' is not a plain identifier"
          "empty_primitive|primitives.0. '' is not a plain identifier"
          "empty_annotation|annotations.0. '' is not a plain identifier"
          "comment_annotation|annotation 'IMCE_FAKE' is not defined"
          "disabled_annotation|annotation 'IMCE_HOST_DEVICE' does not expand"
          "typo_annotation|annotation 'IMCE_HOST_DEVICE' does not expand"
          "decision_history|rule item 3 differs"
          "fenced_history|rule item 3 differs"
          "tilde_history|rule item 3 differs"
          "indented_history|rule item 3 differs"
          "spaced_heading|2 Decision sections"
          "semicolon_heading|rule item 3 differs"
          "eof_heading|2 Decision sections")
    string(REPLACE "|" ";" _mutant "${_mutant}")
    list(GET _mutant 0 _name)
    list(GET _mutant 1 _regex)
    add_test(NAME imce.foundation.prototypes.adr0012.interface_mutant_${_name}
             COMMAND "${CMAKE_COMMAND}" ${_interface_inputs}
                     "-DMUTATION=${_name}" "-DREGEX=${_regex}"
                     "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/interface-mutants"
                     "-DCHECK=${CMAKE_CURRENT_SOURCE_DIR}/check_interface.cmake"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/check_interface_mutant.cmake")
  endforeach()
endif()

# The check refuses each kind of vendor code: for one fixture per kind it
# must fail and list exactly the lines marked "// refused", so each fixture
# is refused for its own violation (check_upper_fixture.cmake).
foreach(_kind IN ITEMS vendor_header toolkit_header nv_header quoted_header
                       comment_include range_comment block_comment_end
                       string_literal raw_string digit_separator
                       runtime_call runtime_call_2d
                       profiler_call launch annotation grid_constant)
  add_test(NAME imce.foundation.prototypes.adr0012.upper_check_refuses_${_kind}
           COMMAND "${CMAKE_COMMAND}"
                   "-DDIR=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/${_kind}"
                   "-DCHECK=${CMAKE_CURRENT_SOURCE_DIR}/check_upper.cmake"
                   -P "${CMAKE_CURRENT_SOURCE_DIR}/check_upper_fixture.cmake")
endforeach()
