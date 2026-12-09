# SPDX-License-Identifier: Apache-2.0
# Fails when a layer depends on, compiles with, or passes to its consumers
# a layer at or above its own position (OS.md, binding rule 6), or when a
# required layer target is missing (CTX-BUILD A2).
#
#   cmake -DBUILD=<build directory> -P ImceCheckLayering.cmake
#
# Policy: a layer reaches another layer only through CMake targets
# (target_link_libraries, target_include_directories). Raw arguments that
# select project directories or IMCE libraries are refused on the inspected
# targets even when they point downwards.
#
# The graph is read from CMake's own file-API reply (codemodel v2): CMake
# has already evaluated every generator expression, alias, imported and
# interface target, so the check sees the dependencies the build uses,
# whatever syntax created them. For each layer it inspects the layer target
# (what the layer itself uses), imce_<layer>_link, an executable that links
# only IMCE::<layer>, and imce_<layer>_<type>_consumer, one static, shared,
# module and object library that links only IMCE::<layer> (what the layer
# gives a consumer of each target type).
#
# Support boundary. The check proves nothing about other targets: a usage
# requirement that depends on a consumer's name or on other properties of
# it ($<TARGET_PROPERTY:NAME>, custom properties) is evaluated only for
# these probes. It reads the configuration of the build tree it is given
# (one per preset; CI runs cpu-debug and cpu-release) and refuses a
# multi-configuration codemodel. Raw compile and link arguments are read
# only for the options listed below (_dir_options and the following);
# relative paths are resolved from the build tree and from the target's
# build directory, the directories the generator runs the tools in. Any
# other raw argument that contains a higher layer's directory as an
# absolute path is upward; the operand of the linker map option is an
# output and is not checked (_output_options). The
# contents of response files and linker scripts are not read: their use is
# refused, a response file in any position (also as an option's operand).
# Paths are resolved as the kernel resolves them (each symbolic link before
# a later '..') and compared component-wise (cmake_path IS_PREFIX), so the
# root directory contains every layer. #include directives are not read
# (CTX-ARCH-TESTS).
#
# These raw-argument diagnostics are supplementary checks on the forms
# enumerated here, not a parser of every compiler or linker command line.
# The guarantee is the resolved target graph; the written rule
# (research/interfaces/build.json) forbids raw -I, -L, -l and other
# arguments as a way to express an inter-layer dependency.
#
# <BUILD>/imce_layers.cmake, written by ImceBuild.cmake, names the layers in
# order, the directories each owns, the targets inspected for each, the
# project's source and build trees and the required layers.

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
if(NOT _configurations EQUAL 1)
  message(FATAL_ERROR "ImceCheckLayering: the codemodel has "
    "${_configurations} configurations; the check supports single-"
    "configuration generators (Ninja, ADR 0002) only")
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

# Real path of the absolute <path>, resolving each symbolic link before a
# later '..' applies to it, as the kernel does (file(REAL_PATH) collapses
# '..' first under CMake < 3.28 or policy CMP0152 OLD). Missing components
# are kept as written; at most 40 links are followed.
function(_imce_real_path path out)
  string(REPLACE "/" ";" _rest "${path}")
  set(_done "")
  set(_links 0)
  list(LENGTH _rest _n)
  while(_n GREATER 0)
    list(POP_FRONT _rest _c)
    if(_c STREQUAL "..")
      string(REGEX REPLACE "/[^/]*$" "" _done "${_done}")
    elseif(_c STREQUAL "" OR _c STREQUAL ".")
    elseif(IS_SYMLINK "${_done}/${_c}" AND _links LESS 40)
      math(EXPR _links "${_links} + 1")
      file(READ_SYMLINK "${_done}/${_c}" _target)
      if(IS_ABSOLUTE "${_target}")
        set(_done "")
      endif()
      string(REPLACE "/" ";" _target "${_target}")
      list(PREPEND _rest ${_target})
    else()
      string(APPEND _done "/${_c}")
    endif()
    list(LENGTH _rest _n)
  endwhile()
  if(_done STREQUAL "")
    set(_done "/")
  endif()
  set("${out}" "${_done}" PARENT_SCOPE)
endfunction()

# Real paths of the directories each layer owns.
foreach(_layer IN LISTS IMCE_CHECK_LAYERS)
  set("_roots_${_layer}" "")
  foreach(_dir IN LISTS "IMCE_CHECK_ROOTS_${_layer}")
    _imce_real_path("${_dir}" _dir)
    list(APPEND "_roots_${_layer}" "${_dir}")
  endforeach()
endforeach()

# Highest rank above <rank> whose directories <path> reaches: the path is a
# root of that layer, lies inside one, or contains one. "" when none.
function(_imce_upper_owner path rank out)
  _imce_real_path("${path}" _path)
  set(_result "")
  set(_r 0)
  foreach(_layer IN LISTS IMCE_CHECK_LAYERS)
    if(_r GREATER rank)
      foreach(_root IN LISTS "_roots_${_layer}")
        # Component-wise, so that the root directory / contains every path.
        cmake_path(IS_PREFIX _root "${_path}" NORMALIZE _inside)
        cmake_path(IS_PREFIX _path "${_root}" NORMALIZE _contains)
        if(_inside OR _contains)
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

# Higher layer one of whose directories appears, as an absolute path,
# anywhere in a raw compile or link argument (an output operand excepted,
# see _output_options).
function(_imce_token_owner token rank out)
  set(_result "")
  set(_r 0)
  foreach(_layer IN LISTS IMCE_CHECK_LAYERS)
    if(_r GREATER rank)
      foreach(_root IN LISTS "_roots_${_layer}")
        string(FIND "${token}/" "${_root}/" _at)
        if(NOT _at EQUAL -1)
          set(_result "${_layer}")
        endif()
      endforeach()
    endif()
    math(EXPR _r "${_r} + 1")
  endforeach()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

# Real paths of the project's source and build trees.
set(_project_dirs "")
foreach(_dir IN LISTS IMCE_CHECK_PROJECT)
  _imce_real_path("${_dir}" _dir)
  list(APPEND _project_dirs "${_dir}")
endforeach()

# The absolute paths a path argument can denote: itself when absolute,
# otherwise relative to each directory the tool may run in (the build tree
# for Ninja, the target's build directory for Makefiles). Not normalized:
# '..' is applied by _imce_real_path, after the links before it.
function(_imce_candidates path target_dir out)
  if(IS_ABSOLUTE "${path}")
    set(_bases "/")
  else()
    set(_bases "${BUILD}" "${BUILD}/${target_dir}")
  endif()
  set(_result "")
  foreach(_base IN LISTS _bases)
    cmake_path(ABSOLUTE_PATH path BASE_DIRECTORY "${_base}"
               OUTPUT_VARIABLE _absolute)
    list(APPEND _result "${_absolute}")
  endforeach()
  list(REMOVE_DUPLICATES _result)
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

# TRUE when <path> lies inside or contains the project's source or build tree.
function(_imce_in_project path out)
  _imce_real_path("${path}" _path)
  set(_result FALSE)
  foreach(_dir IN LISTS _project_dirs)
    cmake_path(IS_PREFIX _dir "${_path}" NORMALIZE _inside)
    cmake_path(IS_PREFIX _path "${_dir}" NORMALIZE _contains)
    if(_inside OR _contains)
      set(_result TRUE)
    endif()
  endforeach()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

# Raw arguments that can select what a target compiles or links with. This
# list is the check's support boundary for raw flags: other options are not
# interpreted. -Wl,a,b and -Wp,a,b are split at the commas, and the
# argument after -Xlinker, -Xpreprocessor or -Xclang is read as an option.
#   directories   a project directory is refused; a higher layer's is upward
set(_dir_options -I -iquote -isystem -idirafter --include-directory-after
                 --include-directory -L --library-path)
#   files         a higher layer's file is upward
set(_file_options -include -imacros)
#   libraries     an imce_* name is refused; a higher layer's is upward
set(_library_options -l --library)
# Response files (@file) and linker scripts (-T, -dT, --script) can name
# further inputs; IMCE targets may not use them. In a link command, an
# argument that is not an option is an input file: a higher layer's
# directory or file is upward.
set(_script_options -T -dT --script)
# Outputs: the operand of the linker's map option (-Map <file>, -Map=<file>,
# and the same with --) is a file the linker writes, not a dependency; it is
# skipped, wherever it points. No other output option is interpreted.
set(_output_options -Map --Map)

# Appends to the caller's _problems what the raw <fragments> of _target, a
# target of _layer at _rank whose build directory is _target_dir, select.
# <kind> is "compile" or "link".
function(_imce_check_raw kind fragments)
  set(_tokens "")
  foreach(_fragment IN LISTS fragments)
    separate_arguments(_split UNIX_COMMAND "${_fragment}")
    foreach(_token IN LISTS _split)
      if(_token MATCHES "^-W[lp],(.*)$")
        string(REPLACE "," ";" _forwarded "${CMAKE_MATCH_1}")
        list(APPEND _tokens ${_forwarded})
      elseif(NOT _token MATCHES "^-X(linker|preprocessor|clang)$")
        list(APPEND _tokens "${_token}")
      endif()
    endforeach()
  endforeach()
  # Response files first, wherever they stand: the compiler driver and the
  # linker expand @file in any position, also as an option's operand
  # (-include @file, -Map @file), so no option below may consume one.
  foreach(_token IN LISTS _tokens)
    if(_token MATCHES "^@")
      list(APPEND _problems "Layer ${_layer} uses the raw selector '${_token}' (${_target}): IMCE targets may not use a response file or linker script, which can name further inputs")
    endif()
  endforeach()
  list(LENGTH _tokens _count)
  set(_i 0)
  while(_i LESS _count)
    list(GET _tokens ${_i} _token)
    math(EXPR _i "${_i} + 1")
    if(_token MATCHES "^@")
      continue()  # refused above
    elseif(_token IN_LIST _output_options)
      math(EXPR _i "${_i} + 1")  # the operand is an output
      continue()
    elseif(_token MATCHES "^(-Map|--Map)=")
      continue()
    endif()
    set(_class "")
    set(_value "")
    if(NOT _token MATCHES
       "^-T(text|data|bss|ldata|rodata-segment|text-segment|ldata-segment)(=|$)")
      # (-Ttext=<address>, -Ttext <address> and similar set section
      # addresses; they are not scripts. -Ttext.ld is the script text.ld.)
      foreach(_kind_options IN ITEMS script dir file library)
        foreach(_option IN LISTS "_${_kind_options}_options")
          string(LENGTH "${_option}" _length)
          string(SUBSTRING "${_token}" 0 ${_length} _head)
          if(NOT _head STREQUAL _option)
            continue()
          endif()
          string(SUBSTRING "${_token}" ${_length} -1 _rest)
          if(_option MATCHES "^--" AND NOT _rest MATCHES "^(=|$)")
            continue()  # a longer option with this prefix
          endif()
          if(_rest STREQUAL "")
            # The value is the next argument.
            if(_i LESS _count)
              list(GET _tokens ${_i} _value)
              math(EXPR _i "${_i} + 1")
              string(APPEND _token " ${_value}")
            endif()
          else()
            string(REGEX REPLACE "^=" "" _value "${_rest}")
          endif()
          set(_class "${_kind_options}")
          break()
        endforeach()
        if(_class)
          break()
        endif()
      endforeach()
      if(NOT _class AND kind STREQUAL "link" AND NOT _token MATCHES "^-")
        set(_class input)
        set(_value "${_token}")
      endif()
    endif()

    # Any argument, interpreted or not, that contains a higher layer's
    # directory as an absolute path.
    _imce_token_owner("${_token}" "${_rank}" _owner)
    if(_owner)
      list(APPEND _problems
        "Layer ${_layer} links upward to imce_${_owner} (${_target} uses '${_token}')")
    endif()

    set(_prefix "Layer ${_layer} uses the raw selector '${_token}' (${_target}): ")
    if(_class STREQUAL "script")
      list(APPEND _problems "${_prefix}IMCE targets may not use a response file or linker script, which can name further inputs")
    elseif(_class STREQUAL "library")
      string(REGEX REPLACE "^:" "" _value "${_value}")
      if(_value MATCHES "imce_")
        list(APPEND _problems "${_prefix}it names an IMCE library, which a layer links only through its target")
      endif()
      set(_r 0)
      foreach(_other IN LISTS IMCE_CHECK_LAYERS)
        if(_r GREATER _rank AND _value MATCHES "imce_${_other}([^A-Za-z0-9_]|$)")
          list(APPEND _problems
            "Layer ${_layer} links upward to imce_${_other} (${_target} uses '${_token}')")
        endif()
        math(EXPR _r "${_r} + 1")
      endforeach()
    elseif(_class AND NOT _value STREQUAL "")
      _imce_candidates("${_value}" "${_target_dir}" _paths)
      set(_raw FALSE)
      foreach(_path IN LISTS _paths)
        _imce_upper_owner("${_path}" "${_rank}" _owner)
        if(_owner)
          list(APPEND _problems
            "Layer ${_layer} links upward to imce_${_owner} (${_target} uses '${_token}')")
        endif()
        if(_class STREQUAL "dir")
          _imce_in_project("${_path}" _inside)
          if(_inside)
            set(_raw TRUE)
          endif()
        endif()
      endforeach()
      if(_raw)
        list(APPEND _problems "${_prefix}it names a project directory, which a layer reaches only through targets (target_include_directories, target_link_libraries)")
      endif()
    endif()
  endwhile()
  set(_problems "${_problems}" PARENT_SCOPE)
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
  foreach(_target IN LISTS "IMCE_CHECK_TARGETS_${_layer}")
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
    string(JSON _target_dir ERROR_VARIABLE _no GET "${_t}" paths build)
    set(_compile "")
    string(JSON _groups ERROR_VARIABLE _none LENGTH "${_t}" compileGroups)
    if(NOT _none AND _groups GREATER 0)
      math(EXPR _last_group "${_groups} - 1")
      foreach(_g RANGE ${_last_group})
        string(JSON _array ERROR_VARIABLE _no
          GET "${_t}" compileGroups ${_g} compileCommandFragments)
        if(NOT _no)
          _imce_fragments("${_array}" _found)
          list(APPEND _compile ${_found})
        endif()
      endforeach()
    endif()
    set(_link "")
    string(JSON _array ERROR_VARIABLE _no GET "${_t}" link commandFragments)
    if(NOT _no)
      _imce_fragments("${_array}" _link)
    endif()
    _imce_check_raw(compile "${_compile}")
    _imce_check_raw(link "${_link}")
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
