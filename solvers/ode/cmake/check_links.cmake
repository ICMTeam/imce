# SPDX-License-Identifier: Apache-2.0
# Checks the link closure of the consumer test of solvers.ode (A1): it holds
# IMCE::solvers and no target of the engine layer.
#
#   cmake -DLINKS=<consumer_links.txt> -P check_links.cmake
cmake_minimum_required(VERSION 3.25)
if(NOT LINKS)
  message(FATAL_ERROR "check_links: set LINKS")
endif()
file(STRINGS "${LINKS}" _links)
message(STATUS "check_links: ${_links}")
if(NOT "IMCE::solvers" IN_LIST _links)
  message(FATAL_ERROR "check_links: the consumer does not link IMCE::solvers")
endif()
foreach(_link IN LISTS _links)
  if(_link MATCHES "engine")
    message(FATAL_ERROR "check_links: the consumer links ${_link}")
  endif()
endforeach()
