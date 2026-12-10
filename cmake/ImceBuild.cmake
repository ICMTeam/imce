# SPDX-License-Identifier: Apache-2.0
# Build policy of IMCE: the four layer targets, automatic discovery of module
# subdirectories, target-local C++20 and warning settings (through the
# vendored asc-cmake functions in cmake/asc), generated layer umbrellas,
# test registration and the test imce.build.layering, which reads CMake's
# resolved target graph (cmake/ImceCheckLayering.cmake) and fails when a
# layer depends on a layer above it.
#
# Layout of a module owned by a later node, for example kernels/time:
#   kernels/time/CMakeLists.txt         imce_add_module()
#   kernels/time/include/imce/kernels/  public headers
#   kernels/time/src/*.cc               sources of IMCE::kernels
#   kernels/time/tests/*_test.cc        tests imce.kernels.time.<name>
# Tests of a layer may also live in tests/<layer>/<name>_test.cc
# (CODING_STANDARD 3.11); a module keeps its tests inside its own directory
# because a node owns only its module's paths.
# The layer finds the module by its CMakeLists.txt at any depth (for example
# foundation/prototypes/adr0012), also on an incremental build; no file of
# the layer is edited. A module may contain further modules.

include_guard(GLOBAL)

set(_IMCE_BUILD_DIR "${CMAKE_CURRENT_LIST_DIR}")

# Ask CMake for its file-API codemodel, which the layering test reads. CMake
# reads queries when a configuration starts, so the first configuration of a
# build tree gives no reply. It therefore makes the first build configure
# once more before it compiles anything: a configure dependency dated a
# little ahead of build.ninja. That configuration finds the query, drops the
# dependency and writes the reply, so the build and the codemodel the
# layering test judges come from the same configuration.
set(_imce_query "${CMAKE_BINARY_DIR}/.cmake/api/v1/query/codemodel-v2")
if(NOT EXISTS "${_imce_query}")
  file(WRITE "${_imce_query}" "")
  set(_imce_stamp "${CMAKE_BINARY_DIR}/CMakeFiles/imce-codemodel.stamp")
  string(TIMESTAMP _imce_now "%s" UTC)
  math(EXPR _imce_later "${_imce_now} + 30")
  file(WRITE "${_imce_stamp}" "")
  execute_process(COMMAND touch -d "@${_imce_later}" "${_imce_stamp}"
                  RESULT_VARIABLE _imce_touch)
  if(NOT _imce_touch EQUAL 0)
    message(FATAL_ERROR "ImceBuild: cannot date ${_imce_stamp}")
  endif()
  set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY
               CMAKE_CONFIGURE_DEPENDS "${_imce_stamp}")
endif()

list(PREPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/asc/modules")
include(ASCTargetDefaults)
include(ASCCompilerWarnings)
include(ASCTesting)

# The layer order of OS.md, binding rule 6. A layer links the one below it
# and, through it, every lower layer.
set(IMCE_LAYER_ORDER foundation kernels solvers engine)

option(IMCE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)

# Applies the language level and the warning policy to one target.
# Scope is PUBLIC for a layer library and PRIVATE for an executable.
function(_imce_apply_policy target scope)
  if(scope STREQUAL "PUBLIC")
    asc_target_enable_cxx20(TARGET "${target}" PUBLIC)
  else()
    asc_target_enable_cxx20(TARGET "${target}")
  endif()
  if(IMCE_WARNINGS_AS_ERRORS)
    asc_target_enable_warnings(TARGET "${target}" AS_ERRORS)
  else()
    asc_target_enable_warnings(TARGET "${target}")
  endif()
endfunction()

# Registers one test source of a layer or module, where <name> is the file
# name without "_test.cc":
#   tests/<layer>/<name>_test.cc       test imce.<layer>.<name>,
#                                      target imce_<layer>_<name>_test
#   <layer>/<a>/<b>/tests/<name>_test.cc  test imce.<layer>.<a>.<b>.<name>,
#                                      target imce.<layer>.<a>.<b>.<name>_test
# <module> is the module's path below its layer ("" for tests/<layer>).
# <name> and each directory of <module> must consist of letters, digits,
# "_", "+" and "-", so no two sources get the same test or target name:
# names of layer tests have one part after the layer and no ".", names of
# module tests have two or more.
function(_imce_add_test layer module source)
  get_filename_component(_file "${source}" NAME)
  string(REGEX REPLACE "_test\\.cc$" "" _name "${_file}")
  set(_parts ${_name})
  if(NOT module STREQUAL "")
    string(REPLACE "/" ";" _parts "${module}")
    list(APPEND _parts "${_name}")
  endif()
  foreach(_part IN LISTS _parts)
    if(NOT _part MATCHES "^[A-Za-z0-9_+-]+$")
      message(FATAL_ERROR "imce: ${source}: test and module directory names "
        "may contain only letters, digits, _, + and -, not '${_part}'")
    endif()
  endforeach()
  if(module STREQUAL "" AND _name STREQUAL "link")
    message(FATAL_ERROR "imce: ${source}: imce.${layer}.link is the name of "
                        "the layer's link probe; rename the test")
  endif()
  if(module STREQUAL "")
    set(_test "imce.${layer}.${_name}")
    set(_target "imce_${layer}_${_name}_test")
  else()
    list(JOIN _parts "." _qualified)
    set(_test "imce.${layer}.${_qualified}")
    set(_target "${_test}_test")
  endif()
  add_executable("${_target}" "${source}")
  _imce_apply_policy("${_target}" PRIVATE)
  target_link_libraries("${_target}" PRIVATE "IMCE::${layer}")
  asc_register_test(
    NAME "${_test}"
    TARGET "${_target}"
    LABELS "${layer}"
    TIMEOUT 60
  )
endfunction()

# Adds the tests <dir>/*_test.cc of the given layer and module path.
function(_imce_add_test_dir layer module dir)
  if(NOT BUILD_TESTING)
    return()
  endif()
  file(GLOB _tests CONFIGURE_DEPENDS "${dir}/*_test.cc")
  list(SORT _tests)
  foreach(_test IN LISTS _tests)
    _imce_add_test("${layer}" "${module}" "${_test}")
  endforeach()
endfunction()

# Adds every directory below <dir> whose CMakeLists.txt is not inside
# another such directory below <dir>: the modules directly owned by <dir>,
# at any depth. The glob is re-checked on every build, so a module added
# after configuration is picked up by `cmake --build`.
function(_imce_add_modules dir)
  file(GLOB_RECURSE _lists CONFIGURE_DEPENDS RELATIVE "${dir}"
    "${dir}/*/CMakeLists.txt")
  set(_dirs "")
  foreach(_list IN LISTS _lists)
    get_filename_component(_d "${_list}" DIRECTORY)
    list(APPEND _dirs "${_d}")
  endforeach()
  list(SORT _dirs)
  foreach(_d IN LISTS _dirs)
    set(_nested FALSE)
    foreach(_other IN LISTS _dirs)
      string(FIND "${_d}/" "${_other}/" _at)
      if(_at EQUAL 0 AND NOT _other STREQUAL _d)
        set(_nested TRUE)
      endif()
    endforeach()
    if(NOT _nested)
      add_subdirectory("${_d}")
    endif()
  endforeach()
endfunction()

# Adds <dir> to the public include directories of the current layer when it
# exists. The glob is re-checked on every build: when a layer or module
# without headers gains its include directory, the build re-configures and
# registers it.
function(_imce_add_include_dir dir)
  file(GLOB _found CONFIGURE_DEPENDS LIST_DIRECTORIES true "${dir}")
  if(_found)
    target_include_directories("imce_${IMCE_CURRENT_LAYER}"
      PUBLIC "$<BUILD_INTERFACE:${dir}>")
    set_property(GLOBAL APPEND PROPERTY
      "IMCE_INCLUDE_DIRS_${IMCE_CURRENT_LAYER}" "${dir}")
  endif()
endfunction()

# imce_add_layer(NAME <layer>)
#
# Called from <layer>/CMakeLists.txt. Creates imce_<layer> and its alias
# IMCE::<layer> from <layer>/src/*.cc and <layer>/include, links the layer
# below, registers tests/<layer>/*_test.cc and adds every directory below it
# that has a CMakeLists.txt as a module of the layer.
function(imce_add_layer)
  cmake_parse_arguments(PARSE_ARGV 0 ARG "" "NAME" "")
  if(ARG_UNPARSED_ARGUMENTS OR NOT ARG_NAME)
    message(FATAL_ERROR "imce_add_layer: use imce_add_layer(NAME <layer>)")
  endif()
  list(FIND IMCE_LAYER_ORDER "${ARG_NAME}" _rank)
  if(_rank LESS 0)
    message(FATAL_ERROR
      "imce_add_layer: '${ARG_NAME}' is not one of ${IMCE_LAYER_ORDER}")
  endif()
  set(_target "imce_${ARG_NAME}")
  add_library("${_target}" STATIC)
  add_library("IMCE::${ARG_NAME}" ALIAS "${_target}")
  set_target_properties("${_target}" PROPERTIES
    IMCE_LAYER "${ARG_NAME}"
    IMCE_LAYER_RANK "${_rank}"
  )
  file(GLOB _sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cc")
  target_sources("${_target}" PRIVATE ${_sources})
  target_include_directories("${_target}" PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/imce_umbrella/${ARG_NAME}>")
  set(IMCE_CURRENT_LAYER "${ARG_NAME}")
  _imce_add_include_dir("${CMAKE_CURRENT_SOURCE_DIR}/include")
  _imce_apply_policy("${_target}" PUBLIC)
  if(_rank GREATER 0)
    math(EXPR _below "${_rank} - 1")
    list(GET IMCE_LAYER_ORDER "${_below}" _lower)
    if(NOT TARGET "imce_${_lower}")
      message(FATAL_ERROR
        "imce_add_layer: add the ${_lower} layer before ${ARG_NAME}")
    endif()
    target_link_libraries("${_target}" PUBLIC "imce_${_lower}")
  endif()
  set_property(GLOBAL APPEND PROPERTY IMCE_LAYERS "${ARG_NAME}")
  set_property(GLOBAL PROPERTY "IMCE_LAYER_ROOT_${ARG_NAME}"
    "${CMAKE_CURRENT_SOURCE_DIR}")
  set_property(GLOBAL PROPERTY "IMCE_LAYER_BINARY_${ARG_NAME}"
    "${CMAKE_CURRENT_BINARY_DIR}")
  # Tests of the layer itself live in tests/<layer> (CODING_STANDARD 3.11).
  _imce_add_test_dir("${ARG_NAME}" "" "${CMAKE_SOURCE_DIR}/tests/${ARG_NAME}")

  # Modules read the layer from IMCE_CURRENT_LAYER, inherited by their
  # directory scope.
  _imce_add_modules("${CMAKE_CURRENT_SOURCE_DIR}")
endfunction()

# imce_add_module()
#
# Called from the CMakeLists.txt of a module anywhere below <layer>/. Adds
# <module>/src/*.cc and <module>/include to IMCE::<layer>, registers
# <module>/tests and adds the modules below it.
function(imce_add_module)
  if(ARGN)
    message(FATAL_ERROR "imce_add_module: takes no arguments")
  endif()
  set(_layer "${IMCE_CURRENT_LAYER}")
  if(NOT _layer OR NOT TARGET "imce_${_layer}")
    message(FATAL_ERROR
      "imce_add_module: ${CMAKE_CURRENT_SOURCE_DIR} is not inside a layer")
  endif()
  file(GLOB _sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cc")
  target_sources("imce_${_layer}" PRIVATE ${_sources})
  _imce_add_include_dir("${CMAKE_CURRENT_SOURCE_DIR}/include")
  get_property(_root GLOBAL PROPERTY "IMCE_LAYER_ROOT_${_layer}")
  file(RELATIVE_PATH _module "${_root}" "${CMAKE_CURRENT_SOURCE_DIR}")
  _imce_add_test_dir("${_layer}" "${_module}"
                     "${CMAKE_CURRENT_SOURCE_DIR}/tests")
  _imce_add_modules("${CMAKE_CURRENT_SOURCE_DIR}")
endfunction()

# Writes the umbrella header imce/<layer>.h of every layer into the build
# tree. It includes each public header of the layer and of its modules,
# include/imce/<layer>/**/*.h, so a module's API is reachable through the
# umbrella without editing a file of the layer (CODING_STANDARD 3.2).
# Headers whose path says they are internal (an "internal" directory or a
# name ending in _internal.h) are left out. The file is rewritten only when
# its content changes; the globs are re-checked on every build.
function(imce_generate_umbrellas)
  get_property(_layers GLOBAL PROPERTY IMCE_LAYERS)
  foreach(_layer IN LISTS _layers)
    get_property(_dirs GLOBAL PROPERTY "IMCE_INCLUDE_DIRS_${_layer}")
    set(_headers "")
    foreach(_dir IN LISTS _dirs)
      file(GLOB_RECURSE _found CONFIGURE_DEPENDS RELATIVE "${_dir}"
        "${_dir}/imce/${_layer}/*.h")
      foreach(_header IN LISTS _found)
        if(NOT _header MATCHES "(/internal/|_internal\\.h$)")
          list(APPEND _headers "${_header}")
        endif()
      endforeach()
    endforeach()
    list(REMOVE_DUPLICATES _headers)
    list(SORT _headers)
    string(TOUPPER "${_layer}" _guard)
    set(_includes "")
    foreach(_header IN LISTS _headers)
      string(APPEND _includes "#include \"${_header}\"  // IWYU pragma: export\n")
    endforeach()
    file(CONFIGURE
      OUTPUT "${CMAKE_BINARY_DIR}/imce_umbrella/${_layer}/imce/${_layer}.h"
      CONTENT "// SPDX-License-Identifier: Apache-2.0
// Generated by cmake/ImceBuild.cmake; do not edit.
/**
 * @file
 * @brief Umbrella header of the ${_layer} layer: includes the public
 *   headers of the layer and of its modules.
 * @ingroup imce_${_layer}
 */
#ifndef IMCE_${_guard}_H_
#define IMCE_${_guard}_H_

${_includes}
#endif  // IMCE_${_guard}_H_
"
    )
  endforeach()
endfunction()

# Creates imce_<layer>_link for every layer: an executable that includes
# only the umbrella header and links only IMCE::<layer>, so it receives
# exactly what the layer gives its consumers. It is built and run as the
# test imce.<layer>.link, and the layering test inspects what it compiles
# and links with. When IMCE_LINK_PROBE_INDEX is set, the probe also calls
# imce::<Layer>LayerIndex() and checks it against the layer's position in
# IMCE_REQUIRED_LAYERS, which the project states independently.
#
# Usage requirements can depend on the consumer ($<TARGET_PROPERTY:TYPE>),
# so each layer also gets one consumer of every other target type that can
# link a library, imce_<layer>_<type>_consumer for static, shared, module
# and object. They are only configured (EXCLUDE_FROM_ALL): the layering
# test reads what CMake resolved for them.
set(IMCE_PROBE_TYPES static shared module object)
function(_imce_add_link_probes)
  get_property(_layers GLOBAL PROPERTY IMCE_LAYERS)
  foreach(_layer IN LISTS _layers)
    set(_body "  return 0;")
    if(IMCE_LINK_PROBE_INDEX)
      list(FIND IMCE_REQUIRED_LAYERS "${_layer}" _expected)
      string(SUBSTRING "${_layer}" 0 1 _first)
      string(SUBSTRING "${_layer}" 1 -1 _rest)
      string(TOUPPER "${_first}" _first)
      set(_body "  // Expected: position in IMCE_REQUIRED_LAYERS.
  return imce::${_first}${_rest}LayerIndex() == ${_expected} ? 0 : 1;")
    endif()
    set(_main "${CMAKE_BINARY_DIR}/imce_umbrella/${_layer}_link.cc")
    file(CONFIGURE OUTPUT "${_main}" CONTENT "// Generated by cmake/ImceBuild.cmake; do not edit.
#include \"imce/${_layer}.h\"

int main() {
${_body}
}
")
    add_executable("imce_${_layer}_link" "${_main}")
    _imce_apply_policy("imce_${_layer}_link" PRIVATE)
    target_link_libraries("imce_${_layer}_link" PRIVATE "IMCE::${_layer}")
    # Never compiled, so without the target policy (which asc-cmake refuses
    # for object libraries); a source of their own keeps the compilation
    # database entry of <layer>_link.cc, which clang-tidy reads, unique.
    set(_consumer_source "${CMAKE_BINARY_DIR}/imce_umbrella/${_layer}_consumer.cc")
    file(CONFIGURE OUTPUT "${_consumer_source}" CONTENT "// Generated by cmake/ImceBuild.cmake; do not edit.
#include \"imce/${_layer}.h\"
")
    foreach(_type IN LISTS IMCE_PROBE_TYPES)
      string(TOUPPER "${_type}" _kind)
      set(_consumer "imce_${_layer}_${_type}_consumer")
      add_library("${_consumer}" "${_kind}" EXCLUDE_FROM_ALL
                  "${_consumer_source}")
      target_link_libraries("${_consumer}" PRIVATE "IMCE::${_layer}")
    endforeach()
    if(BUILD_TESTING)
      asc_register_test(
        NAME "imce.${_layer}.link"
        TARGET "imce_${_layer}_link"
        LABELS "${_layer}" architecture
        TIMEOUT 60
      )
    endif()
  endforeach()
endfunction()

# Writes <build>/imce_layers.cmake for the layering test: the layers in
# order, the directories each owns (its source tree, its build tree and its
# generated umbrella), the targets inspected for each layer, the project's
# source and build trees, and the layers the project requires, in order.
function(_imce_write_layer_map)
  get_property(_layers GLOBAL PROPERTY IMCE_LAYERS)
  set(_content "# Generated by cmake/ImceBuild.cmake.\n")
  string(APPEND _content "set(IMCE_CHECK_LAYERS \"${_layers}\")\n")
  string(APPEND _content
    "set(IMCE_CHECK_REQUIRED \"${IMCE_REQUIRED_LAYERS}\")\n")
  string(APPEND _content
    "set(IMCE_CHECK_PROJECT \"${CMAKE_SOURCE_DIR};${CMAKE_BINARY_DIR}\")\n")
  foreach(_layer IN LISTS _layers)
    set(_targets "imce_${_layer}" "imce_${_layer}_link")
    foreach(_type IN LISTS IMCE_PROBE_TYPES)
      list(APPEND _targets "imce_${_layer}_${_type}_consumer")
    endforeach()
    string(APPEND _content
      "set(IMCE_CHECK_TARGETS_${_layer} \"${_targets}\")\n")
  endforeach()
  foreach(_layer IN LISTS _layers)
    get_property(_root GLOBAL PROPERTY "IMCE_LAYER_ROOT_${_layer}")
    get_property(_binary GLOBAL PROPERTY "IMCE_LAYER_BINARY_${_layer}")
    set(_dirs "${_root}" "${_binary}"
              "${CMAKE_BINARY_DIR}/imce_umbrella/${_layer}")
    string(APPEND _content
      "set(IMCE_CHECK_ROOTS_${_layer} \"${_dirs}\")\n")
  endforeach()
  file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/imce_layers.cmake"
    CONTENT "${_content}")
endfunction()

# Runs after every directory has been added.
function(_imce_finish)
  imce_generate_umbrellas()
  _imce_add_link_probes()
  _imce_write_layer_map()
  if(BUILD_TESTING)
    add_test(NAME imce.build.layering
      COMMAND "${CMAKE_COMMAND}" "-DBUILD=${CMAKE_BINARY_DIR}"
              -P "${_IMCE_BUILD_DIR}/ImceCheckLayering.cmake")
    set_tests_properties(imce.build.layering PROPERTIES
      LABELS "build;policy;architecture")
  endif()
endfunction()

cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _imce_finish)
