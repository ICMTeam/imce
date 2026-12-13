// SPDX-License-Identifier: Apache-2.0
// What the array tests expect of the device in this build, and helpers that
// place values in an array of any space and read them back through explicit
// copies. A CUDA build of the tests (IMCE_RUNTIME_CUDA, compiled by nvcc)
// requires the device; a CPU-only build must report it unavailable.
#ifndef IMCE_FOUNDATION_ARRAY_TESTS_ARRAY_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_ARRAY_TESTS_ARRAY_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce::internal_array_test {

#ifdef IMCE_ARRAY_REQUIRE_DEVICE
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

// Every memory space of foundation.runtime: the enumerators 0 to
// kMemorySpaceCount - 1, which imce.foundation.array.interface ties to the
// memory_spaces of array.json and runtime.json.
inline std::vector<MemorySpace> AllSpaces() {
  std::vector<MemorySpace> spaces;
  spaces.reserve(kMemorySpaceCount);
  for (int i = 0; i < kMemorySpaceCount; ++i) {
    spaces.push_back(static_cast<MemorySpace>(i));
  }
  return spaces;
}

// Extents that must be valid.
template <class... Values>
auto Shape(Values... values) {
  auto extents = MakeExtents(values...);
  EXPECT_TRUE(extents.ok());
  return *extents;
}

// An array of `extents` in `space`, in the layout `Kind`, whose buffer holds
// `storage` (in storage order), copied there from a host array.
template <class Kind, rank_t Rank>
Array<double, Rank> Placed(MemorySpace space, const Extents<Rank>& extents,
                           const std::vector<double>& storage) {
  Result<Array<double, Rank>> host =
      imce::CreateArray<double>(MemorySpace::kHost, extents, Kind{});
  EXPECT_TRUE(host.ok());
  const View<double> elements = host->view().elements();
  EXPECT_EQ(static_cast<std::size_t>(elements.size()), storage.size());
  for (index_t k = 0; k < elements.size(); ++k) {
    elements[k] = storage[static_cast<std::size_t>(k)];
  }
  Result<Array<double, Rank>> placed =
      imce::CreateArray<double>(space, extents, Kind{});
  EXPECT_TRUE(placed.ok());
  EXPECT_TRUE(Copy(*host, *placed).ok());
  return std::move(placed).value();
}

// The buffer of `array`, in storage order, after the work in its space has
// completed, read through an explicit copy to a host array.
template <rank_t Rank>
std::vector<double> Storage(const Array<double, Rank>& array) {
  EXPECT_TRUE(Fence(array.space()).ok());
  Result<Array<double, Rank>> host =
      array.layout().kind() == LayoutKind::kRight
          ? imce::CreateArray<double>(MemorySpace::kHost, array.extents(),
                                      LayoutRight{})
          : imce::CreateArray<double>(MemorySpace::kHost, array.extents());
  EXPECT_TRUE(host.ok());
  EXPECT_TRUE(Copy(array, *host).ok());
  const View<double> elements = host->view().elements();
  std::vector<double> values;
  values.reserve(static_cast<std::size_t>(elements.size()));
  for (index_t k = 0; k < elements.size(); ++k) {
    values.push_back(elements[k]);
  }
  return values;
}

}  // namespace imce::internal_array_test

#endif  // IMCE_FOUNDATION_ARRAY_TESTS_ARRAY_TEST_SUPPORT_H_
