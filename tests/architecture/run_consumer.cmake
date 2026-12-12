# SPDX-License-Identifier: Apache-2.0
# Builds and runs the external consumer of one layer (CTX-ARCH-TESTS A2).
#
#   cmake -DSOURCE=<repository> -DCONSUMER=<consumer project>
#         -DBINARY=<build dir> -DLAYER=<layer> -DLAYERS=<a,b,c,d>
#         -DCXX=<compiler> -DGENERATOR=<generator> -DMAKE=<make program>
#         -DBUILD_TYPE=<type> -DPYTHON=<python3> [-DMUTANT=<name>]
#         [-DJUDGE_SOURCE=<repository spelled otherwise>] -P run_consumer.cmake
#
# LAYERS is the layer order, lowest first. The consumer project links only
# IMCE::<LAYER> (MUTANT selects a deliberately wrong consumer, see
# consumer/CMakeLists.txt). This script configures it with the Ninja
# generator, builds only its executable and has judge_consumer.py judge the
# result (see there); it fails when any step fails. JUDGE_SOURCE, by default
# SOURCE, is the spelling of the repository given to the judge (a control
# passes it with a leading "//").

cmake_minimum_required(VERSION 3.25)

foreach(_var SOURCE CONSUMER BINARY LAYER LAYERS CXX GENERATOR PYTHON)
  if(NOT ${_var})
    message(FATAL_ERROR "run_consumer: ${_var} is not set")
  endif()
endforeach()
if(NOT GENERATOR STREQUAL "Ninja" OR NOT MAKE)
  message(FATAL_ERROR "run_consumer: needs the Ninja generator and its "
                      "program (it runs ninja -t commands), not ${GENERATOR}")
endif()
set(LAYERS_ARG "${LAYERS}")
string(REPLACE "," ";" LAYERS "${LAYERS}")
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

if(NOT JUDGE_SOURCE)
  set(JUDGE_SOURCE "${SOURCE}")
endif()

set(_above "")
if(MUTANT)
  math(EXPR _next "${_rank} + 1")
  list(GET LAYERS ${_next} _above)
endif()

file(REMOVE_RECURSE "${BINARY}")
set(_configure "${CMAKE_COMMAND}" -S "${CONSUMER}" -B "${BINARY}"
    -G "${GENERATOR}" "-DCMAKE_CXX_COMPILER=${CXX}"
    "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}" "-DIMCE_SOURCE_DIR=${SOURCE}"
    "-DIMCE_CONSUMER_LAYER=${LAYER}" "-DIMCE_CONSUMER_MUTANT=${MUTANT}"
    "-DIMCE_CONSUMER_ABOVE=${_above}"
    -DBUILD_TESTING=OFF)
if(MAKE)
  list(APPEND _configure "-DCMAKE_MAKE_PROGRAM=${MAKE}")
endif()
_run("configuring the ${LAYER} consumer" ${_configure})
_run("building the ${LAYER} consumer" "${CMAKE_COMMAND}" --build "${BINARY}"
     --target imce_layer_consumer)

_run("judging the ${LAYER} consumer" "${PYTHON}" -I
     "${CMAKE_CURRENT_LIST_DIR}/judge_consumer.py" --binary "${BINARY}"
     --source "${JUDGE_SOURCE}" --layer "${LAYER}" --layers "${LAYERS_ARG}"
     --ninja "${MAKE}")
