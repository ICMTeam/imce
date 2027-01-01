# SPDX-License-Identifier: Apache-2.0
# Script of the imce.build.cuda.* tests (CTX-BUILD, M1 layer-end change).
#
#   cmake -DSTEP=inert -DCXX=<compiler> -DSOURCE=<repository> -DWORK=<dir> -P <this>
#     compiles cmake/cuda/tests/compat_inert.cc with the CUDA compatibility
#     header force-included (-include) and runs it.
#   cmake -DSTEP=configure -DCASE=<case> -DCXX=<compiler> -DMAKE=<make>
#         -DDEPCACHE=<dependency cache> -DSOURCE=<repository> -DWORK=<dir> -P <this>
#     configures the repository (its root CMakeLists.txt, BUILD_TESTING off)
#     with IMCE_RUNTIME_CUDA on and CMAKE_CUDA_COMPILER a fake nvcc that
#     CMake identifies: a toolkit tree <dir>/toolkit (bin/nvcc,
#     nvvm/libdevice, lib64) whose nvcc prints nvcc's --version text and
#     toolkit lines, and compiles CMake's identification source (and only
#     that source) with the C++ compiler as nvcc of the case's version would
#     (__NVCC__, __CUDACC__, __CUDACC_VER_MAJOR__/MINOR__/BUILD__), leaving
#     <dir>/identified; any other invocation leaves <dir>/continued and
#     fails. Cases: other_major (13.3.73) and older_major (11.8.89) must
#     be identified and then fail with the IMCE diagnostic naming the
#     identified version, before CMake tests the compiler (no continued);
#     pinned_major (12.9.86) must be identified, pass the check and go on
#     to CMake's test of the compiler (continued, no IMCE diagnostic);
#     other_major_undetermined is other_major without the implicit link
#     line in the fake's verbose output: identified, CMake cannot complete
#     its determination, and the configuration must fail without the IMCE
#     diagnostic and before CMake tests the compiler, with the messages of
#     the pinned CMake (cmake/toolchain.json host.cmake) for both steps ("The
#     CUDA compiler identification is NVIDIA <version>", "Failed to extract
#     nvcc implicit link line"; another CMake fails the fixture, naming the
#     pin); user_override and
#     user_override_same pass a CMAKE_USER_MAKE_RULES_OVERRIDE_CUDA of their
#     own (another file; ImceCudaCheck.cmake itself) and must be refused by
#     name before the identification. The IMCE diagnostic is compared in
#     full, with the pin read from cmake/toolchain.json and the fake's path.
#   cmake -DSTEP=flags -DSOURCE=<repository> -DWORK=<dir> -P <this>
#     checks the CUDA flags imce_cuda_compat_flags() sets: the include of the
#     header first, then the user's flags from the cache entry, else from
#     CUDAFLAGS, else nothing.
#
# The pinned major is stated here from ADR 0002 (CUDA 12), independently of
# cmake/toolchain.json.
cmake_minimum_required(VERSION 3.25)
set(_adr_major 12)
file(MAKE_DIRECTORY "${WORK}")

if(STEP STREQUAL "inert")
  # The macros a host translation unit including <features.h> and <math.h>
  # defines, with and without the header force-included, are the same (as
  # sorted lists of -dM -E lines).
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
    # The compiler lists the macros in no fixed order: compare them sorted,
    # one line per item (";" kept as text).
    string(REPLACE ";" "<semicolon>" _sorted "${_macros_${_with}}")
    string(REPLACE "\n" ";" _sorted "${_sorted}")
    list(SORT _sorted)
    list(JOIN _sorted "\n" _macros_${_with})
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
elseif(STEP STREQUAL "configure")
  # The pinned version the diagnostic names, read from cmake/toolchain.json
  # (the major is stated above from ADR 0002).
  file(READ "${SOURCE}/cmake/toolchain.json" _pins)
  string(JSON _pin GET "${_pins}" device nvcc version)
  # This case recognises the message text of the test host's pinned CMake;
  # under another CMake (the CI runner's) it is skipped, with the reason
  # printed (SKIP_REGULAR_EXPRESSION of the test, cmake/tests/CMakeLists.txt).
  if(CASE STREQUAL "other_major_undetermined")
    string(JSON _cmake_pin GET "${_pins}" host cmake version)
    if(NOT CMAKE_VERSION VERSION_EQUAL _cmake_pin)
      message("IMCE-SKIP: message text of the pinned CMake ${_cmake_pin} is what "
              "this case recognises; running ${CMAKE_VERSION}")
      return()
    endif()
  endif()
  if(CASE STREQUAL "other_major" OR CASE STREQUAL "other_major_undetermined")
    set(_version 13.3.73)
  elseif(CASE STREQUAL "older_major")
    set(_version 11.8.89)
  elseif(CASE STREQUAL "pinned_major" OR CASE STREQUAL "user_override" OR
         CASE STREQUAL "user_override_same")
    set(_version 12.9.86)
  else()
    message(FATAL_ERROR "CASE must be other_major, other_major_undetermined, older_major, pinned_major, user_override or user_override_same")
  endif()
  string(REPLACE "." ";" _parts "${_version}")
  list(GET _parts 0 _major)
  list(GET _parts 1 _minor)
  list(GET _parts 2 _build)
  set(_root "${WORK}/toolkit")
  file(REMOVE_RECURSE "${WORK}/tree" "${_root}" "${WORK}/identified" "${WORK}/continued")
  file(MAKE_DIRECTORY "${_root}/bin" "${_root}/nvvm/libdevice" "${_root}/lib64")
  set(_fake "${_root}/bin/nvcc")
  # The implicit link line of nvcc's verbose output; other_major_undetermined
  # leaves it out, so CMake identifies the compiler but cannot complete its
  # determination.
  set(_link_line "  echo '#$ \"${CXX}\" -o \"a.out\" CMakeCUDACompilerId.o -L\"${_root}/lib64\" -lcudart_static'\n")
  if(CASE STREQUAL "other_major_undetermined")
    set(_link_line "")
  endif()
  file(WRITE "${_fake}"
    "#!/bin/sh\n"
    "for a in \"$@\"; do\n"
    "  if [ \"$a\" = --version ]; then\n"
    "    echo 'nvcc: NVIDIA (R) Cuda compiler driver'\n"
    "    echo 'Cuda compilation tools, release ${_major}.${_minor}, V${_version}'\n"
    "    exit 0\n"
    "  fi\n"
    "done\n"
    "if [ \"$1\" = -v ] && [ \"$2\" = __cmake_determine_cuda ]; then\n"
    "  echo '#$ TOP=${_root}'\n"
    "  echo '#$ NVVMIR_LIBRARY_DIR=${_root}/nvvm/libdevice'\n"
    "  exit 1\n"
    "fi\n"
    "src=\n"
    "for a in \"$@\"; do\n"
    "  case \"$a\" in *CMakeCUDACompilerId.cu) src=\"$a\" ;; esac\n"
    "done\n"
    "if [ -n \"$src\" ]; then\n"
    "  touch '${WORK}/identified'\n"
    "  echo '#$ PATH=${_root}/bin'\n"
    "  echo '#$ LIBRARIES=  -L\"${_root}/lib64\"'\n"
    "  echo '#$ INCLUDES=\"-I${_root}/include\"'\n"
    "${_link_line}"
    "  exec \"${CXX}\" -x c++ -D__NVCC__ -D__CUDACC__ -D__CUDACC_VER_MAJOR__=${_major}"
    " -D__CUDACC_VER_MINOR__=${_minor} -D__CUDACC_VER_BUILD__=${_build} \"$src\" -o a.out\n"
    "fi\n"
    "touch '${WORK}/continued'\n"
    "echo 'IMCE-FAKE-NVCC: not a compiler' >&2\n"
    "exit 1\n")
  file(CHMOD "${_fake}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  set(_extra "")
  if(CASE STREQUAL "user_override")
    file(WRITE "${WORK}/user-rules.cmake" "# a user's CUDA rules override\n")
    set(_extra "-DCMAKE_USER_MAKE_RULES_OVERRIDE_CUDA=${WORK}/user-rules.cmake")
  elseif(CASE STREQUAL "user_override_same")
    set(_extra "-DCMAKE_USER_MAKE_RULES_OVERRIDE_CUDA=${SOURCE}/cmake/cuda/ImceCudaCheck.cmake")
  endif()
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${SOURCE}" -B "${WORK}/tree" -G Ninja
            "-DCMAKE_MAKE_PROGRAM=${MAKE}" "-DCMAKE_CXX_COMPILER=${CXX}"
            "-DIMCE_DEPENDENCY_CACHE=${DEPCACHE}" -DBUILD_TESTING=OFF
            -DIMCE_COMPILER_CACHE=OFF -DIMCE_RUNTIME_CUDA=ON
            "-DCMAKE_CUDA_COMPILER=${_fake}" ${_extra}
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
  string(REGEX REPLACE "[ \t\r\n]+" " " _flat "${_out}")
  # The whole diagnostic, with the pin of ADR 0002 and the fake's path,
  # compared as a literal substring of the output with whitespace runs
  # folded to one space (CMake wraps messages).
  string(CONCAT _diagnostic
    "the CUDA build needs CUDA ${_adr_major} (cmake/toolchain.json, ${_pin}); "
    "CMake identified NVIDIA ${_version} (${_fake})")
  string(REGEX REPLACE "[ \t\r\n]+" " " _diagnostic "${_diagnostic}")
  string(FIND "${_flat}" "${_diagnostic}" _at)
  if(CASE STREQUAL "user_override" OR CASE STREQUAL "user_override_same")
    if(_rc EQUAL 0 OR EXISTS "${WORK}/identified" OR
       NOT _flat MATCHES "the CUDA build sets CMAKE_USER_MAKE_RULES_OVERRIDE_CUDA itself")
      message(FATAL_ERROR "a user's CMAKE_USER_MAKE_RULES_OVERRIDE_CUDA was not refused by name "
                          "before the identification:\n${_out}")
    endif()
    message("a user's CMAKE_USER_MAKE_RULES_OVERRIDE_CUDA refused by name")
  elseif(CASE STREQUAL "other_major_undetermined")
    # CMake's own messages for the two steps, as the pinned CMake prints
    # them (only that CMake reaches here): the identification succeeded,
    # then the determination failed.
    string(FIND "${_flat}" "The CUDA compiler identification is NVIDIA ${_version}" _identified_at)
    string(FIND "${_flat}" "Failed to extract nvcc implicit link line" _undetermined_at)
    if(_rc EQUAL 0 OR NOT EXISTS "${WORK}/identified" OR EXISTS "${WORK}/continued" OR
       _flat MATCHES "the CUDA build needs CUDA" OR _identified_at EQUAL -1 OR
       _undetermined_at EQUAL -1)
      message(FATAL_ERROR "CUDA ${_version} without a complete determination did not end "
                          "with CMake's own error alone (CMake ${CMAKE_VERSION}):\n${_out}")
    endif()
    message("CUDA ${_version} identified, determination incomplete: CMake's own error")
  elseif(CASE STREQUAL "pinned_major")
    if(NOT EXISTS "${WORK}/identified" OR NOT EXISTS "${WORK}/continued" OR
       _flat MATCHES "the CUDA build needs CUDA")
      message(FATAL_ERROR "CUDA ${_version} was not identified and let through to "
                          "CMake's test of the compiler:\n${_out}")
    endif()
    message("CUDA ${_version} identified and let through")
  else()
    if(_rc EQUAL 0 OR NOT EXISTS "${WORK}/identified" OR EXISTS "${WORK}/continued" OR
       _at EQUAL -1)
      message(FATAL_ERROR "CUDA ${_version} was not refused right after the identification "
                          "with the IMCE diagnostic:\n${_out}")
    endif()
    message("CUDA ${_version} identified and refused")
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
  message(FATAL_ERROR "STEP must be inert, configure or flags")
endif()
