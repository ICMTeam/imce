# SPDX-License-Identifier: Apache-2.0
# Fails when a layer depends on, compiles with, or passes to its consumers
# a layer at or above its own position (OS.md, binding rule 6), or when a
# required layer target is missing (CTX-BUILD A2).
#
#   cmake -DBUILD=<build directory> -P ImceCheckLayering.cmake
#
# Policy (OS.md binding rule 6, research/interfaces/build.json): a layer
# reaches other code only through CMake targets (target_link_libraries,
# target_include_directories).
#
# The graph is read from CMake's own file-API reply (codemodel v2): CMake
# has already evaluated every generator expression, alias, imported and
# interface target, so the check sees the dependencies the build uses,
# whatever syntax created them. For each layer it inspects the layer target
# (what the layer itself uses), imce_<layer>_link, an executable that links
# only IMCE::<layer>, and imce_<layer>_<type>_consumer, one static, shared,
# module and object library that links only IMCE::<layer> (what the layer
# gives a consumer of each target type), and every other target their
# dependencies reach (helpers). On these targets it fails on
#   - a dependency on a higher layer's target;
#   - an include directory or a source file equal to, inside or containing a
#     directory a higher layer owns (symbolic links resolved before '..'),
#     or an include directory holding a symbolic link that leads into one;
#   - any raw compile, link or archive argument outside a short allowlist
#     of flags that cannot name a file, directory or library
#     (_allowed_flags), and any link library that is not the artifact of a
#     lower or the same layer or of a target in the layer's closure, a
#     system -l<name> or an absolute path outside the project. Precompiled
#     headers are therefore not supported. Raw arguments are not
#     interpreted beyond that.
# A name, path or argument it must inspect that holds '[', ']' or ';', a
# path that holds '\', and a directory below an include directory that it
# cannot list are refused (CMake lists cannot represent such names; the
# glob skips such directories).
# A sysroot is refused, and so is an include directory outside the
# directories of the layer and those below it, or a link library outside
# the project, that does not exist when the check runs (after the build).
# The check reads what the target graph records, not what the toolchain
# executes: compiler and linker launchers, rule variables, the contents of
# link libraries outside the project (which may be linker scripts) are not
# inspected.
# A usage requirement that depends on other properties of the consumer
# ($<TARGET_PROPERTY:NAME>, custom properties) is evaluated only for these
# probes. One build-tree configuration is read (Ninja, one per preset);
# a multi-configuration codemodel is refused. #include directives are not
# read (CTX-ARCH-TESTS), nor what a custom command reads to produce a
# generated source.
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
  list(LENGTH _indexes _index_count)
  if(_index_count GREATER 0)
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

# ImceBuild.cmake makes the first build configure once more, so a built tree
# has the reply of the configuration it was built from. A tree only
# configured (nothing built) has none: the check configures it once more,
# from the same cache, and then refuses if any artifact the codemodel lists
# exists already, since that file was built from another configuration.
# A reply older than build.ninja (left from an earlier configuration whose
# query was removed) is refused too.
set(_reply "${BUILD}/.cmake/api/v1/reply")
set(_reconfigured FALSE)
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
  set(_reconfigured TRUE)
  _imce_codemodel_reply("${_reply}" _codemodel_file)
endif()
if(NOT _codemodel_file)
  message(FATAL_ERROR "ImceCheckLayering: no codemodel-v2 reply in ${_reply}")
endif()
if(EXISTS "${BUILD}/build.ninja")
  # The reply index is written by every generation (the files it names are
  # kept by content and may be older).
  file(GLOB _indexes "${_reply}/index-*.json")
  list(SORT _indexes)
  list(GET _indexes -1 _index)
  execute_process(
    COMMAND find "${_index}" -newer "${BUILD}/build.ninja" -print
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _newer ERROR_QUIET)
  if(NOT _rc EQUAL 0 OR _newer STREQUAL "")
    message(FATAL_ERROR "ImceCheckLayering: the codemodel reply index is older "
                        "than build.ninja, so it is not the configuration the "
                        "build used; refused.")
  endif()
endif()
file(READ "${_codemodel_file}" _codemodel)

# CMake lists cannot hold '[', ']' or ';' faithfully: an unbalanced bracket
# stops list splitting and ';' separates items. A name, path or argument the
# check must inspect that holds one is refused, so that nothing it cannot
# represent goes unchecked. Values from outside are never tested for truth
# (a value ending in -NOTFOUND is false): lists by length, strings by
# comparison.
function(_imce_require_safe value what)
  if(value MATCHES "[][;]")
    message(FATAL_ERROR "ImceCheckLayering: refused:\n  ${what} '${value}' "
      "holds '[', ']' or ';', which the check cannot represent")
  endif()
endfunction()
# Ninja runs each command through /bin/sh, which expands globs, command
# substitution, quotes and the like in the words CMake leaves unquoted: a
# path or argument holding such a character may name at build time what it
# does not name to the check. Refused.
set(_shell_special "[*?`$~{}'\"!#&|<>()]")
function(_imce_require_shell_safe value what)
  if(value MATCHES "${_shell_special}")
    message(FATAL_ERROR "ImceCheckLayering: refused:\n  ${what} '${value}' "
      "holds a character the shell may expand (* ? ` $ ~ { } ' \" ! # & | < > ( ))")
  endif()
endfunction()

# A path is split into a list at '/', where a '\' would escape the ';'.
function(_imce_require_safe_path value what)
  _imce_require_safe("${value}" "${what}")
  _imce_require_shell_safe("${value}" "${what}")
  if(value MATCHES "[\\]")
    message(FATAL_ERROR "ImceCheckLayering: refused:\n  ${what} '${value}' "
      "holds '\\', which the check cannot represent in a path")
  endif()
endfunction()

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
  list(APPEND _all_targets "${_name}")
  set("_file_of_${_name}" "${_reply}/${_file}")
endforeach()

# Real path of the absolute <path>, resolving each symbolic link before a
# later '..' applies to it, as the kernel does (file(REAL_PATH) collapses
# '..' first under CMake < 3.28 or policy CMP0152 OLD). Missing components
# are kept as written; at most 40 links are followed.
function(_imce_real_path path out)
  _imce_require_safe_path("${path}" "the path")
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
      _imce_require_safe_path("${_target}" "the target of the link ${_done}/${_c}")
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

# Highest rank above <rank> one of whose directories contains <path>
# (inside only: a run-path directory is not searched recursively).
function(_imce_upper_inside path rank out)
  _imce_real_path("${path}" _path)
  set(_result "")
  set(_r 0)
  foreach(_layer IN LISTS IMCE_CHECK_LAYERS)
    if(_r GREATER rank)
      foreach(_root IN LISTS "_roots_${_layer}")
        cmake_path(IS_PREFIX _root "${_path}" NORMALIZE _inside)
        if(_inside)
          set(_result "${_layer}")
        endif()
      endforeach()
    endif()
    math(EXPR _r "${_r} + 1")
  endforeach()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

set(_problems "")

# TRUE when <path> lies in a directory of a layer at or below <rank>: the
# only places where an include directory may be missing when the check runs
# (an umbrella generated by the build, a module's optional directory).
function(_imce_in_own_layers path rank out)
  _imce_real_path("${path}" _path)
  set(_result FALSE)
  set(_r 0)
  foreach(_layer IN LISTS IMCE_CHECK_LAYERS)
    if(NOT _r GREATER rank)
      foreach(_root IN LISTS "_roots_${_layer}")
        cmake_path(IS_PREFIX _root "${_path}" NORMALIZE _inside)
        if(_inside)
          set(_result TRUE)
        endif()
      endforeach()
    endif()
    math(EXPR _r "${_r} + 1")
  endforeach()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

# Symbolic links below a directory, or below any directory such links lead
# to, whose target lies in a directory a layer above <rank> owns: the
# compiler follows them when it resolves #include "<dir>/<file>", so an
# include directory holding one reaches that layer.
function(_imce_upper_link dir rank out)
  if(DEFINED "_upper_link_${rank}_${dir}")
    set("${out}" "${_upper_link_${rank}_${dir}}" PARENT_SCOPE)
    return()
  endif()
  # Walk the directory and every directory a link below it leads to, as the
  # compiler would when it follows the links; each real directory once.
  _imce_require_safe("${dir}" "the include directory")
  set(_queue "${dir}")
  set(_seen "")
  set(_result "")
  list(LENGTH _queue _pending)
  while(_pending GREATER 0 AND _result STREQUAL "")
    list(POP_FRONT _queue _current)
    list(LENGTH _queue _pending)
    _imce_real_path("${_current}" _real)
    if(_real IN_LIST _seen OR NOT IS_DIRECTORY "${_real}")
      continue()
    endif()
    list(APPEND _seen "${_real}")
    # Glob metacharacters in the directory's own name are matched literally.
    string(REGEX REPLACE "([][*?])" "[\\1]" _pattern "${_real}")
    # The compiler needs only search permission to pass through a
    # directory, but the glob skips one it cannot read: refuse it.
    execute_process(COMMAND find "${_real}" -type d ! -readable -print -quit
      OUTPUT_VARIABLE _unreadable OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET)
    if(NOT _unreadable STREQUAL "")
      message(FATAL_ERROR "ImceCheckLayering: refused:\n  the directory "
        "'${_unreadable}' below an include directory cannot be listed, so "
        "the check cannot follow the links in it")
    endif()
    file(GLOB_RECURSE _entries LIST_DIRECTORIES true "${_pattern}/*")
    if(_entries MATCHES "[][\\]")
      _imce_require_safe_path("${_entries}" "a name below ${_real}")
    endif()
    foreach(_entry IN LISTS _entries)
      _imce_require_safe_path("${_entry}" "the name below ${_real}")
      if(NOT IS_ABSOLUTE "${_entry}")
        # GLOB split a name holding ';' into list items.
        _imce_require_safe(";" "a name below ${_real}")
      elseif(IS_SYMLINK "${_entry}")
        _imce_upper_owner("${_entry}" "${rank}" _owner)
        if(NOT _owner STREQUAL "")
          set(_result "${_owner};${_entry}")
          break()
        endif()
        list(APPEND _queue "${_entry}")
        list(LENGTH _queue _pending)
      endif()
    endforeach()
  endwhile()
  set("_upper_link_${rank}_${dir}" "${_result}" PARENT_SCOPE)
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

foreach(_layer IN LISTS IMCE_CHECK_REQUIRED)
  if(NOT _layer IN_LIST IMCE_CHECK_LAYERS
     OR NOT DEFINED "_file_of_imce_${_layer}")
    list(APPEND _problems "no layer target imce_${_layer}")
  endif()
endforeach()
list(LENGTH _problems _problem_count)
if(NOT IMCE_CHECK_REQUIRED STREQUAL "" AND _problem_count EQUAL 0
   AND NOT IMCE_CHECK_LAYERS STREQUAL IMCE_CHECK_REQUIRED)
  list(APPEND _problems "the layers are ${IMCE_CHECK_LAYERS}, in this order; "
                        "required: ${IMCE_CHECK_REQUIRED}")
endif()

# Real paths of the project's source and build trees.
set(_project_dirs "")
foreach(_dir IN LISTS IMCE_CHECK_PROJECT)
  _imce_real_path("${_dir}" _dir)
  list(APPEND _project_dirs "${_dir}")
endforeach()

# TRUE when the absolute <path> lies inside the project's source or build
# tree, or contains one of them.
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

# Artifacts of every target in the codemodel, as written in link commands
# (relative to the build tree) and as absolute paths.
set(_artifacts "")
foreach(_name IN LISTS _all_targets)
  file(READ "${_file_of_${_name}}" _a)
  string(JSON _n ERROR_VARIABLE _none LENGTH "${_a}" artifacts)
  if(NOT _none AND _n GREATER 0)
    math(EXPR _last "${_n} - 1")
    foreach(_i RANGE ${_last})
      string(JSON _path GET "${_a}" artifacts ${_i} path)
      _imce_require_safe("${_path}" "the artifact of ${_name}")
      list(APPEND _artifacts "${_path}")
      cmake_path(ABSOLUTE_PATH _path BASE_DIRECTORY "${BUILD}" NORMALIZE
                 OUTPUT_VARIABLE _absolute)
      list(APPEND _artifacts "${_absolute}")
    endforeach()
  endif()
endforeach()

# The allowlist of raw arguments (OS.md binding rule 6, build.json): a
# layer reaches other code only through CMake targets, so the raw compile
# and link arguments of the inspected targets may only be flags that cannot
# name a file, a directory or a library. Anything else -- -I, -L, -l of an
# IMCE library, -Wl,..., @file, -T, -include, a path -- fails, whichever way
# it points. Extending the list is a change to CTX-BUILD.
set(_allowed_flags
  "^-W[A-Za-z0-9=+_-]*$"                # warnings (no -Wl, -Wp, -Wa: commas)
  "^-w$" "^-pedantic(-errors)?$"
  "^-g[a-z0-9]*$"
  "^-O([0-3sgz]|fast)?$"
  "^-std=(c|gnu)\\+\\+[0-9a-z]+$"
  "^-f(no-)?[A-Za-z0-9+-]+$"            # value-less -f flags only
  "^-fsanitize=[a-z,_-]+$" "^-fvisibility=[a-z]+$"
  "^-fdiagnostics-color(=[a-z]+)?$"
  "^-flto(=(auto|thin|full|jobserver|[0-9]+))?$"  # INTERPROCEDURAL_OPTIMIZATION
  "^-m[a-z0-9-]+(=[a-z0-9_-]+)?$"       # target options, no paths
  "^-[DU][A-Za-z_][A-Za-z0-9_]*(=.*)?$"  # macros
  "^-pthread$"
)
set(_allowed_link_flags ${_allowed_flags} "^-shared$" "^-rdynamic$"
  "^-(no-)?pie$"                         # POSITION_INDEPENDENT_CODE, CMP0083
  "^-fuse-ld=(bfd|lld|gold|mold)$")      # CMAKE_LINKER_TYPE

# TRUE when <token> matches one of the patterns in the list <patterns>.
function(_imce_allowed token patterns out)
  set(_result FALSE)
  foreach(_pattern IN LISTS "${patterns}")
    if(token MATCHES "${_pattern}")
      set(_result TRUE)
    endif()
  endforeach()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

# TRUE when a link library argument is acceptable: the artifact of a
# target in this build (its layer is checked through the dependency graph),
# a system library -l<name> that is not an IMCE library, or an absolute
# path outside the project; and CMake's own run-path flag for directories
# of such artifacts or outside the project.
# TRUE when an artifact path is the file it names: no symbolic link lies on
# its way, wherever it is, except above the build root (which may itself
# be reached through one). Otherwise a listed artifact of an allowed target
# could stand for another target's output.
# Whether a link named <name> in the real directory <dir>, of the form
# <form> (".so" for libx.so -> libx.so.N, "exe" for x -> x-N), lies on the
# version-link chain CMake makes for a listed artifact there: a shared
# library's name link or a link between it and its versioned file (libx.so,
# libx.so.1 for the artifact libx.so), an executable's name link (x).
function(_imce_on_version_chain dir name form out)
  set(_result FALSE)
  if(form STREQUAL ".so")
    foreach(_artifact IN LISTS "_shared_names_${dir}")
      string(LENGTH "${_artifact}" _length)
      string(LENGTH "${name}" _name_length)
      if(_name_length LESS _length)
        continue()
      endif()
      string(SUBSTRING "${name}" 0 ${_length} _head)
      string(SUBSTRING "${name}" ${_length} -1 _tail)
      if(_head STREQUAL _artifact AND _tail MATCHES "^(\\.[0-9]+)*$")
        set(_result TRUE)
      endif()
    endforeach()
  elseif(name IN_LIST "_exe_names_${dir}")
    set(_result TRUE)
  endif()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

function(_imce_unaliased path out)
  cmake_path(ABSOLUTE_PATH path BASE_DIRECTORY "${BUILD}" NORMALIZE
             OUTPUT_VARIABLE _written)
  set(_expected "${_written}")
  string(FIND "${_written}" "${_build_root}/" _in_build)
  if(_in_build EQUAL 0)
    string(LENGTH "${_build_root}/" _skip)
    string(SUBSTRING "${_written}" ${_skip} -1 _below)
    set(_expected "${_real_build_root}/${_below}")
  endif()
  # The directory must be reached without a link. The file itself may be a
  # version link (libx.so -> libx.so.1.2.3, x -> x-1.2) to a versioned file
  # beside it.
  get_filename_component(_dir "${_written}" DIRECTORY)
  get_filename_component(_name "${_written}" NAME)
  get_filename_component(_expected_dir "${_expected}" DIRECTORY)
  _imce_real_path("${_dir}" _real_dir)
  set(_result FALSE)
  if(_real_dir STREQUAL _expected_dir)
    if(NOT IS_SYMLINK "${_written}")
      set(_result TRUE)
    else()
      _imce_real_path("${_written}" _real)
      get_filename_component(_target_dir "${_real}" DIRECTORY)
      get_filename_component(_target_name "${_real}" NAME)
      string(LENGTH "${_name}" _name_length)
      string(SUBSTRING "${_target_name}" 0 ${_name_length} _head)
      string(SUBSTRING "${_target_name}" ${_name_length} -1 _tail)
      # Neither the file it names nor the file it ends at may be another
      # target's artifact.
      file(READ_SYMLINK "${_written}" _next)
      # Version links CMake makes: libx.so -> libx.so.1.2.3 for a shared
      # library, x -> x-1.2 for an executable.
      set(_form "")
      if(_name MATCHES "\\.so$" AND _tail MATCHES "^(\\.[0-9]+)+$")
        set(_form ".so")
      elseif(_tail MATCHES "^-[0-9][0-9.]*$")
        set(_form "exe")
      endif()
      set(_on_chain FALSE)
      if(_form)
        _imce_on_version_chain("${_real_dir}" "${_name}" "${_form}" _on_chain)
      endif()
      if(_target_dir STREQUAL _real_dir AND _head STREQUAL _name AND _on_chain
         AND NOT DEFINED "_owner_of_${_dir}/${_target_name}"
         AND NOT DEFINED "_owner_of_${_dir}/${_next}"
         AND NOT DEFINED "_owner_of_${_real_dir}/${_target_name}"
         AND NOT DEFINED "_owner_of_${_real_dir}/${_next}")
        set(_result TRUE)
      endif()
    endif()
  endif()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

function(_imce_library_allowed token out)
  set(_result FALSE)
  # The link line names the real file of a versioned shared library
  # (libx.so.1.2.3); the codemodel names its name link (libx.so).
  # It counts as that artifact only when it is the very file the artifact's
  # own link chain ends at; any other file of that name (a prebuilt file, a
  # link elsewhere) is no artifact.
  if(NOT token IN_LIST _artifacts AND token MATCHES "^(.*\\.so)(\\.[0-9]+)+$"
     AND CMAKE_MATCH_1 IN_LIST _artifacts)
    set(_name_link "${CMAKE_MATCH_1}")
    cmake_path(ABSOLUTE_PATH token BASE_DIRECTORY "${BUILD}" NORMALIZE
               OUTPUT_VARIABLE _token_path)
    cmake_path(ABSOLUTE_PATH _name_link BASE_DIRECTORY "${BUILD}" NORMALIZE
               OUTPUT_VARIABLE _name_link_path)
    if(NOT EXISTS "${_token_path}" AND NOT IS_SYMLINK "${_token_path}"
       AND NOT EXISTS "${_name_link_path}" AND NOT IS_SYMLINK "${_name_link_path}")
      # Nothing built yet: no file of that name exists to stand for another.
      set(token "${_name_link}")
    elseif(EXISTS "${_name_link_path}" AND EXISTS "${_token_path}")
      _imce_real_path("${_token_path}" _token_real)
      _imce_real_path("${_name_link_path}" _name_link_real)
      if(_token_real STREQUAL _name_link_real)
        set(token "${_name_link}")
      endif()
    endif()
  endif()
  if(token IN_LIST _artifacts)
    # Only the artifact of a lower or the same layer, or of a target this
    # layer's dependency closure reaches (and so inspects): a higher
    # layer's library named by its path creates no target dependency.
    set(_owner "${_owner_of_${token}}")
    _imce_target_rank("${_owner}" _owner_rank)
    _imce_unaliased("${token}" _plain_path)
    if(NOT _plain_path)
      set(_imce_aliased_artifact TRUE PARENT_SCOPE)
    elseif(_owner IN_LIST "_closure_${_layer}"
       OR (NOT _owner_rank STREQUAL "" AND NOT _owner_rank GREATER _rank))
      set(_result TRUE)
    else()
      _imce_target_rank("${_owner}" _r)
      if(NOT _r STREQUAL "" AND _r GREATER _rank)
        list(GET IMCE_CHECK_LAYERS ${_r} _higher)
        set(_imce_upward_artifact "${_higher}" PARENT_SCOPE)
      endif()
    endif()
  elseif(token MATCHES "^-l([A-Za-z0-9+_.-]+)$")
    if(NOT CMAKE_MATCH_1 MATCHES "^imce")
      set(_result TRUE)
    endif()
  elseif(token MATCHES "^-Wl,-rpath(-link)?,([^,]+)$")
    # Exactly one linker argument: the linker splits -Wl, at every comma, so
    # "-Wl,-rpath,/x,<file>" would pass <file> as an input of its own.
    # Each directory must lie outside the project, or inside no higher
    # layer's directories and hold the artifact of a target in this layer's
    # closure or of a lower layer. $ORIGIN is the directory of the inspected
    # target's artifact. Which file the loader then picks for a needed name
    # (other libraries in the directory, glibc-hwcaps subdirectories) is a
    # run-time matter the check does not inspect.
    string(REPLACE ":" ";" _dirs "${CMAKE_MATCH_2}")
    set(_result TRUE)
    foreach(_dir IN LISTS _dirs)
      if(_dir MATCHES "^\\$+ORIGIN(/.*)?$")
        set(_rest "${CMAKE_MATCH_1}")
        set(_base "${_artifact_dir_of_${_target}}")
        if(_base STREQUAL "")
          set(_result FALSE)
          continue()
        endif()
        set(_dir "${_base}${_rest}")
      endif()
      if(NOT IS_ABSOLUTE "${_dir}")
        set(_result FALSE)
        continue()
      endif()
      _imce_real_path("${_dir}" _real)
      _imce_in_project("${_real}" _inside)
      if(NOT _inside)
        continue()
      endif()
      _imce_upper_inside("${_real}" "${_rank}" _upper)
      set(_held FALSE)
      foreach(_holder IN LISTS "_dir_targets_${_real}")
        _imce_owner_rank("${_holder}" _holder_rank)
        if(_holder IN_LIST "_closure_${_layer}"
           OR (NOT _holder_rank STREQUAL "" AND NOT _holder_rank GREATER _rank))
          set(_held TRUE)
        endif()
      endforeach()
      if(NOT _upper STREQUAL "" OR NOT _held)
        set(_result FALSE)
      endif()
    endforeach()
  elseif(IS_ABSOLUTE "${token}")
    _imce_in_project("${token}" _inside)
    # A library that is gone when the check runs may have been a link a
    # build step made and removed.
    if(NOT _inside AND EXISTS "${token}")
      set(_result TRUE)
    endif()
  endif()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

# Appends to the caller's _problems each argument of the raw <fragments>
# of _target (a target of _layer) that the allowlist <patterns> does not
# admit. <role> "libraries" uses _imce_library_allowed instead.
# Linker mode switches that CMake writes around libraries, for example for
# $<LINK_LIBRARY:WHOLE_ARCHIVE,...>: they name nothing, and each library
# between them is checked on its own.
set(_linker_switches --push-state --pop-state --whole-archive
    --no-whole-archive --as-needed --no-as-needed
    --fatal-warnings)  # LINK_WARNING_AS_ERROR
function(_imce_linker_switches token out)
  set(_result FALSE)
  if(token MATCHES "^-Wl,(.+)$")
    string(REPLACE "," ";" _items "${CMAKE_MATCH_1}")
    set(_result TRUE)
    foreach(_item IN LISTS _items)
      if(NOT _item IN_LIST _linker_switches)
        set(_result FALSE)
      endif()
    endforeach()
  endif()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

function(_imce_check_raw role patterns fragments)
  foreach(_fragment IN LISTS fragments)
    _imce_require_safe("${_fragment}" "the ${role} argument of ${_target}")
    # separate_arguments and sh disagree on '\' inside quotes, and '`'
    # substitutes a command: refuse both, except CMake's own \$ORIGIN.
    string(REGEX REPLACE "\\\\\\$+ORIGIN" "" _plain "${_fragment}")
    if(_plain MATCHES "[`\\\\]")
      message(FATAL_ERROR "ImceCheckLayering: refused:\n  the ${role} "
        "argument of ${_target} '${_fragment}' holds '\\' or '`', which the "
        "check cannot read as the shell does")
    endif()
    separate_arguments(_split UNIX_COMMAND "${_fragment}")
    # "-Xlinker <arg>" passes <arg> to the linker like "-Wl,<arg>": check
    # the pair as one argument.
    set(_tokens "")
    set(_xlinker FALSE)
    foreach(_token IN LISTS _split)
      if(_xlinker)
        list(APPEND _tokens "-Wl,${_token}")
        set(_xlinker FALSE)
      elseif(_token STREQUAL "-Xlinker")
        set(_xlinker TRUE)
      else()
        list(APPEND _tokens "${_token}")
      endif()
    endforeach()
    if(_xlinker)
      list(APPEND _tokens "-Xlinker")
    endif()
    foreach(_token IN LISTS _tokens)
      set(_plain "${_token}")
      if(_token MATCHES "^-Wl,-rpath(-link)?,")
        string(REGEX REPLACE "\\$+ORIGIN" "" _plain "${_token}")
      endif()
      _imce_require_shell_safe("${_plain}" "the ${role} argument of ${_target}")
      _imce_linker_switches("${_token}" _switch)
      if(_switch)
        set(_ok TRUE)
      elseif(role STREQUAL "libraries")
        _imce_library_allowed("${_token}" _ok)
      else()
        _imce_allowed("${_token}" "${patterns}" _ok)
      endif()
      if(NOT _ok AND _imce_aliased_artifact)
        list(APPEND _problems "Layer ${_layer}: ${_target} links the library '${_token}', an artifact reached through a symbolic link")
        unset(_imce_aliased_artifact)
      elseif(NOT _ok AND NOT "${_imce_upward_artifact}" STREQUAL "")
        list(APPEND _problems "Layer ${_layer} links upward to imce_${_imce_upward_artifact} (${_target} links its library '${_token}')")
        unset(_imce_upward_artifact)
      elseif(NOT _ok)
        list(APPEND _problems "Layer ${_layer}: ${_target} has the raw argument '${_token}', which is not on the allowlist; a layer reaches other code only through CMake targets")
      endif()
    endforeach()
  endforeach()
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
        _imce_require_safe("${_f}" "the compile argument of ${_target}")
        list(APPEND _result "${_f}")
      endif()
    endforeach()
  endif()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

# Rank of a target: its layer's position for imce_<layer> and the probes of
# that layer listed in IMCE_CHECK_TARGETS_<layer>, "" for any other target.
function(_imce_target_rank name out)
  set(_result "")
  set(_r 0)
  foreach(_layer IN LISTS IMCE_CHECK_LAYERS)
    if(name IN_LIST "IMCE_CHECK_TARGETS_${_layer}")
      set(_result "${_r}")
    endif()
    math(EXPR _r "${_r} + 1")
  endforeach()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

# Rank of the layer a target belongs to: its own for a layer target or
# probe, else the lowest layer whose closure reaches it; "" for none.
function(_imce_owner_rank name out)
  _imce_target_rank("${name}" _result)
  if(_result STREQUAL "")
    set(_r 0)
    foreach(_layer IN LISTS IMCE_CHECK_LAYERS)
      if(_result STREQUAL "" AND name IN_LIST "_closure_${_layer}")
        set(_result "${_r}")
      endif()
      math(EXPR _r "${_r} + 1")
    endforeach()
  endif()
  set("${out}" "${_result}" PARENT_SCOPE)
endfunction()

# Targets each layer is responsible for: its own targets and probes, and
# every other target (helper, object or imported-into-the-build library)
# that their dependencies reach, through any number of such targets. Layer
# targets end the walk: a lower one is checked on its own, a higher one is
# upward.
foreach(_layer IN LISTS IMCE_CHECK_LAYERS)
  set(_queue ${IMCE_CHECK_TARGETS_${_layer}})
  set(_closure "")
  list(LENGTH _queue _pending)
  while(_pending GREATER 0)
    list(POP_FRONT _queue _name)
    list(LENGTH _queue _pending)
    if(_name IN_LIST _closure OR NOT DEFINED "_file_of_${_name}")
      continue()
    endif()
    list(APPEND _closure "${_name}")
    file(READ "${_file_of_${_name}}" _t)
    string(JSON _count ERROR_VARIABLE _none LENGTH "${_t}" dependencies)
    if(NOT _none AND _count GREATER 0)
      math(EXPR _last "${_count} - 1")
      foreach(_i RANGE ${_last})
        string(JSON _id GET "${_t}" dependencies ${_i} id)
        _imce_target_rank("${_name_of_${_id}}" _dep_rank)
        if(_dep_rank STREQUAL "")
          list(APPEND _queue "${_name_of_${_id}}")
          list(LENGTH _queue _pending)
        endif()
      endforeach()
    endif()
  endwhile()
  set("_closure_${_layer}" ${_closure})
endforeach()

# The build tree as written and as a real path (it may itself lie below a
# symbolic link; links inside it are what the source check refuses).
cmake_path(NORMAL_PATH BUILD OUTPUT_VARIABLE _build_root)
string(REGEX REPLACE "/+$" "" _build_root "${_build_root}")
_imce_real_path("${_build_root}" _real_build_root)
string(REGEX REPLACE "/+$" "" _real_build_root "${_real_build_root}")

# Owning target of each artifact path (relative and absolute spellings).
foreach(_name IN LISTS _all_targets)
  file(READ "${_file_of_${_name}}" _a)
  string(JSON _n ERROR_VARIABLE _none LENGTH "${_a}" artifacts)
  if(NOT _none AND _n GREATER 0)
    math(EXPR _last "${_n} - 1")
    foreach(_i RANGE ${_last})
      string(JSON _path GET "${_a}" artifacts ${_i} path)
      cmake_path(ABSOLUTE_PATH _path BASE_DIRECTORY "${BUILD}" NORMALIZE
                 OUTPUT_VARIABLE _absolute)
      set("_owner_of_${_path}" "${_name}")
      set("_owner_of_${_absolute}" "${_name}")
      if(_reconfigured AND (EXISTS "${_absolute}" OR IS_SYMLINK "${_absolute}"))
        list(APPEND _problems
          "Target ${_name} has a built artifact, but the codemodel had to be made after the build, so it may not be the configuration the build used (configure, build, then test):\n    ${_path}")
      endif()
      # Directory of each artifact (real path), and the targets it holds.
      get_filename_component(_artifact_dir "${_absolute}" DIRECTORY)
      _imce_real_path("${_artifact_dir}" _artifact_dir)
      get_filename_component(_artifact_name "${_absolute}" NAME)
      string(JSON _artifact_type GET "${_a}" type)
      if(_artifact_type STREQUAL "SHARED_LIBRARY")
        list(APPEND "_shared_names_${_artifact_dir}" "${_artifact_name}")
      elseif(_artifact_type STREQUAL "EXECUTABLE")
        list(APPEND "_exe_names_${_artifact_dir}" "${_artifact_name}")
      endif()
      # Two targets whose artifacts are one file, by real directory and
      # name or by the file the artifact finally resolves to, are refused:
      # one would stand for the other, however either is spelled.
      set(_same "${_artifact_dir}/${_artifact_name}")
      if(DEFINED "_artifact_at_${_same}"
         AND NOT "${_artifact_at_${_same}}" STREQUAL "${_name}")
        list(APPEND _problems
          "Targets ${_artifact_at_${_same}} and ${_name} write the same artifact:\n    ${_same}")
      endif()
      set("_artifact_at_${_same}" "${_name}")
      set("_owner_of_${_same}" "${_name}")
      if(EXISTS "${_absolute}")
        _imce_real_path("${_absolute}" _resolved)
        if(DEFINED "_resolved_owner_${_resolved}"
           AND NOT "${_resolved_owner_${_resolved}}" STREQUAL "${_name}")
          list(APPEND _problems
            "Targets ${_resolved_owner_${_resolved}} and ${_name} have artifacts that are one file:\n    ${_resolved}")
        endif()
        set("_resolved_owner_${_resolved}" "${_name}")
      endif()
      if(NOT DEFINED "_artifact_dir_of_${_name}")
        set("_artifact_dir_of_${_name}" "${_artifact_dir}")
      endif()
      list(APPEND "_dir_targets_${_artifact_dir}" "${_name}")
    endforeach()
  endif()
endforeach()

# Where files are written, for every target of the project and not only the
# inspected ones: a target outside every closure could otherwise write its
# output, through a symbolic link, onto a file an inspected target links.
# 1. Every target's build directory lies in the build tree, so its object
#    files do.
# 2. Every target's artifact is reached without a symbolic link.
# 3. The build tree holds no symbolic link but the version links CMake
#    makes (libx.so -> libx.so.1.2.3, x -> x-1.2) to a file beside them
#    that is no target's artifact. Only one directory is not searched: the
#    one where this project's own tests configure the fixture projects
#    (cmake/tests/fixtures below the build root, a fixed place no module
#    chooses), and no target of this project may be built inside it. A
#    CMakeCache.txt hides nothing: any configure step can write one.
set(_fixture_builds "${_build_root}/cmake/tests/fixtures")
set(_real_fixture_builds "${_real_build_root}/cmake/tests/fixtures")
foreach(_name IN LISTS _all_targets)
  file(READ "${_file_of_${_name}}" _a)
  string(JSON _target_build GET "${_a}" paths build)
  cmake_path(ABSOLUTE_PATH _target_build BASE_DIRECTORY "${_build_root}" NORMALIZE
             OUTPUT_VARIABLE _target_build_absolute)
  string(REGEX REPLACE "/+$" "" _target_build_absolute "${_target_build_absolute}")
  list(APPEND _target_build_dirs "${_target_build_absolute}|${_name}")
  if(IS_ABSOLUTE "${_target_build}" OR _target_build MATCHES "^\\.\\.(/|$)")
    list(APPEND _problems
      "Target ${_name} has its build directory outside the build tree:\n    ${_target_build}")
  endif()
  string(JSON _n ERROR_VARIABLE _none LENGTH "${_a}" artifacts)
  if(NOT _none AND _n GREATER 0)
    math(EXPR _last "${_n} - 1")
    foreach(_i RANGE ${_last})
      string(JSON _path GET "${_a}" artifacts ${_i} path)
      _imce_unaliased("${_path}" _plain_path)
      if(NOT _plain_path)
        list(APPEND _problems
          "Target ${_name} writes its artifact through a symbolic link:\n    ${_path}")
      endif()
      cmake_path(ABSOLUTE_PATH _path BASE_DIRECTORY "${_build_root}" NORMALIZE
                 OUTPUT_VARIABLE _artifact_absolute)
      string(FIND "${_artifact_absolute}" "${_fixture_builds}/" _at)
      string(FIND "${_artifact_absolute}" "${_real_fixture_builds}/" _real_at)
      if(_at EQUAL 0 OR _real_at EQUAL 0)
        list(APPEND _problems
          "Target ${_name} writes its artifact inside the directory of the test fixtures' builds:\n    ${_path}")
      endif()
    endforeach()
  endif()
endforeach()
# find matches -path as a pattern: its special characters are escaped.
# The search starts at the build root's real path: find does not descend
# into a starting point that is itself a symbolic link.
string(REGEX REPLACE "([][*?\\\\])" "\\\\\\1" _fixture_pattern "${_real_fixture_builds}")
execute_process(
  COMMAND find "${_real_build_root}" -mindepth 1 -path "${_fixture_pattern}" -prune
          -o -type l -print
  RESULT_VARIABLE _find_result OUTPUT_VARIABLE _links ERROR_VARIABLE _find_error)
if(NOT _find_result EQUAL 0)
  list(APPEND _problems
    "The build tree cannot be searched for symbolic links:\n    ${_build_root}")
endif()
if(_links MATCHES "[][;]")
  # Such a name cannot be split into a list safely: refused as a whole.
  list(APPEND _problems
    "The build tree has a symbolic link whose path holds a bracket or a semicolon")
  set(_links "")
endif()
foreach(_entry IN LISTS _target_build_dirs)
  string(REGEX REPLACE "\\|[^|]*$" "" _dir "${_entry}")
  string(REGEX REPLACE "^.*\\|" "" _target "${_entry}")
  string(FIND "${_dir}/" "${_fixture_builds}/" _at)
  string(FIND "${_dir}/" "${_real_fixture_builds}/" _real_at)
  if(_at EQUAL 0 OR _real_at EQUAL 0)
    list(APPEND _problems
      "Target ${_target} is built inside the directory of the test fixtures' builds:\n    ${_dir}")
  endif()
endforeach()
string(REPLACE "\n" ";" _links "${_links}")
foreach(_link IN LISTS _links)
  if(_link STREQUAL "")
    continue()
  endif()
  file(READ_SYMLINK "${_link}" _points_to)
  get_filename_component(_link_dir "${_link}" DIRECTORY)
  get_filename_component(_link_name "${_link}" NAME)
  string(LENGTH "${_link_name}" _name_length)
  set(_version_link FALSE)
  if(NOT _points_to MATCHES "/" AND EXISTS "${_link_dir}/${_points_to}"
     AND NOT IS_SYMLINK "${_link_dir}/${_points_to}"
     AND NOT IS_DIRECTORY "${_link_dir}/${_points_to}")
    string(SUBSTRING "${_points_to}" 0 ${_name_length} _head)
    string(SUBSTRING "${_points_to}" ${_name_length} -1 _tail)
    if(_head STREQUAL _link_name AND _tail MATCHES "^(\\.[0-9]+)+$|^-[0-9][0-9.]*$")
      set(_version_link TRUE)
    endif()
  elseif(NOT _points_to MATCHES "/" AND IS_SYMLINK "${_link_dir}/${_points_to}")
    # A chain libx.so -> libx.so.1 -> libx.so.1.2.3: judged link by link.
    string(SUBSTRING "${_points_to}" 0 ${_name_length} _head)
    string(SUBSTRING "${_points_to}" ${_name_length} -1 _tail)
    if(_head STREQUAL _link_name AND _tail MATCHES "^(\\.[0-9]+)+$")
      set(_version_link TRUE)
    endif()
  endif()
  _imce_real_path("${_link_dir}" _real_link_dir)
  if(_version_link)
    # Only on the chain CMake makes for a listed artifact of the kind the
    # form belongs to.
    if(_tail MATCHES "^-")
      _imce_on_version_chain("${_real_link_dir}" "${_link_name}" "exe" _version_link)
    else()
      _imce_on_version_chain("${_real_link_dir}" "${_link_name}" ".so" _version_link)
    endif()
  endif()
  if(_version_link AND (DEFINED "_owner_of_${_link_dir}/${_points_to}"
                        OR DEFINED "_owner_of_${_real_link_dir}/${_points_to}"))
    set(_version_link FALSE)
  endif()
  if(NOT _version_link)
    list(APPEND _problems
      "The build tree has a symbolic link, which may make one file stand for another:\n    ${_link} -> ${_points_to}")
  endif()
endforeach()

string(JSON _source_root GET "${_codemodel}" paths source)

set(_rank 0)
foreach(_layer IN LISTS IMCE_CHECK_LAYERS)
  foreach(_target IN LISTS "_closure_${_layer}")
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
        # Any target of a higher layer counts, its probes included.
        _imce_target_rank("${_other}" _other_rank)
        if(NOT _other_rank STREQUAL "" AND _other_rank GREATER _rank)
          list(APPEND _problems
            "Layer ${_layer} links upward to ${_other} (${_target} depends on it)")
        endif()
      endforeach()
    endif()

    # A sysroot (CMAKE_SYSROOT) adds its own header and library search
    # directories, which name nothing the check can follow: refused.
    string(JSON _sysroot ERROR_VARIABLE _no_sysroot GET "${_t}" link sysroot path)
    if(NOT _no_sysroot)
      list(APPEND _problems
        "Layer ${_layer}: ${_target} links with the sysroot ${_sysroot}, which is not supported")
    endif()

    # Include directories: a higher layer's directories on the compile line.
    string(JSON _groups ERROR_VARIABLE _none LENGTH "${_t}" compileGroups)
    if(NOT _none AND _groups GREATER 0)
      math(EXPR _last_group "${_groups} - 1")
      foreach(_g RANGE ${_last_group})
        string(JSON _sysroot ERROR_VARIABLE _no_sysroot
          GET "${_t}" compileGroups ${_g} sysroot path)
        if(NOT _no_sysroot)
          list(APPEND _problems
            "Layer ${_layer}: ${_target} compiles with the sysroot ${_sysroot}, which is not supported")
        endif()
        string(JSON _includes ERROR_VARIABLE _no_includes
          LENGTH "${_t}" compileGroups ${_g} includes)
        if(_no_includes OR _includes EQUAL 0)
          continue()
        endif()
        math(EXPR _last_include "${_includes} - 1")
        foreach(_k RANGE ${_last_include})
          string(JSON _path GET "${_t}" compileGroups ${_g} includes ${_k} path)
          _imce_upper_owner("${_path}" "${_rank}" _owner)
          _imce_in_own_layers("${_path}" "${_rank}" _own)
          if(NOT EXISTS "${_path}" AND NOT _own)
            # The check runs after the build: a directory that is gone may
            # have been a link a build step made and removed.
            list(APPEND _problems
              "Layer ${_layer}: ${_target} compiles with ${_path}, which does not exist when the check runs")
          endif()
          if(NOT _owner STREQUAL "")
            list(APPEND _problems
              "Layer ${_layer} links upward to imce_${_owner} (${_target} compiles with ${_path})")
          else()
            _imce_upper_link("${_path}" "${_rank}" _found)
            if(NOT _found STREQUAL "")
              list(GET _found 0 _owner)
              list(GET _found 1 _link)
              list(APPEND _problems
                "Layer ${_layer} links upward to imce_${_owner} (${_target} compiles with ${_path}, whose link ${_link} leads there)")
            endif()
          endif()
        endforeach()
      endforeach()
    endif()

    # Sources: none may lie in a directory a higher layer owns (its source
    # tree, build tree or umbrella), whichever target compiles it.
    string(JSON _n ERROR_VARIABLE _none LENGTH "${_t}" sources)
    if(NOT _none AND _n GREATER 0)
      math(EXPR _last "${_n} - 1")
      foreach(_i RANGE ${_last})
        string(JSON _source GET "${_t}" sources ${_i} path)
        _imce_require_safe("${_source}" "the source of ${_target}")
        cmake_path(ABSOLUTE_PATH _source BASE_DIRECTORY "${_source_root}"
                   OUTPUT_VARIABLE _source)
        _imce_upper_owner("${_source}" "${_rank}" _owner)
        if(NOT _owner STREQUAL "")
          list(APPEND _problems
            "Layer ${_layer} links upward to imce_${_owner} (${_target} has the source ${_source})")
        endif()
        # A source the target links but does not compile, named as an
        # object file or library, creates no target dependency. It is
        # accepted only as an artifact the codemodel lists (such as the
        # objects of an OBJECT library) of a target in this layer's closure
        # or of a lower layer, and only by its own path: no symbolic link
        # may lie on its way (above the build root aside), so it cannot
        # stand for another file. Where CMake puts other
        # objects (CMakeFiles/<t>.dir, or .o/<hash> under the SHORT
        # strategy) is not relied on: any other such source is refused.
        cmake_path(NORMAL_PATH _source OUTPUT_VARIABLE _normal_source)
        set(_producer "")
        if(DEFINED "_owner_of_${_normal_source}")
          set(_producer "${_owner_of_${_normal_source}}")
        endif()
        string(JSON _group ERROR_VARIABLE _not_compiled
               GET "${_t}" sources ${_i} compileGroupIndex)
        set(_linked_suffix "\\.(o|obj|a|lib|so|dylib)(\\.[0-9]+)*$")
        if(_not_compiled AND _normal_source MATCHES "${_linked_suffix}")
          if(_producer STREQUAL "")
            list(APPEND _problems
              "Layer ${_layer}: ${_target} has the source ${_source}, an object file or library that is no artifact the codemodel lists")
          endif()
          _imce_unaliased("${_normal_source}" _plain_path)
          if(NOT _plain_path)
            list(APPEND _problems
              "Layer ${_layer}: ${_target} has the source ${_source}, reached through a symbolic link")
          endif()
        endif()
        if(NOT _producer STREQUAL "")
          _imce_target_rank("${_producer}" _producer_rank)
          if(NOT _producer IN_LIST "_closure_${_layer}"
             AND (_producer_rank STREQUAL "" OR _producer_rank GREATER _rank))
            list(APPEND _problems
              "Layer ${_layer}: ${_target} has the source ${_source}, the output of ${_producer}, which is outside the layer's closure and lower layers")
          endif()
        endif()
      endforeach()
    endif()

    # Archiver arguments of a static library, against the allowlist.
    string(JSON _n ERROR_VARIABLE _none LENGTH "${_t}" archive commandFragments)
    if(NOT _none AND _n GREATER 0)
      math(EXPR _last "${_n} - 1")
      foreach(_i RANGE ${_last})
        string(JSON _fragment GET "${_t}" archive commandFragments ${_i} fragment)
        _imce_check_raw(archive _allowed_flags "${_fragment}")
      endforeach()
    endif()

    # Raw arguments: compile fragments of each group and the link command,
    # against the allowlist.
    string(JSON _groups ERROR_VARIABLE _none LENGTH "${_t}" compileGroups)
    if(NOT _none AND _groups GREATER 0)
      math(EXPR _last_group "${_groups} - 1")
      foreach(_g RANGE ${_last_group})
        string(JSON _array ERROR_VARIABLE _no
          GET "${_t}" compileGroups ${_g} compileCommandFragments)
        if(NOT _no)
          _imce_fragments("${_array}" _found)
          _imce_check_raw(compile _allowed_flags "${_found}")
        endif()
      endforeach()
    endif()
    string(JSON _n ERROR_VARIABLE _none LENGTH "${_t}" link commandFragments)
    if(NOT _none AND _n GREATER 0)
      math(EXPR _last "${_n} - 1")
      foreach(_i RANGE ${_last})
        string(JSON _fragment GET "${_t}" link commandFragments ${_i} fragment)
        string(JSON _role GET "${_t}" link commandFragments ${_i} role)
        if(_role STREQUAL "flags")
          _imce_check_raw(flags _allowed_link_flags "${_fragment}")
        elseif(_role STREQUAL "libraries")
          _imce_check_raw(libraries "" "${_fragment}")
        else()
          # libraryPath (link_directories), frameworkPath: directories.
          list(APPEND _problems "Layer ${_layer}: ${_target} has the raw argument '${_fragment}' (${_role}), which is not on the allowlist; a layer reaches other code only through CMake targets")
        endif()
      endforeach()
    endif()
  endforeach()
  math(EXPR _rank "${_rank} + 1")
endforeach()

list(LENGTH _problems _problem_count)
if(_problem_count GREATER 0)
  list(REMOVE_DUPLICATES _problems)
  list(JOIN _problems "\n  " _list)
  message(FATAL_ERROR "ImceCheckLayering: a layer links only the layers "
                      "below it (${IMCE_CHECK_LAYERS}):\n  ${_list}")
endif()
message(STATUS "ImceCheckLayering: ${IMCE_CHECK_LAYERS} link only downwards")
