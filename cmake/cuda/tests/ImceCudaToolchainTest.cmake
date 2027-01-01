# SPDX-License-Identifier: Apache-2.0
# Script of the imce.build.cuda.* tests (CTX-BUILD, M1 layer-end change).
#
#   cmake -DSTEP=inert -DCXX=<compiler> -DSOURCE=<repository> -DWORK=<dir> -P <this>
#     compiles cmake/cuda/tests/compat_inert.cc with the CUDA compatibility
#     header force-included (-include) and runs it.
#   cmake -DSTEP=major -DVERSION_LINE=<text> -DSOURCE=<repository> -DWORK=<dir> -P <this>
#     writes a fake CUDA compiler whose --version prints VERSION_LINE and
#     runs the check of cmake/cuda/ImceCudaToolchain.cmake on it.
#   cmake -DSTEP=configure -DVERSION_LINE=<text> -DCXX=<compiler> -DMAKE=<make>
#         -DDEPCACHE=<dependency cache> -DSOURCE=<repository> -DWORK=<dir> -P <this>
#     configures the repository (its root CMakeLists.txt, BUILD_TESTING off)
#     with IMCE_RUNTIME_CUDA on and CMAKE_CUDA_COMPILER a fake CUDA compiler
#     that prints VERSION_LINE for --version and, for anything else, prints
#     "IMCE-FAKE-NVCC compilation attempted", leaves the file <dir>/attempted
#     and fails. For a release 12 line the configuration must reach CMake's
#     identification (the file exists: the fake is indeed asked to compile,
#     the control); for any other line it must fail with the refusal and
#     leave no such file (refused before the identification).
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
  # The macros a host translation unit including <features.h> and <math.h>
  # defines, with and without the header force-included, are the same.
  file(WRITE "${WORK}/macros.cc" "#include <features.h>\n#include <math.h>\n")
  foreach(_with IN ITEMS without with)
    set(_include "")
    if(_with STREQUAL "with")
      set(_include -include "${SOURCE}/cmake/cuda/imce_cuda12_glibc_compat.h")
    endif()
    execute_process(COMMAND "${CXX}" -std=c++20 -dM -E ${_include} "${WORK}/macros.cc"
                    RESULT_VARIABLE _rc OUTPUT_VARIABLE _macros_${_with}
                    ERROR_VARIABLE _err)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "the macro listing ${_with} the header failed:\n${_err}")
    endif()
  endforeach()
  if(NOT _macros_with STREQUAL _macros_without)
    file(WRITE "${WORK}/macros-with.txt" "${_macros_with}")
    file(WRITE "${WORK}/macros-without.txt" "${_macros_without}")
    message(FATAL_ERROR "the header changes the host macros (see ${WORK}/macros-*.txt)")
  endif()
  string(REGEX MATCHALL "\n" _lines "${_macros_with}")
  list(LENGTH _lines _count)
  message("host macros unchanged by the header: ${_count} macros")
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
elseif(STEP STREQUAL "configure")
  set(_fake "${WORK}/nvcc")
  file(WRITE "${_fake}"
    "#!/bin/sh\n"
    "if [ \"$1\" = --version ]; then\n"
    "  printf '%s\\n' 'nvcc: NVIDIA (R) Cuda compiler driver' '${VERSION_LINE}'\n"
    "  exit 0\n"
    "fi\n"
    "echo 'IMCE-FAKE-NVCC compilation attempted'\n"
    "touch '${WORK}/attempted'\n"
    "exit 1\n")
  file(CHMOD "${_fake}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  file(REMOVE_RECURSE "${WORK}/tree" "${WORK}/attempted")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${SOURCE}" -B "${WORK}/tree" -G Ninja
            "-DCMAKE_MAKE_PROGRAM=${MAKE}" "-DCMAKE_CXX_COMPILER=${CXX}"
            "-DIMCE_DEPENDENCY_CACHE=${DEPCACHE}" -DBUILD_TESTING=OFF
            -DIMCE_COMPILER_CACHE=OFF -DIMCE_RUNTIME_CUDA=ON
            "-DCMAKE_CUDA_COMPILER=${_fake}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
  string(REGEX REPLACE "[ \t\r\n]+" " " _flat "${_out}")
  if(_rc EQUAL 0)
    message(FATAL_ERROR "the configuration with the fake CUDA compiler passed:\n${_out}")
  endif()
  if(VERSION_LINE MATCHES "release ${_adr_major}\\.")
    if(NOT EXISTS "${WORK}/attempted")
      message(FATAL_ERROR "CUDA ${_adr_major} did not reach the identification:\n${_out}")
    endif()
    message("CUDA ${_adr_major} reaches the identification (control)")
  else()
    if(EXISTS "${WORK}/attempted")
      message(FATAL_ERROR "the identification ran on the fake compiler:\n${_out}")
    endif()
    if(NOT _flat MATCHES "the CUDA build needs CUDA ${_adr_major} \\(cmake/toolchain\\.json\\); .*nvcc is CUDA")
      message(FATAL_ERROR "the configuration failed without the refusal:\n${_out}")
    endif()
    message("refused before the identification: ${VERSION_LINE}")
  endif()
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
  message(FATAL_ERROR "STEP must be inert, major, configure or flags")
endif()
