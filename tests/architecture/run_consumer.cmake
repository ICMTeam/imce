# SPDX-License-Identifier: Apache-2.0
# Builds and runs the external consumer of one layer (CTX-ARCH-TESTS A2).
#
#   cmake -DSOURCE=<repository> -DCONSUMER=<consumer project>
#         -DBINARY=<build dir> -DLAYER=<layer> -DLAYERS=<a|b|c|d>
#         -DCXX=<compiler> -DGENERATOR=<generator> -DMAKE=<make program>
#         -DBUILD_TYPE=<type> -P run_consumer.cmake
#
# LAYERS is the layer order, lowest first. The consumer project links only
# IMCE::<LAYER>. Building only its executable must succeed, and the
# executable (the consumer target's artifact, from CMake's codemodel) must
# exit 0: it exits 0 only when the layer's index equals the index it expects.
# Every layer's target must be defined. For LAYER and each layer below it,
# its archive (the codemodel's artifact path) must exist and Ninja's
# commands for the consumer must produce it and compile each of its
# sources. For each layer above, the archive must not exist and those
# commands must name none of its archive, its sources, its source
# directories <layer>/ and tests/<layer>/ or its generated umbrella.

cmake_minimum_required(VERSION 3.25)

foreach(_var SOURCE CONSUMER BINARY LAYER LAYERS CXX GENERATOR)
  if(NOT ${_var})
    message(FATAL_ERROR "run_consumer: ${_var} is not set")
  endif()
endforeach()
if(NOT GENERATOR STREQUAL "Ninja" OR NOT MAKE)
  message(FATAL_ERROR "run_consumer: needs the Ninja generator and its "
                      "program (it runs ninja -t commands), not ${GENERATOR}")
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

# The configured build graph, from CMake's file-API codemodel (the IMCE
# build asks for it): each target's artifact and sources, by target name.
file(GLOB _indexes "${BINARY}/.cmake/api/v1/reply/index-*.json")
list(SORT _indexes)
list(POP_BACK _indexes _index_file)
if(NOT _index_file)
  message(FATAL_ERROR "run_consumer: no file-API reply in ${BINARY}")
endif()
file(READ "${_index_file}" _index_json)
string(JSON _codemodel GET "${_index_json}" reply "codemodel-v2" jsonFile)
file(READ "${BINARY}/.cmake/api/v1/reply/${_codemodel}" _model)
string(JSON _targets GET "${_model}" configurations 0 targets)
string(JSON _count LENGTH "${_targets}")
math(EXPR _last "${_count} - 1")
foreach(_i RANGE ${_last})
  string(JSON _name GET "${_targets}" ${_i} name)
  string(JSON _file GET "${_targets}" ${_i} jsonFile)
  set("_json_${_name}" "${BINARY}/.cmake/api/v1/reply/${_file}")
endforeach()

# Sets <out>_ARTIFACT to the target's artifact (relative to BINARY) and
# <out>_SOURCES to its compiled sources (absolute).
function(_target_facts name out)
  if(NOT DEFINED "_json_${name}")
    message(FATAL_ERROR "run_consumer: the project defines no target ${name}")
  endif()
  file(READ "${_json_${name}}" _t)
  string(JSON _artifact GET "${_t}" artifacts 0 path)
  string(JSON _source_dir GET "${_model}" paths source)
  string(JSON _n LENGTH "${_t}" sources)
  set(_sources "")
  math(EXPR _end "${_n} - 1")
  foreach(_j RANGE ${_end})
    string(JSON _path GET "${_t}" sources ${_j} path)
    cmake_path(ABSOLUTE_PATH _path BASE_DIRECTORY "${_source_dir}" NORMALIZE)
    list(APPEND _sources "${_path}")
  endforeach()
  set("${out}_ARTIFACT" "${_artifact}" PARENT_SCOPE)
  set("${out}_SOURCES" "${_sources}" PARENT_SCOPE)
endfunction()

_target_facts(imce_layer_consumer _consumer)
set(_exe "${BINARY}/${_consumer_ARTIFACT}")
if(NOT EXISTS "${_exe}")
  message(FATAL_ERROR "run_consumer: the consumer executable ${_exe} was not built")
endif()
_run("running the ${LAYER} consumer" "${_exe}")

# Every command Ninja runs to build the consumer.
execute_process(COMMAND "${MAKE}" -C "${BINARY}" -t commands imce_layer_consumer
                RESULT_VARIABLE _rc OUTPUT_VARIABLE _commands
                ERROR_VARIABLE _commands_error)
if(NOT _rc EQUAL 0 OR _commands STREQUAL "")
  message(FATAL_ERROR "run_consumer: ninja -t commands failed: ${_commands_error}")
endif()

set(_index 0)
foreach(_layer IN LISTS LAYERS)
  _target_facts("imce_${_layer}" _l)
  set(_archive "${BINARY}/${_l_ARTIFACT}")
  if(_index LESS_EQUAL _rank)
    string(FIND "${_commands}" "${_l_ARTIFACT}" _at)
    if(NOT EXISTS "${_archive}" OR _at LESS 0)
      message(FATAL_ERROR "run_consumer: the ${LAYER} consumer did not build "
                          "the ${_layer} layer it needs (${_archive})")
    endif()
    foreach(_source IN LISTS _l_SOURCES)
      string(FIND "${_commands}" "${_source}" _at)
      if(_at LESS 0)
        message(FATAL_ERROR "run_consumer: the ${LAYER} consumer did not "
                            "compile ${_source} of the ${_layer} layer")
      endif()
    endforeach()
    message("built: ${_layer} (${_l_ARTIFACT})")
  else()
    if(EXISTS "${_archive}")
      message(FATAL_ERROR "run_consumer: the ${LAYER} consumer built the "
                          "${_layer} layer above it: ${_archive}")
    endif()
    # Nothing of the layer above: not its archive, not one of its sources,
    # no path in its source directories or its generated umbrella.
    foreach(_needle IN ITEMS "${_l_ARTIFACT}" ${_l_SOURCES}
            "${SOURCE}/${_layer}/" "${SOURCE}/tests/${_layer}/"
            "${BINARY}/imce_umbrella/${_layer}")
      string(FIND "${_commands}" "${_needle}" _at)
      if(_at GREATER_EQUAL 0)
        message(FATAL_ERROR "run_consumer: building the ${LAYER} consumer "
                            "uses ${_needle} of the ${_layer} layer above it")
      endif()
    endforeach()
    message("not built: ${_layer} (${_l_ARTIFACT})")
  endif()
  math(EXPR _index "${_index} + 1")
endforeach()
message("consumer of ${LAYER}: links only IMCE::${LAYER} and passed")
