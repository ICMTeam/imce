# SPDX-License-Identifier: Apache-2.0
# Probe project of check_cache.cmake: makes every library of the manifest's
# "engine" list available through cmake/dependencies, as a consumer would.
#   cmake -S probe -B <dir> -DIMCE_MODULE_DIR=<repository>/cmake [...]
cmake_minimum_required(VERSION 3.25)
project(imce_dependencies_probe LANGUAGES CXX)

list(PREPEND CMAKE_MODULE_PATH "${IMCE_MODULE_DIR}")
include(dependencies/ImceDependencies)
file(READ "${IMCE_DEPENDENCY_MANIFEST}" _manifest)
string(JSON _count LENGTH "${_manifest}" engine)
math(EXPR _last "${_count} - 1")
foreach(_i RANGE ${_last})
  string(JSON _name GET "${_manifest}" engine ${_i} name)
  imce_dependency("${_name}")
endforeach()
