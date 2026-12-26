# SPDX-License-Identifier: Apache-2.0
# kernels.mesh.geometry (CTX-K-GEOMETRY): geometric shapes and intersections
# in one to three dimensions: orthotopes, simplices, balls and spheres
# (shapes.h),
# convex polytopes with their measure, radial map and intersection
# (polytope.h), and segment-hyperplane and segment-segment intersection
# (segment_intersection.h), all under include/imce/kernels/mesh/.
# The module is header-only and is found by the layer (cmake/ImceBuild.cmake);
# headers and tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003)
#   imce.kernels.mesh.geometry.no_exceptions
#                         the public headers compile with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.kernels.mesh.geometry.docs
#                         Doxygen reports no warning for the public headers
#                         (the check of kernels.mesh, ../cmake/check_docs.cmake)
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.kernels\\.mesh\\.geometry\\.[A-Za-z0-9_+-]+_test$")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests")
  endif()
endforeach()

# Compiles a translation unit that includes the layer's umbrella header and
# instantiates each public template with exceptions disabled; building it is
# the test.
add_library(imce_kernels_mesh_geometry_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_kernels_mesh_geometry_no_exceptions PRIVATE
  IMCE::kernels)
asc_target_enable_cxx20(TARGET imce_kernels_mesh_geometry_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_kernels_mesh_geometry_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_kernels_mesh_geometry_no_exceptions)
endif()
target_compile_options(imce_kernels_mesh_geometry_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_kernels_mesh_geometry_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.kernels.mesh.geometry.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_kernels_mesh_geometry_no_exceptions)
set_tests_properties(imce.kernels.mesh.geometry.no_exceptions PROPERTIES
  LABELS kernels)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.kernels.mesh.geometry.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/check_docs.cmake")
  set_tests_properties(imce.kernels.mesh.geometry.docs PROPERTIES
    LABELS "kernels;docs")
endif()
