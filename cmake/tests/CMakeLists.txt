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
                       LINK_DIRECT INTERFACE SUBDIR RAWINCLUDE)
  string(TOLOWER "${_form}" _name)
  imce_add_expect_test(NAME "imce.build.layering.fixture_fails.${_name}"
    EXPECT fail REGEX "Layer foundation links upward to imce_kernels"
    COMMAND ${_build} "-DBINARY=${_bin}/upward-${_name}" "-DRUN_TESTS=ON"
    "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=${_form}" -P "${_fixture}")
endforeach()

# Raw linker arguments naming kernels' library. Only configuration and the
# layering test run: linking would race the kernels build.
imce_add_expect_test(NAME imce.build.layering.fixture_fails.rawlink
  EXPECT fail REGEX "Layer foundation links upward to imce_kernels"
  COMMAND ${_build} "-DBINARY=${_bin}/upward-rawlink" "-DRUN_TESTS=ON"
  "-DNO_BUILD=ON" "-DTEST_REGEX=imce\\.build\\.layering"
  "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=RAWLINK" -P "${_fixture}")

# Further forms, each checked by configuration and the layering test only,
# with the diagnostic it must produce: a relative include path or archive
# path resolved from the directory the tool runs in; a response file, which
# IMCE targets may not use; kernels added only for a consumer of one target
# type, seen by that type's probe; a raw include path to the layer's own
# headers, which is not upward but bypasses the targets.
set(_upward "Layer foundation links upward to imce_kernels")
set(_raw "Layer foundation uses the raw selector")
set(_regex_RAWINCLUDE_RELATIVE "${_upward}.*${_raw} '-I")
set(_regex_RAWLINK_RELATIVE "${_upward}.*kernels/libimce_kernels\\.a")
set(_regex_RAWLINK_RSP "${_raw} '@deps\\.rsp'.*response file")
set(_regex_RAWSELF "${_raw} '-I[^']*foundation/include'")
# Round 7: a response file as an option's operand (-include, the map
# option); -T with an attached script whose name begins like a section
# (text.ld); the filesystem root, which contains every layer.
set(_regex_RSP_INCLUDE
    "${_raw} '@header\\.rsp' \\(imce_foundation\\): [^\n]*response file")
set(_regex_RSP_MAP
    "${_raw} '@deps\\.rsp' \\(imce_foundation_link\\): [^\n]*response file")
set(_regex_SCRIPT_TEXT
    "${_raw} '-Ttext\\.ld' \\(imce_foundation_link\\): [^\n]*linker script")
set(_regex_ROOT_INCLUDE "${_upward} \\(imce_foundation compiles with /\\)")
set(_regex_RAWINCLUDE_ROOT
    "${_upward} \\(imce_foundation uses '-I/'\\).*${_raw} '-I/'")
# Round 8: a relative include path through a directory symlink followed by
# '..'; -T with an attached script whose name begins like -Tldata-segment.
set(_regex_RAWINCLUDE_SYMLINK
    "${_upward} \\(imce_foundation uses '-Iup/\\.\\./\\.\\./\\.\\./kernels/include'\\)")
set(_regex_SCRIPT_LDATA
    "${_raw} '-Tldata-segment\\.ld' \\(imce_foundation_link\\): [^\n]*linker script")
foreach(_type IN ITEMS STATIC SHARED MODULE OBJECT)
  string(TOLOWER "${_type}" _lower)
  set("_regex_CONSUMER_${_type}_LIBRARY"
      "${_upward} \\(imce_foundation_${_lower}_consumer depends on it\\)")
endforeach()
foreach(_form IN ITEMS RAWINCLUDE_RELATIVE RAWLINK_RELATIVE RAWLINK_RSP
                       RAWSELF CONSUMER_STATIC_LIBRARY CONSUMER_SHARED_LIBRARY
                       CONSUMER_MODULE_LIBRARY CONSUMER_OBJECT_LIBRARY
                       RSP_INCLUDE RSP_MAP SCRIPT_TEXT ROOT_INCLUDE
                       RAWINCLUDE_ROOT RAWINCLUDE_SYMLINK SCRIPT_LDATA)
  string(TOLOWER "${_form}" _name)
  string(REPLACE "_" "-" _dir "${_name}")
  imce_add_expect_test(NAME "imce.build.layering.fixture_fails.${_name}"
    EXPECT fail REGEX "${_regex_${_form}}"
    COMMAND ${_build} "-DBINARY=${_bin}/upward-${_dir}" "-DRUN_TESTS=ON"
    "-DNO_BUILD=ON" "-DTEST_REGEX=imce\\.build\\.layering"
    "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=${_form}" -P "${_fixture}")
endforeach()

# Control: a link map whose file name contains kernels' library name is an
# output, not a dependency; the project builds and every test passes.
imce_add_expect_test(NAME imce.build.layering.fixture_passes.map
  EXPECT pass
  REGEX "imce\\.build\\.layering[ .]+Passed.*100% tests passed"
  COMMAND ${_build} "-DBINARY=${_bin}/map" "-DRUN_TESTS=ON"
  "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=MAP" -P "${_fixture}")
# Link maps written into kernels' build tree, one named like its library,
# are outputs as well (configuration and the layering test only).
imce_add_expect_test(NAME imce.build.layering.fixture_passes.map_upper
  EXPECT pass
  REGEX "imce\\.build\\.layering[ .]+Passed.*100% tests passed"
  COMMAND ${_build} "-DBINARY=${_bin}/map-upper" "-DRUN_TESTS=ON"
  "-DNO_BUILD=ON" "-DTEST_REGEX=imce\\.build\\.layering"
  "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=MAP_UPPER" -P "${_fixture}")
# Section-address options (-Ttext=<addr>, -Ttext <addr>, -Ttext-segment=)
# are not linker scripts (configuration and the layering test only).
imce_add_expect_test(NAME imce.build.layering.fixture_passes.section_address
  EXPECT pass
  REGEX "imce\\.build\\.layering[ .]+Passed.*100% tests passed"
  COMMAND ${_build} "-DBINARY=${_bin}/section-address" "-DRUN_TESTS=ON"
  "-DNO_BUILD=ON" "-DTEST_REGEX=imce\\.build\\.layering"
  "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=SECTION_ADDRESS" -P "${_fixture}")
# Nor is the ldata segment address -Tldata-segment=<addr>.
imce_add_expect_test(NAME imce.build.layering.fixture_passes.segment_address
  EXPECT pass
  REGEX "imce\\.build\\.layering[ .]+Passed.*100% tests passed"
  COMMAND ${_build} "-DBINARY=${_bin}/segment-address" "-DRUN_TESTS=ON"
  "-DNO_BUILD=ON" "-DTEST_REGEX=imce\\.build\\.layering"
  "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=SEGMENT_ADDRESS" -P "${_fixture}")
# The map option skips only its operand: kernels' archive after it, relative
# and absolute, is upward.
imce_add_expect_test(NAME imce.build.layering.fixture_fails.map_input
  EXPECT fail
  REGEX "${_upward} \\(imce_foundation_link uses 'kernels/libimce_kernels\\.a'\\).*${_upward} \\(imce_foundation_link uses '/[^']*/kernels/libimce_kernels\\.a'\\)"
  COMMAND ${_build} "-DBINARY=${_bin}/map-input" "-DRUN_TESTS=ON"
  "-DNO_BUILD=ON" "-DTEST_REGEX=imce\\.build\\.layering"
  "-DOPTIONS=-DIMCE_FIXTURE_UPWARD=MAP_INPUT" -P "${_fixture}")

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
