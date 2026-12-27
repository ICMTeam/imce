# SPDX-License-Identifier: Apache-2.0
# foundation/fft (CTX-F-FFT): the module foundation.fft, discrete Fourier
# transforms of complex and real arrays of rank 1 to 3 and any extents
# (fft.h) and discrete cosine and sine transforms of types I to IV
# (trig_transform.h), for float and double. The module is header-only;
# its kernels run through ParallelFor on the host and on the device, and
# it calls no vendor library. The module is found by the layer
# (cmake/ImceBuild.cmake); headers and tests/*_test.cc are added by
# imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with tests/ on the include path
#   CUDA build            with IMCE_RUNTIME_CUDA (foundation.runtime's
#                         option), each test target is built instead from
#                         tests/cuda/<name>_test.cu, which includes the same
#                         <name>_test.cc, compiled by nvcc; it requires the
#                         device (IMCE_FFT_REQUIRE_DEVICE), and the test is
#                         registered again as imce.foundation.fft.<name>.cuda;
#                         both are labelled gpu (CODING_STANDARD 3.11)
#   imce.foundation.fft.mixed.cuda
#                         CUDA build: one program of an nvcc translation unit
#                         (tests/cuda/fft_mixed.cu) and a host-compiled one
#                         (tests/fft_mixed_host.cc) using the same
#                         transforms; the nvcc transforms run on the device
#                         and agree with the host ones, and the host-compiled
#                         ones refuse the device
#   imce.foundation.fft.no_exceptions
#                         the public headers compile with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.foundation.fft.docs
#                         Doxygen reports no warning for the public headers,
#                         with foundation.core's check (registered when
#                         Doxygen is found, as there)
#
# The expected values of the tests are the defining sums of the transforms
# evaluated in long double, and exact transforms (tests/fft_test_support.h).
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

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
  if(_target MATCHES "^imce\\.foundation\\.fft\\.([A-Za-z0-9_+-]+)_test$")
    set(_name "${CMAKE_MATCH_1}")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    # The references are direct sums in long double: slow in debug builds.
    set_tests_properties("imce.foundation.fft.${_name}" PROPERTIES
      TIMEOUT 900)
    if(IMCE_RUNTIME_CUDA)
      set_property(TARGET "${_target}" PROPERTY SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/cuda/${_name}_test.cu")
      set_target_properties("${_target}" PROPERTIES
        CUDA_STANDARD 20 CUDA_STANDARD_REQUIRED ON CUDA_EXTENSIONS OFF
        CUDA_ARCHITECTURES "${CMAKE_CUDA_ARCHITECTURES}")
      target_compile_definitions("${_target}" PRIVATE
        IMCE_FFT_REQUIRE_DEVICE=1)
      target_compile_options("${_target}" PRIVATE
        $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=-Wall,-Wextra>)
      if(IMCE_WARNINGS_AS_ERRORS)
        target_compile_options("${_target}" PRIVATE
          $<$<COMPILE_LANGUAGE:CUDA>:-Werror=all-warnings -Xcompiler=-Werror>)
      endif()
      add_test(NAME "imce.foundation.fft.${_name}.cuda"
               COMMAND "${_target}")
      set_tests_properties("imce.foundation.fft.${_name}"
        "imce.foundation.fft.${_name}.cuda"
        PROPERTIES LABELS "foundation;gpu" TIMEOUT 900)
    endif()
  endif()
endforeach()

if(IMCE_RUNTIME_CUDA)
  add_executable(imce_foundation_fft_mixed
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/cuda/fft_mixed.cu"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/fft_mixed_host.cc")
  set_target_properties(imce_foundation_fft_mixed PROPERTIES
    CUDA_STANDARD 20 CUDA_STANDARD_REQUIRED ON CUDA_EXTENSIONS OFF
    CUDA_ARCHITECTURES "${CMAKE_CUDA_ARCHITECTURES}")
  target_link_libraries(imce_foundation_fft_mixed PRIVATE IMCE::foundation)
  target_include_directories(imce_foundation_fft_mixed PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/tests")
  asc_target_enable_cxx20(TARGET imce_foundation_fft_mixed)
  target_compile_options(imce_foundation_fft_mixed PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wpedantic>
    $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=-Wall,-Wextra>)
  if(IMCE_WARNINGS_AS_ERRORS)
    target_compile_options(imce_foundation_fft_mixed PRIVATE
      $<$<COMPILE_LANGUAGE:CXX>:-Werror>
      $<$<COMPILE_LANGUAGE:CUDA>:-Werror=all-warnings -Xcompiler=-Werror>)
  endif()
  add_test(NAME imce.foundation.fft.mixed.cuda
           COMMAND imce_foundation_fft_mixed)
  set_tests_properties(imce.foundation.fft.mixed.cuda PROPERTIES
    LABELS "foundation;gpu")
endif()

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_foundation_fft_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_foundation_fft_no_exceptions PRIVATE
  IMCE::foundation)
asc_target_enable_cxx20(TARGET imce_foundation_fft_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_foundation_fft_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_foundation_fft_no_exceptions)
endif()
target_compile_options(imce_foundation_fft_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_foundation_fft_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.foundation.fft.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_foundation_fft_no_exceptions)
set_tests_properties(imce.foundation.fft.no_exceptions PROPERTIES
  LABELS foundation)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.foundation.fft.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs" -DEXPECT=pass
            -P "${PROJECT_SOURCE_DIR}/foundation/core/cmake/check_docs.cmake")
  set_tests_properties(imce.foundation.fft.docs PROPERTIES
    LABELS "foundation;docs")
endif()
