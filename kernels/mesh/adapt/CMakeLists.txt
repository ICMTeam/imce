# SPDX-License-Identifier: Apache-2.0
# kernels.mesh.adapt (CTX-K-MESH-ADAPT): adaptive refinement and coarsening
# of meshes, under include/imce/kernels/mesh/: quadtree and octree meshes
# with 2:1 balance and hanging-vertex constraints (tree_mesh.h),
# newest-vertex bisection of simplicial meshes (bisection_mesh.h),
# red-green refinement of triangle meshes (red_green_mesh.h) and the
# solution transfer they fill (adapt_transfer.h).
# The module is header-only and is found by the layer (cmake/ImceBuild.cmake);
# headers and tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003)
#   TIMEOUT 600           for every test of the module (the brute-force
#                         oracles are quadratic in the mesh size, slow in
#                         debug builds)
#   imce.kernels.mesh.adapt.no_exceptions
#                         the public headers compile with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.kernels.mesh.adapt.docs
#                         Doxygen reports no warning for the public headers
#                         (the check of kernels.mesh, ../cmake/check_docs.cmake)
#   imce.kernels.mesh.adapt.interface
#                         research/interfaces/mesh_adapt.json against the
#                         headers (cmake/check_interface.cmake)
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.kernels\\.mesh\\.adapt\\.[A-Za-z0-9_+-]+_test$")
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
add_library(imce_kernels_mesh_adapt_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_kernels_mesh_adapt_no_exceptions PRIVATE
  IMCE::kernels)
asc_target_enable_cxx20(TARGET imce_kernels_mesh_adapt_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_kernels_mesh_adapt_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_kernels_mesh_adapt_no_exceptions)
endif()
target_compile_options(imce_kernels_mesh_adapt_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_kernels_mesh_adapt_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.kernels.mesh.adapt.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_kernels_mesh_adapt_no_exceptions)
set_tests_properties(imce.kernels.mesh.adapt.no_exceptions PROPERTIES
  LABELS kernels)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.kernels.mesh.adapt.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/check_docs.cmake")
  set_tests_properties(imce.kernels.mesh.adapt.docs PROPERTIES
    LABELS "kernels;docs")
endif()

add_test(NAME imce.kernels.mesh.adapt.interface
  COMMAND "${CMAKE_COMMAND}"
          "-DJSON=${PROJECT_SOURCE_DIR}/research/interfaces/mesh_adapt.json"
          "-DINCLUDE=${CMAKE_CURRENT_SOURCE_DIR}/include"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_interface.cmake")
set_tests_properties(imce.kernels.mesh.adapt.interface PROPERTIES
  LABELS kernels)
