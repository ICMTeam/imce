# SPDX-License-Identifier: Apache-2.0
# Builds and runs the external consumer of one layer (CTX-ARCH-TESTS A2).
#
#   cmake -DSOURCE=<repository> -DCONSUMER=<consumer project>
#         -DBINARY=<build dir> -DLAYER=<layer> -DLAYERS=<a,b,c,d>
#         -DCXX=<compiler> -DGENERATOR=<generator> -DMAKE=<make program>
#         -DBUILD_TYPE=<type> [-DMUTANT=<name>] -P run_consumer.cmake
#
# LAYERS is the layer order, lowest first. The consumer project links only
# IMCE::<LAYER> (MUTANT selects a deliberately wrong consumer, see
# consumer/CMakeLists.txt). Building only its executable must succeed, and
# the executable (the consumer target's artifact, from CMake's codemodel)
# must exit 0: it exits 0 only when the layer's index equals the index it
# expects. Every layer's target imce_<layer> must be defined as a static
# library. The build graph is Ninja's: the inputs of the consumer
# (ninja -t inputs, transitive) and the object files that are the explicit
# inputs of each archive (ninja -t query).
#   * LAYER and each layer below it: its archive, each of its object files
#     and each source it compiles are inputs of the consumer, and the
#     archive and the object files exist.
#   * Each layer above: its archive and its object files do not exist; none
#     of them and none of its compiled sources is an input of the consumer;
#     and no input of the consumer and no path argument of Ninja's commands
#     for it (resolved against the build directory, after an option prefix
#     such as -I, -L, -o, a "=" or a "," is split off) is or lies below one
#     of its directories: <layer>/ and tests/<layer>/ in the source tree,
#     its build directory, its generated umbrella.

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

# The configured targets, from CMake's file-API codemodel (the IMCE build
# asks for it).
file(GLOB _indexes "${BINARY}/.cmake/api/v1/reply/index-*.json")
list(SORT _indexes)
list(POP_BACK _indexes _index_file)
if(NOT _index_file)
  message(FATAL_ERROR "run_consumer: no file-API reply in ${BINARY}")
endif()
file(READ "${_index_file}" _index_json)
string(JSON _codemodel GET "${_index_json}" reply "codemodel-v2" jsonFile)
file(READ "${BINARY}/.cmake/api/v1/reply/${_codemodel}" _model)
string(JSON _source_root GET "${_model}" paths source)
string(JSON _build_root GET "${_model}" paths build)
string(JSON _targets GET "${_model}" configurations 0 targets)
string(JSON _count LENGTH "${_targets}")
math(EXPR _last "${_count} - 1")
foreach(_i RANGE ${_last})
  string(JSON _name GET "${_targets}" ${_i} name)
  string(JSON _file GET "${_targets}" ${_i} jsonFile)
  set("_json_${_name}" "${BINARY}/.cmake/api/v1/reply/${_file}")
endforeach()

# Resolves <path> against the build directory, normalised, without a
# trailing slash.
function(_absolute path out)
  cmake_path(ABSOLUTE_PATH path BASE_DIRECTORY "${_build_root}" NORMALIZE
             OUTPUT_VARIABLE _p)
  string(REGEX REPLACE "(.)/+$" "\\1" _p "${_p}")
  set("${out}" "${_p}" PARENT_SCOPE)
endfunction()

# Sets <out>_TYPE, <out>_ARTIFACT (absolute), <out>_NINJA (the artifact as
# Ninja names it, relative to the build directory when inside it),
# <out>_BUILD_DIR (absolute) and <out>_SOURCES (the sources it compiles,
# absolute) of a target.
function(_target_facts name out)
  if(NOT DEFINED "_json_${name}")
    message(FATAL_ERROR "run_consumer: the project defines no target ${name}")
  endif()
  file(READ "${_json_${name}}" _t)
  string(JSON _type GET "${_t}" type)
  string(JSON _artifact GET "${_t}" artifacts 0 path)
  _absolute("${_artifact}" _artifact)
  file(RELATIVE_PATH _ninja "${_build_root}" "${_artifact}")
  if(_ninja MATCHES "^\\.\\./")
    set(_ninja "${_artifact}")
  endif()
  string(JSON _dir GET "${_t}" paths build)
  _absolute("${_dir}" _dir)
  string(JSON _n LENGTH "${_t}" sources)
  set(_sources "")
  math(EXPR _end "${_n} - 1")
  foreach(_j RANGE ${_end})
    string(JSON _group ERROR_VARIABLE _not_compiled
           GET "${_t}" sources ${_j} compileGroupIndex)
    if(_not_compiled)
      continue()
    endif()
    string(JSON _path GET "${_t}" sources ${_j} path)
    cmake_path(ABSOLUTE_PATH _path BASE_DIRECTORY "${_source_root}" NORMALIZE)
    list(APPEND _sources "${_path}")
  endforeach()
  set("${out}_TYPE" "${_type}" PARENT_SCOPE)
  set("${out}_ARTIFACT" "${_artifact}" PARENT_SCOPE)
  set("${out}_NINJA" "${_ninja}" PARENT_SCOPE)
  set("${out}_BUILD_DIR" "${_dir}" PARENT_SCOPE)
  set("${out}_SOURCES" "${_sources}" PARENT_SCOPE)
endfunction()

function(_ninja_tool out)
  execute_process(COMMAND "${MAKE}" -C "${BINARY}" -t ${ARGN}
                  RESULT_VARIABLE _rc OUTPUT_VARIABLE _o ERROR_VARIABLE _e)
  if(NOT _rc EQUAL 0 OR _o STREQUAL "")
    message(FATAL_ERROR "run_consumer: ninja -t ${ARGN} failed: ${_e}")
  endif()
  set("${out}" "${_o}" PARENT_SCOPE)
endfunction()

_target_facts(imce_layer_consumer _consumer)
if(NOT _consumer_TYPE STREQUAL "EXECUTABLE")
  message(FATAL_ERROR "run_consumer: imce_layer_consumer is a ${_consumer_TYPE}")
endif()
if(NOT EXISTS "${_consumer_ARTIFACT}")
  message(FATAL_ERROR "run_consumer: the consumer executable "
                      "${_consumer_ARTIFACT} was not built")
endif()
_run("running the ${LAYER} consumer" "${_consumer_ARTIFACT}")

# Every input of the consumer, transitively, as absolute paths.
_ninja_tool(_text inputs imce_layer_consumer)
string(REGEX REPLACE "\n+$" "" _text "${_text}")
string(REPLACE "\n" ";" _lines "${_text}")
set(_inputs "")
foreach(_line IN LISTS _lines)
  _absolute("${_line}" _p)
  list(APPEND _inputs "${_p}")
endforeach()

# Every path argument of Ninja's commands for the consumer, absolute.
_ninja_tool(_commands commands imce_layer_consumer)
string(REGEX REPLACE "[ \t\n\"']+" ";" _tokens "${_commands}")
set(_paths "")
foreach(_token IN LISTS _tokens)
  string(REGEX REPLACE "^-(I|L|B|F|o|isystem|iquote|idirafter|include|imacros|MF|MT|MQ)" "" _stripped "${_token}")
  string(REPLACE "=" ";" _parts "${_stripped}")
  string(REPLACE "," ";" _parts "${_parts}")
  list(APPEND _parts "${_token}")
  foreach(_part IN LISTS _parts)
    if(NOT _part STREQUAL "" AND NOT _part MATCHES "^-")
      _absolute("${_part}" _p)
      list(APPEND _paths "${_p}")
    endif()
  endforeach()
endforeach()
list(REMOVE_DUPLICATES _paths)

# Fails when a path of <paths> is or lies below one of <dirs>.
function(_none_below what dirs paths)
  foreach(_path IN LISTS paths)
    foreach(_dir IN LISTS dirs)
      string(FIND "${_path}/" "${_dir}/" _at)
      if(_at EQUAL 0)
        message(FATAL_ERROR "run_consumer: building the ${LAYER} consumer "
                            "uses ${_path} (${what}), in ${_dir}")
      endif()
    endforeach()
  endforeach()
endfunction()

set(_index 0)
foreach(_layer IN LISTS LAYERS)
  _target_facts("imce_${_layer}" _l)
  if(NOT _l_TYPE STREQUAL "STATIC_LIBRARY")
    message(FATAL_ERROR "run_consumer: imce_${_layer} is a ${_l_TYPE}, not a "
                        "static library")
  endif()
  # The object files the archive is made of: its edge's explicit inputs.
  _ninja_tool(_query query "${_l_NINJA}")
  string(REPLACE "\n" ";" _qlines "${_query}")
  set(_objects "")
  set(_in_input FALSE)
  foreach(_q IN LISTS _qlines)
    if(_q MATCHES "^  input: ")
      set(_in_input TRUE)
    elseif(_q MATCHES "^  [a-z]" OR _q MATCHES "^    (\\||\\|\\|) ")
      set(_in_input FALSE)
    elseif(_in_input AND _q MATCHES "^    ([^ ].*)$")
      _absolute("${CMAKE_MATCH_1}" _o)
      list(APPEND _objects "${_o}")
    endif()
  endforeach()
  if(NOT _objects OR NOT _l_SOURCES)
    message(FATAL_ERROR "run_consumer: no object file or compiled source "
                        "found for imce_${_layer}")
  endif()
  if(_index LESS_EQUAL _rank)
    foreach(_needed IN ITEMS "${_l_ARTIFACT}" ${_objects} ${_l_SOURCES})
      if(NOT _needed IN_LIST _inputs)
        message(FATAL_ERROR "run_consumer: the ${LAYER} consumer does not "
                            "build ${_needed} of the ${_layer} layer it needs")
      endif()
    endforeach()
    foreach(_file IN ITEMS "${_l_ARTIFACT}" ${_objects})
      if(NOT EXISTS "${_file}")
        message(FATAL_ERROR "run_consumer: ${_file} of the ${_layer} layer "
                            "was not built")
      endif()
    endforeach()
    message("built: ${_layer} (${_l_NINJA})")
  else()
    foreach(_file IN ITEMS "${_l_ARTIFACT}" ${_objects})
      if(EXISTS "${_file}")
        message(FATAL_ERROR "run_consumer: the ${LAYER} consumer built the "
                            "${_layer} layer above it: ${_file}")
      endif()
    endforeach()
    foreach(_file IN ITEMS "${_l_ARTIFACT}" ${_objects} ${_l_SOURCES})
      if(_file IN_LIST _inputs)
        message(FATAL_ERROR "run_consumer: the ${LAYER} consumer depends on "
                            "${_file} of the ${_layer} layer above it")
      endif()
    endforeach()
    _absolute("${SOURCE}/${_layer}" _d1)
    _absolute("${SOURCE}/tests/${_layer}" _d2)
    _absolute("${BINARY}/imce_umbrella/${_layer}" _d3)
    set(_dirs "${_d1}" "${_d2}" "${_l_BUILD_DIR}" "${_d3}")
    _none_below("an input of the consumer" "${_dirs}" "${_inputs}")
    _none_below("a path in its build commands" "${_dirs}" "${_paths}")
    message("not built: ${_layer} (${_l_NINJA})")
  endif()
  math(EXPR _index "${_index} + 1")
endforeach()
message("consumer of ${LAYER}: links only IMCE::${LAYER} and passed")
