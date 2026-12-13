// SPDX-License-Identifier: Apache-2.0
// What the linalg tests expect of the device in this build, vectors placed
// in any space (contiguous or strided) through explicit copies, and the
// relative error the tests accept. A CUDA build of the tests
// (IMCE_RUNTIME_CUDA, compiled by nvcc) requires the device; a CPU-only build
// must report it unavailable.
#ifndef IMCE_FOUNDATION_LINALG_TESTS_LINALG_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_LINALG_TESTS_LINALG_TEST_SUPPORT_H_

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce::internal_linalg_test {

#ifdef IMCE_LINALG_REQUIRE_DEVICE
inline constexpr bool kDeviceBuild = true;
#else
inline constexpr bool kDeviceBuild = false;
#endif

// The relative error accepted against the NumPy references (CTX-F-LINALG
// A1) and between the spaces (A2).
inline constexpr double kTolerance = 1e-14;

// Whether work in `space` must succeed in this build.
constexpr bool Runs(MemorySpace space) {
  return space == MemorySpace::kHost || kDeviceBuild;
}

// A test-name suffix for a space parameter.
inline std::string SpaceSuffix(MemorySpace space) {
  return std::string(MemorySpaceName(space));
}

// Every memory space of foundation.runtime.
inline std::vector<MemorySpace> AllSpaces() {
  std::vector<MemorySpace> spaces;
  spaces.reserve(kMemorySpaceCount);
  for (int i = 0; i < kMemorySpaceCount; ++i) {
    spaces.push_back(static_cast<MemorySpace>(i));
  }
  return spaces;
}

// A vector in a space: an array of `stride` n elements (at least one
// element apart) and the view of every `stride`-th one, starting at 0. The
// elements between are set to -7, which no case uses, so that a write
// through a wrong stride shows.
struct Placed {
  Array<double, 1> array;
  VectorView view;
};

inline Placed PlaceVector(MemorySpace space, const std::vector<double>& values,
                          extent_t stride = 1) {
  const auto n = static_cast<extent_t>(values.size());
  const extent_t span = n == 0 ? 0 : (stride * (n - 1)) + 1;
  Result<Array<double, 1>> host =
      CreateArray<double>(MemorySpace::kHost, *MakeExtents(span));
  EXPECT_TRUE(host.ok());
  const View<double> elements = host->view().elements();
  for (index_t k = 0; k < span; ++k) {
    elements[k] =
        k % stride == 0 ? values[static_cast<std::size_t>(k / stride)] : -7.0;
  }
  Result<Array<double, 1>> placed =
      CreateArray<double>(space, *MakeExtents(span));
  EXPECT_TRUE(placed.ok());
  EXPECT_TRUE(Copy(*host, *placed).ok());
  Result<Layout<1>> layout =
      MakeLayout(*MakeExtents(n), LayoutStride<1>{{stride}});
  EXPECT_TRUE(layout.ok());
  Result<VectorView> view = MakeArrayView(placed->view().elements(), *layout);
  EXPECT_TRUE(view.ok());
  return Placed{std::move(placed).value(), *view};
}

// The whole array behind `placed`, read through an explicit copy to the
// host after the work in its space has completed.
inline std::vector<double> Stored(const Placed& placed) {
  EXPECT_TRUE(Fence(placed.array.space()).ok());
  Result<Array<double, 1>> host =
      CreateArray<double>(MemorySpace::kHost, placed.array.extents());
  EXPECT_TRUE(host.ok());
  EXPECT_TRUE(Copy(placed.array, *host).ok());
  const View<double> elements = host->view().elements();
  return {elements.data(), elements.data() + elements.size()};
}

// The elements of the vector of `placed`; expects the elements between
// them to be unchanged (-7).
inline std::vector<double> Read(const Placed& placed) {
  const std::vector<double> stored = Stored(placed);
  const extent_t stride =
      placed.view.size() < 2 ? 1 : placed.view.layout().stride(0);
  std::vector<double> values;
  for (std::size_t k = 0; k < stored.size(); ++k) {
    if (k % static_cast<std::size_t>(stride) == 0) {
      values.push_back(stored[k]);
    } else {
      EXPECT_EQ(stored[k], -7.0) << "a gap element at " << k;
    }
  }
  return values;
}

// |got - reference| / |reference| (0 when equal; infinity when either is
// not finite and they differ, or either is NaN: the fixtures are finite).
inline double RelativeError(double got, double reference) {
  if (got == reference) {
    return 0.0;
  }
  if (!std::isfinite(got) || !std::isfinite(reference)) {
    return std::numeric_limits<double>::infinity();
  }
  return std::abs(got - reference) / std::abs(reference);
}

// max_i |got_i - reference_i| / max_i |reference_i| (0 when equal; infinity
// when the sizes differ or a pair of elements differs with either not
// finite, NaN included: the fixtures are finite).
inline double RelativeError(const std::vector<double>& got,
                            const std::vector<double>& reference) {
  constexpr double kInfinity = std::numeric_limits<double>::infinity();
  if (got.size() != reference.size()) {
    return kInfinity;
  }
  double difference = 0.0;
  double scale = 0.0;
  for (std::size_t i = 0; i < got.size(); ++i) {
    if (got[i] != reference[i] &&
        (!std::isfinite(got[i]) || !std::isfinite(reference[i]))) {
      return kInfinity;
    }
    difference = std::max(difference, std::abs(got[i] - reference[i]));
    scale = std::max(scale, std::abs(reference[i]));
  }
  return difference == 0.0 ? 0.0 : difference / scale;
}

}  // namespace imce::internal_linalg_test

#endif  // IMCE_FOUNDATION_LINALG_TESTS_LINALG_TEST_SUPPORT_H_
