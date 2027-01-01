# SPDX-License-Identifier: Apache-2.0
# One find_package(IMCE ...) request of the package test "components"
# (CTX-F-PACKAGE A1): REQUEST holds the arguments after IMCE, separated by
# commas. The project prints whether IMCE and each component were found.
cmake_minimum_required(VERSION 3.25)
project(imce_package_components LANGUAGES CXX)

string(REPLACE "," ";" _request "${REQUEST}")
find_package(IMCE ${_request})
set(_line "IMCE_FOUND=")
if(IMCE_FOUND)
  string(APPEND _line "1")
else()
  string(APPEND _line "0")
endif()
foreach(_c IN ITEMS foundation kernels solvers engine cuda cublas cusolver
                   cusparse cufft openmp lapack hdf5)
  if(IMCE_${_c}_FOUND)
    string(APPEND _line " ${_c}=1")
  else()
    string(APPEND _line " ${_c}=0")
  endif()
endforeach()
message(STATUS "${_line}")
