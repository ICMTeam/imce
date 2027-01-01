# SPDX-License-Identifier: Apache-2.0
# The pinned CUDA toolchain of the CUDA build (ADR 0002, CTX-BUILD; M1
# layer-end change: CUDA 12). Included by the root CMakeLists.txt before the
# layers. With IMCE_RUNTIME_CUDA on (the CUDA build, foundation.runtime's
# option; the presets cuda-gcc-*), it
#
# - force-includes imce_cuda12_glibc_compat.h into every CUDA compilation,
#   CMake's identification of the CUDA compiler included
#   (imce_cuda_compat_flags(): -Xcompiler=-include,<header> first in
#   CMAKE_CUDA_FLAGS, before the layers enable CUDA; a compile option would
#   not reach the identification, which then fails on glibc 2.41 or later):
#   CUDA 12's math header and glibc 2.41 or later declare six functions
#   differently (see the header);
# - refuses, at the end of the configuration, a CUDA compiler whose major
#   version is not the major of the pinned nvcc in cmake/toolchain.json
#   (device.nvcc.version): "the CUDA build needs CUDA <major> (cmake/toolchain.json);
#   <compiler> is CUDA <version>". The compiler is the one the layers
#   enabled (CMAKE_CUDA_COMPILER), so the check sees what the build uses.
#
# The CUDA host compiler is the preset's CMAKE_CUDA_HOST_COMPILER (g++-14:
# CUDA 12 accepts GCC up to 14), while the C++ compiler of every layer stays
# the one of the CPU builds.
include_guard(GLOBAL)

file(READ "${CMAKE_CURRENT_LIST_DIR}/../toolchain.json" _imce_pins)
string(JSON IMCE_PINNED_NVCC GET "${_imce_pins}" device nvcc version)
string(REGEX MATCH "^[0-9]+" IMCE_PINNED_CUDA_MAJOR "${IMCE_PINNED_NVCC}")
if(IMCE_PINNED_CUDA_MAJOR STREQUAL "")
  message(FATAL_ERROR "cmake/toolchain.json: device.nvcc '${IMCE_PINNED_NVCC}' "
                      "is not a version")
endif()
set(IMCE_CUDA_COMPAT_HEADER "${CMAKE_CURRENT_LIST_DIR}/imce_cuda12_glibc_compat.h")
set(IMCE_CUDA_COMPAT_FLAG "-Xcompiler=-include,${IMCE_CUDA_COMPAT_HEADER}")

# Sets CMAKE_CUDA_FLAGS in the caller's scope to the compatibility include
# followed by the CUDA flags the user gave: the cache entry when there is
# one (a configured tree), else the CUDAFLAGS environment variable, which
# CMake would otherwise have used (a new tree). Call it before
# enable_language(CUDA).
macro(imce_cuda_compat_flags)
  if(DEFINED CACHE{CMAKE_CUDA_FLAGS})
    set(_imce_cuda_user_flags "$CACHE{CMAKE_CUDA_FLAGS}")
  else()
    set(_imce_cuda_user_flags "$ENV{CUDAFLAGS}")
  endif()
  string(STRIP "${IMCE_CUDA_COMPAT_FLAG} ${_imce_cuda_user_flags}" CMAKE_CUDA_FLAGS)
  unset(_imce_cuda_user_flags)
endmacro()

# Fails unless the CUDA compiler <compiler> reports CUDA of the pinned major.
function(imce_check_cuda_major compiler)
  execute_process(COMMAND "${compiler}" --version
                  OUTPUT_VARIABLE _out ERROR_VARIABLE _out RESULT_VARIABLE _rc)
  string(REGEX MATCH "release ([0-9]+)\\.([0-9]+)" _release "${_out}")
  if(NOT _rc EQUAL 0 OR _release STREQUAL "")
    message(FATAL_ERROR "the CUDA build needs CUDA ${IMCE_PINNED_CUDA_MAJOR} "
                        "(cmake/toolchain.json); ${compiler} reports no CUDA release")
  endif()
  if(NOT CMAKE_MATCH_1 STREQUAL IMCE_PINNED_CUDA_MAJOR)
    message(FATAL_ERROR "the CUDA build needs CUDA ${IMCE_PINNED_CUDA_MAJOR} "
                        "(cmake/toolchain.json); ${compiler} is CUDA "
                        "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}")
  endif()
endfunction()

function(_imce_check_enabled_cuda)
  if(NOT CMAKE_CUDA_COMPILER)
    message(FATAL_ERROR "IMCE_RUNTIME_CUDA is ON, but no layer enabled CUDA")
  endif()
  imce_check_cuda_major("${CMAKE_CUDA_COMPILER}")
endfunction()

if(IMCE_RUNTIME_CUDA)
  imce_cuda_compat_flags()
  cmake_language(DEFER DIRECTORY "${PROJECT_SOURCE_DIR}" CALL _imce_check_enabled_cuda)
endif()
