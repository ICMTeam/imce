// SPDX-License-Identifier: Apache-2.0
// SolveDense: solutions against systems whose exact solution is known (the
// right-hand side is the exact product of the matrix and that solution),
// the factors it leaves, the refusals before any work (which leave
// everything unchanged and charge nothing) and the numerical failures
// (which charge the solve).
#include "imce/kernels/algebra/dense.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <vector>

#include "algebra_test_support.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/work.h"

namespace imce {
namespace {

using algebra_test::AsDevice;
using algebra_test::MakeMatrix;
using algebra_test::MakeVector;
using algebra_test::RelativeError;
using algebra_test::Rows;
using algebra_test::SameWork;
using algebra_test::Values;

struct System {
  std::vector<std::vector<double>> a;
  std::vector<double> x;  // the exact solution
  std::vector<double> b;  // a x, exact in double (small integers)
};

// Small integer systems, so that b = A x is exact; the solution is then
// compared to 1e-14 relative (CODING_STANDARD 3.11): with at most five
// unknowns each element takes a few dozen roundings of 1.1e-16, and these
// well-conditioned systems do not amplify them past that margin.
std::vector<System> Systems() {
  return {
      {{{4.0}}, {-2.5}, {-10.0}},
      {{{0.0, 1.0}, {1.0, 0.0}}, {3.0, 5.0}, {5.0, 3.0}},
      {{{2.0, 1.0, 1.0}, {4.0, -6.0, 0.0}, {-2.0, 7.0, 2.0}},
       {1.0, 2.0, 3.0},
       {7.0, -8.0, 18.0}},
      {{{1.0, 2.0, 0.0, 3.0},
        {2.0, -1.0, 4.0, 0.0},
        {0.0, 5.0, -2.0, 1.0},
        {3.0, 0.0, 1.0, -4.0}},
       {1.0, -1.0, 2.0, 0.5},
       {0.5, 11.0, -8.5, 3.0}},
      {{{10.0, -1.0, 2.0, 0.0, 0.0},
        {-1.0, 11.0, -1.0, 3.0, 0.0},
        {2.0, -1.0, 10.0, -1.0, 1.0},
        {0.0, 3.0, -1.0, 8.0, -2.0},
        {0.0, 0.0, 1.0, -2.0, 9.0}},
       {1.0, 2.0, -1.0, 1.0, 3.0},
       {6.0, 25.0, -8.0, 9.0, 24.0}},
  };
}

TEST(SolveDense, SolutionsMatchTheExactOnes) {
  for (const System& system : Systems()) {
    for (const bool by_rows : {false, true}) {
      algebra_test::HostMatrix a =
          by_rows ? MakeMatrix(system.a, LayoutRight{}) : MakeMatrix(system.a);
      algebra_test::HostVector b = MakeVector(system.b);
      AlgebraWork work;
      ASSERT_TRUE(SolveDense(a.view(), b.view(), work).ok());
      EXPECT_LE(RelativeError(Values(b.view()), system.x), 1e-14)
          << "n = " << system.x.size() << (by_rows ? ", by rows" : "");
      EXPECT_EQ(work.linear_solves, 1);
      EXPECT_EQ(work.linear_unknowns,
                static_cast<std::int64_t>(system.x.size()));
    }
  }
}

TEST(SolveDense, PivotsOnTheLargestMagnitude) {
  // Column 0 holds 2 and 4: rows are swapped, the multiplier is 1/2 and
  // the upper factor is [[4, 3], [0, 1 - 3/2]]; all exact.
  algebra_test::HostMatrix a = MakeMatrix({{2.0, 1.0}, {4.0, 3.0}});
  algebra_test::HostVector b = MakeVector({4.0, 10.0});  // x = (1, 2)
  AlgebraWork work;
  ASSERT_TRUE(SolveDense(a.view(), b.view(), work).ok());
  EXPECT_EQ(Values(b.view()), (std::vector<double>{1.0, 2.0}));
  EXPECT_EQ(Rows(a.view()),
            (std::vector<std::vector<double>>{{4.0, 3.0}, {0.5, -0.5}}));
}

TEST(SolveDense, KeepsTheFirstOfEqualMagnitudes) {
  // |1| = |-1| in column 0: no swap; the multiplier is -1.
  algebra_test::HostMatrix a = MakeMatrix({{1.0, 1.0}, {-1.0, 1.0}});
  algebra_test::HostVector b = MakeVector({3.0, 1.0});  // x = (1, 2)
  AlgebraWork work;
  ASSERT_TRUE(SolveDense(a.view(), b.view(), work).ok());
  EXPECT_EQ(Values(b.view()), (std::vector<double>{1.0, 2.0}));
  EXPECT_EQ(Rows(a.view()),
            (std::vector<std::vector<double>>{{1.0, 1.0}, {-1.0, 2.0}}));
}

TEST(SolveDense, ComparesMagnitudesNotSignedValues) {
  // Column 0 holds 1 and -3: -3 has the larger magnitude (a signed
  // comparison would keep 1), so the rows are swapped.
  algebra_test::HostMatrix a = MakeMatrix({{1.0, 1.0}, {-3.0, 1.0}});
  algebra_test::HostVector b = MakeVector({3.0, -1.0});  // x = (1, 2)
  AlgebraWork work;
  ASSERT_TRUE(SolveDense(a.view(), b.view(), work).ok());
  EXPECT_LE(RelativeError(Values(b.view()), {1.0, 2.0}), 1e-15);
  EXPECT_EQ(a.view()(0, 0), -3.0);
  EXPECT_EQ(a.view()(0, 1), 1.0);
}

TEST(SolveDense, ARoundedSingularMatrixIsSolvedAsDocumented) {
  // [[1, 2, 3], [4, 5, 6], [7, 8, 9]] is singular, but its rounded
  // elimination leaves a last pivot that is not exactly zero; dense.h
  // states that such a matrix is solved (with a large, inaccurate result).
  algebra_test::HostMatrix a =
      MakeMatrix({{1.0, 2.0, 3.0}, {4.0, 5.0, 6.0}, {7.0, 8.0, 9.0}});
  algebra_test::HostVector b = MakeVector({1.0, 2.0, 3.0});
  AlgebraWork work;
  EXPECT_TRUE(SolveDense(a.view(), b.view(), work).ok());
  EXPECT_EQ(work.linear_solves, 1);
}

TEST(SolveDense, AnEmptySystemIsSolvedAndCharged) {
  algebra_test::HostMatrix a = MakeMatrix({});
  algebra_test::HostVector b = MakeVector({});
  AlgebraWork work;
  EXPECT_TRUE(SolveDense(a.view(), b.view(), work).ok());
  EXPECT_EQ(work.linear_solves, 1);
  EXPECT_EQ(work.linear_unknowns, 0);
}

// A refusal before any work: the code, and matrix, right-hand side and
// work all unchanged.
void ExpectRefused(const MatrixView& a, const VectorView& b, ErrorCode code,
                   const MatrixView& host_a, const VectorView& host_b) {
  const auto rows = Rows(host_a);
  const auto values = Values(host_b);
  AlgebraWork work;
  work.linear_solves = 7;
  const AlgebraWork before = work;
  EXPECT_EQ(SolveDense(a, b, work).code(), code);
  EXPECT_TRUE(SameWork(work, before));
  EXPECT_EQ(Rows(host_a), rows);
  EXPECT_EQ(Values(host_b), values);
}

TEST(SolveDense, RefusesWrongShapes) {
  algebra_test::HostMatrix wide =
      MakeMatrix({{1.0, 2.0, 3.0}, {4.0, 5.0, 6.0}});
  algebra_test::HostMatrix square = MakeMatrix({{1.0, 2.0}, {3.0, 5.0}});
  algebra_test::HostVector two = MakeVector({1.0, 2.0});
  algebra_test::HostVector three = MakeVector({1.0, 2.0, 3.0});
  ExpectRefused(wide.view(), two.view(), ErrorCode::kShape, wide.view(),
                two.view());
  ExpectRefused(wide.view(), three.view(), ErrorCode::kShape, wide.view(),
                three.view());
  ExpectRefused(square.view(), three.view(), ErrorCode::kShape, square.view(),
                three.view());
}

TEST(SolveDense, RefusesDeviceMemory) {
  algebra_test::HostMatrix a = MakeMatrix({{1.0, 2.0}, {3.0, 5.0}});
  algebra_test::HostVector b = MakeVector({1.0, 2.0});
  ExpectRefused(AsDevice(a.view()), b.view(), ErrorCode::kMemoryAccess,
                a.view(), b.view());
  ExpectRefused(a.view(), AsDevice(b.view()), ErrorCode::kMemoryAccess,
                a.view(), b.view());
}

TEST(SolveDense, RefusesAMatrixSharingMemoryWithTheRightHandSide) {
  algebra_test::HostMatrix a = MakeMatrix({{1.0, 2.0}, {3.0, 5.0}});
  // The right-hand side is the second column of the matrix.
  const View<double> column(a.view().data() + 2, 2, MemorySpace::kHost);
  Result<VectorView> b =
      MakeArrayView(column, *MakeLayout(*MakeExtents(2), LayoutLeft{}));
  ASSERT_TRUE(b.ok());
  ExpectRefused(a.view(), *b, ErrorCode::kInvalidArgument, a.view(), *b);
}

// A failure after the checks: kNumerical, and the solve is charged.
void ExpectNumerical(const std::vector<std::vector<double>>& rows,
                     const std::vector<double>& rhs) {
  algebra_test::HostMatrix a = MakeMatrix(rows);
  algebra_test::HostVector b = MakeVector(rhs);
  AlgebraWork work;
  EXPECT_EQ(SolveDense(a.view(), b.view(), work).code(), ErrorCode::kNumerical);
  EXPECT_EQ(work.linear_solves, 1);
  EXPECT_EQ(work.linear_unknowns, static_cast<std::int64_t>(rhs.size()));
}

TEST(SolveDense, ASingularMatrixIsANumericalError) {
  ExpectNumerical({{0.0}}, {1.0});
  ExpectNumerical({{1.0, 2.0}, {2.0, 4.0}}, {1.0, 2.0});
  // Row 0 is half of row 1: after the first column the rows are
  // (0, 0, 0) and (0, -2, -2), and the last pivot is exactly 0.
  ExpectNumerical({{1.0, 2.0, 3.0}, {2.0, 4.0, 6.0}, {1.0, 0.0, 1.0}},
                  {1.0, 2.0, 3.0});
  ExpectNumerical({{0.0, 0.0}, {0.0, 0.0}}, {0.0, 0.0});
}

TEST(SolveDense, AValueThatIsNotFiniteIsANumericalError) {
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  ExpectNumerical({{nan, 1.0}, {1.0, 2.0}}, {1.0, 2.0});  // a NaN pivot
  ExpectNumerical({{1.0, 1.0}, {nan, 2.0}}, {1.0, 2.0});  // below it
  ExpectNumerical({{inf, 1.0}, {1.0, 2.0}}, {1.0, 2.0});
  ExpectNumerical({{1.0, inf}, {1.0, 2.0}}, {1.0, 2.0});  // a later column
  ExpectNumerical({{1.0, 0.0}, {0.0, 1.0}}, {inf, 1.0});  // the right side
  ExpectNumerical({{1.0, 0.0}, {0.0, 1.0}}, {1.0, nan});
}

TEST(SolveDense, ASolutionThatOverflowsIsANumericalError) {
  ExpectNumerical({{1e-300}}, {1e300});
  ExpectNumerical({{1.0, 0.0}, {0.0, 1e-200}}, {1.0, 1e200});
}

}  // namespace
}  // namespace imce
