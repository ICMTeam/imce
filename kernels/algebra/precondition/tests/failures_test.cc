// SPDX-License-Identifier: Apache-2.0
// Matrices for which a preconditioner is not defined (CTX-K-PRECOND): each
// failure by name, with ErrorCode::kNumerical and the report naming the
// failure, the first row (column for the approximate inverse) where it
// occurs and 0 entries, for float and double. All values are small
// integers, so every pivot below is exact in both types:
// - Jacobi and SSOR: a stored zero diagonal entry and a diagonal entry not
//   stored (kZeroDiagonal), the earlier of two such rows reported;
// - block Jacobi: a singular block [[1, 2], [2, 4]] at rows 2-3, whose
//   partial pivoting leaves 2 - (1/2) 4 = 0 at step 1 (row 3), and a block
//   whose first column is zero (row 2) (kZeroPivot);
// - ILU(0): [[1, 1], [1, 1]] (u_11 = 1 - 1 = 0, row 1), a first row with
//   no stored diagonal and one with a stored zero (row 0) (kZeroPivot);
// - ILUT: [[1, 1], [1, 1]] (row 1), and [[1, 0], [1, 0]] with (1, 1) not
//   stored and no fill reaching it (row 1) (kZeroPivot);
// - IC(0): [[1, 2], [2, 1]] (pivot 1 - 4 < 0, row 1), [[1, 1], [1, 1]]
//   (pivot exactly 0, row 1), a_00 = -1 (row 0) and a second row with no
//   stored diagonal (row 1) (kNonPositivePivot);
// - sparse approximate inverse: [[2, 0], [0, 0]] with (1, 1) stored as 0
//   (column 1's problem is [0]) and [[1, 1], [0, 0]] with (1, 1) stored as
//   0 (column 1's problem [[1, 1], [0, 0]] has rank 1: its second
//   Householder column is exactly 0) (kRankDeficient, column 1).
// The same call with a null report gives the same status (code and
// message), for every case.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/approximate_inverse.h"
#include "imce/kernels/algebra/incomplete_factorization.h"
#include "imce/kernels/algebra/precondition.h"
#include "precondition_test_support.h"

namespace imce {
namespace {

using precondition_test::Csr;
using precondition_test::Entry;

template <class T>
class Failures : public ::testing::Test {};
using Scalars = ::testing::Types<float, double>;
TYPED_TEST_SUITE(Failures, Scalars);

// The check of one failure: the status and the report; then the same call
// with no report, which must return the same status.
template <class Make>
void ExpectFailure(const Make& make, PreconditionerFailure failure, index_t row,
                   const std::string& what) {
  PreconditionerReport report{PreconditionerFailure::kNone, 99, 99};
  const auto made = make(&report);
  ASSERT_FALSE(made.ok()) << what;
  EXPECT_EQ(made.status().code(), ErrorCode::kNumerical) << what;
  EXPECT_EQ(report.failure, failure) << what;
  EXPECT_EQ(report.row, row) << what;
  EXPECT_EQ(report.entries, 0) << what;
  const auto bare = make(nullptr);
  ASSERT_FALSE(bare.ok()) << what;
  EXPECT_EQ(bare.status().code(), made.status().code()) << what;
  EXPECT_EQ(bare.status().message(), made.status().message()) << what;
}

// Row 1 stores a zero diagonal, row 2 stores none.
std::vector<Entry> ZeroDiagonals() {
  return {{0, 0, 2.0}, {0, 1, 1.0}, {1, 0, 1.0},
          {1, 1, 0.0}, {1, 2, 1.0}, {2, 1, 1.0}};
}

// Row 0 stores no diagonal.
std::vector<Entry> NoFirstDiagonal() {
  return {{0, 1, 1.0}, {1, 0, 1.0}, {1, 1, 3.0}};
}

TYPED_TEST(Failures, JacobiZeroDiagonal) {
  using T = TypeParam;
  const CsrMatrix<T> a = Csr<T>(3, 3, ZeroDiagonals());
  ExpectFailure([&](PreconditionerReport* r) { return MakeJacobi<T>(a, r); },
                PreconditionerFailure::kZeroDiagonal, 1, "stored zero");
  const CsrMatrix<T> b = Csr<T>(2, 2, NoFirstDiagonal());
  ExpectFailure([&](PreconditionerReport* r) { return MakeJacobi<T>(b, r); },
                PreconditionerFailure::kZeroDiagonal, 0, "not stored");
}

TYPED_TEST(Failures, SsorZeroDiagonal) {
  using T = TypeParam;
  const CsrMatrix<T> a = Csr<T>(3, 3, ZeroDiagonals());
  ExpectFailure(
      [&](PreconditionerReport* r) {
        return MakeSsor<T>(a, SsorOptions<T>{T{1}}, r);
      },
      PreconditionerFailure::kZeroDiagonal, 1, "stored zero");
  const CsrMatrix<T> b = Csr<T>(2, 2, NoFirstDiagonal());
  ExpectFailure(
      [&](PreconditionerReport* r) {
        return MakeSsor<T>(b, SsorOptions<T>{T{1}}, r);
      },
      PreconditionerFailure::kZeroDiagonal, 0, "not stored");
}

TYPED_TEST(Failures, BlockJacobiZeroPivot) {
  using T = TypeParam;
  // Blocks of order 2: [[2, 0], [0, 2]] and [[1, 2], [2, 4]].
  const CsrMatrix<T> a = Csr<T>(4, 4,
                                {{0, 0, 2.0},
                                 {0, 2, 1.0},
                                 {1, 1, 2.0},
                                 {2, 2, 1.0},
                                 {2, 3, 2.0},
                                 {3, 0, 5.0},
                                 {3, 2, 2.0},
                                 {3, 3, 4.0}});
  ExpectFailure(
      [&](PreconditionerReport* r) {
        return MakeBlockJacobi<T>(a, BlockJacobiOptions{2}, r);
      },
      PreconditionerFailure::kZeroPivot, 3, "singular block");
  // The second block's first column is zero (entries outside the block
  // are not part of it).
  const CsrMatrix<T> b = Csr<T>(
      4, 4, {{0, 0, 2.0}, {1, 1, 2.0}, {2, 0, 7.0}, {2, 3, 1.0}, {3, 3, 1.0}});
  ExpectFailure(
      [&](PreconditionerReport* r) {
        return MakeBlockJacobi<T>(b, BlockJacobiOptions{2}, r);
      },
      PreconditionerFailure::kZeroPivot, 2, "zero column");
}

TYPED_TEST(Failures, Ilu0ZeroPivot) {
  using T = TypeParam;
  const CsrMatrix<T> a =
      Csr<T>(2, 2, {{0, 0, 1.0}, {0, 1, 1.0}, {1, 0, 1.0}, {1, 1, 1.0}});
  ExpectFailure([&](PreconditionerReport* r) { return MakeIlu0<T>(a, r); },
                PreconditionerFailure::kZeroPivot, 1, "u_11 = 0");
  const CsrMatrix<T> b = Csr<T>(2, 2, NoFirstDiagonal());
  ExpectFailure([&](PreconditionerReport* r) { return MakeIlu0<T>(b, r); },
                PreconditionerFailure::kZeroPivot, 0, "not stored");
  const CsrMatrix<T> c =
      Csr<T>(2, 2, {{0, 0, 0.0}, {0, 1, 1.0}, {1, 0, 1.0}, {1, 1, 1.0}});
  ExpectFailure([&](PreconditionerReport* r) { return MakeIlu0<T>(c, r); },
                PreconditionerFailure::kZeroPivot, 0, "stored zero");
}

TYPED_TEST(Failures, IlutZeroPivot) {
  using T = TypeParam;
  const CsrMatrix<T> a =
      Csr<T>(2, 2, {{0, 0, 1.0}, {0, 1, 1.0}, {1, 0, 1.0}, {1, 1, 1.0}});
  ExpectFailure(
      [&](PreconditionerReport* r) {
        return MakeIlut<T>(a, IlutOptions<T>{T{0}, 1}, r);
      },
      PreconditionerFailure::kZeroPivot, 1, "u_11 = 0");
  const CsrMatrix<T> b = Csr<T>(2, 2, {{0, 0, 1.0}, {1, 0, 1.0}});
  ExpectFailure(
      [&](PreconditionerReport* r) {
        return MakeIlut<T>(b, IlutOptions<T>{T{0}, 1}, r);
      },
      PreconditionerFailure::kZeroPivot, 1, "not stored");
}

TYPED_TEST(Failures, Ic0NonPositivePivot) {
  using T = TypeParam;
  const CsrMatrix<T> a =
      Csr<T>(2, 2, {{0, 0, 1.0}, {0, 1, 2.0}, {1, 0, 2.0}, {1, 1, 1.0}});
  ExpectFailure([&](PreconditionerReport* r) { return MakeIc0<T>(a, r); },
                PreconditionerFailure::kNonPositivePivot, 1, "negative");
  const CsrMatrix<T> b =
      Csr<T>(2, 2, {{0, 0, 1.0}, {0, 1, 1.0}, {1, 0, 1.0}, {1, 1, 1.0}});
  ExpectFailure([&](PreconditionerReport* r) { return MakeIc0<T>(b, r); },
                PreconditionerFailure::kNonPositivePivot, 1, "zero");
  const CsrMatrix<T> c = Csr<T>(2, 2, {{0, 0, -1.0}, {1, 1, 1.0}});
  ExpectFailure([&](PreconditionerReport* r) { return MakeIc0<T>(c, r); },
                PreconditionerFailure::kNonPositivePivot, 0, "a_00 < 0");
  const CsrMatrix<T> d = Csr<T>(2, 2, {{0, 0, 4.0}, {0, 1, 1.0}, {1, 0, 1.0}});
  ExpectFailure([&](PreconditionerReport* r) { return MakeIc0<T>(d, r); },
                PreconditionerFailure::kNonPositivePivot, 1, "not stored");
}

TYPED_TEST(Failures, SparseApproximateInverseRankDeficient) {
  using T = TypeParam;
  const CsrMatrix<T> a = Csr<T>(2, 2, {{0, 0, 2.0}, {1, 1, 0.0}});
  ExpectFailure(
      [&](PreconditionerReport* r) {
        return MakeSparseApproximateInverse<T>(a, r);
      },
      PreconditionerFailure::kRankDeficient, 1, "zero column");
  const CsrMatrix<T> b = Csr<T>(2, 2, {{0, 0, 1.0}, {0, 1, 1.0}, {1, 1, 0.0}});
  ExpectFailure(
      [&](PreconditionerReport* r) {
        return MakeSparseApproximateInverse<T>(b, r);
      },
      PreconditionerFailure::kRankDeficient, 1, "rank 1");
}

}  // namespace
}  // namespace imce
