# SPDX-License-Identifier: Apache-2.0
# solvers.ode (CTX-S-ODE): the relaxation model and its Solve(model,
# strategy, context, solution), callable without the engine, with an optional
# step observer (ADR 0013); the method cards of catalog/methods/ode. The
# module is header-only;
# headers and tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with IMCE_ODE_REPOSITORY, the repository root, for
#                         the method cards and benchmarks/references/A
#   imce.solvers.ode.consumer_links
#                         the link closure of the consumer test (a target of
#                         the module that calls Solve()) holds IMCE::solvers
#                         and no engine target (A1); cmake/check_links.cmake
#   imce.solvers.ode.no_exceptions
#                         the public headers compile with exceptions
#                         disabled, under the layer's C++20 and warning
#                         policy (CODING_STANDARD 3.8)
#   imce.solvers.ode.docs
#                         Doxygen reports no warning for the public headers
#                         (cmake/check_docs.cmake; registered when Doxygen is
#                         found, as foundation.core's check)
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.solvers\\.ode\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_compile_definitions("${_target}" PRIVATE
      "IMCE_ODE_REPOSITORY=\"${PROJECT_SOURCE_DIR}\"")
  endif()
endforeach()

# The link closure of the consumer test, walked at configure time through
# LINK_LIBRARIES and INTERFACE_LINK_LIBRARIES (generator expressions are
# kept as text, so a conditional engine link would show too), written to a
# file that the test checks.
function(_imce_ode_link_closure target out)
  set(_seen "")
  set(_queue "${target}")
  while(_queue)
    list(POP_FRONT _queue _item)
    if(_item IN_LIST _seen)
      continue()
    endif()
    list(APPEND _seen "${_item}")
    if(TARGET "${_item}")
      get_target_property(_aliased "${_item}" ALIASED_TARGET)
      if(_aliased)
        list(APPEND _queue "${_aliased}")
      endif()
      foreach(_property IN ITEMS LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
        get_target_property(_links "${_item}" ${_property})
        if(_links)
          foreach(_link IN LISTS _links)
            string(REGEX REPLACE "^\\$<LINK_ONLY:(.*)>$" "\\1" _link "${_link}")
            # ::@(<directory>) marks the scope of the links after it.
            if(NOT _link MATCHES "^::@")
              list(APPEND _queue "${_link}")
            endif()
          endforeach()
        endif()
      endforeach()
    endif()
  endwhile()
  set(${out} "${_seen}" PARENT_SCOPE)
endfunction()
_imce_ode_link_closure(imce.solvers.ode.consumer_test _closure)
list(JOIN _closure "\n" _closure_text)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/consumer_links.txt" "${_closure_text}\n")
add_test(NAME imce.solvers.ode.consumer_links
  COMMAND "${CMAKE_COMMAND}"
          "-DLINKS=${CMAKE_CURRENT_BINARY_DIR}/consumer_links.txt"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_links.cmake")
set_tests_properties(imce.solvers.ode.consumer_links PROPERTIES
  LABELS solvers)

# Compiles a translation unit that includes the layer's umbrella header and
# calls each public function with exceptions disabled; building it is the
# test.
add_library(imce_solvers_ode_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_solvers_ode_no_exceptions PRIVATE
  IMCE::solvers)
asc_target_enable_cxx20(TARGET imce_solvers_ode_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_solvers_ode_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_solvers_ode_no_exceptions)
endif()
target_compile_options(imce_solvers_ode_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_solvers_ode_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.solvers.ode.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_solvers_ode_no_exceptions)
set_tests_properties(imce.solvers.ode.no_exceptions PROPERTIES
  LABELS solvers)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.solvers.ode.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_docs.cmake")
  set_tests_properties(imce.solvers.ode.docs PROPERTIES
    LABELS "solvers;docs")
endif()
