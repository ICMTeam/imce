# SPDX-License-Identifier: Apache-2.0
# Capability manifest tests (CTX-SCOPE-2, acceptance A1).
#
#   imce.capabilities.manifest  docs/capabilities.yaml lists every capability
#                               of PLAN section 3.3, every module-building
#                               context and every context with tests, and
#                               each glued owner has a test file
#   imce.capabilities.mutants   the check refuses each altered copy of a
#                               fixture that it accepts unaltered
#
# Both carry the label "capabilities". The root CMakeLists.txt adds this
# directory as a test suite, so every CI job runs them.

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)

add_test(NAME imce.capabilities.manifest
  COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/check_capabilities.py"
          --root "${PROJECT_SOURCE_DIR}")
add_test(NAME imce.capabilities.mutants
  COMMAND Python3::Interpreter -I -m unittest discover
          -s "${CMAKE_CURRENT_SOURCE_DIR}" -p "test_*.py" -v)
set_tests_properties(imce.capabilities.manifest imce.capabilities.mutants
  PROPERTIES LABELS capabilities TIMEOUT 300)
# The exit code decides; a FAIL line fails the test as well.
set_tests_properties(imce.capabilities.manifest PROPERTIES
  FAIL_REGULAR_EXPRESSION "FAIL ")
