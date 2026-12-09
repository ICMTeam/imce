# SPDX-License-Identifier: Apache-2.0
# Fails when a layer depends on, compiles with, or passes to its consumers
# a layer at or above its own position (OS.md, binding rule 6), or when a
# required layer target is missing (CTX-BUILD A2).
#
#   cmake -DBUILD=<build directory> -P ImceCheckLayering.cmake
#
# The graph is read from CMake's own file-API reply (codemodel v2): CMake
# has already evaluated every generator expression, alias, imported and
# interface target, so the check sees the dependencies the build uses,
# whatever syntax created them. For each layer it inspects the layer target
# (what the layer itself uses) and imce_<layer>_link, an executable that
# links only IMCE::<layer> (what the layer gives its consumers).
# <BUILD>/imce_layers.cmake, written by ImceBuild.cmake, names the layers in
# order, the directories each owns and the required layers.

cmake_minimum_required(VERSION 3.25)

if(NOT BUILD)
  message(FATAL_ERROR "ImceCheckLayering: set BUILD")
endif()
set(_layers_file "${BUILD}/imce_layers.cmake")
if(NOT EXISTS "${_layers_file}")
  message(FATAL_ERROR "ImceCheckLayering: no ${_layers_file}")
endif()
include("${_layers_file}")

# The codemodel reply file named by the newest reply index, or "".
function(_imce_codemodel_reply reply out)
  set(_result "")
  file(GLOB _indexes "${reply}/index-*.json")
  if(_indexes)
    list(SORT _indexes)
    list(GET _indexes -1 _index)
    file(READ "${_index}" _json)
    string(JSON _file ERROR_VARIABLE _error
      GET "${_json}" reply "codemodel-v2" jsonFile)
    if(NOT _error AND EXISTS "${reply}/${_file}")
      set(_result "${reply}/${_file}")
    endif()
  endif()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

# ImceBuild.cmake writes the query during configuration, but CMake reads
# queries when a configuration starts, so the first configuration of a build
# tree leaves no codemodel reply. Configure once more, from the same cache,
# to get it; later builds that re-configure refresh it themselves.
set(_reply "${BUILD}/.cmake/api/v1/reply")
_imce_codemodel_reply("${_reply}" _codemodel_file)
if(NOT _codemodel_file)
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env --unset=CXX
            "${CMAKE_COMMAND}" "${BUILD}"
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _output
    ERROR_VARIABLE _output
  )
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "ImceCheckLayering: re-configuring ${BUILD} for the "
                        "file-API reply failed:\n${_output}")
  endif()
  _imce_codemodel_reply("${_reply}" _codemodel_file)
endif()
if(NOT _codemodel_file)
  message(FATAL_ERROR "ImceCheckLayering: no codemodel-v2 reply in ${_reply}")
endif()
file(READ "${_codemodel_file}" _codemodel)

# Target id -> name, and the json file of each target.
string(JSON _configurations LENGTH "${_codemodel}" configurations)
if(_configurations EQUAL 0)
  message(FATAL_ERROR "ImceCheckLayering: the codemodel has no configuration")
endif()
string(JSON _targets LENGTH "${_codemodel}" configurations 0 targets)
math(EXPR _last "${_targets} - 1")
foreach(_i RANGE ${_last})
  string(JSON _id GET "${_codemodel}" configurations 0 targets ${_i} id)
  string(JSON _name GET "${_codemodel}" configurations 0 targets ${_i} name)
  string(JSON _file GET "${_codemodel}" configurations 0 targets ${_i} jsonFile)
  set("_name_of_${_id}" "${_name}")
  set("_file_of_${_name}" "${_reply}/${_file}")
endforeach()

# Real paths of the directories each layer owns.
foreach(_layer IN LISTS IMCE_CHECK_LAYERS)
  set("_roots_${_layer}" "")
  foreach(_dir IN LISTS "IMCE_CHECK_ROOTS_${_layer}")
    file(REAL_PATH "${_dir}" _dir)
    list(APPEND "_roots_${_layer}" "${_dir}")
  endforeach()
endforeach()

# Highest rank above <rank> whose directories <path> reaches: the path is a
# root of that layer, lies inside one, or contains one. "" when none.
function(_imce_upper_owner path rank out)
  file(REAL_PATH "${path}" _path)
  set(_result "")
  set(_r 0)
  foreach(_layer IN LISTS IMCE_CHECK_LAYERS)
    if(_r GREATER rank)
      foreach(_root IN LISTS "_roots_${_layer}")
        string(FIND "${_path}/" "${_root}/" _inside)
        string(FIND "${_root}/" "${_path}/" _contains)
        if(_inside EQUAL 0 OR _contains EQUAL 0)
          set(_result "${_layer}")
        endif()
      endforeach()
    endif()
    math(EXPR _r "${_r} + 1")
  endforeach()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

set(_problems "")

foreach(_layer IN LISTS IMCE_CHECK_REQUIRED)
  if(NOT _layer IN_LIST IMCE_CHECK_LAYERS
     OR NOT DEFINED "_file_of_imce_${_layer}")
    list(APPEND _problems "no layer target imce_${_layer}")
  endif()
endforeach()
if(IMCE_CHECK_REQUIRED AND NOT _problems
   AND NOT IMCE_CHECK_LAYERS STREQUAL IMCE_CHECK_REQUIRED)
  list(APPEND _problems "the layers are ${IMCE_CHECK_LAYERS}, in this order; "
                        "required: ${IMCE_CHECK_REQUIRED}")
endif()

# Higher layer named by a raw compile or link fragment: one of its
# directories, or its library (imce_<layer>, as in -limce_<layer>).
function(_imce_fragment_owner fragment rank out)
  set(_result "")
  set(_r 0)
  foreach(_layer IN LISTS IMCE_CHECK_LAYERS)
    if(_r GREATER rank)
      if(fragment MATCHES "imce_${_layer}([^A-Za-z0-9_]|$)")
        set(_result "${_layer}")
      endif()
      foreach(_root IN LISTS "_roots_${_layer}")
        string(FIND "${fragment}/" "${_root}/" _at)
        if(NOT _at EQUAL -1)
          set(_result "${_layer}")
        endif()
      endforeach()
    endif()
    math(EXPR _r "${_r} + 1")
  endforeach()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

# Every "fragment" string in the given JSON array of {fragment: ...}.
function(_imce_fragments json out)
  set(_result "")
  string(JSON _n ERROR_VARIABLE _none LENGTH "${json}")
  if(NOT _none AND _n GREATER 0)
    math(EXPR _last "${_n} - 1")
    foreach(_i RANGE ${_last})
      string(JSON _f ERROR_VARIABLE _no GET "${json}" ${_i} fragment)
      if(NOT _no)
        list(APPEND _result "${_f}")
      endif()
    endforeach()
  endif()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

set(_rank 0)
foreach(_layer IN LISTS IMCE_CHECK_LAYERS)
  foreach(_target "imce_${_layer}" "imce_${_layer}_link")
    if(NOT DEFINED "_file_of_${_target}")
      list(APPEND _problems "no target ${_target} in the codemodel")
      continue()
    endif()
    file(READ "${_file_of_${_target}}" _t)

    # Build dependencies: every target the link closure reaches.
    string(JSON _count ERROR_VARIABLE _none LENGTH "${_t}" dependencies)
    if(NOT _none AND _count GREATER 0)
      math(EXPR _last "${_count} - 1")
      foreach(_i RANGE ${_last})
        string(JSON _id GET "${_t}" dependencies ${_i} id)
        set(_other "${_name_of_${_id}}")
        string(REGEX REPLACE "^imce_" "" _other_layer "${_other}")
        list(FIND IMCE_CHECK_LAYERS "${_other_layer}" _other_rank)
        if(_other MATCHES "^imce_" AND _other_rank GREATER _rank)
          list(APPEND _problems
            "Layer ${_layer} links upward to ${_other} (${_target} depends on it)")
        endif()
      endforeach()
    endif()

    # Include directories: a higher layer's directories on the compile line.
    string(JSON _groups ERROR_VARIABLE _none LENGTH "${_t}" compileGroups)
    if(NOT _none AND _groups GREATER 0)
      math(EXPR _last_group "${_groups} - 1")
      foreach(_g RANGE ${_last_group})
        string(JSON _includes ERROR_VARIABLE _no_includes
          LENGTH "${_t}" compileGroups ${_g} includes)
        if(_no_includes OR _includes EQUAL 0)
          continue()
        endif()
        math(EXPR _last_include "${_includes} - 1")
        foreach(_k RANGE ${_last_include})
          string(JSON _path GET "${_t}" compileGroups ${_g} includes ${_k} path)
          _imce_upper_owner("${_path}" "${_rank}" _owner)
          if(_owner)
            list(APPEND _problems
              "Layer ${_layer} links upward to imce_${_owner} (${_target} compiles with ${_path})")
          endif()
        endforeach()
      endforeach()
    endif()

    # Raw flags: compile fragments of each group and the link command, so
    # that -I<dir> or -L<dir> -limce_<layer> cannot bypass the graph.
    set(_fragments "")
    string(JSON _groups ERROR_VARIABLE _none LENGTH "${_t}" compileGroups)
    if(NOT _none AND _groups GREATER 0)
      math(EXPR _last_group "${_groups} - 1")
      foreach(_g RANGE ${_last_group})
        string(JSON _array ERROR_VARIABLE _no
          GET "${_t}" compileGroups ${_g} compileCommandFragments)
        if(NOT _no)
          _imce_fragments("${_array}" _found)
          list(APPEND _fragments ${_found})
        endif()
      endforeach()
    endif()
    string(JSON _array ERROR_VARIABLE _no GET "${_t}" link commandFragments)
    if(NOT _no)
      _imce_fragments("${_array}" _found)
      list(APPEND _fragments ${_found})
    endif()
    foreach(_fragment IN LISTS _fragments)
      _imce_fragment_owner("${_fragment}" "${_rank}" _owner)
      if(_owner)
        list(APPEND _problems
          "Layer ${_layer} links upward to imce_${_owner} (${_target} uses '${_fragment}')")
      endif()
    endforeach()
  endforeach()
  math(EXPR _rank "${_rank} + 1")
endforeach()

if(_problems)
  list(REMOVE_DUPLICATES _problems)
  list(JOIN _problems "\n  " _list)
  message(FATAL_ERROR "ImceCheckLayering: a layer links only the layers "
                      "below it (${IMCE_CHECK_LAYERS}):\n  ${_list}")
endif()
message(STATUS "ImceCheckLayering: ${IMCE_CHECK_LAYERS} link only downwards")
