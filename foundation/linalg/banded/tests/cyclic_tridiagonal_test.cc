// SPDX-License-Identifier: Apache-2.0
// Tests of the cyclic (periodic) tridiagonal solve (CTX-F-BANDED A1). The
// parameterised tests run in every memory space of foundation.runtime, on
// contiguous vectors and on vectors of stride 3, and compare with the exact
// solutions of structured_reference.h to 1e-13 relative; HostAndDevice
// compares the two spaces with each other. In a CPU-only build the device
// cases check that device work is refused as unavailable; the refusals that
// precede device work are checked for every space on host memory labelled
// with the space.
#include "imce/foundation/linalg/cyclic_tridiagonal.h"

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
using imce::internal_structured_test::Bits;
using imce::internal_structured_test::CyclicCase;
using imce::internal_structured_test::CyclicCases;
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
// `extra` elements more than needed; expects the coefficients unchanged.
Solved Solve(MemorySpace space, const std::vector<double>& lower,
             const std::vector<double>& diagonal,
             const std::vector<double>& upper, const std::vector<double>& rhs,
             extent_t stride = 1, std::size_t extra = 0) {
  const std::size_t n = diagonal.size();
  const std::size_t needed = n < 2 ? 0 : (2 * n) - 3;
  const auto l = PlaceVector(space, lower, stride);
  const auto b = PlaceVector(space, diagonal, stride);
  const auto u = PlaceVector(space, upper, stride);
  const auto x = PlaceVector(space, rhs, stride);
  const auto w =
      PlaceVector(space, std::vector<double>(needed + extra, 0.0), stride);
  // Initialised, not assigned: nvcc warns of a [[nodiscard]] value assigned.
  Solved solved{
      imce::SolveCyclicTridiagonal(l.view, b.view, u.view, x.view, w.view), {}};
  solved.x = Read(x);
  EXPECT_EQ(Bits(Read(l)), Bits(lower));
  EXPECT_EQ(Bits(Read(b)), Bits(diagonal));
  EXPECT_EQ(Bits(Read(u)), Bits(upper));
  static_cast<void>(Read(w));  // checks the gaps
  return solved;
}

class InSpace : public testing::TestWithParam<MemorySpace> {};

TEST_P(InSpace, DeviceWorkIsRefusedWithoutTheDevice) {
  const MemorySpace space = GetParam();
  if (Runs(space)) {
    return;
  }
  // Two rows: lower {1, 1}, diagonal {4, 5}, upper {2, 2}, rhs {7, 8},
  // workspace {9}.
  std::vector<double> memory = {1.0, 1.0, 4.0, 5.0, 2.0, 2.0, 7.0, 8.0, 9.0};
  const std::vector<double> before = memory;
  const Status status = imce::SolveCyclicTridiagonal(
      Labelled(memory, space, 0, 2), Labelled(memory, space, 2, 2),
      Labelled(memory, space, 4, 2), Labelled(memory, space, 6, 2),
      Labelled(memory, space, 8, 1));
  EXPECT_EQ(status.code(), ErrorCode::kUnavailable);
  EXPECT_EQ(memory, before);
}

TEST_P(InSpace, SolutionsMatchTheExactSolutions) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  for (const CyclicCase& c : CyclicCases()) {
    for (const extent_t stride : {1, 3}) {
      for (const std::size_t extra : {0, 2}) {
        SCOPED_TRACE(testing::Message()
                     << c.name << " stride " << stride << " extra " << extra);
        const Solved solved =
            Solve(space, c.lower, c.diagonal, c.upper, c.rhs, stride, extra);
        ASSERT_TRUE(solved.status.ok()) << solved.status.message();
        EXPECT_LE(RelativeError(solved.x, c.solution), kTolerance);
      }
    }
  }
}

TEST_P(InSpace, AnEmptySystemIsSolved) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  const Solved solved = Solve(space, {}, {}, {}, {});
  EXPECT_TRUE(solved.status.ok());
  EXPECT_TRUE(solved.x.empty());
}

TEST_P(InSpace, TheCornerCoefficientsCouple) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // Three rows of 2 x_{i-1} + 4 x_i + 1 x_{i+1} (indices modulo 3) with
  // x = [1, 2, 3]: d = [2 * 3 + 4 + 2, 2 + 8 + 3, 4 + 12 + 1] = [12, 13, 17].
  const Solved solved = Solve(space, {2.0, 2.0, 2.0}, {4.0, 4.0, 4.0},
                              {1.0, 1.0, 1.0}, {12.0, 13.0, 17.0});
  ASSERT_TRUE(solved.status.ok()) << solved.status.message();
  EXPECT_LE(RelativeError(solved.x, {1.0, 2.0, 3.0}), kTolerance);
  // One row: (1 + 4 + 2) x = 14, x = 2.
  const Solved one = Solve(space, {1.0}, {4.0}, {2.0}, {14.0});
  ASSERT_TRUE(one.status.ok()) << one.status.message();
  EXPECT_EQ(one.x, (std::vector<double>{2.0}));
  // Two rows: [[4, 1 + 2], [3 + 1, 5]] x = [10, 14] for x = [1, 2].
  const Solved two =
      Solve(space, {1.0, 3.0}, {4.0, 5.0}, {2.0, 1.0}, {10.0, 14.0});
  ASSERT_TRUE(two.status.ok()) << two.status.message();
  EXPECT_LE(RelativeError(two.x, {1.0, 2.0}), kTolerance);
}

TEST_P(InSpace, CoefficientsOfOneUnknownAreAddedFirst) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // M = 2^55: M + 1 rounds to M, so a sum formed term by term would lose
  // the 1 or make a pivot of 0.
  constexpr double kM = 36028797018963968.0;
  // One row, a_00 = l_0 + b_0 + u_0 = 1 for every order of M, 1 and -M.
  const std::vector<std::vector<double>> orders = {
      {kM, 1.0, -kM}, {kM, -kM, 1.0}, {1.0, kM, -kM},
      {1.0, -kM, kM}, {-kM, kM, 1.0}, {-kM, 1.0, kM}};
  for (const std::vector<double>& o : orders) {
    SCOPED_TRACE(testing::Message() << o[0] << " " << o[1] << " " << o[2]);
    const Solved one = Solve(space, {o[0]}, {o[1]}, {o[2]}, {3.0});
    ASSERT_TRUE(one.status.ok()) << one.status.message();
    EXPECT_EQ(one.x, (std::vector<double>{3.0}));
  }
  // Two rows of the identity: a_10 = l_1 + u_1 = -M + M = 0 and
  // a_01 = l_0 + u_0 = 0, so x = d.
  const Solved two =
      Solve(space, {0.0, -kM}, {1.0, 1.0}, {0.0, kM}, {1.0, 1.0});
  ASSERT_TRUE(two.status.ok()) << two.status.message();
  EXPECT_EQ(two.x, (std::vector<double>{1.0, 1.0}));
  const Solved swapped =
      Solve(space, {kM, 0.0}, {1.0, 1.0}, {-kM, 0.0}, {2.0, 5.0});
  ASSERT_TRUE(swapped.status.ok()) << swapped.status.message();
  EXPECT_EQ(swapped.x, (std::vector<double>{2.0, 5.0}));
}

TEST_P(InSpace, AZeroOrNonFinitePivotIsANumericalError) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // One row: 1 - 2 + 1 = 0.
  EXPECT_EQ(Solve(space, {1.0}, {-2.0}, {1.0}, {1.0}).status.code(),
            ErrorCode::kNumerical);
  // b_0 = 0 (the first pivot of T).
  EXPECT_EQ(Solve(space, {1.0, 1.0, 1.0}, {0.0, 4.0, 4.0}, {1.0, 1.0, 1.0},
                  {1.0, 1.0, 1.0})
                .status.code(),
            ErrorCode::kNumerical);
  // Two rows, [[1, 1 + 1], [1 + 1, 4]], singular: T = [1] is regular,
  // z_0 = 2 and the final denominator 4 - 1 * 2 - 1 * 2 is exactly 0.
  EXPECT_EQ(Solve(space, {1.0, 1.0}, {1.0, 4.0}, {1.0, 1.0}, {1.0, 1.0})
                .status.code(),
            ErrorCode::kNumerical);
  // Two rows with zero coupling: the pivot of T is 1, the final
  // denominator b_1 is infinite.
  EXPECT_EQ(Solve(space, {0.0, 0.0}, {1.0, kInfinity}, {0.0, 0.0}, {1.0, 1.0})
                .status.code(),
            ErrorCode::kNumerical);
  // Not finite coefficients.
  EXPECT_EQ(Solve(space, {0.0}, {kNaN}, {0.0}, {1.0}).status.code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(Solve(space, {1.0, 1.0, 1.0}, {4.0, kInfinity, 4.0},
                  {1.0, 1.0, 1.0}, {1.0, 1.0, 1.0})
                .status.code(),
            ErrorCode::kNumerical);
}

TEST_P(InSpace, ASolutionThatIsNotFiniteIsANumericalError) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  EXPECT_EQ(Solve(space, {0.0}, {1e-10}, {0.0}, {1e308}).status.code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(Solve(space, {1.0, 1.0, 1.0}, {4.0, 4.0, 4.0}, {1.0, 1.0, 1.0},
                  {kInfinity, 1.0, 1.0})
                .status.code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(Solve(space, {1.0, 1.0, 1.0}, {4.0, 4.0, 4.0}, {1.0, 1.0, 1.0},
                  {1.0, 1.0, kNaN})
                .status.code(),
            ErrorCode::kNumerical);
}

TEST_P(InSpace, CoefficientsMayShareMemory) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // 1 x_{i-1} + 4 x_i + 1 x_{i+1} with lower and upper one vector and
  // x = [1, 1, 1]: d = [6, 6, 6].
  const auto off = PlaceVector(space, {1.0, 1.0, 1.0});
  const auto b = PlaceVector(space, {4.0, 4.0, 4.0});
  const auto x = PlaceVector(space, {6.0, 6.0, 6.0});
  const auto w = PlaceVector(space, {0.0, 0.0, 0.0});
  ASSERT_TRUE(
      imce::SolveCyclicTridiagonal(off.view, b.view, off.view, x.view, w.view)
          .ok());
  EXPECT_LE(RelativeError(Read(x), {1.0, 1.0, 1.0}), kTolerance);
  EXPECT_EQ(Read(off), (std::vector<double>{1.0, 1.0, 1.0}));
  EXPECT_EQ(Read(b), (std::vector<double>{4.0, 4.0, 4.0}));
}

TEST_P(InSpace, SizesOtherThanTheSystemsAreAShapeError) {
  const MemorySpace space = GetParam();
  std::vector<double> memory = Distinct(32);
  const std::vector<double> before = memory;
  // Three rows: lower, diagonal, upper and rhs of 3, workspace of at least 3.
  const auto solve = [&](index_t lower, index_t rows, index_t upper,
                         index_t rhs, index_t workspace) {
    const ErrorCode code =
        imce::SolveCyclicTridiagonal(
            Labelled(memory, space, 0, lower), Labelled(memory, space, 4, rows),
            Labelled(memory, space, 8, upper), Labelled(memory, space, 12, rhs),
            Labelled(memory, space, 16, workspace))
            .code();
    EXPECT_EQ(memory, before);
    return code;
  };
  EXPECT_EQ(solve(2, 3, 3, 3, 3), ErrorCode::kShape);
  EXPECT_EQ(solve(3, 3, 4, 3, 3), ErrorCode::kShape);
  EXPECT_EQ(solve(3, 3, 3, 2, 3), ErrorCode::kShape);
  EXPECT_EQ(solve(3, 3, 3, 3, 2), ErrorCode::kShape);
  EXPECT_EQ(solve(2, 2, 2, 2, 0), ErrorCode::kShape);  // workspace >= 1
  EXPECT_EQ(solve(0, 0, 0, 1, 0), ErrorCode::kShape);
}

TEST_P(InSpace, AWorkspaceThatDoesNotFitIsAnOverflow) {
  const MemorySpace space = GetParam();
  // n = 2^62 + 2 rows: 2n - 3 exceeds 2^63. The views are never read: the
  // size is refused first.
  std::vector<double> memory = Distinct(8);
  const std::vector<double> before = memory;
  constexpr extent_t kRows = (extent_t{1} << 62) + 2;
  const auto view = [&](index_t offset, index_t n) {
    return Labelled(memory, space, offset, n);
  };
  EXPECT_EQ(
      imce::SolveCyclicTridiagonal(view(0, kRows), view(1, kRows),
                                   view(2, kRows), view(3, kRows), view(4, 1))
          .code(),
      ErrorCode::kOverflow);
  EXPECT_EQ(memory, before);
}

TEST_P(InSpace, ARightHandSideOrWorkspaceSharingMemoryIsRefused) {
  const MemorySpace space = GetParam();
  // Three rows: lower [0, 3), diagonal [6, 9), upper [12, 15), rhs [18, 21),
  // workspace [24, 27); each refused case overlaps one other argument only.
  std::vector<double> memory = Distinct(30);
  const std::vector<double> before = memory;
  const auto view = [&](index_t offset, index_t n) {
    return Labelled(memory, space, offset, n);
  };
  const auto solve = [&](const VectorView& rhs, const VectorView& workspace) {
    const ErrorCode code =
        imce::SolveCyclicTridiagonal(view(0, 3), view(6, 3), view(12, 3), rhs,
                                     workspace)
            .code();
    EXPECT_EQ(memory, before);
    return code;
  };
  const VectorView rhs = view(18, 3);
  const VectorView workspace = view(24, 3);
  EXPECT_EQ(solve(view(2, 3), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(view(6, 3), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(view(14, 3), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(1, 3)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(8, 3)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(11, 3)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(20, 3)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(18, 3)), ErrorCode::kInvalidArgument);
}

TEST_P(InSpace, AVectorInAnotherSpaceIsRefused) {
  const MemorySpace space = GetParam();
  const MemorySpace other =
      space == MemorySpace::kHost ? MemorySpace::kDevice : MemorySpace::kHost;
  std::vector<double> memory = Distinct(16);
  std::vector<double> elsewhere = Distinct(4);
  const std::vector<double> before = memory;
  const std::vector<double> elsewhere_before = elsewhere;
  const auto view = [&](index_t offset, index_t n) {
    return Labelled(memory, space, offset, n);
  };
  EXPECT_EQ(
      imce::SolveCyclicTridiagonal(view(0, 2), view(2, 2), view(4, 2),
                                   Labelled(elsewhere, other, 0, 2), view(8, 1))
          .code(),
      ErrorCode::kMemoryAccess);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(elsewhere, elsewhere_before);
  EXPECT_EQ(imce::SolveCyclicTridiagonal(view(0, 2), view(2, 2),
                                         Labelled(elsewhere, other, 0, 2),
                                         view(6, 2), view(8, 1))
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
  for (const CyclicCase& c : CyclicCases()) {
    SCOPED_TRACE(c.name);
    const Solved host =
        Solve(MemorySpace::kHost, c.lower, c.diagonal, c.upper, c.rhs);
    const Solved device =
        Solve(MemorySpace::kDevice, c.lower, c.diagonal, c.upper, c.rhs);
    ASSERT_TRUE(host.status.ok() && device.status.ok());
    EXPECT_LE(RelativeError(device.x, host.x), kTolerance);
  }
  EXPECT_EQ(Solve(MemorySpace::kDevice, {1.0, 1.0}, {1.0, 4.0}, {1.0, 1.0},
                  {1.0, 1.0})
                .status.code(),
            ErrorCode::kNumerical);
}

}  // namespace
