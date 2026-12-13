// SPDX-License-Identifier: Apache-2.0
// Tests of the tridiagonal solve (CTX-F-LINALG A1 and A2). The
// parameterised tests run in every memory space of foundation.runtime, on
// contiguous vectors and on vectors of stride 3, and compare with the NumPy
// solutions of numpy_reference.h to 1e-14 relative; HostAndDevice compares
// the two spaces with each other. In a CPU-only build the device cases check
// that device work is refused as unavailable; the refusals that precede
// device work are checked for every space on host memory labelled with the
// space.
#include "imce/foundation/linalg/tridiagonal.h"

#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "linalg_test_support.h"
#include "numpy_reference.h"

namespace {

using imce::ErrorCode;
using imce::extent_t;
using imce::index_t;
using imce::MemorySpace;
using imce::Status;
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
using imce::internal_linalg_test::TridiagonalCase;
using imce::internal_linalg_test::TridiagonalCases;

// A host-memory vector of `n` elements labelled `space`, for the refusals
// that precede any work.
VectorView Labelled(std::vector<double>& memory, MemorySpace space,
                    index_t offset, index_t n) {
  return *imce::MakeArrayView(View<double>(memory.data() + offset, n, space),
                              *imce::MakeLayout(*imce::MakeExtents(n)));
}

// The bits of `values`, so that unchanged NaN elements compare equal.
std::vector<std::uint64_t> Bits(const std::vector<double>& values) {
  std::vector<std::uint64_t> bits;
  bits.reserve(values.size());
  for (const double value : values) {
    bits.push_back(std::bit_cast<std::uint64_t>(value));
  }
  return bits;
}

// The status of the solve and the right-hand side after it.
struct Solved {
  Status status;
  std::vector<double> x;
};

// Solves the system in `space`, its vectors of `stride`, with a workspace of
// `extra` elements more than needed.
Solved Solve(MemorySpace space, const std::vector<double>& lower,
             const std::vector<double>& diagonal,
             const std::vector<double>& upper, const std::vector<double>& rhs,
             extent_t stride = 1, std::size_t extra = 0) {
  const auto l = PlaceVector(space, lower, stride);
  const auto b = PlaceVector(space, diagonal, stride);
  const auto u = PlaceVector(space, upper, stride);
  const auto x = PlaceVector(space, rhs, stride);
  const auto w = PlaceVector(
      space, std::vector<double>(lower.size() + extra, 0.0), stride);
  // Initialised, not assigned: nvcc warns of a [[nodiscard]] value assigned.
  Solved solved{imce::SolveTridiagonal(l.view, b.view, u.view, x.view, w.view),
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
  // lower {1}, diagonal {4, 5}, upper {2}, rhs {7, 8}, workspace {9}.
  std::vector<double> memory = {1.0, 4.0, 5.0, 2.0, 7.0, 8.0, 9.0};
  const std::vector<double> before = memory;
  const Status status = imce::SolveTridiagonal(
      Labelled(memory, space, 0, 1), Labelled(memory, space, 1, 2),
      Labelled(memory, space, 3, 1), Labelled(memory, space, 4, 2),
      Labelled(memory, space, 6, 1));
  EXPECT_EQ(status.code(), ErrorCode::kUnavailable);
  EXPECT_EQ(memory, before);
}

TEST_P(InSpace, SolutionsMatchNumPy) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  for (const TridiagonalCase& c : TridiagonalCases()) {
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

TEST_P(InSpace, AZeroOrNonFinitePivotIsANumericalError) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  constexpr double kInfinity = std::numeric_limits<double>::infinity();
  constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
  // Row 0: b_0 = 0.
  EXPECT_EQ(Solve(space, {1.0}, {0.0, 1.0}, {1.0}, {1.0, 1.0}).status.code(),
            ErrorCode::kNumerical);
  // Row 1: [[1, 1], [1, 1]] is singular; beta_1 = 1 - 1 * 1 = 0.
  EXPECT_EQ(Solve(space, {1.0}, {1.0, 1.0}, {1.0}, {1.0, 2.0}).status.code(),
            ErrorCode::kNumerical);
  // Row 2 of three: beta_2 = 2 - 2 * (1 / 1) = 0, the earlier rows fine.
  EXPECT_EQ(
      Solve(space, {0.0, 2.0}, {4.0, 1.0, 2.0}, {0.0, 1.0}, {1.0, 1.0, 1.0})
          .status.code(),
      ErrorCode::kNumerical);
  // Non-finite pivots.
  EXPECT_EQ(Solve(space, {}, {kInfinity}, {}, {1.0}).status.code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(Solve(space, {}, {kNaN}, {}, {1.0}).status.code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(
      Solve(space, {kInfinity}, {1.0, 1.0}, {1.0}, {1.0, 1.0}).status.code(),
      ErrorCode::kNumerical);
}

TEST_P(InSpace, IntermediateValuesDoNotOverflow) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // [[1, 0], [-1, 2]] x = [s, s] with s = 1e308: x = [s, s] exactly, although
  // s + s overflows.
  constexpr double kLarge = 1e308;
  const Solved solved =
      Solve(space, {-1.0}, {1.0, 2.0}, {0.0}, {kLarge, kLarge});
  ASSERT_TRUE(solved.status.ok()) << solved.status.message();
  EXPECT_EQ(solved.x, (std::vector<double>{kLarge, kLarge}));
}

TEST_P(InSpace, ASmallMultiplierIsNotLost) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // [[2^600, 0], [2^-500, 2^600]] x = [2^800, 0]: x = [2^200, -2^-900]
  // exactly, although 2^-500 / 2^600 = 2^-1100 underflows to 0.
  const Solved solved = Solve(space, {std::ldexp(1.0, -500)},
                              {std::ldexp(1.0, 600), std::ldexp(1.0, 600)},
                              {0.0}, {std::ldexp(1.0, 800), 0.0});
  ASSERT_TRUE(solved.status.ok()) << solved.status.message();
  EXPECT_EQ(solved.x, (std::vector<double>{std::ldexp(1.0, 200),
                                           -std::ldexp(1.0, -900)}));
}

TEST_P(InSpace, ASolutionThatIsNotFiniteIsANumericalError) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  constexpr double kInfinity = std::numeric_limits<double>::infinity();
  // 1e-10 x = 1e308 has no finite solution.
  EXPECT_EQ(Solve(space, {}, {1e-10}, {}, {1e308}).status.code(),
            ErrorCode::kNumerical);
  // A right-hand side that is not finite.
  EXPECT_EQ(
      Solve(space, {1.0}, {4.0, 4.0}, {1.0}, {kInfinity, 1.0}).status.code(),
      ErrorCode::kNumerical);
  EXPECT_EQ(Solve(space, {1.0}, {4.0, 4.0}, {1.0},
                  {1.0, std::numeric_limits<double>::quiet_NaN()})
                .status.code(),
            ErrorCode::kNumerical);
}

TEST_P(InSpace, CoefficientsMayShareMemory) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // A symmetric system [[2, 1], [1, 2]] x = [3, 3] whose lower and upper
  // entries are one vector: x = [1, 1].
  const auto off = PlaceVector(space, {1.0});
  const auto b = PlaceVector(space, {2.0, 2.0});
  const auto x = PlaceVector(space, {3.0, 3.0});
  const auto w = PlaceVector(space, {0.0});
  ASSERT_TRUE(
      imce::SolveTridiagonal(off.view, b.view, off.view, x.view, w.view).ok());
  EXPECT_EQ(Read(x), (std::vector<double>{1.0, 1.0}));
}

TEST_P(InSpace, SizesOtherThanTheSystemsAreAShapeError) {
  const MemorySpace space = GetParam();
  // Three rows: lower and upper of 2, rhs of 3, workspace of at least 2.
  std::vector<double> memory(16);
  for (std::size_t i = 0; i < memory.size(); ++i) {
    memory[i] = 4.0 + static_cast<double>(i);
  }
  const std::vector<double> before = memory;
  const auto solve = [&](index_t lower, index_t upper, index_t rhs,
                         index_t workspace) {
    return imce::SolveTridiagonal(Labelled(memory, space, 0, lower),
                                  Labelled(memory, space, 3, 3),
                                  Labelled(memory, space, 6, upper),
                                  Labelled(memory, space, 9, rhs),
                                  Labelled(memory, space, 13, workspace))
        .code();
  };
  EXPECT_EQ(solve(3, 2, 3, 2), ErrorCode::kShape);
  EXPECT_EQ(solve(2, 1, 3, 2), ErrorCode::kShape);
  EXPECT_EQ(solve(2, 2, 2, 2), ErrorCode::kShape);
  EXPECT_EQ(solve(2, 2, 3, 1), ErrorCode::kShape);
  // One row with a lower entry; no rows with a right-hand side.
  EXPECT_EQ(imce::SolveTridiagonal(
                Labelled(memory, space, 0, 1), Labelled(memory, space, 3, 1),
                Labelled(memory, space, 6, 0), Labelled(memory, space, 9, 1),
                Labelled(memory, space, 13, 0))
                .code(),
            ErrorCode::kShape);
  EXPECT_EQ(imce::SolveTridiagonal(
                Labelled(memory, space, 0, 0), Labelled(memory, space, 3, 0),
                Labelled(memory, space, 6, 0), Labelled(memory, space, 9, 1),
                Labelled(memory, space, 13, 0))
                .code(),
            ErrorCode::kShape);
  EXPECT_EQ(memory, before);
}

TEST_P(InSpace, ARightHandSideOrWorkspaceSharingMemoryIsRefused) {
  const MemorySpace space = GetParam();
  // Three elements apart: lower [0, 2), diagonal [5, 8), upper [11, 13),
  // rhs [16, 19), workspace [22, 24); each refused case overlaps one other
  // argument only.
  std::vector<double> memory(26);
  for (std::size_t i = 0; i < memory.size(); ++i) {
    memory[i] = 4.0 + static_cast<double>(i);
  }
  const std::vector<double> before = memory;
  const auto view = [&](index_t offset, index_t n) {
    return Labelled(memory, space, offset, n);
  };
  const auto solve = [&](const VectorView& rhs, const VectorView& workspace) {
    return imce::SolveTridiagonal(view(0, 2), view(5, 3), view(11, 2), rhs,
                                  workspace)
        .code();
  };
  const VectorView rhs = view(16, 3);
  const VectorView workspace = view(22, 2);
  EXPECT_EQ(solve(view(5, 3), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(view(0, 3), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(view(6, 3), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(view(10, 3), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(1, 2)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(7, 2)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(12, 2)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(17, 2)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(16, 2)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(memory, before);
}

TEST_P(InSpace, AVectorInAnotherSpaceIsRefused) {
  const MemorySpace space = GetParam();
  const MemorySpace other =
      space == MemorySpace::kHost ? MemorySpace::kDevice : MemorySpace::kHost;
  std::vector<double> memory(12);
  for (std::size_t i = 0; i < memory.size(); ++i) {
    memory[i] = 4.0 + static_cast<double>(i);
  }
  std::vector<double> elsewhere = {20.0, 21.0, 22.0};
  const std::vector<double> before = memory;
  const std::vector<double> elsewhere_before = elsewhere;
  const auto view = [&](index_t offset, index_t n) {
    return Labelled(memory, space, offset, n);
  };
  EXPECT_EQ(
      imce::SolveTridiagonal(view(0, 2), view(2, 3), view(5, 2),
                             Labelled(elsewhere, other, 0, 3), view(10, 2))
          .code(),
      ErrorCode::kMemoryAccess);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(elsewhere, elsewhere_before);
  EXPECT_EQ(imce::SolveTridiagonal(view(0, 2), view(2, 3), view(5, 2),
                                   view(7, 3), Labelled(elsewhere, other, 0, 2))
                .code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(elsewhere, elsewhere_before);
}

INSTANTIATE_TEST_SUITE_P(Spaces, InSpace, testing::ValuesIn(AllSpaces()),
                         [](const testing::TestParamInfo<MemorySpace>& info) {
                           return SpaceSuffix(info.param);
                         });

// A2: the device solutions agree with the host solutions to 1e-14
// relative, and the device reports the same failures.
TEST(HostAndDevice, SolutionsAgree) {
  if (!kDeviceBuild) {
    return;  // InSpace.DeviceWorkIsRefusedWithoutTheDevice
  }
  for (const TridiagonalCase& c : TridiagonalCases()) {
    SCOPED_TRACE(c.name);
    const Solved host =
        Solve(MemorySpace::kHost, c.lower, c.diagonal, c.upper, c.rhs);
    const Solved device =
        Solve(MemorySpace::kDevice, c.lower, c.diagonal, c.upper, c.rhs);
    ASSERT_TRUE(host.status.ok() && device.status.ok());
    EXPECT_LE(RelativeError(device.x, host.x), kTolerance);
  }
  EXPECT_EQ(Solve(MemorySpace::kDevice, {1.0}, {1.0, 1.0}, {1.0}, {1.0, 2.0})
                .status.code(),
            ErrorCode::kNumerical);
}

}  // namespace
