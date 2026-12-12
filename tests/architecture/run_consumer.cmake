# SPDX-License-Identifier: Apache-2.0
# Builds and runs the external consumer of one layer (CTX-ARCH-TESTS A2).
#
#   cmake -DSOURCE=<repository> -DCONSUMER=<consumer project>
#         -DBINARY=<build dir> -DLAYER=<layer> -DLAYERS=<a|b|c|d>
#         -DCXX=<compiler> -DGENERATOR=<generator> -DMAKE=<make program>
#         -DBUILD_TYPE=<type> -P run_consumer.cmake
#
# LAYERS is the layer order, lowest first. The consumer project links only
# IMCE::<LAYER>. Building only its executable must succeed, the executable
# must exit 0 (it checks the layer's index), the archive of LAYER and of
# every layer below it must have been built, and no layer above LAYER may
# have been built: neither its archive nor any of its object files exists,
# although the configured project defines its target.

cmake_minimum_required(VERSION 3.25)

foreach(_var SOURCE CONSUMER BINARY LAYER LAYERS CXX GENERATOR)
  if(NOT ${_var})
    message(FATAL_ERROR "run_consumer: ${_var} is not set")
  endif()
endforeach()
if(NOT GENERATOR MATCHES "^Ninja")
  message(FATAL_ERROR "run_consumer: needs a Ninja generator (it reads "
                      "build.ninja), not ${GENERATOR}")
endif()
string(REPLACE "|" ";" LAYERS "${LAYERS}")
list(FIND LAYERS "${LAYER}" _rank)
if(_rank LESS 0)
  message(FATAL_ERROR "run_consumer: ${LAYER} is not one of ${LAYERS}")
endif()

function(_run what)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE _rc
                  OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
  message("${_out}")
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "run_consumer: ${what} failed (${_rc})")
  endif()
endfunction()

file(REMOVE_RECURSE "${BINARY}")
set(_configure "${CMAKE_COMMAND}" -S "${CONSUMER}" -B "${BINARY}"
    -G "${GENERATOR}" "-DCMAKE_CXX_COMPILER=${CXX}"
    "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}" "-DIMCE_SOURCE_DIR=${SOURCE}"
    "-DIMCE_CONSUMER_LAYER=${LAYER}" -DBUILD_TESTING=OFF)
if(MAKE)
  list(APPEND _configure "-DCMAKE_MAKE_PROGRAM=${MAKE}")
endif()
_run("configuring the ${LAYER} consumer" ${_configure})
_run("building the ${LAYER} consumer" "${CMAKE_COMMAND}" --build "${BINARY}"
     --target imce_layer_consumer)

file(GLOB_RECURSE _exe "${BINARY}/imce_layer_consumer")
if(NOT _exe)
  message(FATAL_ERROR "run_consumer: the consumer executable was not built")
endif()
_run("running the ${LAYER} consumer" ${_exe})

file(READ "${BINARY}/build.ninja" _ninja)
set(_index 0)
foreach(_layer IN LISTS LAYERS)
  set(_archive "${BINARY}/imce/${_layer}/libimce_${_layer}.a")
  string(FIND "${_ninja}" "libimce_${_layer}.a" _defined)
  if(_defined LESS 0)
    message(FATAL_ERROR "run_consumer: the project does not define the "
                        "archive of ${_layer} (${_archive})")
  endif()
  file(GLOB_RECURSE _objects
       "${BINARY}/imce/${_layer}/CMakeFiles/imce_${_layer}.dir/*.o")
  if(_index LESS_EQUAL _rank)
    if(NOT EXISTS "${_archive}" OR NOT _objects)
      message(FATAL_ERROR "run_consumer: the ${LAYER} consumer did not build "
                          "the ${_layer} layer it needs (${_archive})")
    endif()
    message("built: ${_layer}")
  else()
    if(EXISTS "${_archive}" OR _objects)
      message(FATAL_ERROR "run_consumer: the ${LAYER} consumer built the "
                          "${_layer} layer above it: ${_archive} ${_objects}")
    endif()
    message("not built: ${_layer}")
  endif()
  math(EXPR _index "${_index} + 1")
endforeach()
message("consumer of ${LAYER}: links only IMCE::${LAYER} and passed")
