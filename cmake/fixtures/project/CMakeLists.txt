# SPDX-License-Identifier: Apache-2.0
# Fixture project for the build-policy tests of CTX-BUILD: two layers built
# with cmake/ImceBuild.cmake, modules discovered by their CMakeLists.txt
# (foundation/probe, and foundation/group/nested below a directory without
# one), and deliberate violations switched on by options.
cmake_minimum_required(VERSION 3.25)
project(ImceBuildFixture LANGUAGES CXX)

set(IMCE_CMAKE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.."
    CACHE PATH "Directory of ImceBuild.cmake")
option(IMCE_FIXTURE_WARNING "Add a source with an unused variable" OFF)
set(IMCE_FIXTURE_UPWARD "" CACHE STRING
    "A way for foundation to reach kernels (see the branches below)")
option(IMCE_FIXTURE_NO_KERNELS "Leave out the required kernels layer" OFF)
option(IMCE_FIXTURE_TWINS
       "Add modules foundation/clock and foundation/device with one test file name"
       OFF)

list(PREPEND CMAKE_MODULE_PATH "${IMCE_CMAKE_DIR}")
include(ImceBuild)
include(CTest)

set(IMCE_REQUIRED_LAYERS foundation kernels)
add_subdirectory(foundation)
if(NOT IMCE_FIXTURE_NO_KERNELS)
  add_subdirectory(kernels)
endif()

if(IMCE_FIXTURE_UPWARD STREQUAL "DIRECT")
  target_link_libraries(imce_foundation PUBLIC IMCE::kernels)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "GENEX")
  target_link_libraries(imce_foundation
    PUBLIC "$<BUILD_INTERFACE:IMCE::kernels>")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "INDIRECT")
  add_library(fixture_helper INTERFACE)
  target_link_libraries(fixture_helper INTERFACE IMCE::kernels)
  target_link_libraries(imce_foundation PRIVATE fixture_helper)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "PROPERTY")
  # The target is selected through a property the check cannot read.
  set_property(TARGET imce_foundation PROPERTY FIXTURE_BACKEND IMCE::kernels)
  target_link_libraries(imce_foundation
    PRIVATE "$<TARGET_PROPERTY:imce_foundation,FIXTURE_BACKEND>")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "INSTALL")
  # An install-only part followed by a build-tree part.
  target_link_libraries(imce_foundation PUBLIC
    "$<INSTALL_INTERFACE:x>$<BUILD_INTERFACE:IMCE::kernels>")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "LINK_DIRECT")
  add_library(fixture_direct INTERFACE)
  set_property(TARGET fixture_direct
    PROPERTY INTERFACE_LINK_LIBRARIES_DIRECT IMCE::kernels)
  target_link_libraries(imce_foundation PRIVATE fixture_direct)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "LOCAL_IMPORTED")
  # Handled in foundation/CMakeLists.txt: a directory-local imported target.
elseif(IMCE_FIXTURE_UPWARD STREQUAL "INTERFACE")
  # Not used by foundation itself, only passed to its consumers.
  target_link_libraries(imce_foundation INTERFACE IMCE::kernels)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SUBDIR")
  # A directory inside kernels' include root, without linking kernels.
  target_include_directories(imce_foundation PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include/imce")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "RAWINCLUDE")
  target_compile_options(imce_foundation PRIVATE
    "-I${CMAKE_CURRENT_SOURCE_DIR}/kernels/include")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "RAWLINK")
  # Linker arguments only: no target name and no include directory.
  target_link_libraries(imce_foundation INTERFACE
    "-L${CMAKE_CURRENT_BINARY_DIR}/kernels" -limce_kernels)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "RAWINCLUDE_RELATIVE")
  # The kernels include root relative to the directory the compiler runs in.
  file(RELATIVE_PATH _relative "${CMAKE_BINARY_DIR}"
       "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include")
  target_compile_options(imce_foundation PRIVATE "-I${_relative}")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "RAWLINK_RELATIVE")
  # kernels' archive named relative to the directory the linker runs in.
  target_link_libraries(imce_foundation INTERFACE
    "-Wl,kernels/libimce_kernels.a")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "RAWLINK_RSP")
  # A linker response file that names kernels' library.
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/deps.rsp"
       "-L${CMAKE_CURRENT_BINARY_DIR}/kernels -limce_kernels\n")
  target_link_libraries(imce_foundation INTERFACE "-Wl,@deps.rsp")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "RAWSELF")
  # A raw include path to the layer's own headers: not upward, but a raw
  # selector of a project directory, which only targets may add.
  target_compile_options(imce_foundation PRIVATE
    "-I${CMAKE_CURRENT_SOURCE_DIR}/foundation/include")
elseif(IMCE_FIXTURE_UPWARD MATCHES
       "^CONSUMER_(STATIC|SHARED|MODULE|OBJECT)_LIBRARY$")
  # kernels only for a consumer of the given type.
  string(REGEX REPLACE "^CONSUMER_" "" _type "${IMCE_FIXTURE_UPWARD}")
  target_link_libraries(imce_foundation INTERFACE
    "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,${_type}>:IMCE::kernels>")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "RSP_INCLUDE")
  # A response file as the operand of -include; the compiler expands it.
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/header.rsp"
       "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include/imce/kernels/kernels.h\n")
  target_compile_options(imce_foundation PRIVATE "SHELL:-include @header.rsp")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SCRIPT_TEXT")
  # -T with the script text.ld attached, not the -Ttext section address.
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL
    target_link_options imce_foundation_link PRIVATE "-Wl,-Ttext.ld")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "RAWINCLUDE_SYMLINK")
  # up -> foundation/include/imce, so up/../../../kernels/include is kernels'
  # include root once the link is followed, but from neither directory the
  # tool may run in when '..' is collapsed first.
  file(CREATE_LINK "${CMAKE_CURRENT_SOURCE_DIR}/foundation/include/imce"
       "${CMAKE_BINARY_DIR}/up" SYMBOLIC)
  target_compile_options(imce_foundation PRIVATE
    "-Iup/../../../kernels/include")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "ROOT_INCLUDE")
  # The filesystem root, which contains every layer, as an include directory.
  target_include_directories(imce_foundation PRIVATE /)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "RAWINCLUDE_ROOT")
  target_compile_options(imce_foundation PRIVATE -I/)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "IPREFIX")
  # kernels' include root through -iprefix/-iwithprefix, relative to the
  # directory the compiler runs in: options the check does not interpret.
  file(RELATIVE_PATH _relative "${CMAKE_BINARY_DIR}"
       "${CMAKE_CURRENT_SOURCE_DIR}/kernels/")
  target_compile_options(imce_foundation PRIVATE
    "SHELL:-iprefix ${_relative}/" "SHELL:-iwithprefix include")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "ARTIFACT_PATH")
  # kernels' archive named by its path: no target, so no target dependency.
  target_link_libraries(imce_foundation INTERFACE
    "${CMAKE_CURRENT_BINARY_DIR}/kernels/libimce_kernels.a")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "ARCHIVE_OBJECT")
  # An object file of kernels added to foundation's archive by an option.
  set_property(TARGET imce_foundation PROPERTY STATIC_LIBRARY_OPTIONS
    "${CMAKE_CURRENT_BINARY_DIR}/kernels/CMakeFiles/imce_kernels.dir/src/kernels.cc.o")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "BRIDGE")
  # A helper target that compiles kernels' source with kernels' headers.
  add_library(fixture_bridge STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/kernels/src/kernels.cc")
  target_include_directories(fixture_bridge PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include")
  target_link_libraries(imce_foundation PUBLIC fixture_bridge)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "FOREIGN_SOURCE")
  # kernels' source compiled into foundation.
  target_sources(imce_foundation PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/kernels/src/kernels.cc")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "PCH")
  # Precompiled headers are not supported: their flags (-include of a
  # generated header) are outside the allowlist.
  target_precompile_headers(imce_foundation PRIVATE <vector>)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SYMLINK_BELOW")
  # An include directory of foundation's own holding a link to kernels'
  # headers: "k/kernels.h" resolves to kernels' header.
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/shim")
  file(CREATE_LINK "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include/imce/kernels"
       "${CMAKE_BINARY_DIR}/shim/k" SYMBOLIC)
  target_include_directories(imce_foundation PRIVATE "${CMAKE_BINARY_DIR}/shim")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SYMLINK_CHAIN")
  # Two links: shim/a -> mid, mid/k -> kernels' headers ("a/k/kernels.h").
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/mid" "${CMAKE_BINARY_DIR}/shim")
  file(CREATE_LINK "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include/imce/kernels"
       "${CMAKE_BINARY_DIR}/mid/k" SYMBOLIC)
  file(CREATE_LINK "${CMAKE_BINARY_DIR}/mid" "${CMAKE_BINARY_DIR}/shim/a"
       SYMBOLIC)
  target_include_directories(imce_foundation PRIVATE "${CMAKE_BINARY_DIR}/shim")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SYMLINK_BRACKET")
  # The same link below a directory whose name is a glob character class.
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/shim[1]")
  file(CREATE_LINK "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include/imce/kernels"
       "${CMAKE_BINARY_DIR}/shim[1]/k" SYMBOLIC)
  target_include_directories(imce_foundation PRIVATE "${CMAKE_BINARY_DIR}/shim[1]")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SYMLINK_SEMICOLON")
  # A link whose name holds ';' ("k;z/kernels.h").
  string(ASCII 59 _semicolon)
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/shim")
  file(CREATE_LINK "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include/imce/kernels"
       "${CMAKE_BINARY_DIR}/shim/k${_semicolon}z" SYMBOLIC)
  target_include_directories(imce_foundation PRIVATE "${CMAKE_BINARY_DIR}/shim")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "NOTFOUND_CLOSURE")
  # A helper whose name ends in -NOTFOUND in the closure walk, and an
  # upward interface link the probes must still see.
  add_custom_target(z-NOTFOUND)
  add_dependencies(imce_foundation z-NOTFOUND)
  target_link_libraries(imce_foundation INTERFACE IMCE::kernels)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "NOTFOUND_LINK")
  # A link to kernels' headers whose name ends in -NOTFOUND.
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/shim")
  file(CREATE_LINK "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include/imce/kernels"
       "${CMAKE_BINARY_DIR}/shim/k-NOTFOUND" SYMBOLIC)
  target_include_directories(imce_foundation PRIVATE "${CMAKE_BINARY_DIR}/shim")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "BRACKET_ARGUMENT")
  # An unbalanced '[' that would keep -I in one list item with -DX=[.
  target_compile_options(imce_foundation PRIVATE
    "SHELL:-DX=[ -I${CMAKE_CURRENT_SOURCE_DIR}/kernels/include")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "BACKSLASH_LINK")
  # shim/k -> other/d\/lnk -> kernels' headers; file() would turn the '\'
  # into '/', so the shell makes the names.
  execute_process(COMMAND mkdir -p "${CMAKE_BINARY_DIR}/other/d\\"
                                   "${CMAKE_BINARY_DIR}/shim")
  execute_process(COMMAND ln -sfn
    "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include/imce/kernels"
    "${CMAKE_BINARY_DIR}/other/d\\/lnk")
  execute_process(COMMAND ln -sfn "${CMAKE_BINARY_DIR}/other/d\\/lnk"
                                  "${CMAKE_BINARY_DIR}/shim/k")
  target_include_directories(imce_foundation PRIVATE "${CMAKE_BINARY_DIR}/shim")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "BACKSLASH_LIBRARY")
  # A link library named by a path whose directory name ends in '\'.
  target_link_libraries(imce_foundation INTERFACE "/nonexistent/x\\/libk.a")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "GLOB_SYSTEM_INCLUDE")
  # -isystem is a word of its own: the shell expands "kerne?s" to kernels.
  target_include_directories(imce_foundation SYSTEM PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/kerne?s/include")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "GLOB_LIBRARY")
  # A nonexistent path the shell expands to kernels' archive.
  target_link_libraries(imce_foundation INTERFACE
    "-Wl,--as-needed ${CMAKE_CURRENT_BINARY_DIR}/kerne?s/libimce_kernels.a")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "BACKQUOTE_LIBRARY")
  # Command substitution naming kernels' archive.
  target_link_libraries(imce_foundation INTERFACE
    "-Wl,--push-state /`pwd`/kernels/libimce_kernels.a -Wl,--pop-state")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SYSROOT")
  # A sysroot whose usr/local/include could hold kernels' headers.
  set(CMAKE_SYSROOT "${CMAKE_BINARY_DIR}/sysroot")
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/sysroot")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "VANISHED_INCLUDE")
  # An include directory a build step could make as a link and remove.
  target_include_directories(imce_foundation PRIVATE
    "${CMAKE_BINARY_DIR}/../vanished/inc")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "RPATH_UPWARD")
  # kernels' build directory on the run path of foundation's consumers.
  target_link_libraries(imce_foundation INTERFACE
    "-Wl,-rpath,${CMAKE_CURRENT_BINARY_DIR}/kernels")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "ORIGIN_UPWARD")
  # The same through $ORIGIN, relative to the probes in the build root.
  target_link_libraries(imce_foundation INTERFACE
    [=[-Wl,-rpath,\$$ORIGIN/kernels]=])
elseif(IMCE_FIXTURE_UPWARD STREQUAL "MISSING_LIBRARY")
  # A library outside the project that is not there when the check runs.
  target_link_libraries(imce_foundation INTERFACE "/nonexistent/libk.a")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "PROBE_DEPENDENCY")
  # Foundation takes kernels code through kernels' object probe, cut loose
  # from IMCE::kernels; deferred until the probes exist.
  function(_fixture_probe_dependency)
    set_property(TARGET imce_kernels_object_consumer PROPERTY LINK_LIBRARIES "")
    set_property(TARGET imce_kernels_object_consumer
                 PROPERTY INTERFACE_LINK_LIBRARIES "")
    set_property(TARGET imce_kernels_object_consumer PROPERTY SOURCES
                 "${CMAKE_CURRENT_SOURCE_DIR}/kernels/src/kernels.cc")
    target_include_directories(imce_kernels_object_consumer PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include")
    target_link_libraries(imce_foundation PRIVATE imce_kernels_object_consumer)
  endfunction()
  cmake_language(DEFER DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
                 CALL _fixture_probe_dependency)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "OBJECT_SOURCE")
  # Foundation compiles kernels code by naming a helper's object file as a
  # plain source: no target dependency is recorded.
  add_library(fixture_kobj OBJECT EXCLUDE_FROM_ALL
    "${CMAKE_CURRENT_SOURCE_DIR}/kernels/src/kernels.cc")
  target_include_directories(fixture_kobj PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include")
  set(_object "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/fixture_kobj.dir/kernels/src/kernels.cc.o")
  set_source_files_properties("${_object}" PROPERTIES
    GENERATED TRUE EXTERNAL_OBJECT TRUE)
  target_sources(imce_foundation PRIVATE "${_object}")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "STATIC_OBJECT_SOURCE")
  # As OBJECT_SOURCE, with a static helper: its object files are no
  # artifact in the codemodel, but lie in its object directory.
  add_library(fixture_kstatic STATIC EXCLUDE_FROM_ALL
    "${CMAKE_CURRENT_SOURCE_DIR}/kernels/src/kernels.cc")
  target_include_directories(fixture_kstatic PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include")
  set(_object "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/fixture_kstatic.dir/kernels/src/kernels.cc.o")
  set_source_files_properties("${_object}" PROPERTIES
    GENERATED TRUE EXTERNAL_OBJECT TRUE)
  target_sources(imce_foundation PRIVATE "${_object}")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "LOOSE_OBJECT_SOURCE")
  # An object file no target produces (here one a custom command writes),
  # named as a source: refused.
  set(_object "${CMAKE_CURRENT_BINARY_DIR}/loose/kernels.o")
  add_custom_command(OUTPUT "${_object}"
    COMMAND "${CMAKE_CXX_COMPILER}" -c
            "${CMAKE_CURRENT_SOURCE_DIR}/kernels/src/kernels.cc"
            "-I${CMAKE_CURRENT_SOURCE_DIR}/kernels/include" -o "${_object}")
  set_source_files_properties("${_object}" PROPERTIES
    GENERATED TRUE EXTERNAL_OBJECT TRUE)
  target_sources(imce_foundation PRIVATE "${_object}")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SPOOFED_OBJECT_DIRECTORY")
  # An object-named file outside the target's real object directory, under
  # a path spelled like it (a source-tree look-alike behaves the same):
  # produced by no target, so refused.
  set(_spoof "${CMAKE_CURRENT_BINARY_DIR}/spoof/foundation/CMakeFiles/imce_foundation_link.dir")
  file(MAKE_DIRECTORY "${_spoof}")
  file(WRITE "${_spoof}/deps.o" "INPUT(kernels/libimce_kernels.a)\n")
  target_sources(imce_foundation INTERFACE "${_spoof}/deps.o")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "NESTED_OBJECT_DIRECTORY")
  # A helper outside foundation's closure built inside foundation's own
  # object directory; its object file, named as a foundation source, is the
  # helper's output.
  set(_nest "${CMAKE_CURRENT_BINARY_DIR}/foundation/CMakeFiles/imce_foundation.dir/k")
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/nested" "${_nest}")
  set(_object "${_nest}/CMakeFiles/fixture_knested.dir/nested.cc.o")
  set_source_files_properties("${_object}" PROPERTIES
    GENERATED TRUE EXTERNAL_OBJECT TRUE)
  target_sources(imce_foundation PRIVATE "${_object}")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "REVERSE_NESTED_OBJECT_DIRECTORY")
  # The reverse nesting: a foundation helper built inside the object
  # directory of a target outside foundation's closure, so that target's
  # object file also lies in the helper's object directory. Both are
  # possible producers; the outside one is refused.
  set(_outer "${CMAKE_CURRENT_BINARY_DIR}/elsewhere/n")
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/nested" "${_outer}")
  set(_inner "${_outer}/CMakeFiles/fixture_knested.dir/a")
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/nested_helper" "${_inner}")
  target_link_libraries(imce_foundation PRIVATE fixture_fhelper)
  target_sources(fixture_knested PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/nested/a/CMakeFiles/fixture_fhelper.dir/k.cc")
  set(_object "${_inner}/CMakeFiles/fixture_fhelper.dir/k.cc.o")
  set_source_files_properties("${_object}" PROPERTIES
    GENERATED TRUE EXTERNAL_OBJECT TRUE)
  target_sources(imce_foundation PRIVATE "${_object}")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "LINKED_OBJECT_DIRECTORY")
  # A target outside foundation's closure whose object directory is a
  # symbolic link to a foundation helper's: its object file is named
  # through the helper's directory only, yet it is that target's output.
  set(_outer "${CMAKE_CURRENT_BINARY_DIR}/elsewhere/n")
  set(_helper "${CMAKE_CURRENT_BINARY_DIR}/elsewhere/h")
  file(MAKE_DIRECTORY "${_outer}/CMakeFiles"
       "${_helper}/CMakeFiles/fixture_fhelper.dir")
  if(NOT IS_SYMLINK "${_outer}/CMakeFiles/fixture_knested.dir")
    file(CREATE_LINK "${_helper}/CMakeFiles/fixture_fhelper.dir"
         "${_outer}/CMakeFiles/fixture_knested.dir" SYMBOLIC)
  endif()
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/nested" "${_outer}")
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/nested_helper" "${_helper}")
  target_link_libraries(imce_foundation PRIVATE fixture_fhelper)
  set(_object "${_helper}/CMakeFiles/fixture_fhelper.dir/nested.cc.o")
  set_source_files_properties("${_object}" PROPERTIES
    GENERATED TRUE EXTERNAL_OBJECT TRUE)
  target_sources(imce_foundation PRIVATE "${_object}")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SYMLINKED_ARTIFACT")
  # An allowed OBJECT library whose object directory is a symbolic link to
  # somewhere else: its listed artifact path would stand for whatever file
  # lies there, so it is refused.
  set(_elsewhere "${CMAKE_CURRENT_BINARY_DIR}/elsewhere/objects")
  file(MAKE_DIRECTORY "${_elsewhere}" "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles")
  if(NOT IS_SYMLINK "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/fixture_fobj.dir")
    file(CREATE_LINK "${_elsewhere}"
         "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/fixture_fobj.dir" SYMBOLIC)
  endif()
  add_library(fixture_fobj OBJECT
    "${CMAKE_CURRENT_SOURCE_DIR}/nested_helper/helper.cc")
  target_sources(imce_foundation PRIVATE "$<TARGET_OBJECTS:fixture_fobj>")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "ALIASED_LIBRARY")
  # A foundation helper whose archive is written through a symbolic link
  # into another target's object directory, under that object's name: its
  # listed artifact would stand for the other target's output.
  set(_alias "${CMAKE_CURRENT_BINARY_DIR}/alias")
  set(_other "${CMAKE_CURRENT_BINARY_DIR}/elsewhere/objects")
  file(MAKE_DIRECTORY "${_other}")
  if(NOT IS_SYMLINK "${_alias}")
    file(CREATE_LINK "${_other}" "${_alias}" SYMBOLIC)
  endif()
  add_library(fixture_falias STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/nested_helper/helper.cc")
  set_target_properties(fixture_falias PROPERTIES ARCHIVE_OUTPUT_DIRECTORY
    "${_alias}" PREFIX "" OUTPUT_NAME "k.cc" SUFFIX ".o")
  target_link_libraries(imce_foundation PUBLIC fixture_falias)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "REVERSED_ALIAS")
  # The link on the writer's side: a target in no layer's closure writes
  # its archive through a symbolic link onto the plain path of a foundation
  # helper's artifact.
  set(_plain "${CMAKE_CURRENT_BINARY_DIR}/plain")
  set(_link "${CMAKE_CURRENT_BINARY_DIR}/writer")
  file(MAKE_DIRECTORY "${_plain}")
  if(NOT IS_SYMLINK "${_link}")
    file(CREATE_LINK "${_plain}" "${_link}" SYMBOLIC)
  endif()
  add_library(fixture_fplain STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/nested_helper/helper.cc")
  set_target_properties(fixture_fplain PROPERTIES ARCHIVE_OUTPUT_DIRECTORY
    "${_plain}" PREFIX "" OUTPUT_NAME "k.cc" SUFFIX ".o")
  target_link_libraries(imce_foundation PUBLIC fixture_fplain)
  add_library(fixture_kwriter STATIC "${CMAKE_CURRENT_SOURCE_DIR}/nested/nested.cc")
  set_target_properties(fixture_kwriter PROPERTIES ARCHIVE_OUTPUT_DIRECTORY
    "${_link}" PREFIX "" OUTPUT_NAME "k.cc" SUFFIX ".o")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "FAKE_CACHE")
  # A CMakeCache.txt written beside a symbolic link, to pass the directory
  # off as another project's build tree: it hides nothing.
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/.o/elsewhere")
  file(WRITE "${CMAKE_BINARY_DIR}/.o/CMakeCache.txt" "")
  if(NOT IS_SYMLINK "${CMAKE_BINARY_DIR}/.o/link")
    file(CREATE_LINK "${CMAKE_BINARY_DIR}/.o/elsewhere"
      "${CMAKE_BINARY_DIR}/.o/link" SYMBOLIC)
  endif()
elseif(IMCE_FIXTURE_UPWARD STREQUAL "FIXTURE_DIRECTORY")
  # A target of the project built in the one directory the link search
  # leaves out.
  add_subdirectory(nested_helper
    "${CMAKE_BINARY_DIR}/cmake/tests/fixtures/inner")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "FIXTURE_ARTIFACT")
  # A foundation helper whose artifact is written into the one directory
  # the link search leaves out.
  add_library(fixture_fshared SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/nested_helper/helper.cc")
  set_target_properties(fixture_fshared PROPERTIES LIBRARY_OUTPUT_DIRECTORY
    "${CMAKE_BINARY_DIR}/cmake/tests/fixtures/out")
  target_link_libraries(imce_foundation PUBLIC fixture_fshared)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "NAME_LINK_TO_ARTIFACT")
  # A foundation helper's name link that leads to another target's
  # artifact beside it: libf.so -> libf.so.1, built from kernels sources.
  set(_out "${CMAKE_CURRENT_BINARY_DIR}/out")
  file(MAKE_DIRECTORY "${_out}")
  if(NOT IS_SYMLINK "${_out}/libf.so")
    file(CREATE_LINK "libf.so.1" "${_out}/libf.so" SYMBOLIC)
  endif()
  add_library(fixture_fshared SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/nested_helper/helper.cc")
  set_target_properties(fixture_fshared PROPERTIES LIBRARY_OUTPUT_DIRECTORY
    "${_out}" OUTPUT_NAME f)
  target_link_libraries(imce_foundation PUBLIC fixture_fshared)
  add_library(fixture_kshared SHARED "${CMAKE_CURRENT_SOURCE_DIR}/nested/nested.cc")
  set_target_properties(fixture_kshared PROPERTIES LIBRARY_OUTPUT_DIRECTORY
    "${_out}" OUTPUT_NAME f SUFFIX ".so.1")
  add_dependencies(fixture_kshared fixture_fshared)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "REAL_SPELLING")
  # NAME_LINK_TO_ARTIFACT with the other target's output directory spelled
  # by its real path, for a build root below a symbolic link.
  set(_out "${CMAKE_CURRENT_BINARY_DIR}/out")
  file(MAKE_DIRECTORY "${_out}")
  file(REAL_PATH "${_out}" _real_out)
  if(NOT IS_SYMLINK "${_out}/libf.so")
    file(CREATE_LINK "libf.so.1" "${_out}/libf.so" SYMBOLIC)
  endif()
  add_library(fixture_fshared SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/nested_helper/helper.cc")
  set_target_properties(fixture_fshared PROPERTIES LIBRARY_OUTPUT_DIRECTORY
    "${_out}" OUTPUT_NAME f)
  target_link_libraries(imce_foundation PUBLIC fixture_fshared)
  add_library(fixture_kshared SHARED "${CMAKE_CURRENT_SOURCE_DIR}/nested/nested.cc")
  set_target_properties(fixture_kshared PROPERTIES LIBRARY_OUTPUT_DIRECTORY
    "${_real_out}" OUTPUT_NAME f SUFFIX ".so.1")
  add_dependencies(fixture_kshared fixture_fshared)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "VERSIONED_SPELLING")
  # REAL_SPELLING with the other target versioned: its real file is no
  # listed artifact, but both targets' artifacts are out/libf.so.
  set(_out "${CMAKE_CURRENT_BINARY_DIR}/out")
  file(MAKE_DIRECTORY "${_out}")
  file(REAL_PATH "${_out}" _real_out)
  if(NOT IS_SYMLINK "${_out}/libf.so")
    file(CREATE_LINK "libf.so.1.2" "${_out}/libf.so" SYMBOLIC)
  endif()
  add_library(fixture_fshared SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/nested_helper/helper.cc")
  set_target_properties(fixture_fshared PROPERTIES LIBRARY_OUTPUT_DIRECTORY
    "${_out}" OUTPUT_NAME f)
  target_link_libraries(imce_foundation PUBLIC fixture_fshared)
  add_library(fixture_kshared SHARED "${CMAKE_CURRENT_SOURCE_DIR}/nested/nested.cc")
  set_target_properties(fixture_kshared PROPERTIES LIBRARY_OUTPUT_DIRECTORY
    "${_real_out}" OUTPUT_NAME f VERSION 1.2)
  add_dependencies(fixture_kshared fixture_fshared)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "ARCHIVE_VERSION_LINK")
  # A static archive given the link an executable's version would have
  # (libfixture_fx.a -> libfixture_fx.a-1): CMake makes none for an archive.
  add_library(fixture_fx STATIC "${CMAKE_CURRENT_SOURCE_DIR}/nested_helper/helper.cc")
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/libfixture_fx.a-1" "")
  if(NOT IS_SYMLINK "${CMAKE_CURRENT_BINARY_DIR}/libfixture_fx.a")
    file(CREATE_LINK "libfixture_fx.a-1" "${CMAKE_CURRENT_BINARY_DIR}/libfixture_fx.a" SYMBOLIC)
  endif()
  target_link_libraries(imce_foundation PRIVATE fixture_fx)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "FOREIGN_VERSIONED_FILE")
  # An unversioned foundation library libfz.so and, beside it, a file
  # libfz.so.1 that is not the end of its chain (here a prebuilt file),
  # linked as an imported library.
  set(_out "${CMAKE_CURRENT_BINARY_DIR}/fz")
  file(MAKE_DIRECTORY "${_out}")
  file(WRITE "${_out}/libfz.so.1" "")
  add_library(fixture_fz SHARED "${CMAKE_CURRENT_SOURCE_DIR}/nested_helper/helper.cc")
  set_target_properties(fixture_fz PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${_out}"
    OUTPUT_NAME fz)
  add_library(fixture_fzimp SHARED IMPORTED)
  set_target_properties(fixture_fzimp PROPERTIES IMPORTED_LOCATION "${_out}/libfz.so.1")
  target_link_libraries(imce_foundation PRIVATE fixture_fz fixture_fzimp)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SKIPPED_REGENERATION")
  # The stamp that makes the first build configure once more is removed, so
  # the tree is built from a configuration that left no codemodel reply.
  file(REMOVE "${CMAKE_BINARY_DIR}/CMakeFiles/imce-codemodel.stamp")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SHARED_OUTPUT_DIRECTORY")
  # Not upward: one library directory for every layer, a shared helper per
  # layer linked only by its own layer; CMake puts lib/ on the run path.
  set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lib")
  add_library(fixture_foundation_helper SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/foundation/src/foundation.cc")
  target_link_libraries(imce_foundation PUBLIC fixture_foundation_helper)
  add_library(fixture_kernels_helper SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/kernels/src/kernels.cc")
  target_link_libraries(imce_kernels PUBLIC fixture_kernels_helper)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "UNREADABLE_DIRECTORY")
  # shim/h can be searched but not listed; shim/h/k -> kernels' headers.
  execute_process(COMMAND chmod u+rwx "${CMAKE_BINARY_DIR}/shim/h" ERROR_QUIET)
  execute_process(COMMAND mkdir -p "${CMAKE_BINARY_DIR}/shim/h")
  execute_process(COMMAND ln -sfn
    "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include/imce/kernels"
    "${CMAKE_BINARY_DIR}/shim/h/k")
  execute_process(COMMAND chmod 0311 "${CMAKE_BINARY_DIR}/shim/h")
  target_include_directories(imce_foundation PRIVATE "${CMAKE_BINARY_DIR}/shim")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "RPATH_COMMA")
  # The linker splits -Wl, at commas: kernels' archive as a second argument.
  target_link_libraries(imce_foundation INTERFACE
    "-Wl,-rpath,/nonexistent,${CMAKE_CURRENT_BINARY_DIR}/kernels/libimce_kernels.a")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "IPO")
  # Not upward: interprocedural optimisation, whose flags CMake generates
  # (configuration and the layering test only: linking LTO objects depends
  # on the host's linker, not on the check).
  set_property(TARGET imce_foundation PROPERTY
    INTERPROCEDURAL_OPTIMIZATION ON)
elseif(IMCE_FIXTURE_UPWARD STREQUAL "GENERATED_LINK_FLAGS")
  # Not upward: link flags CMake generates for position-independent
  # executables (CMP0083), a linker type, -rpath-link for a chain of shared
  # helpers and a whole-archive link of a same-layer helper (configuration
  # and the layering test only).
  include(CheckPIESupported)
  check_pie_supported()
  # The probes are created at the end of this directory, so they take these.
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
  set(CMAKE_LINKER_TYPE BFD)  # CMake 3.29 and later; ignored before
  set(CMAKE_LINK_WARNING_AS_ERROR ON)  # CMake 4.0 and later
  set(CMAKE_BUILD_RPATH_USE_ORIGIN ON)
  # A versioned executable: CMake makes the version link fixture_vexe ->
  # fixture_vexe-1.2.
  add_executable(fixture_vexe "${CMAKE_CURRENT_SOURCE_DIR}/nested_helper/main.cc")
  set_target_properties(fixture_vexe PROPERTIES VERSION 1.2)
  # Two shared same-layer helpers, one linking the other: CMake adds
  # -Wl,-rpath-link,<dir of fixture_sb> to every consumer.
  add_library(fixture_sb SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/foundation/src/foundation.cc")
  add_library(fixture_sa SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/foundation/src/foundation.cc")
  target_link_libraries(fixture_sa PRIVATE fixture_sb)
  # A versioned shared library: the link line names libfixture_sa.so.1.2.3.
  set_target_properties(fixture_sa PROPERTIES VERSION 1.2.3 SOVERSION 1)
  set_property(TARGET fixture_sb PROPERTY LIBRARY_OUTPUT_DIRECTORY
    "${CMAKE_CURRENT_BINARY_DIR}/foundation/lib")
  target_link_libraries(imce_foundation PUBLIC fixture_sa)
  add_library(fixture_whole STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/foundation/src/foundation.cc")
  target_link_libraries(imce_foundation PRIVATE
    "$<LINK_LIBRARY:WHOLE_ARCHIVE,fixture_whole>")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "ALLOWED")
  # Not upward: flags on the allowlist, on a layer and on its link probe.
  target_compile_options(imce_foundation PRIVATE
    -O2 -fno-omit-frame-pointer -DIMCE_FIXTURE_FLAG=1 -pthread)
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL
    target_link_options imce_foundation_link PRIVATE -pthread)
elseif(NOT IMCE_FIXTURE_UPWARD STREQUAL "")
  message(FATAL_ERROR "IMCE_FIXTURE_UPWARD: ${IMCE_FIXTURE_UPWARD}")
endif()
