# SPDX-License-Identifier: Apache-2.0
# Architecture tests (CTX-ARCH-TESTS): the layer order of OS.md binding
# rule 6 and R2/R6 of docs/architecture/README.md.
#
#   imce.architecture.includes                no file of a layer includes a
#                                             layer above it (A1)
#   imce.architecture.upward.<case>           fixtures with an upward include
#                                             fail that check (A1)
#   imce.architecture.control                 a fixture without one passes
#   imce.architecture.consumer.<layer>        an external project linking only
#                                             IMCE::<layer> builds and runs
#                                             without any layer above (A2)
#   imce.architecture.judge_parsing           the consumer judge reads command
#                                             lines and Ninja replies as
#                                             written (A2)
#
# All carry the label "architecture". The root CMakeLists.txt adds this
# directory as a test suite, so `ctest --preset <preset>`, the Test step of
# .github/workflows/build.yml, runs them in every CI job (A3).

# The layer order, stated here from OS.md binding rule 6 rather than read
# from the build, and required to agree with the build's order.
set(_order foundation kernels solvers engine)
if(NOT IMCE_LAYER_ORDER STREQUAL _order)
  message(FATAL_ERROR "tests/architecture: the build's layer order "
    "'${IMCE_LAYER_ORDER}' is not '${_order}' (OS.md binding rule 6)")
endif()
list(JOIN _order "," _layers)

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
set(_expect "${PROJECT_SOURCE_DIR}/cmake/ImceExpect.cmake")

# imce_architecture_expect(NAME <name> EXPECT pass|fail REGEX <regex>
#                          [REQUIRE <file>...] COMMAND <command>...)
function(imce_architecture_expect)
  cmake_parse_arguments(PARSE_ARGV 0 ARG "" "NAME;EXPECT;REGEX"
                        "REQUIRE;COMMAND")
  string(REPLACE ";" "|" _command "${ARG_COMMAND}")
  string(REPLACE ";" "|" _require "${ARG_REQUIRE}")
  add_test(NAME "${ARG_NAME}"
    COMMAND "${CMAKE_COMMAND}" "-DEXPECT=${ARG_EXPECT}" "-DREGEX=${ARG_REGEX}"
            "-DREQUIRE=${_require}" "-DCOMMAND=${_command}" -P "${_expect}")
  set_tests_properties("${ARG_NAME}" PROPERTIES LABELS architecture
                       TIMEOUT 300)
endfunction()

# A1: the repository. Every layer must have files the check judged.
imce_architecture_expect(NAME imce.architecture.includes EXPECT pass
  REGEX "foundation: [1-9][0-9]* files.*kernels: [1-9][0-9]* files.*solvers: [1-9][0-9]* files.*engine: [1-9][0-9]* files.*OK: no layer includes a layer above it"
  COMMAND $<TARGET_FILE:Python3::Interpreter> -I
          "${CMAKE_CURRENT_SOURCE_DIR}/check_includes.py" --layers "${_layers}"
          --require-all --root "${PROJECT_SOURCE_DIR}")

# A1: each fixture holds one upward include and must fail with the
# diagnostic that names its file, line and the two layers.
set(_fixtures "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/includes")
set(_cases
  "angle|foundation/src/a.cc|foundation/src/a.cc:3: #include <imce/kernels/layer.h> names the kernels layer's headers \\(imce/kernels\\), above foundation"
  "umbrella|kernels/src/a.cc|kernels/src/a.cc:3: #include \"imce/engine.h\" names the engine layer's headers \\(imce/engine\\), above kernels"
  "relative|solvers/src/a.cc|solvers/src/a.cc:4: #include \"../../engine/src/detail.h\" reaches engine/src/detail.h in the engine layer, above solvers"
  "layer_test|tests/kernels/a_test.cc|tests/kernels/a_test.cc:3: #include \"imce/solvers/layer.h\" names the solvers layer's headers \\(imce/solvers\\), above kernels"
  "spliced|foundation/include/imce/foundation/a.h|foundation/include/imce/foundation/a.h:4: #include <imce/engine/layer.h> names the engine layer's headers \\(imce/engine\\), above foundation"
  "digraph|kernels/src/a.cc|kernels/src/a.cc:4: #include_next <imce/solvers/layer.h> names the solvers layer's headers \\(imce/solvers\\), above kernels"
  "after_comment|solvers/src/a.cc|solvers/src/a.cc:4: #include <imce/engine/layer.h> names the engine layer's headers \\(imce/engine\\), above solvers"
  "digit_separator|foundation/src/a.cc|foundation/src/a.cc:6: #include <imce/kernels/layer.h> names the kernels layer's headers \\(imce/kernels\\), above foundation"
  "if0_import|foundation/src/a.cc|foundation/src/a.cc:6: #import <imce/kernels/layer.h> names the kernels layer's headers \\(imce/kernels\\), above foundation"
)
foreach(_case IN LISTS _cases)
  string(REPLACE "|" ";" _parts "${_case}")
  list(GET _parts 0 _name)
  list(GET _parts 1 _file)
  list(GET _parts 2 _diagnostic)
  string(REPLACE "." "\\." _diagnostic "${_diagnostic}")
  imce_architecture_expect(NAME "imce.architecture.upward.${_name}"
    EXPECT fail
    REGEX "upward include: ${_diagnostic}\nFAILED: 1 upward include"
    REQUIRE "${_fixtures}/${_name}/${_file}"
    COMMAND $<TARGET_FILE:Python3::Interpreter> -I
            "${CMAKE_CURRENT_SOURCE_DIR}/check_includes.py"
            --layers "${_layers}" --root "${_fixtures}/${_name}")
endforeach()
# Fixtures whose bytes Git would not keep (a lone CR as line end, a byte
# order mark) are written by write_fixtures.py before they are checked, in
# the directory imce.build.layering leaves out (see the consumers below).
set(_generated "${PROJECT_BINARY_DIR}/cmake/tests/fixtures/architecture/includes")
add_test(NAME imce.architecture.write_fixtures
  COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/write_fixtures.py"
          "${_generated}")
set_tests_properties(imce.architecture.write_fixtures PROPERTIES
  LABELS architecture FIXTURES_SETUP imce_architecture_generated)
foreach(_name IN ITEMS cr_only bom)
  if(_name STREQUAL "cr_only")
    set(_line 3)
  else()
    set(_line 1)
  endif()
  imce_architecture_expect(NAME "imce.architecture.upward.${_name}"
    EXPECT fail
    REGEX "upward include: foundation/src/a\\.cc:${_line}: #include <imce/kernels/layer\\.h> names the kernels layer's headers \\(imce/kernels\\), above foundation\nFAILED: 1 upward include"
    COMMAND $<TARGET_FILE:Python3::Interpreter> -I
            "${CMAKE_CURRENT_SOURCE_DIR}/check_includes.py"
            --layers "${_layers}" --root "${_generated}/${_name}")
  set_tests_properties("imce.architecture.upward.${_name}" PROPERTIES
    FIXTURES_REQUIRED imce_architecture_generated)
endforeach()
# A computed include cannot be judged: the check refuses it.
imce_architecture_expect(NAME imce.architecture.upward.computed EXPECT fail
  REGEX "refused: foundation/src/a\\.cc:4: #include with a computed header name cannot be judged"
  REQUIRE "${_fixtures}/computed/foundation/src/a.cc"
  COMMAND $<TARGET_FILE:Python3::Interpreter> -I
          "${CMAKE_CURRENT_SOURCE_DIR}/check_includes.py"
          --layers "${_layers}" --root "${_fixtures}/computed")
# Control: downward includes, and upward text in comments and literals that
# is no directive, pass; the counts show the directives were seen.
imce_architecture_expect(NAME imce.architecture.control EXPECT pass
  REGEX "foundation: 1 files, 3 directives\nkernels: 1 files, 0 directives\nsolvers: 1 files, 1 directives\nengine: 1 files, 3 directives\nOK: no layer includes a layer above it"
  REQUIRE "${_fixtures}/control/foundation/src/a.cc"
  COMMAND $<TARGET_FILE:Python3::Interpreter> -I
          "${CMAKE_CURRENT_SOURCE_DIR}/check_includes.py" --layers "${_layers}"
          --require-all --root "${_fixtures}/control")

# A2: one external consumer per layer. The consumer projects are built in
# the directory below the build root that imce.build.layering leaves out
# for the builds of test fixture projects (cmake/tests/fixtures), so its
# search of the build tree never meets a configuration in progress.
set(_consumer_builds "${PROJECT_BINARY_DIR}/cmake/tests/fixtures/architecture")
set(_driver "${CMAKE_COMMAND}" "-DSOURCE=${PROJECT_SOURCE_DIR}"
    "-DCONSUMER=${CMAKE_CURRENT_SOURCE_DIR}/consumer" "-DLAYERS=${_layers}"
    "-DCXX=${CMAKE_CXX_COMPILER}" "-DGENERATOR=${CMAKE_GENERATOR}"
    "-DMAKE=${CMAKE_MAKE_PROGRAM}" "-DBUILD_TYPE=${CMAKE_BUILD_TYPE}"
    "-DPYTHON=$<TARGET_FILE:Python3::Interpreter>")
foreach(_layer IN LISTS _order)
  add_test(NAME "imce.architecture.consumer.${_layer}"
    COMMAND ${_driver} "-DBINARY=${_consumer_builds}/consumer-${_layer}"
            "-DLAYER=${_layer}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/run_consumer.cmake")
  set_tests_properties("imce.architecture.consumer.${_layer}" PROPERTIES
    LABELS architecture TIMEOUT 600)
endforeach()
# The judge's reading of command lines and Ninja query replies, on cases
# stated by hand (shell operators, quoted punctuation, response files,
# forwarded linker scripts, // roots, query markers, external archives).
add_test(NAME imce.architecture.judge_parsing
  COMMAND Python3::Interpreter -I
          "${CMAKE_CURRENT_SOURCE_DIR}/test_judge_consumer.py"
          --ninja "${CMAKE_MAKE_PROGRAM}")
set_tests_properties(imce.architecture.judge_parsing PROPERTIES
  LABELS architecture TIMEOUT 60
  FAIL_REGULAR_EXPRESSION "FAILED|ERROR|skipped")
# Mutation controls of the consumer driver: a foundation consumer that also
# links IMCE::kernels, one that also has the kernels source directory itself
# as include directory, and ones that pass it through -Wp,-I and -Wl,-L,
# must each be rejected with its diagnostic.
imce_architecture_expect(NAME imce.architecture.consumer_mutant.link_above
  EXPECT fail
  REGEX "run_consumer: the foundation consumer built the kernels layer above it"
  COMMAND ${_driver} "-DBINARY=${_consumer_builds}/mutant-link_above"
          -DLAYER=foundation -DMUTANT=link_above
          -P "${CMAKE_CURRENT_SOURCE_DIR}/run_consumer.cmake")
imce_architecture_expect(NAME imce.architecture.consumer_mutant.include_above
  EXPECT fail
  REGEX "run_consumer: building the foundation consumer uses [^\n]*/kernels \\(a path in its build commands\\), in [^\n]*/kernels of the kernels layer above it"
  COMMAND ${_driver} "-DBINARY=${_consumer_builds}/mutant-include_above"
          -DLAYER=foundation -DMUTANT=include_above
          -P "${CMAKE_CURRENT_SOURCE_DIR}/run_consumer.cmake")
# The same include mutant, with the repository named to the judge as
# "//<repository>", which is the same directory on Linux.
imce_architecture_expect(
  NAME imce.architecture.consumer_mutant.include_above_root_spelling
  EXPECT fail
  REGEX "run_consumer: building the foundation consumer uses [^\n]*/kernels \\(a path in its build commands\\), in [^\n]*/kernels of the kernels layer above it"
  COMMAND ${_driver}
          "-DBINARY=${_consumer_builds}/mutant-include_above_root_spelling"
          -DLAYER=foundation -DMUTANT=include_above
          "-DJUDGE_SOURCE=/${PROJECT_SOURCE_DIR}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/run_consumer.cmake")
foreach(_mutant IN ITEMS wp_include_above wl_libdir_above)
  imce_architecture_expect(NAME "imce.architecture.consumer_mutant.${_mutant}"
    EXPECT fail
    REGEX "run_consumer: building the foundation consumer uses [^\n]*/kernels \\(a path in its build commands\\), in [^\n]*/kernels of the kernels layer above it"
    COMMAND ${_driver} "-DBINARY=${_consumer_builds}/mutant-${_mutant}"
            -DLAYER=foundation "-DMUTANT=${_mutant}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/run_consumer.cmake")
endforeach()
