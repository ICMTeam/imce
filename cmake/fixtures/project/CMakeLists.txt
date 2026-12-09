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
    "Make foundation reach kernels: DIRECT, GENEX, INDIRECT, PROPERTY, INSTALL, LOCAL_IMPORTED, LINK_DIRECT, INTERFACE, SUBDIR, RAWINCLUDE, RAWLINK, RAWINCLUDE_RELATIVE, RAWLINK_RELATIVE, RAWLINK_RSP, CONSUMER_<TYPE>, MAP_INPUT, ROOT_INCLUDE, RAWINCLUDE_ROOT; RAWSELF (raw selector, not upward); RSP_INCLUDE, RSP_MAP, SCRIPT_TEXT (refused); MAP, MAP_UPPER, SECTION_ADDRESS (allowed)")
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
elseif(IMCE_FIXTURE_UPWARD STREQUAL "MAP")
  # Not upward: a link map whose file name contains a layer's library name,
  # on foundation's link probe once ImceBuild.cmake has created it.
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL
    target_link_options imce_foundation_link PRIVATE
    "-Wl,-Map,imce_kernels.map")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "MAP_UPPER")
  # Not upward: link maps written into kernels' build tree, as a separate
  # or attached operand, one named like kernels' library. Not built (the
  # last would overwrite the archive); configuration and the layering test.
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL
    target_link_options imce_foundation_link PRIVATE
    "-Wl,-Map,${CMAKE_CURRENT_BINARY_DIR}/kernels/foundation.map"
    "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/kernels/foundation_eq.map"
    "-Wl,--Map,kernels/libimce_kernels.a")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "MAP_INPUT")
  # Upward: the map option takes only its own operand; kernels' archive
  # after it, relative and absolute, is still a link input.
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL
    target_link_options imce_foundation_link PRIVATE
    "-Wl,-Map=foundation.map,kernels/libimce_kernels.a"
    "-Wl,-Map,foundation.map,${CMAKE_CURRENT_BINARY_DIR}/kernels/libimce_kernels.a")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "RSP_INCLUDE")
  # A response file as the operand of -include; the compiler expands it.
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/header.rsp"
       "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include/imce/kernels/kernels.h\n")
  target_compile_options(imce_foundation PRIVATE "SHELL:-include @header.rsp")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "RSP_MAP")
  # A response file as the operand of the map option; the linker expands it.
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/deps.rsp"
       "foundation.map kernels/libimce_kernels.a\n")
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL
    target_link_options imce_foundation_link PRIVATE "-Wl,-Map,@deps.rsp")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SCRIPT_TEXT")
  # -T with the script text.ld attached, not the -Ttext section address.
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL
    target_link_options imce_foundation_link PRIVATE "-Wl,-Ttext.ld")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SECTION_ADDRESS")
  # Not upward: section-address options, attached and separate. Not built
  # (the addresses are arbitrary); configuration and the layering test.
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL
    target_link_options imce_foundation_link PRIVATE
    "-Wl,-Ttext=0x1000000" "-Wl,-Ttext,0x1000000"
    "-Wl,-Ttext-segment=0x400000")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SEGMENT_ADDRESS")
  # Not upward: the ldata segment address, not a script (layering test only).
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL
    target_link_options imce_foundation_link PRIVATE
    "-Wl,-Tldata-segment=0x600000")
elseif(IMCE_FIXTURE_UPWARD STREQUAL "SCRIPT_LDATA")
  # -T with the script ldata-segment.ld attached.
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL
    target_link_options imce_foundation_link PRIVATE
    "-Wl,-Tldata-segment.ld")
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
elseif(NOT IMCE_FIXTURE_UPWARD STREQUAL "")
  message(FATAL_ERROR "IMCE_FIXTURE_UPWARD: ${IMCE_FIXTURE_UPWARD}")
endif()
