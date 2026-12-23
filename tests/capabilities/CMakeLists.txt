# SPDX-License-Identifier: Apache-2.0
# Capability manifest and provider tests (CTX-SCOPE-2, A1 and A2).
#
#   imce.capabilities.manifest  docs/capabilities.yaml lists every capability
#                               of PLAN section 3.3, every module-building
#                               context and every context with tests, and
#                               each glued owner has a test file (A1)
#   imce.capabilities.providers ADR 0016 decides the eight optional
#                               providers and the manifest agrees (A2)
#   imce.capabilities.mutants   each check refuses every altered copy of a
#                               fixture that it accepts unaltered, including
#                               check_port_map_2.py on Git fixtures (A1, A2)
#
# check_port_map_2.py itself needs the reference clones of
# tools/fetch-refs.sh and is run outside CTest (docs/port-map-2.md section 4).
#
# All carry the label "capabilities". The root CMakeLists.txt adds this
# directory as a test suite, so every CI job runs them.

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)

add_test(NAME imce.capabilities.manifest
  COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/check_capabilities.py"
          --root "${PROJECT_SOURCE_DIR}")
add_test(NAME imce.capabilities.providers
  COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/check_providers.py"
          --root "${PROJECT_SOURCE_DIR}")
add_test(NAME imce.capabilities.mutants
  COMMAND Python3::Interpreter -I -m unittest discover
          -s "${CMAKE_CURRENT_SOURCE_DIR}" -p "test_*.py" -v)
set_tests_properties(imce.capabilities.manifest imce.capabilities.providers
  imce.capabilities.mutants
  PROPERTIES LABELS capabilities TIMEOUT 300)
# The exit code decides; a FAIL line fails the test as well.
set_tests_properties(imce.capabilities.manifest imce.capabilities.providers
  PROPERTIES FAIL_REGULAR_EXPRESSION "FAIL ")
