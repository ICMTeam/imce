// SPDX-License-Identifier: Apache-2.0
// Tests of the block-tridiagonal solve (CTX-F-BANDED A1). The parameterised
// tests run in every memory space of foundation.runtime, on contiguous
// vectors and on vectors of stride 3, and compare with the exact solutions
// of structured_reference.h to 1e-13 relative; HostAndDevice compares the
// two spaces with each other. In a CPU-only build the device cases check
// that device work is refused as unavailable; the refusals that precede
// device work are checked for every space on host memory labelled with the
// space.
#include "imce/foundation/linalg/block_tridiagonal.h"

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
using imce::internal_structured_test::BlockCase;
using imce::internal_structured_test::BlockCases;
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

// Solves the system of block size `m` in `space`, its vectors of `stride`,
// with a workspace of `extra` elements more than needed; expects the blocks
// unchanged.
Solved Solve(MemorySpace space, extent_t m, const std::vector<double>& lower,
             const std::vector<double>& diagonal,
             const std::vector<double>& upper, const std::vector<double>& rhs,
             extent_t stride = 1, std::size_t extra = 0) {
  const std::size_t needed =
      rhs.empty() ? 0
                  : lower.size() + static_cast<std::size_t>(m * ((2 * m) + 1));
  const auto l = PlaceVector(space, lower, stride);
  const auto b = PlaceVector(space, diagonal, stride);
  const auto u = PlaceVector(space, upper, stride);
  const auto x = PlaceVector(space, rhs, stride);
  const auto w =
      PlaceVector(space, std::vector<double>(needed + extra, 0.0), stride);
  // Initialised, not assigned: nvcc warns of a [[nodiscard]] value assigned.
  Solved solved{
      imce::SolveBlockTridiagonal(m, l.view, b.view, u.view, x.view, w.view),
      {}};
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
  // One block row of size 1: diagonal {4}, rhs {8}, workspace of 3.
  std::vector<double> memory = {4.0, 8.0, 0.0, 0.0, 0.0};
  const std::vector<double> before = memory;
  const Status status = imce::SolveBlockTridiagonal(
      1, Labelled(memory, space, 0, 0), Labelled(memory, space, 0, 1),
      Labelled(memory, space, 0, 0), Labelled(memory, space, 1, 1),
      Labelled(memory, space, 2, 3));
  EXPECT_EQ(status.code(), ErrorCode::kUnavailable);
  EXPECT_EQ(memory, before);
}

TEST_P(InSpace, SolutionsMatchTheExactSolutions) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  for (const BlockCase& c : BlockCases()) {
    for (const extent_t stride : {1, 3}) {
      for (const std::size_t extra : {0, 2}) {
        SCOPED_TRACE(testing::Message()
                     << c.name << " stride " << stride << " extra " << extra);
        const Solved solved = Solve(space, c.m, c.lower, c.diagonal, c.upper,
                                    c.rhs, stride, extra);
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
  const Solved solved = Solve(space, 2, {}, {}, {}, {});
  EXPECT_TRUE(solved.status.ok());
  EXPECT_TRUE(solved.x.empty());
}

TEST_P(InSpace, RowsAreInterchangedWithinABlock) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // Two block rows of size 2: B_0 = [[0, 1], [1, 0]], C_0 = [[0, 0],
  // [0, 0]], A_0 = [[1, 0], [0, 1]], B_1 = [[2, 0], [0, 2]]. With
  // x = [1, 2, 3, 4]: d = [2, 1, 7, 10]. S_0 needs a row interchange.
  const Solved solved = Solve(space, 2, {1.0, 0.0, 0.0, 1.0},
                              {0.0, 1.0, 1.0, 0.0, 2.0, 0.0, 0.0, 2.0},
                              {0.0, 0.0, 0.0, 0.0}, {2.0, 1.0, 7.0, 10.0});
  ASSERT_TRUE(solved.status.ok()) << solved.status.message();
  EXPECT_EQ(solved.x, (std::vector<double>{1.0, 2.0, 3.0, 4.0}));
}

TEST_P(InSpace, AZeroOrNonFinitePivotIsANumericalError) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // One block row: a singular block [[1, 2], [2, 4]].
  EXPECT_EQ(
      Solve(space, 2, {}, {1.0, 2.0, 2.0, 4.0}, {}, {1.0, 1.0}).status.code(),
      ErrorCode::kNumerical);
  // [[0, 1], [1, 0]] with block size 1 is regular, but S_0 = 0: no rows
  // are interchanged between blocks.
  EXPECT_EQ(Solve(space, 1, {1.0}, {0.0, 0.0}, {1.0}, {1.0, 2.0}).status.code(),
            ErrorCode::kNumerical);
  // Two block rows of size 1: S_1 = 1 - 1 * (1 / 1) = 0.
  EXPECT_EQ(Solve(space, 1, {1.0}, {1.0, 1.0}, {1.0}, {1.0, 2.0}).status.code(),
            ErrorCode::kNumerical);
  // Not finite entries.
  EXPECT_EQ(Solve(space, 1, {}, {kInfinity}, {}, {1.0}).status.code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(
      Solve(space, 2, {}, {1.0, 0.0, kNaN, 1.0}, {}, {1.0, 1.0}).status.code(),
      ErrorCode::kNumerical);
}

TEST_P(InSpace, ASolutionThatIsNotFiniteIsANumericalError) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  EXPECT_EQ(Solve(space, 1, {}, {1e-10}, {}, {1e308}).status.code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(
      Solve(space, 1, {1.0}, {4.0, 4.0}, {1.0}, {kInfinity, 1.0}).status.code(),
      ErrorCode::kNumerical);
  EXPECT_EQ(
      Solve(space, 1, {1.0}, {4.0, 4.0}, {1.0}, {1.0, kNaN}).status.code(),
      ErrorCode::kNumerical);
}

TEST_P(InSpace, BlocksMayShareMemory) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // [[2, 1], [1, 2]] x = [3, 3] with block size 1, the lower and upper
  // blocks one vector: x = [1, 1].
  const auto off = PlaceVector(space, {1.0});
  const auto b = PlaceVector(space, {2.0, 2.0});
  const auto x = PlaceVector(space, {3.0, 3.0});
  const auto w = PlaceVector(space, {0.0, 0.0, 0.0, 0.0});
  ASSERT_TRUE(
      imce::SolveBlockTridiagonal(1, off.view, b.view, off.view, x.view, w.view)
          .ok());
  EXPECT_EQ(Read(x), (std::vector<double>{1.0, 1.0}));
  EXPECT_EQ(Read(off), (std::vector<double>{1.0}));
  EXPECT_EQ(Read(b), (std::vector<double>{2.0, 2.0}));
}

TEST_P(InSpace, SizesOtherThanTheSystemsAreRefused) {
  const MemorySpace space = GetParam();
  std::vector<double> memory = Distinct(96);
  const std::vector<double> before = memory;
  // Block size 2, three block rows: lower and upper of 8, diagonal of 12,
  // rhs of 6, workspace of at least 8 + 10.
  const auto solve = [&](extent_t m, index_t lower, index_t diagonal,
                         index_t upper, index_t rhs, index_t workspace) {
    const ErrorCode code =
        imce::SolveBlockTridiagonal(m, Labelled(memory, space, 0, lower),
                                    Labelled(memory, space, 10, diagonal),
                                    Labelled(memory, space, 30, upper),
                                    Labelled(memory, space, 40, rhs),
                                    Labelled(memory, space, 50, workspace))
            .code();
    EXPECT_EQ(memory, before);
    return code;
  };
  EXPECT_EQ(solve(2, 8, 13, 8, 6, 18), ErrorCode::kShape);  // not a multiple
  EXPECT_EQ(solve(2, 7, 12, 8, 6, 18), ErrorCode::kShape);
  EXPECT_EQ(solve(2, 8, 12, 9, 6, 18), ErrorCode::kShape);
  EXPECT_EQ(solve(2, 8, 12, 8, 7, 18), ErrorCode::kShape);
  EXPECT_EQ(solve(2, 8, 12, 8, 6, 17), ErrorCode::kShape);
  EXPECT_EQ(solve(2, 0, 0, 0, 1, 0), ErrorCode::kShape);  // no block rows
  EXPECT_EQ(solve(0, 8, 12, 8, 6, 18), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(-1, 8, 12, 8, 6, 18), ErrorCode::kInvalidArgument);
  // m^2 does not fit extent_t.
  EXPECT_EQ(solve(extent_t{1} << 32, 8, 12, 8, 6, 18), ErrorCode::kOverflow);
}

TEST_P(InSpace, ARightHandSideOrWorkspaceSharingMemoryIsRefused) {
  const MemorySpace space = GetParam();
  // Block size 1, three block rows: lower [0, 2), diagonal [8, 11), upper
  // [19, 21), rhs [27, 30), workspace [35, 40); each refused case overlaps
  // one other argument only.
  std::vector<double> memory = Distinct(48);
  const std::vector<double> before = memory;
  const auto view = [&](index_t offset, index_t n) {
    return Labelled(memory, space, offset, n);
  };
  const auto solve = [&](const VectorView& rhs, const VectorView& workspace) {
    const ErrorCode code =
        imce::SolveBlockTridiagonal(1, view(0, 2), view(8, 3), view(19, 2), rhs,
                                    workspace)
            .code();
    EXPECT_EQ(memory, before);
    return code;
  };
  const VectorView rhs = view(27, 3);
  const VectorView workspace = view(35, 5);
  EXPECT_EQ(solve(view(8, 3), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(view(0, 3), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(view(18, 3), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(1, 5)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(10, 5)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(20, 5)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(28, 5)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(27, 5)), ErrorCode::kInvalidArgument);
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
  EXPECT_EQ(
      imce::SolveBlockTridiagonal(1, view(0, 1), view(1, 2), view(3, 1),
                                  Labelled(elsewhere, other, 0, 2), view(10, 4))
          .code(),
      ErrorCode::kMemoryAccess);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(elsewhere, elsewhere_before);
  EXPECT_EQ(imce::SolveBlockTridiagonal(1, Labelled(elsewhere, other, 0, 1),
                                        view(1, 2), view(3, 1), view(5, 2),
                                        view(10, 4))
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
  for (const BlockCase& c : BlockCases()) {
    SCOPED_TRACE(c.name);
    const Solved host =
        Solve(MemorySpace::kHost, c.m, c.lower, c.diagonal, c.upper, c.rhs);
    const Solved device =
        Solve(MemorySpace::kDevice, c.m, c.lower, c.diagonal, c.upper, c.rhs);
    ASSERT_TRUE(host.status.ok() && device.status.ok());
    EXPECT_LE(RelativeError(device.x, host.x), kTolerance);
  }
  EXPECT_EQ(Solve(MemorySpace::kDevice, 1, {1.0}, {1.0, 1.0}, {1.0}, {1.0, 2.0})
                .status.code(),
            ErrorCode::kNumerical);
}

}  // namespace
