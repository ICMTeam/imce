# SPDX-License-Identifier: Apache-2.0
# kernels.phase_space (CTX-K-PHASE-SPACE): the direction-major layout of
# discrete-velocity intensities on a periodic uniform 1D grid, the upwind
# and Lax-Wendroff transport steps, the velocity moment (density) and the
# midpoint space moment, on the host and the device
# (include/imce/kernels/phase_space/transport.h). The module is header-only
# and is found by the layer (cmake/ImceBuild.cmake); headers and
# tests/*_test.cc are added by imce_add_module(); this file adds:
#
#   GoogleTest            linked into every test of the module (ADR 0003),
#                         with tests/ and the generated header on the
#                         include path
#   transport_declared.h  generated into the build tree from the frozen D
#                         references (benchmarks/references/D/expected.json:
#                         the D1 rows and exact moment; the SHA-256 of
#                         cases.json and expected.json as read here), from
#                         research/interfaces/ref-D.json (directory digest,
#                         file digests, D1 time, CFL, cells and target) and
#                         from research/interfaces/parity-transport.json
#                         (reference digest, spaces, cells, design orders,
#                         tolerances, within_tolerance); the configuration
#                         is repeated when one of these files changes and
#                         fails when an entry is missing or of another
#                         JSON type
#   CUDA build            with IMCE_RUNTIME_CUDA (foundation.runtime's
#                         option), each test target is built instead from
#                         tests/cuda/<name>_test.cu, which includes the same
#                         <name>_test.cc, compiled by nvcc; it requires the
#                         device (IMCE_PHASE_SPACE_REQUIRE_DEVICE), and the
#                         test is registered again as
#                         imce.kernels.phase_space.<name>.cuda; both are
#                         labelled gpu (CODING_STANDARD 3.11)
#   imce.kernels.phase_space.no_exceptions
#                         the public header compiles with exceptions
#                         disabled (CODING_STANDARD 3.8)
#   imce.kernels.phase_space.docs
#                         Doxygen reports no warning for the public header
#                         (cmake/check_docs.cmake)
imce_add_module()

if(NOT BUILD_TESTING)
  return()
endif()

# The declarations the tests read, as constants.
set(_ref_dir "${PROJECT_SOURCE_DIR}/benchmarks/references/D")
set(_expected_json "${_ref_dir}/expected.json")
set(_cases_json "${_ref_dir}/cases.json")
set(_ref_d_json "${PROJECT_SOURCE_DIR}/research/interfaces/ref-D.json")
set(_parity_json
    "${PROJECT_SOURCE_DIR}/research/interfaces/parity-transport.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${_expected_json}" "${_cases_json}" "${_ref_d_json}" "${_parity_json}")
file(READ "${_expected_json}" _expected)
file(READ "${_ref_d_json}" _ref_d)
file(READ "${_parity_json}" _parity)
file(SHA256 "${_expected_json}" IMCE_D1_EXPECTED_SHA256)
file(SHA256 "${_cases_json}" IMCE_D1_CASES_SHA256)

# Reads one entry of the JSON text in variable `doc`; a missing entry or one
# of another JSON type stops the configuration.
function(_imce_d1_get out doc type)
  string(JSON _type ERROR_VARIABLE _error TYPE "${${doc}}" ${ARGN})
  if(_error OR NOT _type STREQUAL type)
    list(JOIN ARGN "/" _path)
    message(FATAL_ERROR "${doc}: /${_path} must be a ${type}")
  endif()
  string(JSON _value GET "${${doc}}" ${ARGN})
  set("${out}" "${_value}" PARENT_SCOPE)
endfunction()

# The elements of a JSON array of the given element type, as a C++
# initializer list (strings quoted).
function(_imce_d1_list out doc type)
  _imce_d1_get(_unused "${doc}" ARRAY ${ARGN})
  string(JSON _length LENGTH "${${doc}}" ${ARGN})
  set(_items "")
  if(_length GREATER 0)
    math(EXPR _last "${_length} - 1")
    foreach(_i RANGE ${_last})
      _imce_d1_get(_item "${doc}" "${type}" ${ARGN} ${_i})
      if(type STREQUAL "STRING")
        list(APPEND _items "\"${_item}\"")
      else()
        list(APPEND _items "${_item}")
      endif()
    endforeach()
  endif()
  list(JOIN _items ", " _joined)
  set("${out}" "${_joined}" PARENT_SCOPE)
endfunction()

# expected.json: the exact moment and one row per grid.
_imce_d1_get(IMCE_D1_EXACT_MOMENT _expected NUMBER d1 exact_moment)
_imce_d1_get(_unused _expected ARRAY d1 rows)
string(JSON _rows LENGTH "${_expected}" d1 rows)
set(_row_items "")
if(_rows GREATER 0)
  math(EXPR _last "${_rows} - 1")
  foreach(_i RANGE ${_last})
    _imce_d1_get(_cells _expected NUMBER d1 rows ${_i} cells)
    _imce_d1_get(_steps _expected NUMBER d1 rows ${_i} steps)
    _imce_d1_get(_up _expected NUMBER d1 rows ${_i} upwind_error)
    _imce_d1_get(_lw _expected NUMBER d1 rows ${_i} lax_wendroff_error)
    list(APPEND _row_items "Row{${_cells}, ${_steps}, ${_up}, ${_lw}}")
  endforeach()
endif()
list(JOIN _row_items ", " IMCE_D1_ROWS)

# ref-D.json.
_imce_d1_get(IMCE_REFD_SHA256 _ref_d STRING sha256)
_imce_d1_get(IMCE_REFD_PATH _ref_d STRING path)
_imce_d1_get(IMCE_REFD_CASES_SHA256 _ref_d STRING files cases.json)
_imce_d1_get(IMCE_REFD_EXPECTED_SHA256 _ref_d STRING files expected.json)
_imce_d1_get(IMCE_REFD_T _ref_d STRING d1 t)
_imce_d1_get(IMCE_REFD_CFL _ref_d STRING d1 cfl)
_imce_d1_get(IMCE_REFD_TARGET _ref_d STRING d1 target)
_imce_d1_list(IMCE_REFD_CELLS _ref_d NUMBER d1 cells)

# parity-transport.json.
_imce_d1_get(IMCE_PARITY_REFERENCE_SHA256 _parity STRING reference_sha256)
_imce_d1_get(IMCE_PARITY_REFERENCE_PATH _parity STRING reference_path)
_imce_d1_list(IMCE_PARITY_SPACES _parity STRING memory_spaces)
_imce_d1_list(IMCE_PARITY_CELLS _parity NUMBER cells)
_imce_d1_get(_unused _parity ARRAY schemes)
string(JSON _schemes LENGTH "${_parity}" schemes)
if(NOT _schemes EQUAL 2)
  message(FATAL_ERROR "parity-transport.json: /schemes must have 2 entries")
endif()
_imce_d1_get(_id_up _parity STRING schemes 0 id)
_imce_d1_get(_id_lw _parity STRING schemes 1 id)
if(NOT _id_up STREQUAL "upwind" OR NOT _id_lw STREQUAL "lax_wendroff")
  message(FATAL_ERROR
          "parity-transport.json: /schemes must list upwind, then "
          "lax_wendroff")
endif()
_imce_d1_get(IMCE_PARITY_ORDER_UPWIND _parity NUMBER schemes 0 design_order)
_imce_d1_get(IMCE_PARITY_ORDER_LW _parity NUMBER schemes 1 design_order)
_imce_d1_get(IMCE_PARITY_INTENSITY _parity NUMBER tolerance
             intensity_absolute)
_imce_d1_get(IMCE_PARITY_MOMENT _parity NUMBER tolerance moment_absolute)
_imce_d1_get(IMCE_PARITY_WITHIN _parity BOOLEAN within_tolerance)
if(IMCE_PARITY_WITHIN)
  set(IMCE_PARITY_WITHIN true)
else()
  set(IMCE_PARITY_WITHIN false)
endif()
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/transport_declared.h.in"
               "${CMAKE_CURRENT_BINARY_DIR}/generated/transport_declared.h"
               @ONLY)

if(IMCE_RUNTIME_CUDA)
  # This directory may be configured before foundation/runtime, which
  # enables CUDA for its own directory.
  if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES)
    set(CMAKE_CUDA_ARCHITECTURES 86)
  endif()
  enable_language(CUDA)
endif()

include(dependencies/ImceDependencies)
imce_dependency(GoogleTest)
get_property(_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_target IN LISTS _targets)
  if(_target MATCHES "^imce\\.kernels\\.phase_space\\.([A-Za-z0-9_+-]+)_test$")
    set(_name "${CMAKE_MATCH_1}")
    target_link_libraries("${_target}" PRIVATE GTest::gtest_main)
    target_include_directories("${_target}" PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests"
      "${CMAKE_CURRENT_BINARY_DIR}/generated")
    if(IMCE_RUNTIME_CUDA)
      set_property(TARGET "${_target}" PROPERTY SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/cuda/${_name}_test.cu")
      set_target_properties("${_target}" PROPERTIES
        CUDA_STANDARD 20 CUDA_STANDARD_REQUIRED ON CUDA_EXTENSIONS OFF
        CUDA_ARCHITECTURES "${CMAKE_CUDA_ARCHITECTURES}")
      target_compile_definitions("${_target}" PRIVATE
        IMCE_PHASE_SPACE_REQUIRE_DEVICE=1)
      target_compile_options("${_target}" PRIVATE
        $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=-Wall,-Wextra>)
      if(IMCE_WARNINGS_AS_ERRORS)
        target_compile_options("${_target}" PRIVATE
          $<$<COMPILE_LANGUAGE:CUDA>:-Werror=all-warnings -Xcompiler=-Werror>)
      endif()
      add_test(NAME "imce.kernels.phase_space.${_name}.cuda"
               COMMAND "${_target}")
      set_tests_properties("imce.kernels.phase_space.${_name}"
        "imce.kernels.phase_space.${_name}.cuda"
        PROPERTIES LABELS "kernels;gpu")
    endif()
  endif()
endforeach()

# Compiles a translation unit that includes the public header and calls
# each public function with exceptions disabled; building it is the test.
add_library(imce_kernels_phase_space_no_exceptions STATIC
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/no_exceptions.cc")
target_link_libraries(imce_kernels_phase_space_no_exceptions PRIVATE
  IMCE::kernels)
asc_target_enable_cxx20(TARGET imce_kernels_phase_space_no_exceptions)
if(IMCE_WARNINGS_AS_ERRORS)
  asc_target_enable_warnings(TARGET imce_kernels_phase_space_no_exceptions
                             AS_ERRORS)
else()
  asc_target_enable_warnings(TARGET imce_kernels_phase_space_no_exceptions)
endif()
target_compile_options(imce_kernels_phase_space_no_exceptions PRIVATE
  -fno-exceptions)
set_target_properties(imce_kernels_phase_space_no_exceptions PROPERTIES
  EXCLUDE_FROM_ALL ON)
add_test(NAME imce.kernels.phase_space.no_exceptions
  COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}"
          --target imce_kernels_phase_space_no_exceptions)
set_tests_properties(imce.kernels.phase_space.no_exceptions PROPERTIES
  LABELS kernels)

# foundation.core finds Doxygen (and requires it with IMCE_REQUIRE_DOXYGEN).
find_program(IMCE_DOXYGEN NAMES doxygen)
if(IMCE_DOXYGEN)
  add_test(NAME imce.kernels.phase_space.docs
    COMMAND "${CMAKE_COMMAND}" "-DDOXYGEN=${IMCE_DOXYGEN}"
            "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DSTRIP=${PROJECT_SOURCE_DIR}" "-DBUILD=${CMAKE_BINARY_DIR}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_docs.cmake")
  set_tests_properties(imce.kernels.phase_space.docs PROPERTIES
    LABELS "kernels;docs")
endif()
