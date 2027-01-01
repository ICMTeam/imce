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
# - refuses, once CMake has completed its determination of the CUDA
#   compiler (in CMake 4.4.4 and 4.5.1, read from their modules: its identification and
#   the extraction of the compiler's implicit information), a compiler that
#   CMake determined as another compiler than NVIDIA's nvcc or as a CUDA of
#   another major than the pinned nvcc in cmake/toolchain.json
#   (device.nvcc.version): "the CUDA build needs CUDA <major>
#   (cmake/toolchain.json, <pinned version>); CMake identified <id>
#   <version> (<compiler>)". The check is ImceCudaCheck.cmake, named as
#   CMAKE_USER_MAKE_RULES_OVERRIDE_CUDA: the first point at which IMCE code
#   runs after that determination (before CMake tests the compiler). It
#   reads CMake's own CMAKE_CUDA_COMPILER_ID and CMAKE_CUDA_COMPILER_VERSION
#   and does not select or run the compiler itself. When CMake cannot
#   complete the determination, the configuration ends with CMake's own
#   error and no IMCE diagnostic.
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
set(IMCE_CUDA_CHECK "${CMAKE_CURRENT_LIST_DIR}/ImceCudaCheck.cmake")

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

# At the end of the configuration: a layer enabled CUDA.
function(_imce_check_enabled_cuda)
  if(NOT CMAKE_CUDA_COMPILER)
    message(FATAL_ERROR "IMCE_RUNTIME_CUDA is ON, but no layer enabled CUDA")
  endif()
endfunction()

# Prepares a directory for enable_language(CUDA), in the caller's scope:
# names ImceCudaCheck.cmake as CMAKE_USER_MAKE_RULES_OVERRIDE_CUDA (any value
# the variable already has, a user's cache entry or a normal variable, even
# one naming ImceCudaCheck.cmake, is refused by name, not chained) and sets
# CMAKE_CUDA_FLAGS (imce_cuda_compat_flags()). Call it before
# enable_language(CUDA); the root calls it when IMCE_RUNTIME_CUDA is on.
macro(imce_cuda_setup)
  if(DEFINED CMAKE_USER_MAKE_RULES_OVERRIDE_CUDA OR
     DEFINED CACHE{CMAKE_USER_MAKE_RULES_OVERRIDE_CUDA})
    message(FATAL_ERROR "the CUDA build sets CMAKE_USER_MAKE_RULES_OVERRIDE_CUDA "
                        "itself (cmake/cuda/ImceCudaCheck.cmake); it is already "
                        "'${CMAKE_USER_MAKE_RULES_OVERRIDE_CUDA}'")
  endif()
  set(CMAKE_USER_MAKE_RULES_OVERRIDE_CUDA "${IMCE_CUDA_CHECK}")
  imce_cuda_compat_flags()
endmacro()

if(IMCE_RUNTIME_CUDA)
  imce_cuda_setup()
  cmake_language(DEFER DIRECTORY "${PROJECT_SOURCE_DIR}" CALL _imce_check_enabled_cuda)
endif()
