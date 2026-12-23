// SPDX-License-Identifier: Apache-2.0
// Tests of the batched tridiagonal solve (CTX-F-BANDED A1: the device path
// for batched tridiagonal systems). The parameterised tests run in every
// memory space of foundation.runtime, on contiguous vectors and on vectors
// of stride 3, and compare with the exact solutions of
// structured_reference.h to 1e-13 relative, also for a batch of 6400
// systems (on the device, many concurrent work items); HostAndDevice
// compares the two spaces with each other. In a CPU-only build the device
// cases check that device work is refused as unavailable; the refusals that
// precede device work are checked for every space on host memory labelled
// with the space.
#include "imce/foundation/linalg/batched_tridiagonal.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <string_view>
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
using imce::internal_structured_test::BatchedCase;
using imce::internal_structured_test::BatchedCases;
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

// Solves the batch in `space`, its vectors of `stride`, with a workspace of
// `extra` elements more than needed; expects the coefficients unchanged.
Solved Solve(MemorySpace space, extent_t systems,
             const std::vector<double>& lower,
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
  Solved solved{imce::SolveTridiagonalBatched(systems, l.view, b.view, u.view,
                                              x.view, w.view),
                {}};
  solved.x = Read(x);
  EXPECT_EQ(Bits(Read(l)), Bits(lower));
  EXPECT_EQ(Bits(Read(b)), Bits(diagonal));
  EXPECT_EQ(Bits(Read(u)), Bits(upper));
  static_cast<void>(Read(w));  // checks the gaps
  return solved;
}

// The largest relative error of the systems of `n` rows in `got` against
// `reference` (each system judged on its own scale).
double LargestSystemError(const std::vector<double>& got,
                          const std::vector<double>& reference, std::size_t n) {
  if (got.size() != reference.size()) {
    return std::numeric_limits<double>::infinity();
  }
  double largest = 0.0;
  for (std::size_t first = 0; first < got.size(); first += n) {
    const auto begin = static_cast<std::ptrdiff_t>(first);
    const auto end = static_cast<std::ptrdiff_t>(first + n);
    largest = std::max(
        largest, RelativeError(std::vector<double>(got.begin() + begin,
                                                   got.begin() + end),
                               std::vector<double>(reference.begin() + begin,
                                                   reference.begin() + end)));
  }
  return largest;
}

// `values` repeated `times` times.
std::vector<double> Repeated(const std::vector<double>& values,
                             std::size_t times) {
  std::vector<double> repeated;
  repeated.reserve(values.size() * times);
  for (std::size_t k = 0; k < times; ++k) {
    repeated.insert(repeated.end(), values.begin(), values.end());
  }
  return repeated;
}

// The rows of each system of a case.
std::size_t Rows(const BatchedCase& c) {
  return static_cast<std::size_t>(static_cast<extent_t>(c.rhs.size()) /
                                  c.systems);
}

// The reference case named `name`.
BatchedCase Case(std::string_view name) {
  for (const BatchedCase& c : BatchedCases()) {
    if (std::string_view(c.name) == name) {
      return c;
    }
  }
  ADD_FAILURE() << "no case " << name;
  return BatchedCases().front();
}

class InSpace : public testing::TestWithParam<MemorySpace> {};

TEST_P(InSpace, DeviceWorkIsRefusedWithoutTheDevice) {
  const MemorySpace space = GetParam();
  if (Runs(space)) {
    return;
  }
  // Two systems of two rows: lower {1, 1}, diagonal {4, 5, 4, 5}, upper
  // {2, 2}, rhs {7, 8, 7, 8}, workspace {9, 9}.
  std::vector<double> memory = {1.0, 1.0, 4.0, 5.0, 4.0, 5.0, 2.0,
                                2.0, 7.0, 8.0, 7.0, 8.0, 9.0, 9.0};
  const std::vector<double> before = memory;
  const Status status = imce::SolveTridiagonalBatched(
      2, Labelled(memory, space, 0, 2), Labelled(memory, space, 2, 4),
      Labelled(memory, space, 6, 2), Labelled(memory, space, 8, 4),
      Labelled(memory, space, 12, 2));
  EXPECT_EQ(status.code(), ErrorCode::kUnavailable);
  EXPECT_EQ(memory, before);
}

TEST_P(InSpace, SolutionsMatchTheExactSolutions) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  for (const BatchedCase& c : BatchedCases()) {
    for (const extent_t stride : {1, 3}) {
      for (const std::size_t extra : {0, 2}) {
        SCOPED_TRACE(testing::Message()
                     << c.name << " stride " << stride << " extra " << extra);
        const Solved solved = Solve(space, c.systems, c.lower, c.diagonal,
                                    c.upper, c.rhs, stride, extra);
        ASSERT_TRUE(solved.status.ok()) << solved.status.message();
        // Each system against its own solution.
        EXPECT_LE(LargestSystemError(solved.x, c.solution, Rows(c)),
                  kTolerance);
      }
    }
  }
}

TEST_P(InSpace, ALargeBatchIsSolved) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // The 64 systems of s64_n8 repeated 100 times: 6400 systems.
  constexpr std::size_t kTimes = 100;
  const BatchedCase c = Case("s64_n8");
  ASSERT_EQ(Rows(c), 8U);
  const std::vector<double> expected = Repeated(c.solution, kTimes);
  for (const extent_t stride : {1, 3}) {
    for (const std::size_t extra : {0, 2}) {
      SCOPED_TRACE(testing::Message()
                   << "stride " << stride << " extra " << extra);
      const Solved solved = Solve(
          space, c.systems * static_cast<extent_t>(kTimes),
          Repeated(c.lower, kTimes), Repeated(c.diagonal, kTimes),
          Repeated(c.upper, kTimes), Repeated(c.rhs, kTimes), stride, extra);
      ASSERT_TRUE(solved.status.ok()) << solved.status.message();
      EXPECT_LE(LargestSystemError(solved.x, expected, Rows(c)), kTolerance);
    }
  }
}

TEST_P(InSpace, EmptyBatchesAreSolved) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  EXPECT_TRUE(Solve(space, 0, {}, {}, {}, {}).status.ok());
  // Three systems of no rows.
  EXPECT_TRUE(Solve(space, 3, {}, {}, {}, {}).status.ok());
}

TEST_P(InSpace, AFailingSystemLeavesTheOthersSolved) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // Three systems of two rows; the second is singular ([[1, 1], [1, 1]]).
  // The first and third, [[4, 1], [1, 4]] x = [5, 5], give x = [1, 1].
  const Solved solved =
      Solve(space, 3, {1.0, 1.0, 1.0}, {4.0, 4.0, 1.0, 1.0, 4.0, 4.0},
            {1.0, 1.0, 1.0}, {5.0, 5.0, 1.0, 2.0, 5.0, 5.0});
  EXPECT_EQ(solved.status.code(), ErrorCode::kNumerical);
  ASSERT_EQ(solved.x.size(), 6U);
  EXPECT_EQ(solved.x[0], 1.0);
  EXPECT_EQ(solved.x[1], 1.0);
  EXPECT_EQ(solved.x[4], 1.0);
  EXPECT_EQ(solved.x[5], 1.0);
}

TEST_P(InSpace, AZeroOrNonFinitePivotIsANumericalError) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // b_0 = 0 in the second of two systems.
  EXPECT_EQ(Solve(space, 2, {}, {1.0, 0.0}, {}, {1.0, 1.0}).status.code(),
            ErrorCode::kNumerical);
  // Row 1 of the only system: [[1, 1], [1, 1]].
  EXPECT_EQ(Solve(space, 1, {1.0}, {1.0, 1.0}, {1.0}, {1.0, 2.0}).status.code(),
            ErrorCode::kNumerical);
  // [[0, 1], [1, 0]] is regular, but b_0 = 0: no rows are interchanged.
  EXPECT_EQ(Solve(space, 1, {1.0}, {0.0, 0.0}, {1.0}, {1.0, 2.0}).status.code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(Solve(space, 1, {}, {kInfinity}, {}, {1.0}).status.code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(
      Solve(space, 1, {kNaN}, {4.0, 4.0}, {1.0}, {1.0, 1.0}).status.code(),
      ErrorCode::kNumerical);
}

TEST_P(InSpace, ASolutionThatIsNotFiniteIsANumericalError) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  EXPECT_EQ(Solve(space, 2, {}, {1.0, 1e-10}, {}, {1.0, 1e308}).status.code(),
            ErrorCode::kNumerical);
  EXPECT_EQ(
      Solve(space, 1, {1.0}, {4.0, 4.0}, {1.0}, {kInfinity, 1.0}).status.code(),
      ErrorCode::kNumerical);
  EXPECT_EQ(
      Solve(space, 1, {1.0}, {4.0, 4.0}, {1.0}, {1.0, kNaN}).status.code(),
      ErrorCode::kNumerical);
}

TEST_P(InSpace, IntermediateValuesDoNotOverflow) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // [[1, 0], [-1, 2]] x = [s, s] with s = 1e308: x = [s, s] exactly,
  // although s + s overflows.
  constexpr double kLarge = 1e308;
  const Solved solved =
      Solve(space, 1, {-1.0}, {1.0, 2.0}, {0.0}, {kLarge, kLarge});
  ASSERT_TRUE(solved.status.ok()) << solved.status.message();
  EXPECT_EQ(solved.x, (std::vector<double>{kLarge, kLarge}));
}

TEST_P(InSpace, CoefficientsMayShareMemory) {
  const MemorySpace space = GetParam();
  if (!Runs(space)) {
    return;  // DeviceWorkIsRefusedWithoutTheDevice
  }
  // Two systems [[2, 1], [1, 2]] x = [3, 3] whose lower and upper entries
  // are one vector: x = [1, 1] for each.
  const auto off = PlaceVector(space, {1.0, 1.0});
  const auto b = PlaceVector(space, {2.0, 2.0, 2.0, 2.0});
  const auto x = PlaceVector(space, {3.0, 3.0, 3.0, 3.0});
  const auto w = PlaceVector(space, {0.0, 0.0});
  ASSERT_TRUE(imce::SolveTridiagonalBatched(2, off.view, b.view, off.view,
                                            x.view, w.view)
                  .ok());
  EXPECT_EQ(Read(x), (std::vector<double>{1.0, 1.0, 1.0, 1.0}));
  EXPECT_EQ(Read(off), (std::vector<double>{1.0, 1.0}));
  EXPECT_EQ(Read(b), (std::vector<double>{2.0, 2.0, 2.0, 2.0}));
}

TEST_P(InSpace, SizesOtherThanTheSystemsAreRefused) {
  const MemorySpace space = GetParam();
  std::vector<double> memory = Distinct(64);
  const std::vector<double> before = memory;
  // Two systems of three rows: lower and upper of 4, diagonal and rhs of 6,
  // workspace of at least 4.
  const auto solve = [&](extent_t systems, index_t lower, index_t diagonal,
                         index_t upper, index_t rhs, index_t workspace) {
    const ErrorCode code = imce::SolveTridiagonalBatched(
                               systems, Labelled(memory, space, 0, lower),
                               Labelled(memory, space, 8, diagonal),
                               Labelled(memory, space, 16, upper),
                               Labelled(memory, space, 24, rhs),
                               Labelled(memory, space, 32, workspace))
                               .code();
    EXPECT_EQ(memory, before);
    return code;
  };
  EXPECT_EQ(solve(2, 4, 7, 4, 7, 4), ErrorCode::kShape);  // not a multiple
  // 7 diagonal entries for 2 systems, the other sizes 7 - 2 = 5 as the
  // checks after divisibility would accept: only the divisibility is wrong.
  EXPECT_EQ(solve(2, 5, 7, 5, 7, 5), ErrorCode::kShape);
  EXPECT_EQ(solve(2, 3, 6, 4, 6, 4), ErrorCode::kShape);
  EXPECT_EQ(solve(2, 4, 6, 5, 6, 4), ErrorCode::kShape);
  EXPECT_EQ(solve(2, 4, 6, 4, 5, 4), ErrorCode::kShape);
  EXPECT_EQ(solve(2, 4, 6, 4, 6, 3), ErrorCode::kShape);
  EXPECT_EQ(solve(0, 0, 1, 0, 1, 0), ErrorCode::kShape);  // no systems
  EXPECT_EQ(solve(-1, 4, 6, 4, 6, 4), ErrorCode::kInvalidArgument);
}

TEST_P(InSpace, ARightHandSideOrWorkspaceSharingMemoryIsRefused) {
  const MemorySpace space = GetParam();
  // One system of three rows: lower [0, 2), diagonal [5, 8), upper
  // [11, 13), rhs [16, 19), workspace [22, 24); each refused case overlaps
  // one other argument only.
  std::vector<double> memory = Distinct(26);
  const std::vector<double> before = memory;
  const auto view = [&](index_t offset, index_t n) {
    return Labelled(memory, space, offset, n);
  };
  const auto solve = [&](const VectorView& rhs, const VectorView& workspace) {
    const ErrorCode code =
        imce::SolveTridiagonalBatched(1, view(0, 2), view(5, 3), view(11, 2),
                                      rhs, workspace)
            .code();
    EXPECT_EQ(memory, before);
    return code;
  };
  const VectorView rhs = view(16, 3);
  const VectorView workspace = view(22, 2);
  EXPECT_EQ(solve(view(5, 3), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(view(0, 3), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(view(10, 3), workspace), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(1, 2)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(7, 2)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(12, 2)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(17, 2)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(solve(rhs, view(16, 2)), ErrorCode::kInvalidArgument);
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
  EXPECT_EQ(imce::SolveTridiagonalBatched(1, view(0, 1), view(1, 2), view(3, 1),
                                          Labelled(elsewhere, other, 0, 2),
                                          view(8, 1))
                .code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(memory, before);
  EXPECT_EQ(elsewhere, elsewhere_before);
  EXPECT_EQ(imce::SolveTridiagonalBatched(1, view(0, 1), view(1, 2), view(3, 1),
                                          view(5, 2),
                                          Labelled(elsewhere, other, 0, 1))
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
  for (const BatchedCase& c : BatchedCases()) {
    SCOPED_TRACE(c.name);
    const Solved host = Solve(MemorySpace::kHost, c.systems, c.lower,
                              c.diagonal, c.upper, c.rhs);
    const Solved device = Solve(MemorySpace::kDevice, c.systems, c.lower,
                                c.diagonal, c.upper, c.rhs);
    ASSERT_TRUE(host.status.ok() && device.status.ok());
    EXPECT_LE(LargestSystemError(device.x, host.x, Rows(c)), kTolerance);
  }
  EXPECT_EQ(Solve(MemorySpace::kDevice, 1, {1.0}, {1.0, 1.0}, {1.0}, {1.0, 2.0})
                .status.code(),
            ErrorCode::kNumerical);
}

}  // namespace
