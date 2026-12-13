# SPDX-License-Identifier: Apache-2.0
# foundation.runtime (CTX-F-RUNTIME): memory spaces, buffers, the device,
# ParallelFor/ParallelReduce/LinearCombination, Fence and explicit copies
# (ADR 0012). Sources, headers and tests/*_test.cc are added by
# imce_add_module(); this file adds:
#
#   IMCE_RUNTIME_CUDA     option, off by default: the CUDA build of this
#                         module. CUDA is enabled for this directory only;
#                         src/ calls the CUDA runtime API (compiled by the
#                         host compiler, linked with CUDA::cudart), and
#                         each test target is built instead from
#                         tests/cuda/<name>_test.cu, which includes the same
#                         <name>_test.cc, compiled by nvcc; it requires the
#                         device, and its tests are labelled gpu. Layers above cannot yet be compiled by
#                         nvcc: a project-wide CUDA build is a later node's.
#   GoogleTest            linked into every test of the module (ADR 0003)
#   imce.foundation.runtime.<name>.cuda
#                         in the CUDA build, each test again under the
#                         GPU-variant name, labelled gpu (CODING_STANDARD
#                         3.11)
#   imce.foundation.runtime.consumer.cuda
#                         in the CUDA build, a program linking only
#                         IMCE::foundation launches device work
#   imce.foundation.runtime.no_exceptions
#                         the public headers compile with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.foundation.runtime.interface and .interface_mutant_<name>
#                         research/interfaces/runtime.json matches the
#                         headers, and the check refuses each mutant
#   imce.foundation.runtime.docs
#                         Doxygen reports no warning for the public headers,
#                         with foundation.core's check (registered when
#                         Doxygen is found, as there)
imce_add_module()

option(IMCE_RUNTIME_CUDA "Build foundation.runtime and its tests with CUDA"
       OFF)
if(IMCE_RUNTIME_CUDA)
  if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES)
    set(CMAKE_CUDA_ARCHITECTURES 86)
  endif()
  enable_language(CUDA)
  find_package(CUDAToolkit REQUIRED)
  target_compile_definitions(imce_foundation PRIVATE IMCE_RUNTIME_CUDA=1)
  target_link_libraries(imce_foundation PUBLIC CUDA::cudart)
  # parallel.h holds IMCE_HOST_DEVICE lambdas, which nvcc accepts only with
  # --extended-lambda: a usage requirement of every CUDA consumer.
  target_compile_options(imce_foundation INTERFACE
    $<$<COMPILE_LANGUAGE:CUDA>:--extended-lambda>)
endif()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.foundation\\.runtime\\.([A-Za-z0-9_+-]+)_test$")
    set(_name "${CMAKE_MATCH_1}")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    if(IMCE_RUNTIME_CUDA)
      # The CUDA translation unit tests/cuda/<name>_test.cu includes the
      # same test source, <name>_test.cc, and replaces it in the target.
      set_property(TARGET "${_target}" PROPERTY SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/cuda/${_name}_test.cu")
      set_target_properties("${_target}" PROPERTIES
        CUDA_STANDARD 20 CUDA_STANDARD_REQUIRED ON CUDA_EXTENSIONS OFF
        CUDA_ARCHITECTURES "${CMAKE_CUDA_ARCHITECTURES}")
      target_compile_definitions("${_target}" PRIVATE
        IMCE_RUNTIME_REQUIRE_DEVICE=1)
      target_compile_options("${_target}" PRIVATE
        $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=-Wall,-Wextra>)
      if(IMCE_WARNINGS_AS_ERRORS)
        target_compile_options("${_target}" PRIVATE
          $<$<COMPILE_LANGUAGE:CUDA>:-Werror=all-warnings -Xcompiler=-Werror>)
      endif()
      # Both registrations of the test run on the device.
      add_test(NAME "imce.foundation.runtime.${_name}.cuda"
               COMMAND "${_target}")
      set_tests_properties("imce.foundation.runtime.${_name}"
        "imce.foundation.runtime.${_name}.cuda"
        PROPERTIES LABELS "foundation;gpu")
    endif()
  endif()
endforeach()

# In the CUDA build, a program compiled by nvcc that links only
# IMCE::foundation, with no compile option of its own, launches device
# work through parallel.h: the target carries what nvcc needs.
if(IMCE_RUNTIME_CUDA)
  add_executable(imce_foundation_runtime_cuda_consumer
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/cuda/consumer.cu")
  set_target_properties(imce_foundation_runtime_cuda_consumer PROPERTIES
    CUDA_STANDARD 20 CUDA_STANDARD_REQUIRED ON CUDA_EXTENSIONS OFF
    CUDA_ARCHITECTURES "${CMAKE_CUDA_ARCHITECTURES}")
  target_link_libraries(imce_foundation_runtime_cuda_consumer PRIVATE
    IMCE::foundation)
  add_test(NAME imce.foundation.runtime.consumer.cuda
           COMMAND imce_foundation_runtime_cuda_consumer)
  set_tests_properties(imce.foundation.runtime.consumer.cuda PROPERTIES
    LABELS "foundation;gpu")
endif()

# Compiles a translation unit that includes the layer's umbrella header and
# uses each public template with exceptions disabled; building it is the test.
add_library(imce_foundation_runtime_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_foundation_runtime_no_exceptions PRIVATE
  IMCE::foundation)
asc_target_enable_cxx20(TARGET imce_foundation_runtime_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_foundation_runtime_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_foundation_runtime_no_exceptions)
endif()
target_compile_options(imce_foundation_runtime_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_foundation_runtime_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.foundation.runtime.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_foundation_runtime_no_exceptions)
set_tests_properties(imce.foundation.runtime.no_exceptions PROPERTIES
  LABELS foundation)

# runtime.json against the headers (A3), and the mutants the check refuses.
set(_interface_inputs
  "-DJSON=${PROJECT_SOURCE_DIR}/research/interfaces/runtime.json"
  "-DEXECUTION=${PROJECT_SOURCE_DIR}/research/interfaces/execution.json"
  "-DINCLUDES=$<JOIN:$<TARGET_PROPERTY:imce_foundation,INTERFACE_INCLUDE_DIRECTORIES>,|>"
  "-DCXX=${CMAKE_CXX_COMPILER}")
add_test(NAME imce.foundation.runtime.interface
  COMMAND "${CMAKE_COMMAND}" ${_interface_inputs}
          "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/interface"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_interface.cmake")
set_tests_properties(imce.foundation.runtime.interface PROPERTIES
  LABELS foundation)
foreach(_mutant IN ITEMS
        "none|"
        "extra_space|headers do not match&number of memory spaces"
        "missing_space|headers do not match&number of memory spaces"
        "repeated_space|repeats 'host'"
        "unknown_primitive|headers do not match&Launch"
        "missing_annotation|annotations of runtime.json () differ from execution.json")
# Each mutant names the texts its refusal must hold, separated by "&": the
# probe's refusal says "the headers do not match", the comparison with
# execution.json "differ from execution.json".
  string(REPLACE "|" ";" _parts "${_mutant}")
  list(GET _parts 0 _name)
  list(GET _parts 1 _expect)
  add_test(NAME "imce.foundation.runtime.interface_mutant_${_name}"
    COMMAND "${CMAKE_COMMAND}" ${_interface_inputs}
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/interface_${_name}"
            "-DMUTANT=${_name}" "-DEXPECT=${_expect}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_interface_mutant.cmake")
  set_tests_properties("imce.foundation.runtime.interface_mutant_${_name}"
    PROPERTIES LABELS foundation)
endforeach()

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.foundation.runtime.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs" -DEXPECT=pass
            -P "${PROJECT_SOURCE_DIR}/foundation/core/cmake/check_docs.cmake")
  set_tests_properties(imce.foundation.runtime.docs PROPERTIES
    LABELS "foundation;docs")
endif()
