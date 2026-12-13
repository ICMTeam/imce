// SPDX-License-Identifier: Apache-2.0
// What the runtime tests expect of the device in this build: a CUDA build
// of the tests (IMCE_RUNTIME_CUDA, compiled by nvcc) requires the device; a
// CPU-only build must report it unavailable.
#ifndef IMCE_FOUNDATION_RUNTIME_TESTS_TEST_SPACES_H_
#define IMCE_FOUNDATION_RUNTIME_TESTS_TEST_SPACES_H_

#include <string>

#include "imce/foundation/runtime/memory_space.h"

namespace imce::internal_runtime_test {

#ifdef IMCE_RUNTIME_REQUIRE_DEVICE
inline constexpr bool kDeviceBuild = true;
#else
inline constexpr bool kDeviceBuild = false;
#endif

// Whether work in `space` must succeed in this build.
constexpr bool Runs(MemorySpace space) {
  return space == MemorySpace::kHost || kDeviceBuild;
}

// A test-name suffix for a space parameter.
inline std::string SpaceSuffix(MemorySpace space) {
  return std::string(MemorySpaceName(space));
}

}  // namespace imce::internal_runtime_test

#endif  // IMCE_FOUNDATION_RUNTIME_TESTS_TEST_SPACES_H_
