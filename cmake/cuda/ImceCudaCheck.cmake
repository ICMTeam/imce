# SPDX-License-Identifier: Apache-2.0
# The CUDA compiler check of the CUDA build (CTX-BUILD, M1 layer-end change).
# cmake/cuda/ImceCudaToolchain.cmake names this file as
# CMAKE_USER_MAKE_RULES_OVERRIDE_CUDA, so CMake includes it inside
# enable_language(CUDA) once it has completed its determination of the
# compiler (identification and implicit information) and before it tests
# it: the first point at which IMCE code runs after that determination. It fails unless CMake identified NVIDIA's nvcc of the major of
# the pinned nvcc in cmake/toolchain.json (device.nvcc.version). It reads
# only what CMake identified; it selects and runs nothing.
file(READ "${CMAKE_CURRENT_LIST_DIR}/../toolchain.json" _imce_check_pins)
string(JSON _imce_check_pinned GET "${_imce_check_pins}" device nvcc version)
string(REGEX MATCH "^[0-9]+" _imce_check_major "${_imce_check_pinned}")
string(REGEX MATCH "^[0-9]+" _imce_check_found_major "${CMAKE_CUDA_COMPILER_VERSION}")
if(NOT CMAKE_CUDA_COMPILER_ID STREQUAL "NVIDIA" OR _imce_check_major STREQUAL "" OR
   NOT _imce_check_found_major STREQUAL _imce_check_major)
  message(FATAL_ERROR "the CUDA build needs CUDA ${_imce_check_major} "
                      "(cmake/toolchain.json, ${_imce_check_pinned}); CMake identified "
                      "${CMAKE_CUDA_COMPILER_ID} ${CMAKE_CUDA_COMPILER_VERSION} "
                      "(${CMAKE_CUDA_COMPILER})")
endif()
unset(_imce_check_pins)
unset(_imce_check_pinned)
unset(_imce_check_major)
unset(_imce_check_found_major)
