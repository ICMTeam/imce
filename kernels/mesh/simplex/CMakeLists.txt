# SPDX-License-Identifier: Apache-2.0
# kernels.mesh.simplex (CTX-K-MESH-SIMPLEX): unstructured meshes of one cell
# type in one to three dimensions (unstructured_mesh.h: intervals,
# triangles, quadrilaterals, tetrahedra and hexahedra with their topology,
# orientation repair, geometry and point location), uniform refinement
# (mesh_refinement.h), periodic facet matching (periodic_matching.h), box
# meshes from tensor grids and a distance-function generator
# (mesh_generation.h), and Gmsh and VTK import (mesh_import.h), under
# include/imce/kernels/mesh/.
# The module is header-only and is found by the layer (cmake/ImceBuild.cmake);
# headers and tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003)
#   TIMEOUT 600           for every test of the module (the refinement and
#                         generator tests build meshes of up to about 10^5
#                         cells, slow in debug builds)
#   imce.kernels.mesh.simplex.no_exceptions
#                         the public headers compile with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.kernels.mesh.simplex.docs
#                         Doxygen reports no warning for the public headers
#                         (the check of kernels.mesh, ../cmake/check_docs.cmake)
#   imce.kernels.mesh.simplex.interface
#                         research/interfaces/mesh_simplex.json against the
#                         headers (cmake/check_interface.cmake)
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.kernels\\.mesh\\.simplex\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    string(REGEX REPLACE "_test$" "" _name "${_target}")
    set_tests_properties("${_name}" PROPERTIES TIMEOUT 600)
  endif()
endforeach()

# Compiles a translation unit that includes the layer's umbrella header and
# instantiates each public template with exceptions disabled; building it is
# the test.
add_library(imce_kernels_mesh_simplex_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_kernels_mesh_simplex_no_exceptions PRIVATE
  IMCE::kernels)
asc_target_enable_cxx20(TARGET imce_kernels_mesh_simplex_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_kernels_mesh_simplex_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_kernels_mesh_simplex_no_exceptions)
endif()
target_compile_options(imce_kernels_mesh_simplex_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_kernels_mesh_simplex_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.kernels.mesh.simplex.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_kernels_mesh_simplex_no_exceptions)
set_tests_properties(imce.kernels.mesh.simplex.no_exceptions PROPERTIES
  LABELS kernels)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.kernels.mesh.simplex.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/check_docs.cmake")
  set_tests_properties(imce.kernels.mesh.simplex.docs PROPERTIES
    LABELS "kernels;docs")
endif()

add_test(NAME imce.kernels.mesh.simplex.interface
  COMMAND "${CMAKE_COMMAND}"
          "-DJSON=${PROJECT_SOURCE_DIR}/research/interfaces/mesh_simplex.json"
          "-DINCLUDE=${CMAKE_CURRENT_SOURCE_DIR}/include"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_interface.cmake")
set_tests_properties(imce.kernels.mesh.simplex.interface PROPERTIES
  LABELS kernels)
