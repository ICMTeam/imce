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

# Fixture project built with this policy and this compiler.
set(_project "${_imce_fixtures}/project")
set(_bin "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
set(_build "${CMAKE_COMMAND}" "-DSOURCE=${_project}"
           "-DIMCE_CMAKE_DIR=${_imce_check_dir}"
           "-DCXX=${CMAKE_CXX_COMPILER}" "-DGENERATOR=${CMAKE_GENERATOR}"
           "-DMAKE=${CMAKE_MAKE_PROGRAM}")
set(_fixture "${_imce_check_dir}/ImceBuildFixture.cmake")

# -Werror: a warning in a layer source fails the build.
imce_add_expect_test(NAME imce.build.werror.fixture_fails EXPECT fail
  REGEX "Werror[=,](-W)?unused-variable"
  REQUIRE "${_project}/foundation/warning/warning.cc" COMMAND
  ${_build} "-DBINARY=${_bin}/warning" "-DOPTIONS=-DIMCE_FIXTURE_WARNING=ON"
  -P "${_fixture}")

# Discovery: the clean project builds and runs the tests of a module and of
# a module two levels below its layer.
imce_add_expect_test(NAME imce.build.fixture_passes EXPECT pass
  REGEX "imce\\.foundation\\.link[ .]+Passed.*imce\\.kernels\\.link[ .]+Passed.*imce\\.build\\.layering[ .]+Passed.*imce\\.foundation\\.nested[ .]+Passed.*imce\\.foundation\\.probe[ .]+Passed.*100% tests passed"
  COMMAND ${_build} "-DBINARY=${_bin}/clean" "-DRUN_TESTS=ON" -P "${_fixture}")

# Discovery on an incremental build, each change on its own followed by
# `cmake --build` alone: the first header of a source-only module reaches
# the umbrella and the include path; then a new module is built and tested.
imce_add_expect_test(NAME imce.build.late_module EXPECT pass
  REGEX "umbrella includes imce/foundation/nested\\.h.*added kernels/late.*imce\\.kernels\\.late[ .]+Passed"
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
