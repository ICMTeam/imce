# SPDX-License-Identifier: Apache-2.0
# Package tests (CTX-F-PACKAGE). Each runs a step of package_test.cmake with
# its files below <build>/cmake/tests/fixtures/package; the steps that need
# the installation require the fixture of imce.package.install. They share
# one resource lock, since several configure and build nested projects and
# some read the shared installation.
#
#   imce.package.install          a plain configure installs the layers,
#                                 headers and package files; no absolute
#                                 source or build path in them; a second
#                                 configure keeps the rules (A1)
#   imce.package.old_route        the project include of before the M1
#                                 layer end installs the same files (A1)
#   imce.package.find_package     a find_package consumer of a copy of the
#                                 installation builds and runs (A1)
#   imce.package.subdirectory     an add_subdirectory consumer builds and
#                                 runs and installs the same files (A1)
#   imce.package.components       find_package requests, refusals by name (A1)
#   imce.package.cuda_install     in a CUDA build tree only: an installation
#                                 with the CUDA runtime and the four CUDA
#                                 providers, its five components found, hdf5
#                                 refused, a host consumer linking them runs
#                                 (A1)
#   imce.package.fftw             a build with the FFTW provider configures
#                                 with a status line; its install fails with
#                                 the reason and copies nothing
#   imce.package.headers          no baseline header removed; each installed
#                                 header compiles alone (A2)
#   imce.package.symbols          no baseline symbol removed (A2)
#   imce.package.*_refused        the two baseline checks fail on a baseline
#                                 entry the installation lacks (A2)
#   imce.package.presets          the presets of cmake/package/presets.json
#                                 are listed and each but imce-cuda
#                                 configures (A2)
#   imce.package.suppressions     the leak suppressions of the sanitizer
#                                 presets are exactly the locale entry; a
#                                 leaking fixture is still reported (A2)

# The scratch directory lies below <build>/cmake/tests/fixtures, which
# imce.build.layering does not search: the nested trees and the preset view
# (symbolic links) there are not targets of this build.
set(_work "${CMAKE_BINARY_DIR}/cmake/tests/fixtures/package")
list(JOIN IMCE_LAYER_ORDER "," _layers)
if(CMAKE_NM)
  set(_nm "${CMAKE_NM}")
else()
  find_program(_nm NAMES nm REQUIRED)
endif()
set(_step
  "${CMAKE_COMMAND}" "-DSOURCE=${PROJECT_SOURCE_DIR}" "-DWORK=${_work}"
  "-DOUTER=${CMAKE_BINARY_DIR}" "-DCXX=${CMAKE_CXX_COMPILER}"
  "-DBUILD_TYPE=${CMAKE_BUILD_TYPE}" "-DMAKE=${CMAKE_MAKE_PROGRAM}"
  "-DDEPCACHE=${IMCE_DEPENDENCY_CACHE}" "-DLAYERS=${_layers}" "-DNM=${_nm}"
  "-DBASELINE=${CMAKE_CURRENT_SOURCE_DIR}/baseline")
set(_script "${CMAKE_CURRENT_SOURCE_DIR}/package_test.cmake")

foreach(_name IN ITEMS install old_route find_package subdirectory components
                       fftw headers symbols presets
                       suppressions)
  add_test(NAME "imce.package.${_name}"
    COMMAND ${_step} "-DSTEP=${_name}" -P "${_script}")
endforeach()

# The refused controls: a baseline entry the installation lacks.
string(REPLACE ";" "|" _command "${_step}")
foreach(_case IN ITEMS
    "headers|imce/foundation/no_such_header.h|headers of the baseline missing:.*imce/foundation/no_such_header\\.h"
    "symbols|_ZN4imce13NoSuchSymbolEv|symbols of the baseline missing:.*_ZN4imce13NoSuchSymbolEv")
  string(REPLACE "|" ";" _parts "${_case}")
  list(GET _parts 0 _name)
  list(GET _parts 1 _extra)
  list(GET _parts 2 _regex)
  add_test(NAME "imce.package.${_name}_refused"
    COMMAND "${CMAKE_COMMAND}" -DEXPECT=fail "-DREGEX=${_regex}"
            "-DCOMMAND=${_command}|-DSTEP=${_name}|-DEXTRA=${_extra}|-P|${_script}"
            -P "${PROJECT_SOURCE_DIR}/cmake/ImceExpect.cmake")
endforeach()

# In a CUDA build tree: an installation with the CUDA runtime and the four
# CUDA providers, its components and a consumer that links them (A1).
if(IMCE_RUNTIME_CUDA)
  string(REPLACE ";" "," _arch "${CMAKE_CUDA_ARCHITECTURES}")
  add_test(NAME imce.package.cuda_install
    COMMAND ${_step} "-DCUDA_HOST=${CMAKE_CUDA_HOST_COMPILER}"
            "-DCUDA_ARCH=${_arch}" -DSTEP=cuda_install
            -P "${_script}")
  set_tests_properties(imce.package.cuda_install PROPERTIES
    LABELS package RESOURCE_LOCK imce_package TIMEOUT 1800)
endif()

set(_needs_prefix old_route find_package subdirectory components headers symbols
    headers_refused symbols_refused)
set_tests_properties(imce.package.install PROPERTIES
  FIXTURES_SETUP imce_package_prefix)
foreach(_name IN LISTS _needs_prefix)
  set_tests_properties("imce.package.${_name}" PROPERTIES
    FIXTURES_REQUIRED imce_package_prefix)
endforeach()
foreach(_name IN ITEMS install old_route find_package subdirectory components
                       fftw headers symbols presets suppressions
                       headers_refused
                       symbols_refused)
  set_tests_properties("imce.package.${_name}" PROPERTIES
    LABELS package RESOURCE_LOCK imce_package TIMEOUT 900)
endforeach()
