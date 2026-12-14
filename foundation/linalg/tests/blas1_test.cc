// SPDX-License-Identifier: Apache-2.0
// Tests of BLAS level 1 (CTX-F-LINALG A1 and A2). The parameterised tests
// run in every memory space of foundation.runtime, on contiguous vectors and
// on vectors of stride 3, and compare with the exact references of
// exact_reference.h to 1e-14 relative; HostAndDevice compares the two spaces
// with each other. In a CPU-only build the device cases check that device
// work is refused as unavailable; the refusals that precede device work are
// checked for every space on host memory labelled with the space.
#include "imce/foundation/linalg/blas1.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include "exact_reference.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "linalg_test_support.h"

namespace {

using imce::ErrorCode;
using imce::index_t;
using imce::MemorySpace;
using imce::Result;
using imce::VectorView;
using imce::View;
using imce::internal_linalg_test::AllSpaces;
using imce::internal_linalg_test::kDeviceBuild;
using imce::internal_linalg_test::kTolerance;
using imce::internal_linalg_test::PlaceVector;
using imce::internal_linalg_test::Read;
using imce::internal_linalg_test::RelativeError;
using imce::internal_linalg_test::Runs;
using imce::internal_linalg_test::SpaceSuffix;
using imce::internal_linalg_test::VectorCase;
using imce::internal_linalg_test::VectorCases;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInfinity = std::numeric_limits<double>::infinity();

// A host-memory vector of `n` elements labelled `space`, for the refusals
// that precede any work.
VectorView Labelled(std::vector<double>& memory, MemorySpace space,
                    index_t offset, index_t n) {
  return *imce::MakeArrayView(View<double>(memory.data() + offset, n, space),
                              *imce::MakeLayout(*imce::MakeExtents(n)));
}

// n distinct values: start + 1, start + 2, ..., so that a write shows.
std::vector<double> Distinct(int n, double start = 0.0) {
  std::vector<double> values;
  values.reserve(static_cast<std::size_t>(n));
  for (int i = 1; i <= n; ++i) {
    values.push_back(start + i);
  }
  return values;
}

// Every result of BLAS level 1 for one case in one space.
struct Results {
  double dot = 0.0;
  double asum = 0.0;
  double nrm2 = 0.0;
  index_t iamax = 0;
  std::vector<double> axpy;
  std::vector<double> scal;
  std::vector<double> copy;
  std::vector<double> swapped_x;
  std::vector<double> swapped_y;
};

Results Compute(MemorySpace space, const VectorCase& c, imce::extent_t stride) {
  Results r;
  const auto x = PlaceVector(space, c.x, stride);
  const auto y = PlaceVector(space, c.y, stride);
  const Result<double> dot = imce::Dot(x.view, y.view);
  const Result<double> asum = imce::Asum(x.view);
  const Result<double> nrm2 = imce::Nrm2(x.view);
  const Result<index_t> iamax = imce::Iamax(x.view);
  EXPECT_TRUE(dot.ok() && asum.ok() && nrm2.ok() && iamax.ok());
  r.dot = dot.ok() ? *dot : kNaN;
  r.asum = asum.ok() ? *asum : kNaN;
  r.nrm2 = nrm2.ok() ? *nrm2 : kNaN;
  r.iamax = iamax.ok() ? *iamax : -2;

  const auto axpy = PlaceVector(space, c.y, stride);
  EXPECT_TRUE(imce::Axpy(c.alpha, x.view, axpy.view).ok());
  r.axpy = Read(axpy);
  const auto scal = PlaceVector(space, c.x, stride);
  EXPECT_TRUE(imce::Scal(c.alpha, scal.view).ok());
  r.scal = Read(scal);
  const auto copy = PlaceVector(space, std::vector<double>(c.x.size()), stride);
  EXPECT_TRUE(imce::Copy(x.view, copy.view).ok());
  r.copy = Read(copy);
  const auto first = PlaceVector(space, c.x, stride);
  const auto second = PlaceVector(space, c.y, stride);
  EXPECT_TRUE(imce::Swap(first.view, second.view).ok());
  r.swapped_x = Read(first);
  r.swapped_y = Read(second);
  // The operands only read are unchanged.
  EXPECT_EQ(Read(x), c.x);
  EXPECT_EQ(Read(y), c.y);
  return r;
}

class InSpace : public testing::TestWithParam<MemorySpace> {};

TEST_P(InSpace, DeviceWorkIsRefusedWithoutTheDevice) {
  const MemorySpace space = GetParam();
  if (Runs(space)) {
    return;
  }
  std::vector<double> memory = Distinct(8);
  const std::vector<double> before = memory;
  const VectorView x = Labelled(memory, space, 0, 4);
  const VectorView y = Labelled(memory, space, 4, 4);
  EXPECT_EQ(imce::Axpy(2.0, x, y).code(), ErrorCode::kUnavailable);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(imce::Scal(2.0, x).code(), ErrorCode::kUnavailable);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(imce::Copy(x, y).code(), ErrorCode::kUnavailable);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(imce::Swap(x, y).code(), ErrorCode::kUnavailable);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(imce::Dot(x, y).status().code(), ErrorCode::kUnavailable);
  EXPECT_EQ(imce::Asum(x).status().code(), ErrorCode::kUnavailable);
  EXPECT_EQ(imce::Nrm2(x).status().code(), ErrorCode::kUnavailable);
  EXPECT_EQ(imce::Iamax(x).status().code(), ErrorCode::kUnavailable);
  EXPECT_EQ(memory, before);
}

TEST_P(InSpace, ResultsMatchExactReferences) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  for (const VectorCase& c : VectorCases()) {
    for (const imce::extent_t stride : {1, 3}) {
      SCOPED_TRACE(testing::Message() << c.name << " stride " << stride);
      const Results r = Compute(space, c, stride);
      EXPECT_LE(RelativeError(r.dot, c.dot), kTolerance) << r.dot;
      EXPECT_LE(RelativeError(r.asum, c.asum), kTolerance) << r.asum;
      EXPECT_LE(RelativeError(r.nrm2, c.nrm2), kTolerance) << r.nrm2;
      EXPECT_EQ(r.iamax, c.iamax);
      EXPECT_LE(RelativeError(r.axpy, c.axpy), kTolerance);
      EXPECT_LE(RelativeError(r.scal, c.scal), kTolerance);
      EXPECT_EQ(r.copy, c.x);
      EXPECT_EQ(r.swapped_x, c.y);
      EXPECT_EQ(r.swapped_y, c.x);
    }
  }
}

TEST_P(InSpace, Nrm2PropagatesNaNAndInfinity) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const auto norm = [&](const std::vector<double>& values) {
    const auto x = PlaceVector(space, values);
    const Result<double> result = imce::Nrm2(x.view);
    EXPECT_TRUE(result.ok());
    return result.ok() ? *result : -1.0;
  };
  EXPECT_TRUE(std::isnan(norm({1.0, kNaN, 2.0})));
  EXPECT_TRUE(std::isnan(norm({kInfinity, kNaN})));
  EXPECT_TRUE(std::isnan(norm({kNaN, -kInfinity})));
  EXPECT_EQ(norm({1.0, -kInfinity, 2.0}), kInfinity);
  EXPECT_EQ(norm({0.0, -0.0}), 0.0);
  EXPECT_EQ(norm({0.0, 3.0, 0.0, -4.0}), 5.0);
  // Near the ends of the range, where the squares overflow or underflow but
  // the scaled sum is exact: 3, 4 and 5 times 2^1020 and 2^-1060 (subnormal).
  EXPECT_EQ(norm({std::ldexp(3.0, 1020), -std::ldexp(4.0, 1020)}),
            std::ldexp(5.0, 1020));
  EXPECT_EQ(norm({std::ldexp(3.0, -1060), std::ldexp(4.0, -1060)}),
            std::ldexp(5.0, -1060));
}

TEST_P(InSpace, IamaxTakesTheFirstLargestAndSkipsNaN) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const auto index = [&](const std::vector<double>& values) {
    const auto x = PlaceVector(space, values);
    const Result<index_t> result = imce::Iamax(x.view);
    EXPECT_TRUE(result.ok());
    return result.ok() ? *result : -2;
  };
  EXPECT_EQ(index({}), -1);
  EXPECT_EQ(index({-5.0, 5.0, 4.0}), 0);
  EXPECT_EQ(index({1.0, kNaN, 2.0}), 2);
  EXPECT_EQ(index({kNaN, 1.0, 2.0}), 0);
  EXPECT_EQ(index({1.0, -kInfinity, kInfinity}), 1);
}

TEST_P(InSpace, TheSameVectorTwiceIsAccepted) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const auto x = PlaceVector(space, {1.0, -2.0, 3.0}, 2);
  ASSERT_TRUE(imce::Swap(x.view, x.view).ok());
  EXPECT_EQ(Read(x), (std::vector<double>{1.0, -2.0, 3.0}));
  ASSERT_TRUE(imce::Axpy(2.0, x.view, x.view).ok());  // x = 2x + x
  EXPECT_EQ(Read(x), (std::vector<double>{3.0, -6.0, 9.0}));
  const Result<double> dot = imce::Dot(x.view, x.view);
  ASSERT_TRUE(dot.ok());
  EXPECT_EQ(*dot, 126.0);
}

TEST_P(InSpace, VectorsOfOtherSizesAreAShapeError) {
  const MemorySpace space = GetParam();
  std::vector<double> memory = Distinct(7);
  const std::vector<double> before = memory;
  const VectorView x = Labelled(memory, space, 0, 3);
  const VectorView y = Labelled(memory, space, 3, 4);
  EXPECT_EQ(imce::Axpy(2.0, x, y).code(), ErrorCode::kShape);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(imce::Copy(x, y).code(), ErrorCode::kShape);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(imce::Swap(x, y).code(), ErrorCode::kShape);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(imce::Dot(x, y).status().code(), ErrorCode::kShape);
  EXPECT_EQ(memory, before);
}

TEST_P(InSpace, OverlappingVectorsAreRefused) {
  const MemorySpace space = GetParam();
  std::vector<double> memory = Distinct(5);
  const std::vector<double> before = memory;
  const VectorView x = Labelled(memory, space, 0, 4);
  const VectorView shifted = Labelled(memory, space, 1, 4);
  EXPECT_EQ(imce::Axpy(2.0, x, shifted).code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(imce::Copy(x, shifted).code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(imce::Swap(x, shifted).code(), ErrorCode::kInvalidArgument);
  EXPECT_EQ(memory, before);
}

TEST_P(InSpace, AVectorInAnotherSpaceIsRefused) {
  const MemorySpace space = GetParam();
  const MemorySpace other =
      space == MemorySpace::kHost ? MemorySpace::kDevice : MemorySpace::kHost;
  std::vector<double> first = Distinct(3);
  std::vector<double> second = Distinct(3, 10.0);
  const std::vector<double> first_before = first;
  const std::vector<double> second_before = second;
  const VectorView x = Labelled(first, space, 0, 3);
  const VectorView y = Labelled(second, other, 0, 3);
  const auto unchanged = [&] {
    EXPECT_EQ(first, first_before);
    EXPECT_EQ(second, second_before);
  };
  EXPECT_EQ(imce::Axpy(2.0, y, x).code(), ErrorCode::kMemoryAccess);
  unchanged();
  EXPECT_EQ(imce::Copy(y, x).code(), ErrorCode::kMemoryAccess);
  unchanged();
  EXPECT_EQ(imce::Swap(x, y).code(), ErrorCode::kMemoryAccess);
  unchanged();
  EXPECT_EQ(imce::Dot(x, y).status().code(), ErrorCode::kMemoryAccess);
  unchanged();
}

INSTANTIATE_TEST_SUITE_P(Spaces, InSpace, testing::ValuesIn(AllSpaces()),
                         [](const testing::TestParamInfo<MemorySpace>& info) {
                           return SpaceSuffix(info.param);
                         });

// The error measure of these tests counts an element that is not finite
// against a finite reference as a failure.
TEST(RelativeError, ANonFiniteResultFails) {
  EXPECT_GT(RelativeError(std::vector<double>{kNaN}, {1.0}), kTolerance);
  EXPECT_GT(RelativeError(std::vector<double>{1.0, kNaN}, {1.0, 2.0}),
            kTolerance);
  EXPECT_GT(RelativeError(std::vector<double>{kInfinity, 2.0}, {1.0, 2.0}),
            kTolerance);
  EXPECT_GT(RelativeError(kNaN, 1.0), kTolerance);
  // A NaN or infinity on the reference side (the host result in A2).
  EXPECT_GT(RelativeError(std::vector<double>{1.0, 2.0}, {kNaN, 2.0}),
            kTolerance);
  EXPECT_GT(RelativeError(std::vector<double>{1.0, 2.0}, {1.0, kInfinity}),
            kTolerance);
  EXPECT_GT(RelativeError(1.0, kNaN), kTolerance);
  EXPECT_GT(RelativeError(kNaN, kNaN), kTolerance);
  EXPECT_GT(RelativeError(std::vector<double>{1.0}, {1.0, 2.0}), kTolerance);
  EXPECT_EQ(RelativeError(std::vector<double>{1.0, 2.0}, {1.0, 2.0}), 0.0);
}

// A2: the device results agree with the host results to 1e-14 relative
// (iamax, copies and swaps exactly).
TEST(HostAndDevice, ResultsAgree) {
  if (!kDeviceBuild) {
    return;  // InSpace.DeviceWorkIsRefusedWithoutTheDevice
  }
  for (const VectorCase& c : VectorCases()) {
    SCOPED_TRACE(c.name);
    const Results host = Compute(MemorySpace::kHost, c, 1);
    const Results device = Compute(MemorySpace::kDevice, c, 1);
    EXPECT_LE(RelativeError(device.dot, host.dot), kTolerance);
    EXPECT_LE(RelativeError(device.asum, host.asum), kTolerance);
    EXPECT_LE(RelativeError(device.nrm2, host.nrm2), kTolerance);
    EXPECT_EQ(device.iamax, host.iamax);
    EXPECT_LE(RelativeError(device.axpy, host.axpy), kTolerance);
    EXPECT_LE(RelativeError(device.scal, host.scal), kTolerance);
    EXPECT_EQ(device.copy, host.copy);
    EXPECT_EQ(device.swapped_x, host.swapped_x);
    EXPECT_EQ(device.swapped_y, host.swapped_y);
  }
}

}  // namespace
