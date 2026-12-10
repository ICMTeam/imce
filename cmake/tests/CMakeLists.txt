# SPDX-License-Identifier: Apache-2.0
# Acceptance tests A2, A3 and A4 of CTX-BUILD: the build policy checks, each
# violation shown by a deliberately failing fixture next to a passing
# control. A failing expectation passes only when the fixture exists and
# the output carries the check's own diagnostic.

set(_imce_check_dir "${PROJECT_SOURCE_DIR}/cmake")
set(_imce_fixtures "${PROJECT_SOURCE_DIR}/cmake/fixtures")
set(_imce_expect "${_imce_check_dir}/ImceExpect.cmake")

# imce_add_expect_test(NAME <name> EXPECT pass|fail [REGEX <regex>]
#                      [REQUIRE <file>...] COMMAND <command>...)
function(imce_add_expect_test)
  cmake_parse_arguments(PARSE_ARGV 0 ARG "" "NAME;EXPECT;REGEX"
                        "REQUIRE;COMMAND")
  string(REPLACE ";" "|" _command "${ARG_COMMAND}")
  string(REPLACE ";" "|" _require "${ARG_REQUIRE}")
  add_test(
    NAME "${ARG_NAME}"
    COMMAND "${CMAKE_COMMAND}" "-DEXPECT=${ARG_EXPECT}" "-DREGEX=${ARG_REGEX}"
            "-DREQUIRE=${_require}" "-DCOMMAND=${_command}"
            -P "${_imce_expect}"
  )
  set_tests_properties("${ARG_NAME}" PROPERTIES LABELS "build;policy")
endfunction()

set(_format "${CMAKE_COMMAND}" "-DCLANG_FORMAT=${IMCE_CLANG_FORMAT}"
            "-DROOT=${PROJECT_SOURCE_DIR}")
set(_tidy "${CMAKE_COMMAND}" "-DCLANG_TIDY=${IMCE_CLANG_TIDY}"
          "-DROOT=${PROJECT_SOURCE_DIR}")
set(_spdx "${CMAKE_COMMAND}" "-DROOT=${PROJECT_SOURCE_DIR}")

# The repository itself: formatted, analysed, licensed, and the vendored
# policy unchanged (A4).
imce_add_expect_test(NAME imce.build.format EXPECT pass COMMAND
  ${_format} -P "${_imce_check_dir}/ImceCheckFormat.cmake")
imce_add_expect_test(NAME imce.build.tidy EXPECT pass
  REGEX "checks .*imce_umbrella/engine_link\\.cc" COMMAND
  ${_tidy} "-DBUILD=${PROJECT_BINARY_DIR}"
  -P "${_imce_check_dir}/ImceCheckTidy.cmake")
imce_add_expect_test(NAME imce.build.spdx EXPECT pass COMMAND
  ${_spdx} -P "${_imce_check_dir}/ImceCheckSpdx.cmake")
imce_add_expect_test(NAME imce.build.vendored EXPECT pass COMMAND
  ${_spdx} -P "${_imce_check_dir}/ImceCheckVendored.cmake")

# clang-format: a misformatted file fails the check, a formatted one passes.
set(_bad "${_imce_fixtures}/format/bad.cc")
imce_add_expect_test(NAME imce.build.format.fixture_fails EXPECT fail
  REGEX "files are not formatted:.*format/bad\\.cc:[0-9]+:[0-9]+: error"
  REQUIRE "${_bad}" COMMAND
  ${_format} "-DFILES=${_bad}" -P "${_imce_check_dir}/ImceCheckFormat.cmake")
imce_add_expect_test(NAME imce.build.format.fixture_passes EXPECT pass
  COMMAND ${_format} "-DFILES=${_imce_fixtures}/format/good.cc"
  -P "${_imce_check_dir}/ImceCheckFormat.cmake")

# clang-tidy: an implicit integer-to-bool conversion fails the check.
set(_bad "${_imce_fixtures}/tidy/bad.cc")
imce_add_expect_test(NAME imce.build.tidy.fixture_fails EXPECT fail
  REGEX "tidy/bad\\.cc:[0-9]+:[0-9]+: error.*readability-implicit-bool-conversion"
  REQUIRE "${_bad}" COMMAND
  ${_tidy} "-DFILES=${_bad}" -P "${_imce_check_dir}/ImceCheckTidy.cmake")
# A violation in a header reached only through an include fails as well.
set(_bad "${_imce_fixtures}/tidy/header_consumer.cc")
imce_add_expect_test(NAME imce.build.tidy.fixture_fails.header EXPECT fail
  REGEX "foundation/bad\\.h:[0-9]+:[0-9]+: error.*readability-implicit-bool-conversion"
  REQUIRE "${_bad}" "${_imce_fixtures}/tidy/foundation/bad.h" COMMAND
  ${_tidy} "-DFILES=${_bad}" -P "${_imce_check_dir}/ImceCheckTidy.cmake")
imce_add_expect_test(NAME imce.build.tidy.fixture_passes EXPECT pass
  COMMAND ${_tidy} "-DFILES=${_imce_fixtures}/tidy/good.cc"
  -P "${_imce_check_dir}/ImceCheckTidy.cmake")

# SPDX: a missing line, another licence and the wrong comment form each fail;
# the four accepted forms pass.
foreach(_case IN ITEMS bad.cc bad_licence.py bad_prefix.cc)
  set(_bad "${_imce_fixtures}/spdx/${_case}")
  string(REPLACE "." "\\." _escaped "${_case}")
  imce_add_expect_test(NAME "imce.build.spdx.fixture_fails.${_case}"
    EXPECT fail REGEX "no SPDX licence line in:[^:]*spdx/${_escaped}"
    REQUIRE "${_bad}" COMMAND
    ${_spdx} "-DFILES=${_bad}" -P "${_imce_check_dir}/ImceCheckSpdx.cmake")
endforeach()
foreach(_case IN ITEMS good.cc good.cmake good.m good_script)
  imce_add_expect_test(NAME "imce.build.spdx.fixture_passes.${_case}"
    EXPECT pass REGEX "1 files have their SPDX line" COMMAND
    ${_spdx} "-DFILES=${_imce_fixtures}/spdx/${_case}"
    -P "${_imce_check_dir}/ImceCheckSpdx.cmake")
endforeach()

# Fixture project built with this policy, this compiler and this build's
# warning settings: IMCE_WARNINGS_AS_ERRORS, the build type and the
# compiler flags of the active preset are passed on, so a preset that stops
# treating warnings as errors also stops the -Werror fixture from failing.
set(_project "${_imce_fixtures}/project")
set(_bin "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
string(TOUPPER "${CMAKE_BUILD_TYPE}" _config)
set(_build "${CMAKE_COMMAND}" "-DSOURCE=${_project}"
           "-DIMCE_CMAKE_DIR=${_imce_check_dir}"
           "-DCXX=${CMAKE_CXX_COMPILER}" "-DGENERATOR=${CMAKE_GENERATOR}"
           "-DMAKE=${CMAKE_MAKE_PROGRAM}"
           "-DWARNINGS_AS_ERRORS=${IMCE_WARNINGS_AS_ERRORS}"
           "-DBUILD_TYPE=${CMAKE_BUILD_TYPE}"
           "-DCXX_FLAGS=${CMAKE_CXX_FLAGS}"
           "-DCXX_FLAGS_CONFIG=${CMAKE_CXX_FLAGS_${_config}}")
set(_fixture "${_imce_check_dir}/ImceBuildFixture.cmake")

# -Werror: a warning in a layer source fails the build under this build's
# warning policy.
imce_add_expect_test(NAME imce.build.werror.fixture_fails EXPECT fail
  REGEX "Werror[=,](-W)?unused-variable"
  REQUIRE "${_project}/foundation/warning/warning.cc" COMMAND
  ${_build} "-DBINARY=${_bin}/warning" "-DOPTIONS=-DIMCE_FIXTURE_WARNING=ON"
  -P "${_fixture}")
# Mutation control: the same fixture with warnings as errors switched off
# builds and shows the warning, so the failure above comes from the policy
# the fixture inherits and not from the fixture itself.
imce_add_expect_test(NAME imce.build.werror.fixture_control EXPECT pass
  REGEX "warning: unused variable.*-Wunused-variable"
  REQUIRE "${_project}/foundation/warning/warning.cc" COMMAND
  ${_build} "-DWARNINGS_AS_ERRORS=OFF" "-DBINARY=${_bin}/warning-control"
  "-DOPTIONS=-DIMCE_FIXTURE_WARNING=ON" -P "${_fixture}")

# Discovery: the clean project builds and runs the tests of a module and of
# a module two levels below its layer, named by their module paths.
imce_add_expect_test(NAME imce.build.fixture_passes EXPECT pass
  REGEX "imce\\.foundation\\.link[ .]+Passed.*imce\\.kernels\\.link[ .]+Passed.*imce\\.build\\.layering[ .]+Passed.*imce\\.foundation\\.group\\.nested\\.nested[ .]+Passed.*imce\\.foundation\\.probe\\.probe[ .]+Passed.*100% tests passed"
  COMMAND ${_build} "-DBINARY=${_bin}/clean" "-DRUN_TESTS=ON" -P "${_fixture}")

# Two modules whose tests have the same file name get distinct test targets
# and test names.
imce_add_expect_test(NAME imce.build.test_names EXPECT pass
  REGEX "imce\\.foundation\\.clock\\.timer[ .]+Passed.*imce\\.foundation\\.device\\.timer[ .]+Passed.*100% tests passed"
  REQUIRE "${_project}/foundation/clock/tests/timer_test.cc"
  "${_project}/foundation/device/tests/timer_test.cc" COMMAND
  ${_build} "-DBINARY=${_bin}/twins" "-DRUN_TESTS=ON"
  "-DTEST_REGEX=\\.timer$" "-DOPTIONS=-DIMCE_FIXTURE_TWINS=ON"
  -P "${_fixture}")

# Discovery on an incremental build, each change on its own followed by
# `cmake --build` alone: the first header of a source-only module reaches
# the umbrella and the include path; then a new module is built and tested.
imce_add_expect_test(NAME imce.build.late_module EXPECT pass
  REGEX "umbrella includes imce/foundation/nested\\.h.*added kernels/late.*imce\\.kernels\\.late\\.late[ .]+Passed"
  REQUIRE "${_imce_fixtures}/late_module/CMakeLists.txt"
  "${_imce_fixtures}/late_header/include/imce/foundation/nested.h" COMMAND
  ${_build} "-DBINARY=${_bin}/late" "-DRUN_TESTS=ON"
  "-DLATE_MODULE=${_imce_fixtures}/late_module"
  "-DLATE_HEADER=${_imce_fixtures}/late_header" -P "${_fixture}")

# Layering: the repository's own graph (imce.build.layering, registered by
# ImceBuild.cmake), and fixtures in which foundation reaches kernels through
# each form CMake offers; every one fails the fixture's layering test.
foreach(_form IN ITEMS DIRECT GENEX INDIRECT PROPERTY INSTALL LOCAL_IMPORTED
                       LINK_DIRECT INTERFACE SUBDIR)
  string(TOLOWER "${_form}" _name)
  imce_add_expect_test(NAME "imce.build.layering.fixture_fails.${_name}"
    EXPECT fail REGEX "Layer foundation links upward to imce_kernels"
    COMMAND ${_build} "-DBINARY=${_bin}/upward-${_name}" "-DRUN_TESTS=ON"
    "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=${_form}" -P "${_fixture}")
endforeach()

# kernels added only for a consumer of one target type, seen by that type's
# probe; the filesystem root, which contains every layer, as an include
# directory (configuration and the layering test only).
set(_upward "Layer foundation links upward to imce_kernels")
foreach(_type IN ITEMS STATIC SHARED MODULE OBJECT)
  string(TOLOWER "${_type}" _lower)
  set("_regex_CONSUMER_${_type}_LIBRARY"
      "${_upward} \\(imce_foundation_${_lower}_consumer depends on it\\)")
endforeach()
set(_regex_ROOT_INCLUDE "${_upward} \\(imce_foundation compiles with /\\)")
# A higher layer's archive named by its path, an object of it put into the
# archive, a helper target compiling its source with its headers, and its
# source compiled into the layer.
set(_regex_ARTIFACT_PATH
    "${_upward} \\(imce_foundation_link links its library '[^']*kernels/libimce_kernels\\.a'\\)")
set(_regex_ARCHIVE_OBJECT "Layer foundation: imce_foundation has the raw argument '[^']*kernels\\.cc\\.o'")
set(_regex_BRIDGE
    "${_upward} \\(fixture_bridge compiles with [^)]*kernels/include\\).*${_upward} \\(fixture_bridge has the source [^)]*kernels/src/kernels\\.cc\\)")
set(_regex_FOREIGN_SOURCE
    "${_upward} \\(imce_foundation has the source [^)]*kernels/src/kernels\\.cc\\)")
# Precompiled headers are refused (documented in build.json).
# An include directory holding a symbolic link to kernels' headers.
set(_regex_SYMLINK_BELOW
    "${_upward} \\(imce_foundation compiles with [^,]*shim, whose link [^ ]*shim/k leads there\\)")
# A chain of two links, and kernels' archive hidden behind a comma of -Wl,.
set(_regex_SYMLINK_CHAIN
    "${_upward} \\(imce_foundation compiles with [^,]*shim, whose link [^ ]*mid/k leads there\\)")
set(_regex_RPATH_COMMA
    "Layer foundation: imce_foundation_link has the raw argument '-Wl,-rpath,/nonexistent,[^']*libimce_kernels\\.a'")
# Names CMake lists cannot represent ('[', ']', ';') are refused; values
# ending in -NOTFOUND are still inspected.
set(_unrepresentable "holds '\\[', '\\]' or ';', which the check cannot represent")
set(_regex_SYMLINK_BRACKET "the path '[^']*shim\\[1\\]' ${_unrepresentable}")
set(_regex_SYMLINK_SEMICOLON "a name below [^ ]*shim ';' ${_unrepresentable}")
set(_regex_BRACKET_ARGUMENT "the compile argument of imce_foundation '-DX=\\[[^']*' ${_unrepresentable}")
set(_regex_BACKSLASH_LINK "the target of the link [^ ]*shim/k '[^']*other/d\\\\/lnk' holds '\\\\', which the check cannot represent in a path")
set(_regex_BACKSLASH_LIBRARY "the libraries argument of imce_foundation_link '[^']*/nonexistent/x[^']*/libk\\.a[^']*' holds '.' or '`'")
set(_regex_UNREADABLE_DIRECTORY "the directory '[^']*shim/h' below an include directory cannot be listed")
set(_shell "holds a character the shell may expand")
set(_regex_GLOB_SYSTEM_INCLUDE "the path '[^']*kerne\\?s/include' ${_shell}")
set(_regex_GLOB_LIBRARY "the libraries argument of imce_foundation_link '[^']*kerne\\?s/libimce_kernels\\.a' ${_shell}")
set(_regex_BACKQUOTE_LIBRARY "argument of imce_foundation_link '[^']*`pwd`[^']*' holds '.' or '`'")
set(_regex_SYSROOT "Layer foundation: imce_foundation_link links with the sysroot [^,]*sysroot, which is not supported")
set(_regex_VANISHED_INCLUDE "Layer foundation: imce_foundation compiles with [^ ]*vanished/inc, which does not exist when the check runs")
set(_regex_RPATH_UPWARD "Layer foundation: imce_foundation_link has the raw argument '-Wl,-rpath,[^']*/kernels'")
set(_regex_ORIGIN_UPWARD "Layer foundation: imce_foundation_link has the raw argument '-Wl,-rpath,[$]+ORIGIN/kernels'")
set(_regex_MISSING_LIBRARY "Layer foundation: imce_foundation_link has the raw argument '/nonexistent/libk\\.a'")
set(_regex_PROBE_DEPENDENCY "Layer foundation links upward to imce_kernels_object_consumer")
set(_regex_OBJECT_SOURCE "Layer foundation: imce_foundation has the source [^\n]*fixture_kobj\\.dir[^\n]*, the output of fixture_kobj")
set(_regex_STATIC_OBJECT_SOURCE "Layer foundation: imce_foundation has the source [^\n]*fixture_kstatic\\.dir[^\n]*, an object file or library that is no artifact the codemodel lists")
set(_regex_LOOSE_OBJECT_SOURCE "Layer foundation: imce_foundation has the source [^\n]*loose/kernels\\.o, an object file or library that is no artifact the codemodel lists")
set(_regex_SPOOFED_OBJECT_DIRECTORY "Layer foundation: imce_foundation_link has the source [^\n]*spoof/foundation/CMakeFiles/imce_foundation_link\\.dir/deps\\.o, an object file or library that is no artifact the codemodel lists")
set(_regex_NESTED_OBJECT_DIRECTORY "Layer foundation: imce_foundation has the source [^\n]*fixture_knested\\.dir/nested\\.cc\\.o, an object file or library that is no artifact the codemodel lists")
set(_regex_REVERSE_NESTED_OBJECT_DIRECTORY "Layer foundation: imce_foundation has the source [^\n]*fixture_fhelper\\.dir/k\\.cc\\.o, an object file or library that is no artifact the codemodel lists")
set(_regex_LINKED_OBJECT_DIRECTORY "Layer foundation: imce_foundation has the source [^\n]*elsewhere/h/CMakeFiles/fixture_fhelper\\.dir/nested\\.cc\\.o, an object file or library that is no artifact the codemodel lists")
set(_regex_SYMLINKED_ARTIFACT "Layer foundation: imce_foundation has the source [^\n]*fixture_fobj\\.dir/nested_helper/helper\\.cc\\.o, reached through a symbolic link")
set(_regex_ALIASED_LIBRARY "Layer foundation: imce_foundation_link links the library '[^']*alias/k\\.cc\\.o', an artifact reached through a symbolic link")
set(_regex_REVERSED_ALIAS "Target fixture_kwriter writes its artifact through a symbolic link:[^\n]*\n[ ]+writer/k\\.cc\\.o")
set(_regex_FAKE_CACHE "The build tree has a symbolic link, which may make one file stand for another:[^\n]*\n[ ]+[^\n]*/\\.o/link -> ")
set(_regex_FIXTURE_DIRECTORY "Target fixture_fhelper is built inside the directory of the test fixtures' builds:")
set(_regex_FIXTURE_ARTIFACT "Target fixture_fshared writes its artifact inside the directory of the test fixtures' builds:")
set(_regex_NAME_LINK_TO_ARTIFACT "Target fixture_fshared writes its artifact through a symbolic link:[^\n]*\n[ ]+out/libf\\.so")
set(_regex_ARCHIVE_VERSION_LINK "Target fixture_fx writes its artifact through a symbolic link:[^\n]*\n[ ]+libfixture_fx\\.a")
set(_regex_FOREIGN_VERSIONED_FILE "imce_foundation_link has the raw argument '[^']*fz/libfz\\.so\\.1'")
set(_regex_NOTFOUND_CLOSURE "${_upward} \\(imce_foundation_link depends on it\\)")
set(_regex_NOTFOUND_LINK
    "${_upward} \\(imce_foundation compiles with [^,]*shim, whose link [^ ]*shim/k-NOTFOUND leads there\\)")
set(_regex_PCH "Layer foundation: imce_foundation has the raw argument '(-include|-Xclang)'")

# Raw arguments: a layer reaches other code only through targets, so every
# raw argument outside the allowlist fails, whatever it names and however
# it is spelled. Each fixture names the argument the diagnostic must quote.
set(_raw "Layer foundation: imce_foundation[a-z_]* has the raw argument")
set(_regex_RAWINCLUDE "${_raw} '-I/")
set(_regex_RAWINCLUDE_RELATIVE "${_raw} '-I\\.\\./")
set(_regex_RAWINCLUDE_SYMLINK "${_raw} '-Iup/")
set(_regex_RAWINCLUDE_ROOT "${_raw} '-I/'")
set(_regex_RAWSELF "${_raw} '-I/[^']*foundation/include'")
set(_regex_IPREFIX "${_raw} '-iprefix'")
set(_regex_RSP_INCLUDE "${_raw} '-include'")
set(_regex_RAWLINK "${_raw} '-L/[^']*kernels'")
set(_regex_RAWLINK_RELATIVE "${_raw} '-Wl,kernels/libimce_kernels\\.a'")
set(_regex_RAWLINK_RSP "${_raw} '-Wl,@deps\\.rsp'")
set(_regex_SCRIPT_TEXT "${_raw} '-Wl,-Ttext\\.ld'")
foreach(_form IN ITEMS CONSUMER_STATIC_LIBRARY CONSUMER_SHARED_LIBRARY
                       CONSUMER_MODULE_LIBRARY CONSUMER_OBJECT_LIBRARY
                       ROOT_INCLUDE RAWINCLUDE RAWINCLUDE_RELATIVE
                       RAWINCLUDE_SYMLINK RAWINCLUDE_ROOT RAWSELF IPREFIX
                       RSP_INCLUDE RAWLINK RAWLINK_RELATIVE RAWLINK_RSP
                       SCRIPT_TEXT ARTIFACT_PATH ARCHIVE_OBJECT BRIDGE
                       FOREIGN_SOURCE PCH SYMLINK_BELOW SYMLINK_CHAIN
                       RPATH_COMMA SYMLINK_BRACKET SYMLINK_SEMICOLON
                       BRACKET_ARGUMENT NOTFOUND_CLOSURE NOTFOUND_LINK
                       BACKSLASH_LINK BACKSLASH_LIBRARY UNREADABLE_DIRECTORY
                       GLOB_SYSTEM_INCLUDE GLOB_LIBRARY BACKQUOTE_LIBRARY
                       SYSROOT VANISHED_INCLUDE RPATH_UPWARD ORIGIN_UPWARD
                       MISSING_LIBRARY PROBE_DEPENDENCY OBJECT_SOURCE
                       STATIC_OBJECT_SOURCE LOOSE_OBJECT_SOURCE
                       SPOOFED_OBJECT_DIRECTORY NESTED_OBJECT_DIRECTORY
                       REVERSE_NESTED_OBJECT_DIRECTORY LINKED_OBJECT_DIRECTORY
                       SYMLINKED_ARTIFACT ALIASED_LIBRARY REVERSED_ALIAS FAKE_CACHE FIXTURE_DIRECTORY
                       FIXTURE_ARTIFACT NAME_LINK_TO_ARTIFACT ARCHIVE_VERSION_LINK
                       FOREIGN_VERSIONED_FILE)
  string(TOLOWER "${_form}" _name)
  string(REPLACE "_" "-" _dir "${_name}")
  imce_add_expect_test(NAME "imce.build.layering.fixture_fails.${_name}"
    EXPECT fail REGEX "${_regex_${_form}}"
    COMMAND ${_build} "-DBINARY=${_bin}/upward-${_dir}" "-DRUN_TESTS=ON"
    "-DNO_BUILD=ON" "-DTEST_REGEX=imce\\.build\\.layering"
    "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=${_form}" -P "${_fixture}")
endforeach()
# The same checks with the build root reached through a symbolic link: the
# link search starts at its real path, and artifacts are compared by real
# directory as well as by the spelling the codemodel gives.
set(_regex_linked_FAKE_CACHE "${_regex_FAKE_CACHE}")
set(_regex_linked_REAL_SPELLING "Target fixture_fshared writes its artifact through a symbolic link:[^\n]*\n[ ]+out/libf\\.so")
set(_regex_linked_VERSIONED_SPELLING "Targets fixture_[fk]shared and fixture_[fk]shared write the same artifact:")
foreach(_form IN ITEMS FAKE_CACHE REAL_SPELLING VERSIONED_SPELLING)
  string(TOLOWER "${_form}" _name)
  string(REPLACE "_" "-" _dir "${_name}")
  imce_add_expect_test(NAME "imce.build.layering.fixture_fails.linked_root.${_name}"
    EXPECT fail REGEX "${_regex_linked_${_form}}"
    COMMAND ${_build} "-DBINARY=${_bin}/linked-root-${_dir}" "-DRUN_TESTS=ON"
    "-DNO_BUILD=ON" "-DTEST_REGEX=imce\\.build\\.layering" "-DLINKED_BINARY=ON"
    "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=${_form}" -P "${_fixture}")
endforeach()
# A tree built from a configuration that left no codemodel reply: the check
# must not judge a configuration it makes after the build.
imce_add_expect_test(NAME imce.build.layering.fixture_fails.skipped_regeneration
  EXPECT fail
  REGEX "Target [^ ]+ has a built artifact, but the codemodel had to be made after the build"
  COMMAND ${_build} "-DBINARY=${_bin}/skipped-regeneration" "-DRUN_TESTS=ON"
  "-DTEST_REGEX=imce\\.build\\.layering"
  "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=SKIPPED_REGENERATION" -P "${_fixture}")
# The unreadable directory would stop a later removal of the build tree:
# give its permissions back after the test.
add_test(NAME imce.build.layering.fixture_fails.unreadable_directory.cleanup
  COMMAND chmod -f u+rwx "${_bin}/upward-unreadable-directory/shim/h")
set_tests_properties(imce.build.layering.fixture_fails.unreadable_directory
  PROPERTIES FIXTURES_SETUP imce_unreadable)
set_tests_properties(imce.build.layering.fixture_fails.unreadable_directory.cleanup
  PROPERTIES FIXTURES_CLEANUP imce_unreadable)

# Control: flags on the allowlist pass; the project builds and every test
# passes.
imce_add_expect_test(NAME imce.build.layering.fixture_passes.allowed_flags
  EXPECT pass
  REGEX "imce\\.build\\.layering[ .]+Passed.*100% tests passed"
  COMMAND ${_build} "-DBINARY=${_bin}/allowed" "-DRUN_TESTS=ON"
  "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=ALLOWED" -P "${_fixture}")
# Control: the flags CMake generates for INTERPROCEDURAL_OPTIMIZATION pass
# (configuration and the layering test only).
imce_add_expect_test(NAME imce.build.layering.fixture_passes.ipo
  EXPECT pass REGEX "imce\\.build\\.layering[ .]+Passed.*100% tests passed"
  COMMAND ${_build} "-DBINARY=${_bin}/ipo" "-DRUN_TESTS=ON"
  "-DNO_BUILD=ON" "-DTEST_REGEX=imce\\.build\\.layering"
  "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=IPO" -P "${_fixture}")
# Control: one library output directory for all layers (CMake's own run
# path to it) passes.
imce_add_expect_test(NAME imce.build.layering.fixture_passes.shared_output_directory
  EXPECT pass REGEX "imce\\.build\\.layering[ .]+Passed.*100% tests passed"
  COMMAND ${_build} "-DBINARY=${_bin}/shared_output_directory" "-DRUN_TESTS=ON"
  "-DNO_BUILD=ON" "-DTEST_REGEX=imce\\.build\\.layering"
  "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=SHARED_OUTPUT_DIRECTORY" -P "${_fixture}")
# Control: the link flags CMake generates for position-independent
# executables, a linker type and a whole-archive link pass.
imce_add_expect_test(NAME imce.build.layering.fixture_passes.generated_link_flags
  EXPECT pass REGEX "imce\\.build\\.layering[ .]+Passed.*100% tests passed"
  COMMAND ${_build} "-DBINARY=${_bin}/generated_link_flags" "-DRUN_TESTS=ON"
  "-DNO_BUILD=ON" "-DTEST_REGEX=imce\\.build\\.layering"
  "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=GENERATED_LINK_FLAGS" -P "${_fixture}")
# Control: the same project built in full (a versioned shared library and
# its name links included) below a build root reached through a symbolic
# link passes.
imce_add_expect_test(NAME imce.build.layering.fixture_passes.linked_root
  EXPECT pass REGEX "imce\\.build\\.layering[ .]+Passed.*100% tests passed"
  COMMAND ${_build} "-DBINARY=${_bin}/linked-root-clean" "-DRUN_TESTS=ON"
  "-DTEST_REGEX=imce\\.build\\.layering" "-DLINKED_BINARY=ON"
  "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=GENERATED_LINK_FLAGS" -P "${_fixture}")

# A required layer that is not added fails the layering test.
imce_add_expect_test(NAME imce.build.layering.fixture_fails.missing_layer
  EXPECT fail REGEX "no layer target imce_kernels"
  COMMAND ${_build} "-DBINARY=${_bin}/missing-layer" "-DRUN_TESTS=ON"
  "-DOPTIONS=-DIMCE_FIXTURE_NO_KERNELS=ON" -P "${_fixture}")

# The configuration works outside Git (a source archive): the repository
# checks list the files themselves.
imce_add_expect_test(NAME imce.build.spdx.without_git EXPECT pass
  REGEX "2 files have their SPDX line"
  REQUIRE "${_imce_fixtures}/tree/src/a.cc" COMMAND
  ${CMAKE_COMMAND} "-DROOT=${_imce_fixtures}/tree"
  -P "${_imce_check_dir}/ImceCheckSpdx.cmake")

# Outside Git, a name with ";" that splits into two valid names, and a name
# with a backslash, fail the check instead of being dropped.
# The regex names the offending file; "." stands for ";" and "\\".
set(_unsafe_semicolon "unsafe-semicolon/good\\.m.good\\.cc")
set(_unsafe_backslash "unsafe-backslash/bad.name\\.cc")
foreach(_case IN ITEMS semicolon backslash)
  imce_add_expect_test(NAME "imce.build.spdx.without_git.${_case}"
    EXPECT fail REGEX "unsupported file names under.*${_unsafe_${_case}}"
    COMMAND
    ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-${_case}"
    "-DCASE=${_case}" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
endforeach()
imce_add_expect_test(NAME "imce.build.spdx.without_git.bracket"
  EXPECT fail REGEX "unsupported file names under.*bad.1.\\.cc"
  COMMAND
  ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-bracket"
  "-DCASE=bracket" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
# The archive root given with a trailing "/" or through a symbolic link
# still prunes the bookkeeping and still checks every other file; a name only
# in the Git index (gone from the work tree) is not examined.
foreach(_case IN ITEMS bookkeeping_slash bookkeeping_linked
                       bookkeeping_dotdot bookkeeping_git_index_only)
  imce_add_expect_test(NAME "imce.build.spdx.${_case}"
    EXPECT pass REGEX "2 files have their SPDX line"
    COMMAND
    ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-${_case}"
    "-DCASE=${_case}" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
endforeach()
foreach(_case IN ITEMS bookkeeping_slash_unlicensed
                       bookkeeping_linked_unlicensed
                       bookkeeping_dotdot_unlicensed
                       bookkeeping_git_literal_unlicensed)
  imce_add_expect_test(NAME "imce.build.spdx.${_case}_fails"
    EXPECT fail REGEX "research/evidence_tool\\.cc"
    COMMAND
    ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-${_case}"
    "-DCASE=${_case}" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
endforeach()
# Only the build/, out/ and .git/ directories are left out: an unlicensed
# script that is a regular file named "build" or "out" fails, outside Git
# and in a Git work tree.
foreach(_case IN ITEMS build_file build_file_git)
  imce_add_expect_test(NAME "imce.build.spdx.${_case}_fails"
    EXPECT fail REGEX "unsafe-${_case}/build[\r\n]"
    COMMAND
    ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-${_case}"
    "-DCASE=${_case}" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
endforeach()
# The root is resolved physically before the listing mode is chosen: in Git,
# an unlicensed script tracked under build/ fails with the root given as
# <link>/.. too. An index entry whose path is now a directory is not
# examined. CDPATH and a trailing space in the root's name do not change
# the tree checked.
imce_add_expect_test(NAME "imce.build.spdx.git_dotdot_build_fails"
  EXPECT fail REGEX "build/tool\\.sh"
  COMMAND
  ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-git_dotdot_build"
  "-DCASE=git_dotdot_build" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
foreach(_case IN ITEMS git_dir_replaced git_quoted_index_only cdpath dash)
  imce_add_expect_test(NAME "imce.build.spdx.${_case}"
    EXPECT pass REGEX "2 files have their SPDX line"
    COMMAND
    ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-${_case}"
    "-DCASE=${_case}" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
endforeach()
# A name ending in a carriage return fails (CMake would fold it into the
# line end), and a listing tool that fails without a word fails the check
# instead of listing nothing, outside Git and in Git.
foreach(_case IN ITEMS cr_name git_cr_name)
  imce_add_expect_test(NAME "imce.build.spdx.${_case}_fails"
    EXPECT fail REGEX "unsupported file names under.*bad\\.cc\\\\r"
    COMMAND
    ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-${_case}"
    "-DCASE=${_case}" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
endforeach()
foreach(_case IN ITEMS silent_find git_silent)
  imce_add_expect_test(NAME "imce.build.spdx.${_case}_fails"
    EXPECT fail REGEX "imce_list_files: (find|git ls-files) failed \\(exit statuses 1.0.0\\)"
    COMMAND
    ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-${_case}"
    "-DCASE=${_case}" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
endforeach()
# A root whose path ends in a newline cannot be carried exactly through
# CMake and is refused. GIT_DIR pointing elsewhere does not move the check
# off the root's own repository, so the tracked build/tool.sh still fails.
imce_add_expect_test(NAME "imce.build.spdx.trailing_newline_refused"
  EXPECT fail REGEX "unsupported root"
  COMMAND
  ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-trailing_newline"
  "-DCASE=trailing_newline" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
imce_add_expect_test(NAME "imce.build.spdx.git_dotdot_build_git_dir_fails"
  EXPECT fail REGEX "build/tool\\.sh"
  COMMAND
  ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-git_dotdot_build_git_dir"
  "-DCASE=git_dotdot_build_git_dir" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
# A root a CMake list cannot carry is refused; an unreadable source fails
# the check instead of being dropped, in Git and outside it.
imce_add_expect_test(NAME "imce.build.spdx.git_bracket_root_refused"
  EXPECT fail REGEX "unsupported root"
  COMMAND
  ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-git_bracket_root"
  "-DCASE=git_bracket_root" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
foreach(_case IN ITEMS unreadable git_unreadable)
  imce_add_expect_test(NAME "imce.build.spdx.${_case}_fails"
    EXPECT fail REGEX "bad\\.cc"
    COMMAND
    ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-${_case}"
    "-DCASE=${_case}" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
endforeach()
# Git warning that it could not read a directory fails the check, and a
# TMPDIR inside the tree changes nothing.
imce_add_expect_test(NAME "imce.build.spdx.git_unreadable_dir_fails"
  EXPECT fail REGEX "git ls-files failed"
  COMMAND
  ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-git_unreadable_dir"
  "-DCASE=git_unreadable_dir" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
imce_add_expect_test(NAME "imce.build.spdx.tmpdir_in_tree"
  EXPECT pass REGEX "2 files have their SPDX line"
  COMMAND
  ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-tmpdir_in_tree"
  "-DCASE=tmpdir_in_tree" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
imce_add_expect_test(NAME "imce.build.spdx.git_quoted_fails"
  EXPECT fail REGEX "unsupported file names under.*docs/notes.1\\.md"
  COMMAND
  ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-git_quoted"
  "-DCASE=git_quoted" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
imce_add_expect_test(NAME "imce.build.spdx.trailing_space"
  EXPECT pass REGEX "2 files have their SPDX line"
  COMMAND
  ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-trailing_space"
  "-DCASE=trailing_space" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
# Names in the OS bookkeeping (research/evidence/, research/runs/, ...) are
# the OS tool's to validate: left out before names are examined, they do not
# change the check's outcome, outside Git or in a Git work tree; an
# unlicensed source beside them, or in a path that only looks like
# docs/STATUS.md, still fails.
foreach(_mode IN ITEMS "" "_git")
  imce_add_expect_test(NAME "imce.build.spdx.bookkeeping${_mode}_names_ignored"
    EXPECT pass REGEX "2 files have their SPDX line"
    COMMAND
    ${CMAKE_COMMAND} "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-bookkeeping${_mode}"
    "-DCASE=bookkeeping${_mode}" "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
  imce_add_expect_test(
    NAME "imce.build.spdx.bookkeeping${_mode}_beside_unlicensed_fails"
    EXPECT fail REGEX "research/evidence_tool\\.cc"
    COMMAND
    ${CMAKE_COMMAND}
    "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-bookkeeping${_mode}-unlicensed"
    "-DCASE=bookkeeping${_mode}_unlicensed"
    "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
  imce_add_expect_test(
    NAME "imce.build.spdx.bookkeeping${_mode}_status_lookalike_fails"
    EXPECT fail REGEX "docs/STATUSxmd/script\\.py"
    COMMAND
    ${CMAKE_COMMAND}
    "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/unsafe-bookkeeping${_mode}-lookalike"
    "-DCASE=bookkeeping${_mode}_status_lookalike"
    "-DCHECK=${_imce_check_dir}/ImceCheckSpdx.cmake"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/ImceUnsafeNameTree.cmake")
endforeach()
