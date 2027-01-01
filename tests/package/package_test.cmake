# SPDX-License-Identifier: Apache-2.0
# Steps of the package tests (CTX-F-PACKAGE), run as
#   cmake -DSTEP=<step> -DSOURCE=<repository> -DWORK=<scratch> -DOUTER=<build>
#         -DCXX=<compiler> -DBUILD_TYPE=<type> -DMAKE=<make program>
#         -DDEPCACHE=<dependency cache> -DLAYERS=<a,b,...> -DNM=<nm>
#         -DBASELINE=<directory> [-DEXTRA=<entry>] -P package_test.cmake
# EXTRA adds an entry to the baseline lists of the steps headers and
# symbols (the refused controls).
# Every file is written below WORK, which lies in the build tree of the
# test. A step fails with a message that names what differed.
cmake_minimum_required(VERSION 3.25)

foreach(_v IN ITEMS STEP SOURCE WORK OUTER CXX BUILD_TYPE MAKE LAYERS)
  if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
    message(FATAL_ERROR "package_test: ${_v} is not set")
  endif()
endforeach()
string(REPLACE "," ";" LAYERS "${LAYERS}")
set(_module "${SOURCE}/cmake/package/ImcePackage.cmake")
set(_prefix "${WORK}/prefix")

# The configure arguments of a nested IMCE tree.
set(_common -G Ninja "-DCMAKE_MAKE_PROGRAM=${MAKE}"
  "-DCMAKE_CXX_COMPILER=${CXX}" "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}"
  "-DIMCE_DEPENDENCY_CACHE=${DEPCACHE}" -DIMCE_REQUIRE_DOXYGEN=OFF
  -DIMCE_WARNINGS_AS_ERRORS=ON)

# run(<what> <command>...): runs the command, fails the step on a nonzero
# exit with its output; the output is left in RUN_OUTPUT.
function(run what)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE _rc OUTPUT_VARIABLE _out
                  ERROR_VARIABLE _out)
  if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "package_test: ${what} failed (${_rc}):\n${_out}")
  endif()
  set(RUN_OUTPUT "${_out}" PARENT_SCOPE)
endfunction()

# expect_failure(<what> <regex> <command>...): the command must fail and its
# output must match the regular expression.
function(expect_failure what regex)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE _rc OUTPUT_VARIABLE _out
                  ERROR_VARIABLE _out)
  if(_rc EQUAL 0)
    message(FATAL_ERROR "package_test: ${what} passed, expected a failure:\n"
                        "${_out}")
  endif()
  string(REGEX REPLACE "[ \t\r\n]+" " " _flat "${_out}")
  if(NOT _flat MATCHES "${regex}")
    message(FATAL_ERROR "package_test: ${what} failed without '${regex}':\n"
                        "${_out}")
  endif()
endfunction()

# files_below(<out> <dir>): the files below dir, relative and sorted.
function(files_below out dir)
  file(GLOB_RECURSE _files LIST_DIRECTORIES false RELATIVE "${dir}" "${dir}/*")
  list(SORT _files)
  set(${out} "${_files}" PARENT_SCOPE)
endfunction()

# same_list(<what> <expected> <actual>): fails naming the differences.
function(same_list what expected actual)
  if(NOT "${expected}" STREQUAL "${actual}")
    set(_missing "${expected}")
    list(REMOVE_ITEM _missing ${actual})
    set(_extra "${actual}")
    list(REMOVE_ITEM _extra ${expected})
    message(FATAL_ERROR "package_test: ${what} differ; missing: ${_missing}; "
                        "extra: ${_extra}")
  endif()
endfunction()

# not_removed(<what> <baseline> <actual>): fails naming each baseline entry
# that is not in actual; lists the entries actual adds.
function(not_removed what baseline actual)
  set(_missing "${baseline}")
  list(REMOVE_ITEM _missing ${actual})
  set(_added "${actual}")
  list(REMOVE_ITEM _added ${baseline})
  list(LENGTH _added _count)
  if(_missing)
    list(JOIN _missing " " _missing)
    message(FATAL_ERROR "package_test: ${what} of the baseline missing: "
                        "${_missing}")
  endif()
  message(STATUS "package_test: ${_count} ${what} added since the baseline: "
                 "${_added}")
endfunction()

# A plain configured and built tree (the root CMakeLists.txt includes
# ImcePackage.cmake), installed into <prefix>.
if(STEP STREQUAL "install")
  set(_tree "${WORK}/tree")
  file(REMOVE_RECURSE "${_tree}" "${_prefix}" "${WORK}/prefix-again")
  run("configure" "${CMAKE_COMMAND}" -S "${SOURCE}"
      -B "${_tree}" ${_common} -DBUILD_TESTING=OFF)
  run("build" "${CMAKE_COMMAND}" --build "${_tree}")
  run("install" "${CMAKE_COMMAND}" --install "${_tree}" --prefix "${_prefix}")
  files_below(_installed "${_prefix}")

  # The imported targets are the layers of the build, in its order, and the
  # header-only dependency the archives name.
  file(READ "${_prefix}/lib/cmake/IMCE/IMCETargets.cmake" _targets)
  string(REGEX MATCHALL "add_library\\(IMCE::[A-Za-z0-9_]+" _found
         "${_targets}")
  string(REPLACE "add_library(IMCE::" "" _found "${_found}")
  set(_expected ${LAYERS} nlohmann_json)
  same_list("imported targets" "${_expected}" "${_found}")
  # The archives are those of the layers, and nothing else is in lib but
  # the package files.
  set(_expected "")
  foreach(_layer IN LISTS LAYERS)
    list(APPEND _expected "lib/libimce_${_layer}.a")
  endforeach()
  list(APPEND _expected lib/cmake/IMCE/IMCEConfig.cmake
       lib/cmake/IMCE/IMCEConfigVersion.cmake lib/cmake/IMCE/IMCETargets.cmake)
  string(TOLOWER "${BUILD_TYPE}" _config)
  list(APPEND _expected "lib/cmake/IMCE/IMCETargets-${_config}.cmake")
  list(SORT _expected)
  set(_lib "${_installed}")
  list(FILTER _lib INCLUDE REGEX "^lib/")
  same_list("files in lib" "${_expected}" "${_lib}")
  # Everything else is a header below include/imce.
  set(_other "${_installed}")
  list(FILTER _other EXCLUDE REGEX "^lib/")
  list(FILTER _other EXCLUDE REGEX "^include/imce/.*\\.h$")
  same_list("files outside lib and include/imce/*.h" "" "${_other}")
  # No installed text file names the source or the build tree (the archives
  # are not read: their debug information names the source files).
  foreach(_file IN LISTS _installed)
    if(_file MATCHES "\\.a$")
      continue()
    endif()
    file(READ "${_prefix}/${_file}" _text)
    foreach(_path IN ITEMS "${SOURCE}" "${OUTER}" "${WORK}")
      string(FIND "${_text}" "${_path}" _at)
      if(NOT _at EQUAL -1)
        message(FATAL_ERROR "package_test: ${_file} names ${_path}")
      endif()
    endforeach()
  endforeach()

  # Configuring again gives the same install rules and the same files.
  file(READ "${_tree}/cmake_install.cmake" _rules_before)
  run("configure again" "${CMAKE_COMMAND}" "${_tree}")
  file(READ "${_tree}/cmake_install.cmake" _rules_after)
  if(NOT _rules_before STREQUAL _rules_after)
    message(FATAL_ERROR "package_test: configuring again changed "
                        "cmake_install.cmake")
  endif()
  # The install rule of the export set names its file once.
  string(REGEX MATCHALL "TYPE FILE FILES \"[^\"]*/IMCETargets\\.cmake\""
         _exports "${_rules_after}")
  list(LENGTH _exports _count)
  if(NOT _count EQUAL 1)
    message(FATAL_ERROR "package_test: the export is installed ${_count} "
                        "times")
  endif()
  run("install again" "${CMAKE_COMMAND}" --install "${_tree}"
      --prefix "${WORK}/prefix-again")
  files_below(_again "${WORK}/prefix-again")
  same_list("files of the second install" "${_installed}" "${_again}")
  string(REPLACE ";" "\n" _list "${_installed}")
  file(WRITE "${WORK}/installed.txt" "${_list}\n")
  message(STATUS "package_test install: ${_count} export, "
                 "${LAYERS} installed")

# The route before the M1 layer-end change, the file named as the project
# include of IMCE, still works and changes nothing: the tree built with it
# installs the same files as the tree of step install.
elseif(STEP STREQUAL "old_route")
  set(_tree "${WORK}/tree-old-route")
  file(REMOVE_RECURSE "${_tree}" "${WORK}/prefix-old-route")
  run("configure with the project include" "${CMAKE_COMMAND}" -S "${SOURCE}"
      -B "${_tree}" ${_common} -DBUILD_TESTING=OFF
      "-DCMAKE_PROJECT_IMCE_INCLUDE=${_module}")
  run("build" "${CMAKE_COMMAND}" --build "${_tree}")
  run("install" "${CMAKE_COMMAND}" --install "${_tree}"
      --prefix "${WORK}/prefix-old-route")
  files_below(_old "${WORK}/prefix-old-route")
  file(STRINGS "${WORK}/installed.txt" _installed)
  same_list("files installed with the project include" "${_installed}"
            "${_old}")
  list(LENGTH _old _n)
  message(STATUS "package_test old_route: the same ${_n} files")

# The installation, copied to another prefix, serves a find_package
# consumer that builds and runs.
elseif(STEP STREQUAL "find_package")
  set(_moved "${WORK}/prefix-moved")
  file(REMOVE_RECURSE "${_moved}" "${WORK}/consumer")
  file(COPY "${_prefix}/" DESTINATION "${_moved}")
  run("configure the consumer" "${CMAKE_COMMAND}"
      -S "${SOURCE}/tests/package/consumer" -B "${WORK}/consumer" -G Ninja
      "-DCMAKE_MAKE_PROGRAM=${MAKE}" "-DCMAKE_CXX_COMPILER=${CXX}"
      "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}" -DIMCE_CONSUMER_MODE=find_package
      "-DCMAKE_PREFIX_PATH=${_moved}")
  file(STRINGS "${WORK}/consumer/CMakeCache.txt" _dir REGEX "^IMCE_DIR:")
  if(NOT _dir STREQUAL "IMCE_DIR:PATH=${_moved}/lib/cmake/IMCE")
    message(FATAL_ERROR "package_test: the consumer found ${_dir}")
  endif()
  run("build the consumer" "${CMAKE_COMMAND}" --build "${WORK}/consumer")
  run("run the consumer" "${WORK}/consumer/imce_package_consumer")
  if(NOT RUN_OUTPUT STREQUAL "imce consumer: ok\n")
    message(FATAL_ERROR "package_test: the consumer wrote ${RUN_OUTPUT}")
  endif()
  message(STATUS "package_test find_package: ${RUN_OUTPUT}")

# A consumer that adds the source tree with add_subdirectory builds and runs, and the install of component IMCE from its imce build
# directory gives the same files as the tree of step install (here IMCE's
# BUILD_TESTING is on).
elseif(STEP STREQUAL "subdirectory")
  set(_tree "${WORK}/subdirectory")
  file(REMOVE_RECURSE "${_tree}" "${WORK}/prefix-sub")
  run("configure the consumer" "${CMAKE_COMMAND}"
      -S "${SOURCE}/tests/package/consumer" -B "${_tree}" ${_common}
      -DIMCE_CONSUMER_MODE=subdirectory "-DIMCE_SOURCE_DIR=${SOURCE}")
  file(STRINGS "${_tree}/CMakeCache.txt" _testing REGEX "^BUILD_TESTING:")
  if(NOT _testing STREQUAL "BUILD_TESTING:BOOL=ON")
    message(FATAL_ERROR "package_test: BUILD_TESTING is ${_testing}")
  endif()
  run("build the consumer" "${CMAKE_COMMAND}" --build "${_tree}"
      --target imce_package_consumer)
  run("run the consumer" "${_tree}/imce_package_consumer")
  if(NOT RUN_OUTPUT STREQUAL "imce consumer: ok\n")
    message(FATAL_ERROR "package_test: the consumer wrote ${RUN_OUTPUT}")
  endif()
  # CMake leaves the install scripts of an EXCLUDE_FROM_ALL directory out of
  # the top-level one, so the consumer installs IMCE from IMCE's own build
  # directory.
  run("install component IMCE" "${CMAKE_COMMAND}" --install "${_tree}/imce"
      --component IMCE --prefix "${WORK}/prefix-sub")
  files_below(_sub "${WORK}/prefix-sub")
  file(STRINGS "${WORK}/installed.txt" _installed)
  same_list("files of the subdirectory install" "${_installed}" "${_sub}")
  message(STATUS "package_test subdirectory: ${RUN_OUTPUT}")

# A build with the CUDA runtime and the four CUDA providers on (registered
# only in a CUDA build tree, which passes its CUDA host compiler and
# architectures): installed into a clean prefix, its imported targets name
# the CUDA toolkit targets, find_package reports the five CUDA components
# present (and hdf5, not built, refused by name), and a find_package consumer
# of a relocated copy builds, links the CUDA libraries and runs. The consumer
# is a host program: no GPU computation is made or claimed.
elseif(STEP STREQUAL "cuda_install")
  foreach(_v IN ITEMS CUDA_HOST CUDA_ARCH)
    if(NOT DEFINED ${_v} OR "${${_v}}" STREQUAL "")
      message(FATAL_ERROR "package_test: ${_v} is not set")
    endif()
  endforeach()
  # CUDA_ARCH comes with commas in place of the list separators.
  string(REPLACE "," ";" _arch "${CUDA_ARCH}")
  # link_entries(<out> <text>): the entries of the INTERFACE_LINK_LIBRARIES
  # of IMCE::foundation in an IMCETargets.cmake text, read in the format
  # CMake writes for this export: a quoted value without escaped quotation
  # marks whose entries are each a literal name or exactly $<LINK_ONLY:name>
  # (read as name). A value outside that format (an escaped quotation mark,
  # or an entry holding $, < or > otherwise) gives the single entry
  # UNSUPPORTED.
  function(link_entries out text)
    string(REGEX MATCH "set_target_properties\\(IMCE::foundation PROPERTIES[^)]*INTERFACE_LINK_LIBRARIES \"([^\"]*)\"" _m "${text}")
    set(_raw "${CMAKE_MATCH_1}")
    if(_raw MATCHES "\\\\$")
      set(${out} UNSUPPORTED PARENT_SCOPE)
      return()
    endif()
    string(REPLACE "\\$<" "$<" _raw "${_raw}")
    set(_list "")
    foreach(_entry IN LISTS _raw)
      if(_entry MATCHES "^\\$<LINK_ONLY:([^$<>;]+)>$")
        list(APPEND _list "${CMAKE_MATCH_1}")
      elseif(_entry MATCHES "[$<>]")
        set(${out} UNSUPPORTED PARENT_SCOPE)
        return()
      else()
        list(APPEND _list "${_entry}")
      endif()
    endforeach()
    set(${out} "${_list}" PARENT_SCOPE)
  endfunction()
  # link_names(<out> <command>): the file names of the arguments of a link
  # command that are libraries: lib<name>.a or lib<name>.so[.<n>...], as
  # <name>.
  function(link_names out command)
    separate_arguments(_args UNIX_COMMAND "${command}")
    set(_names "")
    foreach(_arg IN LISTS _args)
      get_filename_component(_base "${_arg}" NAME)
      if(_base MATCHES "^lib(.+)\\.(a|so(\\.[0-9]+)*)$")
        list(APPEND _names "${CMAKE_MATCH_1}")
      endif()
    endforeach()
    set(${out} "${_names}" PARENT_SCOPE)
  endfunction()
  # Controls of the two matchers: a similarly prefixed target and archive
  # are not the names they extend.
  link_entries(_control "set_target_properties(IMCE::foundation PROPERTIES\n  INTERFACE_LINK_LIBRARIES \"\\$<LINK_ONLY:CUDA::cufft_static>;CUDA::cudart\"\n)")
  if(NOT _control STREQUAL "CUDA::cufft_static;CUDA::cudart"
     OR "CUDA::cufft" IN_LIST _control)
    message(FATAL_ERROR "package_test: link_entries control gave ${_control}")
  endif()
  link_entries(_control "set_target_properties(IMCE::foundation PROPERTIES\n  INTERFACE_LINK_LIBRARIES \"CUDA::cublas;\\$<$<CONFIG:Debug>:CUDA::cudart;CUDA::cufft>\"\n)")
  if(NOT _control STREQUAL "UNSUPPORTED")
    message(FATAL_ERROR "package_test: link_entries conditional control gave "
                        "${_control}")
  endif()
  foreach(_case IN ITEMS
      "CUDA::cudart;CUDA::cublas;CUDA::cusolver;CUDA::cusparse;CUDA::cufft;-L\\\"/usr/lib\\\";\\$<\\$<CONFIG:Debug>:CUDA::cufft>"
      "CUDA::cudart;CUDA::cu\\$<LINK_ONLY:fft>")
    link_entries(_control "set_target_properties(IMCE::foundation PROPERTIES\n  INTERFACE_LINK_LIBRARIES \"${_case}\"\n)")
    if(NOT _control STREQUAL "UNSUPPORTED")
      message(FATAL_ERROR "package_test: link_entries control ${_case} gave "
                          "${_control}")
    endif()
  endforeach()
  link_names(_control "/usr/bin/g++ a.o -o x /opt/c/lib64/libcufft_static.a /opt/c/lib64/libcudart.so.12 -lrt")
  if(NOT _control STREQUAL "cufft_static;cudart" OR "cufft" IN_LIST _control)
    message(FATAL_ERROR "package_test: link_names control gave ${_control}")
  endif()

  set(_tree "${WORK}/tree-cuda")
  set(_cuda_prefix "${WORK}/prefix-cuda")
  set(_moved "${WORK}/prefix-cuda-moved")
  file(REMOVE_RECURSE "${_tree}" "${_cuda_prefix}" "${_moved}"
       "${WORK}/consumer-cuda" "${WORK}/components-cuda")
  # The architectures go through an initial cache file, so that a list of
  # them reaches the nested configure whole.
  file(WRITE "${WORK}/cuda-init.cmake"
       "set(CMAKE_CUDA_ARCHITECTURES \"${_arch}\" CACHE STRING \"\")\n")
  run("configure with CUDA" "${CMAKE_COMMAND}" -C "${WORK}/cuda-init.cmake"
      -S "${SOURCE}" -B "${_tree}"
      ${_common} -DBUILD_TESTING=OFF -DIMCE_RUNTIME_CUDA=ON
      -DIMCE_WITH_CUBLAS=ON -DIMCE_WITH_CUSOLVER=ON -DIMCE_WITH_CUSPARSE=ON
      -DIMCE_WITH_CUFFT=ON "-DCMAKE_CUDA_HOST_COMPILER=${CUDA_HOST}")
  run("build with CUDA" "${CMAKE_COMMAND}" --build "${_tree}")
  run("install with CUDA" "${CMAKE_COMMAND}" --install "${_tree}"
      --prefix "${_cuda_prefix}")
  # The exported foundation layer names the CUDA toolkit targets of the
  # runtime and the providers, each as a whole entry.
  file(READ "${_cuda_prefix}/lib/cmake/IMCE/IMCETargets.cmake" _targets)
  link_entries(_entries "${_targets}")
  foreach(_target IN ITEMS CUDA::cudart CUDA::cublas CUDA::cusolver
                           CUDA::cusparse CUDA::cufft)
    if(NOT _target IN_LIST _entries)
      message(FATAL_ERROR "package_test: the link entries of the exported "
                          "IMCE::foundation lack ${_target}: ${_entries}")
    endif()
  endforeach()
  file(COPY "${_cuda_prefix}/" DESTINATION "${_moved}")
  set(_probe -S "${SOURCE}/tests/package/components" -B "${WORK}/components-cuda"
      -G Ninja "-DCMAKE_MAKE_PROGRAM=${MAKE}" "-DCMAKE_CXX_COMPILER=${CXX}"
      "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}" "-DCMAKE_PREFIX_PATH=${_moved}")
  # find_package reports the five CUDA components present, the others absent,
  # from the relocated copy.
  run("find_package of the CUDA components" "${CMAKE_COMMAND}" ${_probe}
      "-DREQUEST=REQUIRED,COMPONENTS,engine,cuda,cublas,cusolver,cusparse,cufft")
  string(REGEX REPLACE "[ \t\r\n]+" " " _flat "${RUN_OUTPUT}")
  set(_want "IMCE_FOUND=1 foundation=1 kernels=1 solvers=1 engine=1 cuda=1 cublas=1 cusolver=1 cusparse=1 cufft=1 openmp=0 lapack=0 hdf5=0")
  if(NOT _flat MATCHES "${_want}")
    message(FATAL_ERROR "package_test: the CUDA installation reported:\n"
                        "${RUN_OUTPUT}")
  endif()
  file(STRINGS "${WORK}/components-cuda/CMakeCache.txt" _dir REGEX "^IMCE_DIR:")
  if(NOT _dir STREQUAL "IMCE_DIR:PATH=${_moved}/lib/cmake/IMCE")
    message(FATAL_ERROR "package_test: the component request found ${_dir}")
  endif()
  # A provider this build lacks is still refused by name.
  file(REMOVE_RECURSE "${WORK}/components-cuda")
  expect_failure("find_package of hdf5 from the CUDA installation"
    "IMCE was built without the component hdf5\\."
    "${CMAKE_COMMAND}" ${_probe} "-DREQUEST=REQUIRED,COMPONENTS,cuda,hdf5")
  file(STRINGS "${WORK}/components-cuda/CMakeCache.txt" _dir REGEX "^IMCE_DIR:")
  if(NOT _dir STREQUAL "IMCE_DIR:PATH=${_moved}/lib/cmake/IMCE")
    message(FATAL_ERROR "package_test: the refused request found ${_dir}")
  endif()
  run("configure the CUDA consumer" "${CMAKE_COMMAND}"
      -S "${SOURCE}/tests/package/consumer" -B "${WORK}/consumer-cuda" -G Ninja
      "-DCMAKE_MAKE_PROGRAM=${MAKE}" "-DCMAKE_CXX_COMPILER=${CXX}"
      "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}" -DIMCE_CONSUMER_MODE=find_package
      "-DCMAKE_PREFIX_PATH=${_moved}")
  file(STRINGS "${WORK}/consumer-cuda/CMakeCache.txt" _dir REGEX "^IMCE_DIR:")
  if(NOT _dir STREQUAL "IMCE_DIR:PATH=${_moved}/lib/cmake/IMCE")
    message(FATAL_ERROR "package_test: the CUDA consumer found ${_dir}")
  endif()
  run("build the CUDA consumer" "${CMAKE_COMMAND}" --build
      "${WORK}/consumer-cuda" -v)
  # The executable's link command (the one line that writes it) names each
  # CUDA library by its whole file name.
  string(REPLACE "\n" ";" _lines "${RUN_OUTPUT}")
  list(FILTER _lines INCLUDE REGEX " -o imce_package_consumer( |$)")
  list(LENGTH _lines _count)
  if(NOT _count EQUAL 1)
    message(FATAL_ERROR "package_test: ${_count} link commands of the CUDA "
                        "consumer:\n${RUN_OUTPUT}")
  endif()
  string(REGEX REPLACE "^\\[[0-9]+/[0-9]+\\] " "" _link "${_lines}")
  link_names(_names "${_link}")
  foreach(_library IN ITEMS cudart cublas cusolver cusparse cufft)
    if(NOT _library IN_LIST _names)
      message(FATAL_ERROR "package_test: the CUDA consumer's link command does "
                          "not name lib${_library}: ${_link}")
    endif()
  endforeach()
  run("run the CUDA consumer" "${WORK}/consumer-cuda/imce_package_consumer")
  if(NOT RUN_OUTPUT STREQUAL "imce consumer: ok\n")
    message(FATAL_ERROR "package_test: the CUDA consumer wrote ${RUN_OUTPUT}")
  endif()
  message(STATUS "package_test cuda_install: five CUDA components, ${RUN_OUTPUT}")

# A build with the FFTW provider configures with a status line that names
# the reason, and has no install rule of IMCE but one that fails with the
# reason: the tree is not built, the install still refuses and copies
# nothing.
elseif(STEP STREQUAL "fftw")
  set(_tree "${WORK}/tree-fftw")
  set(_fake "${WORK}/fake-fftw")
  file(REMOVE_RECURSE "${_tree}" "${_fake}" "${WORK}/prefix-fftw")
  file(WRITE "${_fake}/include/fftw3.h" "")
  file(WRITE "${_fake}/lib/libfftw3.a" "")
  file(WRITE "${_fake}/lib/libfftw3f.a" "")
  set(_why "a build with IMCE_WITH_FFTW=ON cannot be installed \\(the archive would name the FFTW libraries by absolute path\\)")
  run("configure with IMCE_WITH_FFTW" "${CMAKE_COMMAND}" -S "${SOURCE}"
      -B "${_tree}" ${_common} -DBUILD_TESTING=OFF -DIMCE_WITH_FFTW=ON
      "-DIMCE_FFTW_INCLUDE_DIR=${_fake}/include"
      "-DIMCE_FFTW_LIBRARY=${_fake}/lib/libfftw3.a"
      "-DIMCE_FFTWF_LIBRARY=${_fake}/lib/libfftw3f.a")
  string(REGEX REPLACE "[ \t\r\n]+" " " _flat "${RUN_OUTPUT}")
  if(NOT _flat MATCHES "-- ImcePackage: no install rules: ${_why}")
    message(FATAL_ERROR "package_test: no status line of the FFTW build:\n"
                        "${RUN_OUTPUT}")
  endif()
  expect_failure("install of the FFTW build" "ImcePackage: ${_why}"
    "${CMAKE_COMMAND}" --install "${_tree}" --prefix "${WORK}/prefix-fftw")
  files_below(_fftw "${WORK}/prefix-fftw")
  same_list("files installed by the FFTW build" "" "${_fftw}")
  message(STATUS "package_test fftw: configured, install refused")

# find_package requests: each case is a request and its expected outcome.
elseif(STEP STREQUAL "components")
  set(_found "IMCE_FOUND=1 foundation=1 kernels=1 solvers=1 engine=1")
  set(_none "cuda=0 cublas=0 cusolver=0 cusparse=0 cufft=0 openmp=0 lapack=0 hdf5=0")
  set(_all cuda,cublas,cusolver,cusparse,cufft,openmp,lapack,hdf5)
  # case|arguments of find_package after IMCE (comma-separated)|pass or
  # fail|regex of the output
  set(_cases
    "no components||pass|${_found} ${_none}"
    "all layers|COMPONENTS,foundation,kernels,solvers,engine|pass|${_found} ${_none}"
    "one layer|COMPONENTS,kernels|pass|IMCE_FOUND=1 .*kernels=1"
    "version 0.1|0.1|pass|IMCE_FOUND=1"
    "version 0.1.0 exact|0.1.0,EXACT|pass|IMCE_FOUND=1"
    "optional providers|COMPONENTS,engine,OPTIONAL_COMPONENTS,${_all}|pass|${_found} ${_none}"
    "unknown|COMPONENTS,engine,bogus|pass|IMCE has no component bogus.*IMCE_FOUND=0"
    "unknown required|REQUIRED,COMPONENTS,bogus|fail|IMCE has no component bogus"
    "unknown OFF|REQUIRED,COMPONENTS,OFF|fail|IMCE has no component OFF\\."
    "unknown x-NOTFOUND|REQUIRED,COMPONENTS,x-NOTFOUND|fail|IMCE has no component x-NOTFOUND\\."
    "missing cuda|COMPONENTS,cuda|pass|IMCE was built without the component cuda\\..*IMCE_FOUND=0"
    "missing providers|REQUIRED,COMPONENTS,${_all}|fail|IMCE was built without the component cuda, cublas, cusolver, cusparse, cufft, openmp, lapack, hdf5\\."
    "both|REQUIRED,COMPONENTS,x,openmp|fail|IMCE has no component x\\. IMCE was built without the component openmp\\."
    "version 0.2|0.2,REQUIRED|fail|compatible with requested version \"0\\.2\"\\..*IMCEConfig\\.cmake, version: 0\\.1\\.0"
    "version 1.0|1.0,REQUIRED|fail|compatible with requested version \"1\\.0\"\\..*IMCEConfig\\.cmake, version: 0\\.1\\.0")
  foreach(_provider IN ITEMS cuda cublas cusolver cusparse cufft openmp lapack
                            hdf5)
    list(APPEND _cases "missing ${_provider} required|REQUIRED,COMPONENTS,engine,${_provider}|fail|IMCE was built without the component ${_provider}\\.")
  endforeach()
  set(_n 0)
  foreach(_case IN LISTS _cases)
    string(REPLACE "|" ";" _parts "${_case}")
    list(GET _parts 0 _name)
    list(GET _parts 1 _arguments)
    list(GET _parts 2 _outcome)
    list(GET _parts 3 _regex)
    math(EXPR _n "${_n} + 1")
    set(_tree "${WORK}/components-${_n}")
    file(REMOVE_RECURSE "${_tree}")
    set(_command "${CMAKE_COMMAND}" -S "${SOURCE}/tests/package/components"
        -B "${_tree}" -G Ninja "-DCMAKE_MAKE_PROGRAM=${MAKE}"
        "-DCMAKE_CXX_COMPILER=${CXX}" "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}"
        "-DCMAKE_PREFIX_PATH=${_prefix}" "-DREQUEST=${_arguments}")
    if(_outcome STREQUAL "pass")
      run("request '${_name}'" ${_command})
      string(REGEX REPLACE "[ \t\r\n]+" " " _flat "${RUN_OUTPUT}")
      if(NOT _flat MATCHES "${_regex}")
        message(FATAL_ERROR "package_test: request '${_name}' gave no "
                            "'${_regex}':\n${RUN_OUTPUT}")
      endif()
    else()
      expect_failure("request '${_name}'" "${_regex}" ${_command})
    endif()
  endforeach()
  message(STATUS "package_test components: ${_n} requests as expected")

# Every header of the baseline is installed (a header added since is
# listed, not refused), and every installed header compiles alone.
elseif(STEP STREQUAL "headers")
  files_below(_all "${_prefix}/include")
  set(_headers "${_all}")
  list(FILTER _headers INCLUDE REGEX "\\.h$")
  file(STRINGS "${BASELINE}/headers.txt" _baseline)
  list(FILTER _baseline EXCLUDE REGEX "^#")
  list(APPEND _baseline ${EXTRA})
  not_removed("headers" "${_baseline}" "${_headers}")
  set(_project "${WORK}/headers")
  file(REMOVE_RECURSE "${_project}")
  set(_sources "")
  set(_n 0)
  foreach(_header IN LISTS _headers)
    math(EXPR _n "${_n} + 1")
    file(WRITE "${_project}/src/h${_n}.cc"
         "// ${_header}\n#include \"${_header}\"\n")
    list(APPEND _sources "src/h${_n}.cc")
  endforeach()
  list(JOIN _sources " " _sources)
  file(WRITE "${_project}/CMakeLists.txt"
"cmake_minimum_required(VERSION 3.25)
project(imce_headers LANGUAGES CXX)
find_package(IMCE REQUIRED)
add_library(imce_headers OBJECT ${_sources})
target_compile_features(imce_headers PRIVATE cxx_std_20)
set_target_properties(imce_headers PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(imce_headers PRIVATE -Wall -Wextra -Werror)
target_link_libraries(imce_headers PRIVATE IMCE::engine)
")
  run("configure the header project" "${CMAKE_COMMAND}" -S "${_project}"
      -B "${_project}/build" -G Ninja "-DCMAKE_MAKE_PROGRAM=${MAKE}"
      "-DCMAKE_CXX_COMPILER=${CXX}" "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}"
      "-DCMAKE_PREFIX_PATH=${_prefix}")
  run("compile every header alone" "${CMAKE_COMMAND}" --build
      "${_project}/build")
  message(STATUS "package_test headers: ${_n} headers, each compiled alone")

# The global symbols the archives define, against the baseline.
elseif(STEP STREQUAL "symbols")
  set(_symbols "")
  foreach(_layer IN LISTS LAYERS)
    run("nm of libimce_${_layer}.a" "${NM}" --defined-only --extern-only
        --format=posix "${_prefix}/lib/libimce_${_layer}.a")
    string(REPLACE "\n" ";" _lines "${RUN_OUTPUT}")
    foreach(_line IN LISTS _lines)
      # posix format: name type value size; strong definitions only.
      if(_line MATCHES "^([^ ]+) ([TDBR]) ")
        list(APPEND _symbols "${CMAKE_MATCH_1}")
      endif()
    endforeach()
  endforeach()
  list(REMOVE_DUPLICATES _symbols)
  list(SORT _symbols)
  file(STRINGS "${BASELINE}/symbols.txt" _baseline)
  list(FILTER _baseline EXCLUDE REGEX "^#")
  list(APPEND _baseline ${EXTRA})
  string(REPLACE ";" "\n" _list "${_symbols}")
  file(WRITE "${WORK}/symbols.txt" "${_list}\n")
  not_removed("symbols" "${_baseline}" "${_symbols}")
  list(LENGTH _symbols _n)
  message(STATUS "package_test symbols: ${_n} symbols, none of the baseline "
                 "missing")

# The presets of cmake/package/presets.json. First the file itself against
# the table below, stated independently of the file: for each preset its
# configure inheritance and every cache variable, the build preset naming the
# configure preset, and the test preset with its inheritance and every
# environment variable, and the root CMakePresets.json including it. Then
# as a user reaches them: through the root CMakePresets.json, in a view of
# the repository (a directory of links to its top-level entries, without a
# CMakeUserPresets.json) so nothing is written into the repository; the
# presets are listed per kind and each is configured
# except imce-cuda (written, not run here: the toolkit record configures
# and builds it), and every cache variable of the preset is checked.
elseif(STEP STREQUAL "presets")
  # name|inherited configure presets|cache variables|test environment, the
  # lists separated by "!"
  set(_san "-fno-omit-frame-pointer -g")
  set(_supp "suppressions=\${sourceDir}/cmake/package/lsan.supp:print_suppressions=1")
  set(_table
    "imce-asan|base!clang!release|CMAKE_CXX_FLAGS=-fsanitize=address ${_san}!CMAKE_EXE_LINKER_FLAGS=-fsanitize=address!CMAKE_SHARED_LINKER_FLAGS=-fsanitize=address|ASAN_OPTIONS=detect_leaks=1:abort_on_error=1!LSAN_OPTIONS=${_supp}"
    "imce-ubsan|base!clang!release|CMAKE_CXX_FLAGS=-fsanitize=undefined -fno-sanitize-recover ${_san}!CMAKE_EXE_LINKER_FLAGS=-fsanitize=undefined!CMAKE_SHARED_LINKER_FLAGS=-fsanitize=undefined|UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1"
    "imce-tsan|base!clang!release|CMAKE_CXX_FLAGS=-fsanitize=thread ${_san}!CMAKE_EXE_LINKER_FLAGS=-fsanitize=thread!CMAKE_SHARED_LINKER_FLAGS=-fsanitize=thread|TSAN_OPTIONS=halt_on_error=1"
    "imce-lsan|base!clang!release|CMAKE_CXX_FLAGS=-fsanitize=leak ${_san}!CMAKE_EXE_LINKER_FLAGS=-fsanitize=leak!CMAKE_SHARED_LINKER_FLAGS=-fsanitize=leak|LSAN_OPTIONS=exitcode=23:${_supp}"
    "imce-coverage|base!gcc!debug|CMAKE_CXX_FLAGS=-fprofile-arcs -ftest-coverage!CMAKE_EXE_LINKER_FLAGS=-fprofile-arcs!CMAKE_SHARED_LINKER_FLAGS=-fprofile-arcs|"
    "imce-openmp|base!gcc!release|IMCE_WITH_OPENMP=ON|"
    "imce-cuda|base!gcc!release!cuda|IMCE_WITH_CUBLAS=ON!IMCE_WITH_CUSOLVER=ON!IMCE_WITH_CUSPARSE=ON!IMCE_WITH_CUFFT=ON|")
  # same_object(<what> <json object> <expected name=value items>): the
  # object has exactly these members, each a string equal to its value
  # (compared as strings, so a value holding ";" cannot pose as two).
  function(same_object what object)
    string(JSON _count LENGTH "${object}")
    list(LENGTH ARGN _expected)
    if(NOT _count EQUAL _expected)
      message(FATAL_ERROR "package_test: ${what} has ${_count} members, "
                          "expected ${_expected}: ${object}")
    endif()
    foreach(_pair IN LISTS ARGN)
      string(FIND "${_pair}" "=" _eq)
      string(SUBSTRING "${_pair}" 0 ${_eq} _key)
      math(EXPR _eq "${_eq} + 1")
      string(SUBSTRING "${_pair}" ${_eq} -1 _value)
      string(JSON _type ERROR_VARIABLE _error TYPE "${object}" "${_key}")
      string(JSON _got ERROR_VARIABLE _error GET "${object}" "${_key}")
      if(_error OR NOT _type STREQUAL "STRING" OR NOT _got STREQUAL _value)
        message(FATAL_ERROR "package_test: ${what}: ${_key} is not the "
                            "string '${_value}': ${object}")
      endif()
    endforeach()
  endfunction()
  # same_array(<what> <json array> <expected items>): exactly these strings.
  function(same_array what json)
    string(JSON _count LENGTH "${json}")
    list(LENGTH ARGN _expected)
    if(NOT _count EQUAL _expected)
      message(FATAL_ERROR "package_test: ${what} has ${_count} items, "
                          "expected ${_expected}: ${json}")
    endif()
    set(_i 0)
    foreach(_item IN LISTS ARGN)
      string(JSON _type TYPE "${json}" ${_i})
      string(JSON _got GET "${json}" ${_i})
      if(NOT _type STREQUAL "STRING" OR NOT _got STREQUAL _item)
        message(FATAL_ERROR "package_test: ${what} item ${_i} is not "
                            "'${_item}': ${json}")
      endif()
      math(EXPR _i "${_i} + 1")
    endforeach()
  endfunction()
  file(READ "${SOURCE}/cmake/package/presets.json" _json)
  string(JSON _version GET "${_json}" version)
  if(NOT _version EQUAL 6)
    message(FATAL_ERROR "package_test: presets.json version ${_version}")
  endif()
  string(JSON _include GET "${_json}" include)
  same_array("include" "${_include}" "../presets/base.json")
  # The root CMakePresets.json includes the file, so the presets reach a
  # user without a CMakeUserPresets.json.
  file(READ "${SOURCE}/CMakePresets.json" _root_json)
  string(JSON _root_include GET "${_root_json}" include)
  same_array("root include" "${_root_include}" "cmake/presets/base.json"
             "cmake/package/presets.json")
  set(_names "")
  foreach(_kind IN ITEMS configurePresets buildPresets testPresets)
    string(JSON _n LENGTH "${_json}" ${_kind})
    if(NOT _n EQUAL 7)
      message(FATAL_ERROR "package_test: ${_kind} has ${_n} presets, not 7")
    endif()
  endforeach()
  set(_i 0)
  foreach(_row IN LISTS _table)
    string(REPLACE "|" ";" _parts "${_row}")
    list(GET _parts 0 _name)
    list(GET _parts 1 _inherits)
    list(GET _parts 2 _cache)
    list(LENGTH _parts _np)
    set(_environment "")
    if(_np GREATER 3)
      list(GET _parts 3 _environment)
    endif()
    string(REPLACE "!" ";" _cache "${_cache}")
    string(REPLACE "!" ";" _inherits "${_inherits}")
    string(REPLACE "!" ";" _environment "${_environment}")
    list(SORT _cache)
    list(SORT _environment)
    list(APPEND _names "${_name}")
    # configure preset _i: name, inherits and cache variables exactly
    string(JSON _c GET "${_json}" configurePresets ${_i})
    string(JSON _got GET "${_c}" name)
    if(NOT _got STREQUAL _name)
      message(FATAL_ERROR "package_test: configure preset ${_i} is ${_got}, "
                          "expected ${_name}")
    endif()
    string(JSON _inh GET "${_c}" inherits)
    same_array("${_name} inherits" "${_inh}" ${_inherits})
    string(JSON _cv GET "${_c}" cacheVariables)
    same_object("${_name} cacheVariables" "${_cv}" ${_cache})
    # build preset _i: its name and configure preset, nothing else
    string(JSON _b GET "${_json}" buildPresets ${_i})
    same_object("build preset ${_i}" "${_b}" "name=${_name}"
                "configurePreset=${_name}")
    # test preset _i: name, configure preset, inherits and environment
    string(JSON _t GET "${_json}" testPresets ${_i})
    string(JSON _members LENGTH "${_t}")
    set(_expected_members 3)
    if(_environment)
      set(_expected_members 4)
    endif()
    if(NOT _members EQUAL _expected_members)
      message(FATAL_ERROR "package_test: test preset ${_i} has ${_members} "
                          "members: ${_t}")
    endif()
    string(JSON _tn GET "${_t}" name)
    string(JSON _tc GET "${_t}" configurePreset)
    if(NOT _tn STREQUAL _name OR NOT _tc STREQUAL _name)
      message(FATAL_ERROR "package_test: test preset ${_i} is ${_tn} for "
                          "${_tc}, expected ${_name}")
    endif()
    string(JSON _ti GET "${_t}" inherits)
    same_array("test preset ${_name} inherits" "${_ti}" per-configuration)
    if(_environment)
      string(JSON _te GET "${_t}" environment)
      same_object("test preset ${_name} environment" "${_te}" ${_environment})
    endif()
    set(_cache_${_i} "${_cache}")
    math(EXPR _i "${_i} + 1")
  endforeach()

  set(_view "${WORK}/view")
  file(REMOVE_RECURSE "${_view}")
  file(MAKE_DIRECTORY "${_view}")
  file(GLOB _entries LIST_DIRECTORIES true RELATIVE "${SOURCE}" "${SOURCE}/*"
       "${SOURCE}/.*")
  foreach(_entry IN LISTS _entries)
    if(_entry MATCHES "^(\\.|\\.\\.|\\.git|build|CMakeUserPresets\\.json|\\.imce.*|\\.ai)$")
      continue()
    endif()
    file(CREATE_LINK "${SOURCE}/${_entry}" "${_view}/${_entry}" SYMBOLIC)
  endforeach()
  foreach(_kind IN ITEMS configure build test)
    execute_process(COMMAND "${CMAKE_COMMAND}" --list-presets=${_kind}
                    WORKING_DIRECTORY "${_view}" RESULT_VARIABLE _rc
                    OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "package_test: --list-presets=${_kind} failed:\n"
                          "${_out}")
    endif()
    foreach(_name IN LISTS _names)
      string(FIND "${_out}" "\"${_name}\"" _at)
      if(_at EQUAL -1)
        message(FATAL_ERROR "package_test: ${_kind} preset ${_name} not "
                            "listed:\n${_out}")
      endif()
    endforeach()
  endforeach()
  set(_i 0)
  foreach(_name IN LISTS _names)
    if(_name STREQUAL "imce-cuda")
      math(EXPR _i "${_i} + 1")
      continue()
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" --preset "${_name}"
                            -DBUILD_TESTING=OFF
                    WORKING_DIRECTORY "${_view}" RESULT_VARIABLE _rc
                    OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
    if(NOT _rc EQUAL 0)
      message(FATAL_ERROR "package_test: preset ${_name} did not configure:"
                          "\n${_out}")
    endif()
    file(STRINGS "${_view}/build/${_name}/CMakeCache.txt" _lines)
    foreach(_pair IN LISTS _cache_${_i})
      string(FIND "${_pair}" "=" _eq)
      string(SUBSTRING "${_pair}" 0 ${_eq} _key)
      math(EXPR _eq "${_eq} + 1")
      string(SUBSTRING "${_pair}" ${_eq} -1 _value)
      set(_hit FALSE)
      foreach(_line IN LISTS _lines)
        if(_line MATCHES "^${_key}:[A-Z]+=(.*)$" AND CMAKE_MATCH_1 STREQUAL _value)
          set(_hit TRUE)
        endif()
      endforeach()
      if(NOT _hit)
        message(FATAL_ERROR "package_test: preset ${_name} left no ${_pair}")
      endif()
    endforeach()
    math(EXPR _i "${_i} + 1")
  endforeach()
  message(STATUS "package_test presets: 7 of each kind as stated, listed, "
                 "6 configured")

# The leak suppressions of the sanitizer test presets (lsan.supp): the file
# is exactly the bytes written here; and, run
# in the test environment of the presets imce-lsan and imce-asan (the
# presets.json values, ${sourceDir} replaced by the repository), a fixture
# built with the sanitizer that leaks a block allocated in main is still
# reported (exit code 23 of imce-lsan, the abort of imce-asan), while a
# block leaked under a frame the entry names is suppressed and listed under
# "Suppressions used".
elseif(STEP STREQUAL "suppressions")
  # lsan.supp must be exactly these bytes (compared as hexadecimal, so any
  # added line, comment or whitespace fails; nothing is parsed).
  set(_expected [==[
# SPDX-License-Identifier: Apache-2.0
# LeakSanitizer suppressions of the sanitizer test presets imce-asan and
# imce-lsan (cmake/package/presets.json, CTX-F-PACKAGE A2), added for the
# locale tests of foundation.io, foundation.io.config and
# foundation.metering.profile (glibc's newlocale() keeps the name list of a
# loaded locale for the life of the process). LeakSanitizer suppresses every
# leak whose allocation stack has a frame matching the substring (function,
# module or source file name), whatever allocated it. imce.package.suppressions
# fails unless this file is exactly these bytes (a copy is written in
# tests/package/package_test.cmake).
leak:newlocale
]==])
  string(HEX "${_expected}" _want)
  file(READ "${SOURCE}/cmake/package/lsan.supp" _got HEX)
  if(NOT _got STREQUAL _want)
    message(FATAL_ERROR "package_test: cmake/package/lsan.supp differs from "
                        "the content written in this test")
  endif()
  file(READ "${SOURCE}/cmake/package/presets.json" _json)
  string(JSON _n LENGTH "${_json}" testPresets)
  math(EXPR _last "${_n} - 1")
  foreach(_i RANGE ${_last})
    string(JSON _name GET "${_json}" testPresets ${_i} name)
    if(_name STREQUAL "imce-lsan" OR _name STREQUAL "imce-asan")
      string(JSON _env GET "${_json}" testPresets ${_i} environment)
      string(JSON _count LENGTH "${_env}")
      math(EXPR _elast "${_count} - 1")
      set(_vars_${_name} "")
      foreach(_j RANGE ${_elast})
        string(JSON _key MEMBER "${_env}" ${_j})
        string(JSON _value GET "${_env}" "${_key}")
        string(REPLACE "\${sourceDir}" "${SOURCE}" _value "${_value}")
        list(APPEND _vars_${_name} "${_key}=${_value}")
      endforeach()
    endif()
  endforeach()
  file(MAKE_DIRECTORY "${WORK}/suppressions")
  file(WRITE "${WORK}/suppressions/leak.cc"
    "#include <cstdlib>\n"
    "void* volatile kept = nullptr;\n"
    "int main() {\n"
    "  kept = std::malloc(64);\n"
    "  kept = nullptr;\n"
    "  return 0;\n"
    "}\n")
  file(WRITE "${WORK}/suppressions/suppressed.cc"
    "#include <cstdlib>\n"
    "void* volatile kept = nullptr;\n"
    "namespace fixture {\n"
    "[[gnu::noinline]] void newlocale() { kept = std::malloc(64); }\n"
    "}  // namespace fixture\n"
    "int main() {\n"
    "  fixture::newlocale();\n"
    "  kept = nullptr;\n"
    "  return 0;\n"
    "}\n")
  foreach(_case IN ITEMS "imce-lsan|leak" "imce-asan|address")
    string(REPLACE "|" ";" _parts "${_case}")
    list(GET _parts 0 _preset)
    list(GET _parts 1 _sanitizer)
    if(NOT _vars_${_preset})
      message(FATAL_ERROR "package_test: no test environment of ${_preset}")
    endif()
    foreach(_fixture IN ITEMS leak suppressed)
      set(_exe "${WORK}/suppressions/${_fixture}-${_sanitizer}")
      run("${_fixture}.cc with -fsanitize=${_sanitizer}" "${CXX}" -std=c++20
          -g -O0 -fno-omit-frame-pointer "-fsanitize=${_sanitizer}"
          "${WORK}/suppressions/${_fixture}.cc" -o "${_exe}")
    endforeach()
    set(_run "${CMAKE_COMMAND}" -E env ${_vars_${_preset}})
    execute_process(COMMAND ${_run} "${WORK}/suppressions/leak-${_sanitizer}"
                    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out
                    ERROR_VARIABLE _out)
    if(_rc EQUAL 0 OR NOT _out MATCHES "detected memory leaks")
      message(FATAL_ERROR "package_test: ${_preset}: the leak in main was "
                          "not reported (${_rc}):\n${_out}")
    endif()
    if(_preset STREQUAL "imce-lsan" AND NOT _rc EQUAL 23)
      message(FATAL_ERROR "package_test: imce-lsan: the leak exited with "
                          "${_rc}, not 23:\n${_out}")
    endif()
    execute_process(COMMAND ${_run}
                            "${WORK}/suppressions/suppressed-${_sanitizer}"
                    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out
                    ERROR_VARIABLE _out)
    if(NOT _rc EQUAL 0 OR NOT _out MATCHES "Suppressions used:"
       OR NOT _out MATCHES "newlocale")
      message(FATAL_ERROR "package_test: ${_preset}: the leak under "
                          "newlocale was not suppressed and listed (${_rc}):"
                          "\n${_out}")
    endif()
  endforeach()
  message(STATUS "package_test suppressions: only leak:newlocale; a leak in "
                 "main reported and one under newlocale suppressed in "
                 "imce-lsan and imce-asan")

else()
  message(FATAL_ERROR "package_test: unknown STEP ${STEP}")
endif()
