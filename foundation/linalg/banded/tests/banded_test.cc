// SPDX-License-Identifier: Apache-2.0
// Tests of the banded solve (CTX-F-BANDED A1). The parameterised tests run
// in every memory space of foundation.runtime, on contiguous vectors and on
// vectors of stride 3, and compare with the exact solutions of
// structured_reference.h to 1e-13 relative; HostAndDevice compares the two
// spaces with each other. In a CPU-only build the device cases check that
// device work is refused as unavailable; the refusals that precede device
// work are checked for every space on host memory labelled with the space.
#include "imce/foundation/linalg/banded.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <limits>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/memory_space.h"
#include "linalg_test_support.h"
#include "structured_reference.h"
#include "structured_test_support.h"

namespace {

using imce::ErrorCode;
using imce::extent_t;
using imce::index_t;
using imce::MemorySpace;
using imce::Status;
using imce::VectorView;
using imce::internal_linalg_test::AllSpaces;
using imce::internal_linalg_test::kDeviceBuild;
using imce::internal_linalg_test::PlaceVector;
using imce::internal_linalg_test::Read;
using imce::internal_linalg_test::RelativeError;
using imce::internal_linalg_test::Runs;
using imce::internal_linalg_test::SpaceSuffix;
using imce::internal_structured_test::BandedCase;
using imce::internal_structured_test::BandedCases;
using imce::internal_structured_test::Bits;
using imce::internal_structured_test::Distinct;
using imce::internal_structured_test::kTolerance;
using imce::internal_structured_test::Labelled;

constexpr double kInfinity = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// The status of the solve and the right-hand side after it.
struct Solved {
  Status status;
  std::vector<double> x;
};

// Solves the system in `space`, its vectors of `stride`, with a workspace of
// `extra` elements more than needed; expects the band unchanged.
Solved Solve(MemorySpace space, extent_t kl, extent_t ku,
             const std::vector<double>& band, const std::vector<double>& rhs,
             extent_t stride = 1, std::size_t extra = 0) {
  const std::size_t needed =
      static_cast<std::size_t>((2 * kl) + ku + 1) * rhs.size();
  const auto a = PlaceVector(space, band, stride);
  const auto x = PlaceVector(space, rhs, stride);
  const auto w =
      PlaceVector(space, std::vector<double>(needed + extra, 0.0), stride);
  // Initialised, not assigned: nvcc warns of a [[nodiscard]] value assigned.
  Solved solved{imce::SolveBanded(kl, ku, a.view, x.view, w.view), {}};
  solved.x = Read(x);
  EXPECT_EQ(Bits(Read(a)), Bits(band));
  static_cast<void>(Read(w));  // checks the gaps
  return solved;
}

// The band storage of the n x n matrix `dense` (row by row) with kl and ku.
std::vector<double> Band(const std::vector<double>& dense, extent_t n,
                         extent_t kl, extent_t ku) {
  const extent_t rows = kl + ku + 1;
  std::vector<double> band(static_cast<std::size_t>(rows * n), 0.0);
  for (extent_t j = 0; j < n; ++j) {
    for (extent_t i = j - ku < 0 ? 0 : j - ku; i < n && i <= j + kl; ++i) {
      band[static_cast<std::size_t>(ku + i - j + (j * rows))] =
          dense[static_cast<std::size_t>((i * n) + j)];
    }
  }
  return band;
}

class InSpace : public testing::TestWithParam<MemorySpace> {};

TEST_P(InSpace, DeviceWorkIsRefusedWithoutTheDevice) {
  const MemorySpace space = GetParam();
  if (Runs(space)) {
    return;
  }
  // [[4, 1], [1, 5]], kl = ku = 1: band {0, 4, 1, 1, 5, 0}, rhs {7, 8},
  // workspace of 8.
  std::vector<double> memory = {0.0, 4.0, 1.0, 1.0, 5.0, 0.0, 7.0, 8.0};
  memory.resize(16, 9.0);
  const std::vector<double> before = memory;
  const Status status = imce::SolveBanded(1, 1, Labelled(memory, space, 0, 6),
                                          Labelled(memory, space, 6, 2),
                                          Labelled(memory, space, 8, 8));
  EXPECT_EQ(status.code(), ErrorCode::kUnavailable);
  EXPECT_EQ(memory, before);
}

TEST_P(InSpace, SolutionsMatchTheExactSolutions) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  for (const BandedCase& c : BandedCases()) {
    for (const extent_t stride : {1, 3}) {
      for (const std::size_t extra : {0, 2}) {
        SCOPED_TRACE(testing::Message()
                     << c.name << " stride " << stride << " extra " << extra);
        const Solved solved =
            Solve(space, c.kl, c.ku, c.band, c.rhs, stride, extra);
        ASSERT_TRUE(solved.status.ok()) << solved.status.message();
        EXPECT_LE(RelativeError(solved.x, c.solution), kTolerance);
      }
    }
  }
}

TEST_P(InSpace, PositionsOutsideTheMatrixDoNotAffectTheSolution) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // [[4, 1, 0], [2, 5, 1], [0, 2, 6]] x = [5, 8, 8]: x = [1, 1, 1]. The
  // band positions above row 0 and below row 2 hold NaN, which would make
  // the solution NaN if it entered the arithmetic.
  const std::vector<double> band = {kNaN, 4.0, 2.0, 1.0, 5.0,
                                    2.0,  1.0, 6.0, kNaN};
  const Solved solved = Solve(space, 1, 1, band, {5.0, 8.0, 8.0});
  ASSERT_TRUE(solved.status.ok()) << solved.status.message();
  EXPECT_EQ(solved.x, (std::vector<double>{1.0, 1.0, 1.0}));
}

TEST_P(InSpace, RowsAreInterchanged) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // [[0, 1], [1, 0]] x = [2, 3]: x = [3, 2], only with an interchange.
  const Solved swap =
      Solve(space, 1, 1, Band({0.0, 1.0, 1.0, 0.0}, 2, 1, 1), {2.0, 3.0});
  ASSERT_TRUE(swap.status.ok()) << swap.status.message();
  EXPECT_EQ(swap.x, (std::vector<double>{3.0, 2.0}));
  // [[0, 1, 0], [2, 1, 1], [0, 4, 1]] (kl = ku = 1): a_00 = 0, so the
  // elimination fails without interchanges; the pivots are rows 1 and 2,
  // and U gains the entry 1 two places above its diagonal (fill-in), which
  // the back substitution uses. x = [1, 2, 3] for d = [2, 7, 11].
  const Solved fill = Solve(
      space, 1, 1, Band({0.0, 1.0, 0.0, 2.0, 1.0, 1.0, 0.0, 4.0, 1.0}, 3, 1, 1),
      {2.0, 7.0, 11.0});
  ASSERT_TRUE(fill.status.ok()) << fill.status.message();
  EXPECT_EQ(fill.x, (std::vector<double>{1.0, 2.0, 3.0}));
}

TEST_P(InSpace, AZeroOrNonFinitePivotIsANumericalError) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const auto code = [&](const std::vector<double>& dense, extent_t n,
                        extent_t kl, extent_t ku,
                        const std::vector<double>& rhs) {
    return Solve(space, kl, ku, Band(dense, n, kl, ku), rhs).status.code();
  };
  // Column 0 is zero.
  EXPECT_EQ(code({0.0, 1.0, 0.0, 1.0}, 2, 1, 1, {1.0, 1.0}),
            ErrorCode::kNumerical);
  // [[1, 2], [2, 4]] is singular: the second pivot is 4 - 2 * 2 = 0 after
  // the interchange (row 1 has the larger magnitude).
  EXPECT_EQ(code({1.0, 2.0, 2.0, 4.0}, 2, 1, 1, {1.0, 1.0}),
            ErrorCode::kNumerical);
  // A diagonal matrix (kl = ku = 0) with a zero on row 2.
  EXPECT_EQ(code({1.0, 0.0, 0.0, 0.0, 2.0, 0.0, 0.0, 0.0, 0.0}, 3, 0, 0,
                 {1.0, 1.0, 1.0}),
            ErrorCode::kNumerical);
  // Not finite pivots.
  EXPECT_EQ(code({kInfinity}, 1, 0, 0, {1.0}), ErrorCode::kNumerical);
  EXPECT_EQ(code({kNaN}, 1, 0, 0, {1.0}), ErrorCode::kNumerical);
  EXPECT_EQ(code({1.0, 1.0, kNaN, 1.0}, 2, 1, 1, {1.0, 1.0}),
            ErrorCode::kNumerical);
}

TEST_P(InSpace, ASolutionThatIsNotFiniteIsANumericalError) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // 1e-10 x = 1e308 has no finite solution.
  EXPECT_EQ(Solve(space, 0, 0, {1e-10}, {1e308}).status.code(),
            ErrorCode::kNumerical);
  // A right-hand side that is not finite.
  const std::vector<double> band = Band({4.0, 1.0, 1.0, 4.0}, 2, 1, 1);
  EXPECT_EQ(Solve(space, 1, 1, band, {kInfinity, 1.0}).status.code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(Solve(space, 1, 1, band, {1.0, kNaN}).status.code(),
            ErrorCode::kNumerical);
}

TEST_P(InSpace, SizesOtherThanTheSystemsAreRefused) {
  const MemorySpace space = GetParam();
  std::vector<double> memory = Distinct(64);
  const std::vector<double> before = memory;
  // Three rows: band (kl + ku + 1) 3 from 0, rhs from 30, workspace from 34.
  const auto solve = [&](extent_t kl, extent_t ku, index_t band, index_t rhs,
                         index_t workspace) {
    const ErrorCode code =
        imce::SolveBanded(kl, ku, Labelled(memory, space, 0, band),
                          Labelled(memory, space, 30, rhs),
                          Labelled(memory, space, 34, workspace))
            .code();
    EXPECT_EQ(memory, before);
    return code;
  };
  EXPECT_EQ(solve(1, 1, 8, 3, 12), ErrorCode::kShape);   // band of 9
  EXPECT_EQ(solve(1, 1, 10, 3, 12), ErrorCode::kShape);  // band of 9
  EXPECT_EQ(solve(1, 1, 9, 3, 11), ErrorCode::kShape);   // workspace >= 12
  EXPECT_EQ(solve(1, 0, 6, 3, 8), ErrorCode::kShape);    // workspace >= 9
  EXPECT_EQ(solve(3, 0, 12, 3, 21), ErrorCode::kShape);  // kl > n - 1
  EXPECT_EQ(solve(0, 3, 12, 3, 12), ErrorCode::kShape);  // ku > n - 1
  EXPECT_EQ(solve(0, 0, 1, 0, 0), ErrorCode::kShape);    // band of 0
  EXPECT_EQ(solve(-1, 1, 9, 3, 12), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(1, -1, 9, 3, 12), ErrorCode::kInvalidArgument);
}

TEST_P(InSpace, AWorkspaceThatDoesNotFitIsAnOverflow) {
  const MemorySpace space = GetParam();
  // n = 2^32 rows with kl = ku = n - 1: (2 kl + ku + 1) n = (3n - 2) n
  // exceeds 2^63. The views are never read: the sizes are refused first.
  std::vector<double> memory = Distinct(4);
  const std::vector<double> before = memory;
  constexpr extent_t kRows = extent_t{1} << 32;
  EXPECT_EQ(
      imce::SolveBanded(kRows - 1, kRows - 1, Labelled(memory, space, 0, 1),
                        Labelled(memory, space, 1, kRows),
                        Labelled(memory, space, 2, 1))
          .code(),
      ErrorCode::kOverflow);
  EXPECT_EQ(memory, before);
  // n = 2^31 rows with kl = n - 1 and ku = 1: the band storage
  // (2^31 + 1) n fits, the workspace (2^32) n = 2^63 does not.
  constexpr extent_t kHalf = extent_t{1} << 31;
  EXPECT_EQ(imce::SolveBanded(kHalf - 1, 1, Labelled(memory, space, 0, 1),
                              Labelled(memory, space, 1, kHalf),
                              Labelled(memory, space, 2, 1))
                .code(),
            ErrorCode::kOverflow);
  EXPECT_EQ(memory, before);
}

TEST_P(InSpace, ARightHandSideOrWorkspaceSharingMemoryIsRefused) {
  const MemorySpace space = GetParam();
  // Two rows, kl = ku = 1: band [0, 6), rhs [10, 12), workspace [20, 28);
  // each refused case overlaps one other argument only.
  std::vector<double> memory = Distinct(32);
  const std::vector<double> before = memory;
  const auto view = [&](index_t offset, index_t n) {
    return Labelled(memory, space, offset, n);
  };
  const auto solve = [&](const VectorView& rhs, const VectorView& workspace) {
    const ErrorCode code =
        imce::SolveBanded(1, 1, view(0, 6), rhs, workspace).code();
    EXPECT_EQ(memory, before);
    return code;
  };
  const VectorView rhs = view(10, 2);
  const VectorView workspace = view(20, 8);
  EXPECT_EQ(solve(view(0, 2), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(view(5, 2), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(2, 8)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(11, 8)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(10, 8)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(view(27, 2), workspace), ErrorCode::kInvalidArgument);
}

TEST_P(InSpace, AVectorInAnotherSpaceIsRefused) {
  const MemorySpace space = GetParam();
  const MemorySpace other =
      space == MemorySpace::kHost ? MemorySpace::kDevice : MemorySpace::kHost;
  std::vector<double> memory = Distinct(20);
  std::vector<double> elsewhere = Distinct(8);
  const std::vector<double> before = memory;
  const std::vector<double> elsewhere_before = elsewhere;
  const auto view = [&](index_t offset, index_t n) {
    return Labelled(memory, space, offset, n);
  };
  EXPECT_EQ(imce::SolveBanded(1, 1, Labelled(elsewhere, other, 0, 6),
                              view(6, 2), view(8, 8))
                .code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(elsewhere, elsewhere_before);
  EXPECT_EQ(imce::SolveBanded(1, 1, view(0, 6), view(6, 2),
                              Labelled(elsewhere, other, 0, 8))
                .code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(elsewhere, elsewhere_before);
}

INSTANTIATE_TEST_SUITE_P(Spaces, InSpace, testing::ValuesIn(AllSpaces()),
                         [](const testing::TestParamInfo<MemorySpace>& info) {
                           return SpaceSuffix(info.param);
                         });

// The device solutions agree with the host solutions to 1e-13 relative,
// and the device reports the same failures.
TEST(HostAndDevice, SolutionsAgree) {
  if (!kDeviceBuild) {
    return;  // InSpace.DeviceWorkIsRefusedWithoutTheDevice
  }
  for (const BandedCase& c : BandedCases()) {
    SCOPED_TRACE(c.name);
    const Solved host = Solve(MemorySpace::kHost, c.kl, c.ku, c.band, c.rhs);
    const Solved device =
        Solve(MemorySpace::kDevice, c.kl, c.ku, c.band, c.rhs);
    ASSERT_TRUE(host.status.ok() && device.status.ok());
    EXPECT_LE(RelativeError(device.x, host.x), kTolerance);
  }
  EXPECT_EQ(Solve(MemorySpace::kDevice, 1, 1,
                  Band({1.0, 2.0, 2.0, 4.0}, 2, 1, 1), {1.0, 1.0})
                .status.code(),
            ErrorCode::kNumerical);
}

}  // namespace
