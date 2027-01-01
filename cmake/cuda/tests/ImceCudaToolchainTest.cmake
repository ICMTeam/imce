# SPDX-License-Identifier: Apache-2.0
# Script of the imce.build.cuda.* tests (CTX-BUILD, M1 layer-end change).
#
#   cmake -DSTEP=inert -DCXX=<compiler> -DSOURCE=<repository> -DWORK=<dir> -P <this>
#     compiles cmake/cuda/tests/compat_inert.cc with the CUDA compatibility
#     header force-included (-include) and runs it.
#   cmake -DSTEP=major -DVERSION_LINE=<text> -DSOURCE=<repository> -DWORK=<dir> -P <this>
#     writes a fake CUDA compiler whose --version prints VERSION_LINE and
#     runs the check of cmake/cuda/ImceCudaToolchain.cmake on it.
#   cmake -DSTEP=flags -DSOURCE=<repository> -DWORK=<dir> -P <this>
#     checks the CUDA flags imce_cuda_compat_flags() sets: the include of the
#     header first, then the user's flags from the cache entry, else from
#     CUDAFLAGS, else nothing.
#
# The pinned major is stated here from ADR 0002 (CUDA 12), independently of
# cmake/toolchain.json, and must equal what the module read from that file.
cmake_minimum_required(VERSION 3.25)
set(_adr_major 12)
file(MAKE_DIRECTORY "${WORK}")

if(STEP STREQUAL "inert")
  execute_process(
    COMMAND "${CXX}" -std=c++20 -Wall -Wextra -Werror
            -include "${SOURCE}/cmake/cuda/imce_cuda12_glibc_compat.h"
            "${SOURCE}/cmake/cuda/tests/compat_inert.cc" -o "${WORK}/compat_inert"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "compat_inert.cc did not compile with the header:\n${_out}")
  endif()
  execute_process(COMMAND "${WORK}/compat_inert" RESULT_VARIABLE _rc
                  OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
  message("${_out}")
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "compat_inert failed (exit ${_rc})")
  endif()
elseif(STEP STREQUAL "major")
  include("${SOURCE}/cmake/cuda/ImceCudaToolchain.cmake")
  if(NOT IMCE_PINNED_CUDA_MAJOR STREQUAL _adr_major)
    message(FATAL_ERROR "cmake/toolchain.json pins CUDA ${IMCE_PINNED_CUDA_MAJOR}, "
                        "ADR 0002 CUDA ${_adr_major}")
  endif()
  set(_fake "${WORK}/nvcc")
  file(WRITE "${_fake}" "#!/bin/sh\nprintf '%s\\n' 'nvcc: NVIDIA (R) Cuda compiler driver' '${VERSION_LINE}'\n")
  file(CHMOD "${_fake}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  imce_check_cuda_major("${_fake}")
  message("CUDA ${_adr_major} accepted: ${VERSION_LINE}")
elseif(STEP STREQUAL "flags")
  include("${SOURCE}/cmake/cuda/ImceCudaToolchain.cmake")
  set(_inc "-Xcompiler=-include,${SOURCE}/cmake/cuda/imce_cuda12_glibc_compat.h")
  function(expect_flags what expected)
    imce_cuda_compat_flags()
    if(NOT CMAKE_CUDA_FLAGS STREQUAL expected)
      message(FATAL_ERROR "${what}: CMAKE_CUDA_FLAGS is '${CMAKE_CUDA_FLAGS}', "
                          "expected '${expected}'")
    endif()
  endfunction()
  unset(ENV{CUDAFLAGS})
  expect_flags("no user flags" "${_inc}")
  set(ENV{CUDAFLAGS} "-O3 -lineinfo")
  expect_flags("CUDAFLAGS" "${_inc} -O3 -lineinfo")
  set(CMAKE_CUDA_FLAGS "-G" CACHE STRING "")
  expect_flags("cache entry before CUDAFLAGS" "${_inc} -G")
  message("CUDA flags: the compatibility include first, then the user's flags")
else()
  message(FATAL_ERROR "STEP must be inert, major or flags")
endif()
