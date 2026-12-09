# SPDX-License-Identifier: Apache-2.0
imce_add_layer(NAME foundation)
if(IMCE_FIXTURE_WARNING)
  target_sources(imce_foundation PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/warning/warning.cc")
endif()
if(IMCE_FIXTURE_UPWARD STREQUAL "LOCAL_IMPORTED")
  add_library(fixture_local INTERFACE IMPORTED)
  set_property(TARGET fixture_local
    PROPERTY INTERFACE_LINK_LIBRARIES IMCE::kernels)
  target_link_libraries(imce_foundation PRIVATE fixture_local)
endif()
