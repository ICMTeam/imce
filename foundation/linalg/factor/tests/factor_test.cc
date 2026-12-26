// SPDX-License-Identifier: Apache-2.0
// The accuracy tests of foundation/linalg/factor (CTX-F-FACTOR) on the IMCE
// implementation (host): exact factors of small integer and dyadic data,
// closed-form singular values and eigenvalues, exact least-squares
// solutions of matrices with orthogonal columns or rows, exact
// determinants and inverses, and the backward-error bounds below on
// pseudo-random data, for float and double. The singular and indefinite
// reports are tested on matrices that are singular or indefinite in exact
// arithmetic and at the threshold itself.
//
// Bounds (u the unit roundoff, n the largest extent, norms Frobenius):
//   solves (LU, Cholesky, LDLT, inverse)  ||A X - B|| / (||A|| ||X|| + ||B||)
//                                         <= 10 n u
//   QR                                    ||A P - Q R|| <= 20 n u ||A||,
//                                         ||Q^T Q - I|| <= 20 n u
//   singular values, symmetric eigenvalues |computed - exact| <= 20 n u s,
//                                         s the largest exact value
//   singular vectors, eigenvectors        residual <= 20 n u ||A||,
//                                         orthogonality <= 20 n u
//   general eigenvalues                   |computed - exact| <= 50 n u k ||A||
//                                         (k a bound on the condition of
//                                         the eigenvector basis)
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "factor_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/dense_factor.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce::internal_factor_test {
namespace {

template <class T>
class Factor : public ::testing::Test {
 protected:
  void SetUp() override { SelectHost(FactorProvider::kImce); }
};

using Types = ::testing::Types<float, double>;
TYPED_TEST_SUITE(Factor, Types);

constexpr LD kPi = std::numbers::pi_v<LD>;

// -------------------------------------------------------------- data

// L unit lower with multipliers in {-1/2, -1/4, 0, 1/4, 1/2}, U upper with
// small integers and a diagonal of powers of two, and the row permutation
// pi: A(r, :) = (L U)(pi[r], :). Every step of the elimination is exact in
// float and double, and partial pivoting picks the row of L U row k at
// step k (every other candidate is at most half of it).
struct LuData {
  Ref l;
  Ref u;
  std::vector<index_t> pi;
  Ref a;
};

LuData MakeLuData(index_t n) {
  LuData d{Identity(n), Ref(n, n), {}, Ref(n, n)};
  const LD diag[] = {1, -2, 4, -1, 2, -4};
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = 0; i < n; ++i) {
      if (i > j) {
        d.l(i, j) = static_cast<LD>((((i * 7) + (j * 3)) % 5) - 2) / 4;
      } else if (i < j) {
        d.u(i, j) = static_cast<LD>((((i * 5) + (j * 11)) % 9) - 4);
      } else {
        d.u(i, j) = diag[i % 6];
      }
    }
  }
  for (index_t r = 0; r < n; ++r) {
    d.pi.push_back((r * 5 + 3) % n);  // a permutation for n coprime to 5
  }
  const Ref lu = Multiply(d.l, d.u);
  for (index_t r = 0; r < n; ++r) {
    for (index_t j = 0; j < n; ++j) {
      d.a(r, j) = lu(d.pi[static_cast<std::size_t>(r)], j);
    }
  }
  return d;
}

// The interchanges partial pivoting makes on MakeLuData(): at step k the
// row holding L U row k.
std::vector<index_t> ExpectedPivots(const std::vector<index_t>& pi) {
  std::vector<index_t> cur = pi;
  std::vector<index_t> pivots;
  for (std::size_t k = 0; k < cur.size(); ++k) {
    std::size_t r = k;
    while (cur[r] != static_cast<index_t>(k)) {
      ++r;
    }
    pivots.push_back(static_cast<index_t>(r));
    std::swap(cur[k], cur[r]);
  }
  return pivots;
}

// The sign of the permutation pi (by its inversions).
LD PermutationSign(const std::vector<index_t>& pi) {
  int inversions = 0;
  for (std::size_t i = 0; i < pi.size(); ++i) {
    for (std::size_t j = i + 1; j < pi.size(); ++j) {
      inversions += pi[i] > pi[j] ? 1 : 0;
    }
  }
  return inversions % 2 == 0 ? 1 : -1;
}

Ref RandomMatrix(index_t m, index_t n, std::uint64_t seed) {
  Draw draw(seed);
  Ref a(m, n);
  for (auto& x : a.v) {
    x = draw.Next();
  }
  return a;
}

// A host matrix of T from a list of rows.
template <class T>
Mat<T> FromRows(const std::vector<std::vector<LD>>& rows, index_t pad = 1) {
  const auto m = static_cast<index_t>(rows.size());
  const auto n = m == 0 ? index_t{0} : static_cast<index_t>(rows[0].size());
  Ref r(m, n);
  for (index_t i = 0; i < m; ++i) {
    for (index_t j = 0; j < n; ++j) {
      r(i, j) = rows[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
    }
  }
  return Mat<T>::FromRef(r, pad);
}

// The upper triangle of the first rows of a factor (zero below).
template <class T>
Ref UpperPart(const Mat<T>& f, index_t rows) {
  Ref r(rows, f.cols());
  for (index_t j = 0; j < f.cols(); ++j) {
    for (index_t i = 0; i <= std::min(j, rows - 1); ++i) {
      r(i, j) = static_cast<LD>(f(i, j));
    }
  }
  return r;
}

// Q (m x m) of a QR factor, by QrApplyQ on the identity.
template <class T>
Ref FormQ(Mat<T>& qr, Vec<T>& tau) {
  Mat<T> q = Mat<T>::FromRef(Identity(qr.rows()), 1);
  EXPECT_TRUE(
      QrApplyQ<T>(QrOperation::kQ, qr.View(), tau.View(), q.View()).ok());
  return q.ToRef();
}

// --------------------------------------------------------------------- LU

TYPED_TEST(Factor, LuGivesTheExactFactorOfDyadicData) {
  using T = TypeParam;
  for (const index_t n : {1, 2, 3, 4, 6, 7}) {
    const LuData d = MakeLuData(n);
    Mat<T> a = Mat<T>::FromRef(d.a, 2);
    Vec<index_t> pivots(n, 2, -7);
    ASSERT_TRUE(LuFactor<T>(a.View(), pivots.View()).ok()) << n;
    const std::vector<index_t> want = ExpectedPivots(d.pi);
    for (index_t k = 0; k < n; ++k) {
      EXPECT_EQ(pivots[k], want[static_cast<std::size_t>(k)]) << n << " " << k;
      if (k + 1 < n) {
        EXPECT_EQ(pivots.data()[static_cast<std::size_t>((2 * k) + 1)], -7);
      }
      for (index_t i = 0; i < n; ++i) {
        const LD expected = i > k ? d.l(i, k) : d.u(i, k);
        EXPECT_EQ(static_cast<LD>(a(i, k)), expected) << n << " " << i << k;
      }
      EXPECT_TRUE(std::isnan(a(n, k)) && std::isnan(a(n + 1, k)));
    }
  }
}

TYPED_TEST(Factor, LuSolveRecoversAnIntegerSolution) {
  using T = TypeParam;
  const index_t n = 7;
  const LuData d = MakeLuData(n);
  Ref x(n, 2);
  for (index_t i = 0; i < n; ++i) {
    x(i, 0) = static_cast<LD>((i % 5) - 2);
    x(i, 1) = static_cast<LD>(((3 * i) % 7) - 3);
  }
  Mat<T> a = Mat<T>::FromRef(d.a);
  Mat<T> b = Mat<T>::FromRef(Multiply(d.a, x), 1);
  Vec<index_t> pivots(n);
  ASSERT_TRUE(LuFactor<T>(a.View(), pivots.View()).ok());
  ASSERT_TRUE(LuSolve<T>(a.View(), pivots.View(), b.View()).ok());
  for (index_t j = 0; j < 2; ++j) {
    for (index_t i = 0; i < n; ++i) {
      EXPECT_EQ(static_cast<LD>(b(i, j)), x(i, j)) << i << " " << j;
    }
  }
}

TYPED_TEST(Factor, LuSolvesRandomSystemsBackwardStably) {
  using T = TypeParam;
  for (const index_t n : {1, 2, 7, 30}) {
    const Mat<T> a0 = Mat<T>::FromRef(RandomMatrix(n, n, 11 + n), 1);
    const Mat<T> b0 = Mat<T>::FromRef(RandomMatrix(n, 3, 97 + n), 2);
    Mat<T> a = a0;
    Mat<T> b = b0;
    Vec<index_t> pivots(n);
    ASSERT_TRUE(LuFactor<T>(a.View(), pivots.View()).ok());
    ASSERT_TRUE(LuSolve<T>(a.View(), pivots.View(), b.View()).ok());
    EXPECT_LE(SolveBackwardError(a0.ToRef(), b.ToRef(), b0.ToRef()),
              10 * n * kU<T>)
        << n;
  }
}

TYPED_TEST(Factor, LuReportsSingularMatrices) {
  using T = TypeParam;
  const T eps = std::numeric_limits<T>::epsilon();  // 2 u: the threshold of
                                                    // diag(1, x), n = 2
  const std::vector<std::vector<std::vector<LD>>> singular = {
      {{1, 2}, {2, 4}},
      {{1, 2}, {3, 6}},
      {{1, 2, 3}, {4, 5, 6}, {7, 8, 9}},
      {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}},
      {{0}},
      {{1, 0}, {0, eps}},
      {{2, 1, 1}, {4, 2, 2}, {1, 1, 0}},
  };
  for (std::size_t c = 0; c < singular.size(); ++c) {
    Mat<T> a = FromRows<T>(singular[c]);
    Vec<index_t> pivots(a.rows(), 1, -9);
    const Status status = LuFactor<T>(a.View(), pivots.View());
    EXPECT_EQ(status.code(), ErrorCode::kNumerical) << c;
    for (index_t k = 0; k < a.rows(); ++k) {
      EXPECT_GE(pivots[k], k) << "the pivots are written, case " << c;
    }
  }
  Mat<T> regular = FromRows<T>({{1, 0}, {0, 2 * eps}});
  Vec<index_t> pivots(2);
  EXPECT_TRUE(LuFactor<T>(regular.View(), pivots.View()).ok());
}

TYPED_TEST(Factor, LuAcceptsAnEmptyMatrix) {
  using T = TypeParam;
  Mat<T> a(0, 0);
  Vec<index_t> pivots(0);
  Mat<T> b(0, 3);
  EXPECT_TRUE(LuFactor<T>(a.View(), pivots.View()).ok());
  EXPECT_TRUE(LuSolve<T>(a.View(), pivots.View(), b.View()).ok());
}

// --------------------------------------------------------------- Cholesky

// L lower with a diagonal of powers of two and off-diagonal elements in
// {-1, -1/2, 0, 1/2, 1}: the factor of L L^T is exact.
Ref CholeskyL(index_t n) {
  Ref l(n, n);
  const LD diag[] = {2, 1, 4, 2, 1, 8};
  for (index_t j = 0; j < n; ++j) {
    l(j, j) = diag[j % 6];
    for (index_t i = j + 1; i < n; ++i) {
      l(i, j) = static_cast<LD>((((i * 3) + j) % 5) - 2) / 2;
    }
  }
  return l;
}

TYPED_TEST(Factor, CholeskyGivesTheExactFactorAndReadsTheLowerTriangle) {
  using T = TypeParam;
  for (const index_t n : {1, 3, 6}) {
    const Ref l = CholeskyL(n);
    Mat<T> a = Mat<T>::FromRef(Multiply(l, Transpose(l)), 1);
    for (index_t j = 0; j < n; ++j) {
      for (index_t i = 0; i < j; ++i) {
        a(i, j) = std::numeric_limits<T>::quiet_NaN();
      }
    }
    ASSERT_TRUE(CholeskyFactor<T>(a.View()).ok()) << n;
    for (index_t j = 0; j < n; ++j) {
      for (index_t i = 0; i < n; ++i) {
        if (i >= j) {
          EXPECT_EQ(static_cast<LD>(a(i, j)), l(i, j)) << i << " " << j;
        } else {
          EXPECT_TRUE(std::isnan(a(i, j))) << "upper triangle written";
        }
      }
    }
    Ref x(n, 1);
    for (index_t i = 0; i < n; ++i) {
      x(i, 0) = static_cast<LD>((i % 3) - 1);
    }
    Mat<T> b = Mat<T>::FromRef(Multiply(Multiply(l, Transpose(l)), x));
    ASSERT_TRUE(CholeskySolve<T>(a.View(), b.View()).ok());
    for (index_t i = 0; i < n; ++i) {
      EXPECT_EQ(static_cast<LD>(b(i, 0)), x(i, 0));
    }
  }
}

TYPED_TEST(Factor, CholeskySolvesRandomPositiveDefiniteSystems) {
  using T = TypeParam;
  for (const index_t n : {2, 9, 25}) {
    std::vector<LD> lambda;
    lambda.reserve(n);
    for (index_t k = 0; k < n; ++k) {
      lambda.push_back(1 + (99 * static_cast<LD>(k) / static_cast<LD>(n)));
    }
    const Mat<T> a0 = Mat<T>::FromRef(WithEigenvalues(lambda, 5 + n), 1);
    const Mat<T> b0 = Mat<T>::FromRef(RandomMatrix(n, 2, 41 + n));
    Mat<T> a = a0;
    Mat<T> b = b0;
    ASSERT_TRUE(CholeskyFactor<T>(a.View()).ok());
    ASSERT_TRUE(CholeskySolve<T>(a.View(), b.View()).ok());
    EXPECT_LE(SolveBackwardError(a0.ToRef(), b.ToRef(), b0.ToRef()),
              10 * n * kU<T>);
  }
}

TYPED_TEST(Factor, CholeskyReportsIndefiniteAndSemidefiniteMatrices) {
  using T = TypeParam;
  struct Case {
    std::vector<std::vector<LD>> rows;
    index_t column;
  };
  const std::vector<Case> cases = {
      {{{1, 2}, {2, 1}}, 1},
      {{{-1, 0}, {0, 1}}, 0},
      {{{1, 1}, {1, 1}}, 1},
      {{{0, 0}, {0, 0}}, 0},
      {{{4, 2, 0}, {2, 1, 0}, {0, 0, 3}}, 1},
  };
  for (const Case& c : cases) {
    Mat<T> a = FromRows<T>(c.rows);
    const Status status = CholeskyFactor<T>(a.View());
    EXPECT_EQ(status.code(), ErrorCode::kNumerical);
    EXPECT_NE(status.message().find("index " + std::to_string(c.column)),
              std::string::npos)
        << status.message();
  }
}

// ------------------------------------------------------------------- LDLT

TYPED_TEST(Factor, LdltGivesTheStatedFactorsOfSmallCases) {
  using T = TypeParam;
  struct Case {
    std::vector<std::vector<LD>> a;
    std::vector<index_t> pivots;
    std::vector<LD> lower;  // a(0,0), a(1,0), a(1,1) [, a(2,0), a(2,1), a(2,2)]
  };
  const std::vector<Case> cases = {
      {{{0, 1}, {1, 0}}, {-2, -2}, {0, 1, 0}},
      {{{1, 4}, {4, 8}}, {1, 1}, {8, 0.5L, -1}},
      {{{4, 0, 0}, {0, -2, 0}, {0, 0, 1}}, {0, 1, 2}, {4, 0, -2, 0, 0, 1}},
  };
  for (const Case& c : cases) {
    Mat<T> a = FromRows<T>(c.a);
    const index_t n = a.rows();
    Vec<index_t> pivots(n);
    ASSERT_TRUE(LdltFactor<T>(a.View(), pivots.View()).ok());
    std::size_t e = 0;
    for (index_t j = 0; j < n; ++j) {
      EXPECT_EQ(pivots[j], c.pivots[static_cast<std::size_t>(j)]);
    }
    for (index_t i = 0; i < n; ++i) {
      for (index_t j = 0; j <= i; ++j) {
        EXPECT_EQ(static_cast<LD>(a(i, j)), c.lower[e++]) << i << " " << j;
      }
    }
  }
}

TYPED_TEST(Factor, LdltSolvesRandomIndefiniteSystems) {
  using T = TypeParam;
  for (const index_t n : {1, 2, 5, 20, 40}) {
    std::vector<LD> lambda;
    lambda.reserve(n);
    for (index_t k = 0; k < n; ++k) {
      lambda.push_back((k % 2 == 0 ? 1 : -1) *
                       (1 + (9 * static_cast<LD>(k) / static_cast<LD>(n))));
    }
    Ref sym = WithEigenvalues(lambda, 3 + n);
    if (n >= 4) {  // a zero diagonal forces 2 x 2 pivots
      for (index_t i = 0; i < n; ++i) {
        sym(i, i) = 0;
      }
    }
    const Mat<T> a0 = Mat<T>::FromRef(sym, 1);
    const Mat<T> b0 = Mat<T>::FromRef(RandomMatrix(n, 2, 7 + n));
    Mat<T> a = a0;
    Mat<T> b = b0;
    Vec<index_t> pivots(n);
    ASSERT_TRUE(LdltFactor<T>(a.View(), pivots.View()).ok()) << n;
    ASSERT_TRUE(LdltSolve<T>(a.View(), pivots.View(), b.View()).ok());
    EXPECT_LE(SolveBackwardError(a0.ToRef(), b.ToRef(), b0.ToRef()),
              10 * n * kU<T>)
        << n;
    if (n >= 4) {
      EXPECT_LT(pivots[0], 0) << "a 2 x 2 block was expected";
    }
  }
}

TYPED_TEST(Factor, LdltReportsSingularMatrices) {
  using T = TypeParam;
  const std::vector<std::vector<std::vector<LD>>> singular = {
      {{1, 1}, {1, 1}},
      {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}},
      {{0, 1, 1}, {1, 0, 1}, {1, 1, 2}},
  };
  for (const auto& rows : singular) {
    Mat<T> a = FromRows<T>(rows);
    Vec<index_t> pivots(a.rows());
    EXPECT_EQ(LdltFactor<T>(a.View(), pivots.View()).code(),
              ErrorCode::kNumerical);
  }
}

// --------------------------------------------------------------------- QR

TYPED_TEST(Factor, QrOfAColumnGivesTheStatedReflector) {
  using T = TypeParam;
  Mat<T> a = FromRows<T>({{3}, {4}});
  Vec<T> tau(1);
  ASSERT_TRUE(QrFactor<T>(a.View(), tau.View()).ok());
  EXPECT_EQ(a(0, 0), T{-5});
  EXPECT_EQ(a(1, 0), T{0.5});
  EXPECT_EQ(tau[0], T{8} / T{5});
}

TYPED_TEST(Factor, QrIsBackwardStableAndQIsOrthogonal) {
  using T = TypeParam;
  const std::vector<std::pair<index_t, index_t>> shapes = {
      {5, 3}, {3, 5}, {8, 8}, {1, 4}, {4, 1}, {20, 12}};
  for (const auto& [m, n] : shapes) {
    const Mat<T> a0 = Mat<T>::FromRef(RandomMatrix(m, n, 3 + m + (7 * n)), 1);
    Mat<T> qr = a0;
    Vec<T> tau(std::min(m, n), 2);
    ASSERT_TRUE(QrFactor<T>(qr.View(), tau.View()).ok());
    const Ref q = FormQ(qr, tau);
    const Ref r = UpperPart(qr, m);
    const index_t big = std::max(m, n);
    EXPECT_LE(Frobenius(Subtract(Multiply(q, r), a0.ToRef())),
              20 * big * kU<T> * Frobenius(a0.ToRef()))
        << m << "x" << n;
    EXPECT_LE(OrthogonalityError(q), 20 * big * kU<T>);
    Mat<T> c = a0;  // Q^T A = R
    ASSERT_TRUE(
        QrApplyQ<T>(QrOperation::kQTranspose, qr.View(), tau.View(), c.View())
            .ok());
    EXPECT_LE(Frobenius(Subtract(c.ToRef(), r)),
              20 * big * kU<T> * Frobenius(a0.ToRef()));
  }
}

TYPED_TEST(Factor, PivotedQrOrdersTheColumnsByNorm) {
  using T = TypeParam;
  Mat<T> a = FromRows<T>({{1, 0, 0}, {0, 3, 0}, {0, 0, 2}});
  Vec<index_t> permutation(3);
  Vec<T> tau(3);
  ASSERT_TRUE(
      QrPivotedFactor<T>(a.View(), permutation.View(), tau.View()).ok());
  EXPECT_EQ(permutation[0], 1);
  EXPECT_EQ(permutation[1], 2);
  EXPECT_EQ(permutation[2], 0);
  EXPECT_EQ(std::abs(a(0, 0)), T{3});
  EXPECT_EQ(std::abs(a(1, 1)), T{2});
  EXPECT_EQ(std::abs(a(2, 2)), T{1});
  for (const auto& [m, n] :
       std::vector<std::pair<index_t, index_t>>{{9, 6}, {6, 9}, {12, 12}}) {
    Ref r0 = RandomMatrix(m, n, 17 + m);
    for (index_t i = 0; i < m; ++i) {  // a rank-deficient column
      r0(i, n - 1) = r0(i, 0) + r0(i, 1);
    }
    const Mat<T> a0 = Mat<T>::FromRef(r0, 1);
    Mat<T> qr = a0;
    Vec<index_t> perm(n);
    Vec<T> t(std::min(m, n));
    ASSERT_TRUE(QrPivotedFactor<T>(qr.View(), perm.View(), t.View()).ok());
    std::vector<bool> seen(static_cast<std::size_t>(n), false);
    Ref ap(m, n);
    for (index_t j = 0; j < n; ++j) {
      ASSERT_TRUE(perm[j] >= 0 && perm[j] < n);
      seen[static_cast<std::size_t>(perm[j])] = true;
      for (index_t i = 0; i < m; ++i) {
        ap(i, j) = r0(i, perm[j]);
      }
    }
    EXPECT_TRUE(
        std::all_of(seen.begin(), seen.end(), [](bool s) { return s; }));
    for (index_t k = 1; k < std::min(m, n); ++k) {
      EXPECT_LE(std::abs(qr(k, k)),
                std::abs(qr(k - 1, k - 1)) * (1 + 20 * m * kU<T>));
    }
    const Ref q = FormQ(qr, t);
    EXPECT_LE(Frobenius(Subtract(Multiply(q, UpperPart(qr, m)),
                                 Mat<T>::FromRef(ap).ToRef())),
              20 * std::max(m, n) * kU<T> * Frobenius(a0.ToRef()));
  }
}

// ---------------------------------------------------------- least squares

TYPED_TEST(Factor, LeastSquaresFindsTheExactSolutions) {
  using T = TypeParam;
  // Orthogonal columns; r orthogonal to them: b = A x + r.
  const Mat<T> a0 =
      FromRows<T>({{1, 1, 0}, {1, -1, 0}, {1, 1, 0}, {1, -1, 0}, {0, 0, 2}});
  const LD x[3] = {3, -2, 5};
  const LD r[5] = {1, 1, -1, -1, 0};
  Mat<T> b(5, 2, 1);
  for (index_t i = 0; i < 5; ++i) {
    LD ax = 0;
    for (index_t j = 0; j < 3; ++j) {
      ax += static_cast<LD>(a0(i, j)) * x[j];
    }
    b(i, 0) = static_cast<T>(ax + r[i]);
    b(i, 1) = static_cast<T>(ax);
  }
  Mat<T> a = a0;
  ASSERT_TRUE(LeastSquares<T>(a.View(), b.View()).ok());
  for (index_t c = 0; c < 2; ++c) {
    for (index_t j = 0; j < 3; ++j) {
      ExpectNear(static_cast<LD>(b(j, c)), x[j], 20 * 5 * 3 * kU<T> * 7,
                 "tall least squares");
    }
  }
  // Orthogonal rows: the solution of least norm.
  Mat<T> w = FromRows<T>({{1, 1, 1, 1}, {1, -1, 1, -1}});
  Mat<T> bw(4, 2, 1, std::numeric_limits<T>::quiet_NaN());
  bw(0, 0) = 4;
  bw(1, 0) = 0;
  bw(0, 1) = 0;
  bw(1, 1) = 4;
  ASSERT_TRUE(LeastSquares<T>(w.View(), bw.View()).ok());
  for (index_t i = 0; i < 4; ++i) {
    ExpectNear(static_cast<LD>(bw(i, 0)), 1, 20 * 4 * 2 * kU<T> * 2,
               "least norm");
    ExpectNear(static_cast<LD>(bw(i, 1)), i % 2 == 0 ? 1 : -1,
               20 * 4 * 2 * kU<T> * 2, "least norm");
  }
}

TYPED_TEST(Factor, LeastSquaresSatisfiesTheNormalEquationsOnRandomData) {
  using T = TypeParam;
  for (const auto& [m, n] :
       std::vector<std::pair<index_t, index_t>>{{12, 5}, {30, 30}, {7, 1}}) {
    std::vector<LD> sigma;
    sigma.reserve(n);
    for (index_t k = 0; k < n; ++k) {
      sigma.push_back(1 + static_cast<LD>(k));
    }
    const Ref ar = WithSingularValues(m, n, sigma, 29 + m);
    const Mat<T> a0 = Mat<T>::FromRef(ar);
    const Mat<T> b0 = Mat<T>::FromRef(RandomMatrix(m, 1, 5 + m));
    Mat<T> a = a0;
    Mat<T> b = b0;
    ASSERT_TRUE(LeastSquares<T>(a.View(), b.View()).ok());
    Ref xr(n, 1);
    for (index_t i = 0; i < n; ++i) {
      xr(i, 0) = static_cast<LD>(b(i, 0));
    }
    const Ref res = Subtract(b0.ToRef(), Multiply(a0.ToRef(), xr));
    const LD normal = Frobenius(Multiply(Transpose(a0.ToRef()), res));
    const LD scale =
        Frobenius(a0.ToRef()) *
        ((Frobenius(a0.ToRef()) * Frobenius(xr)) + Frobenius(b0.ToRef()));
    EXPECT_LE(normal, 50 * m * n * kU<T> * scale) << m << "x" << n;
  }
}

TYPED_TEST(Factor, LeastSquaresReportsRankDeficiency) {
  using T = TypeParam;
  const std::vector<std::vector<std::vector<LD>>> cases = {
      {{1, 2, 1}, {3, 4, 3}, {5, 6, 5}, {7, 8, 7}},
      {{1, 2, 3}, {2, 4, 6}},
      {{0, 0}, {0, 0}, {0, 0}},
  };
  for (const auto& rows : cases) {
    Mat<T> a = FromRows<T>(rows);
    Mat<T> b(std::max(a.rows(), a.cols()), 1, 0, T{1});
    EXPECT_EQ(LeastSquares<T>(a.View(), b.View()).code(),
              ErrorCode::kNumerical);
  }
}

// ---------------------------------------------- singular value decomposition

// Checks an SVD of a0 against the exact values `sigma` (decreasing).
template <class T>
void CheckSvd(const Mat<T>& a0, const std::vector<LD>& sigma) {
  const index_t m = a0.rows();
  const index_t n = a0.cols();
  const index_t k = std::min(m, n);
  const index_t big = std::max<index_t>(std::max(m, n), 1);
  const LD top = sigma.empty() ? 0 : sigma[0];
  Mat<T> a = a0;
  Vec<T> s(k, 2);
  Mat<T> u(m, k, 1);
  Mat<T> vt(k, n, 1);
  const Status status = Svd<T>(a.View(), s.View(), u.View(), vt.View());
  ASSERT_TRUE(status.ok()) << status.message();
  Ref us(m, k);
  for (index_t j = 0; j < k; ++j) {
    ExpectNear(static_cast<LD>(s[j]), sigma[static_cast<std::size_t>(j)],
               20 * big * kU<T> * top, "singular value");
    for (index_t i = 0; i < m; ++i) {
      us(i, j) = static_cast<LD>(u(i, j)) * static_cast<LD>(s[j]);
    }
  }
  EXPECT_LE(OrthogonalityError(u.ToRef()), 20 * big * kU<T>);
  EXPECT_LE(OrthogonalityError(Transpose(vt.ToRef())), 20 * big * kU<T>);
  EXPECT_LE(Frobenius(Subtract(Multiply(us, vt.ToRef()), a0.ToRef())),
            20 * big * kU<T> * std::max(Frobenius(a0.ToRef()), top));
  Mat<T> a2 = a0;
  Vec<T> s2(k);
  ASSERT_TRUE(SingularValues<T>(a2.View(), s2.View()).ok());
  for (index_t j = 0; j < k; ++j) {
    ExpectNear(static_cast<LD>(s2[j]), sigma[static_cast<std::size_t>(j)],
               20 * big * kU<T> * top, "singular value (values only)");
  }
}

TYPED_TEST(Factor, SvdMatchesClosedFormSingularValues) {
  using T = TypeParam;
  const index_t n = 5;
  // B (n x (n+1)) with ones on the diagonal and superdiagonal:
  // sigma_k = 2 cos(k pi / (2 (n + 1))), k = 1..n.
  Ref bidiagonal(n, n + 1);
  std::vector<LD> sb;
  for (index_t i = 0; i < n; ++i) {
    bidiagonal(i, i) = 1;
    bidiagonal(i, i + 1) = 1;
    sb.push_back(2 * std::cos(static_cast<LD>(i + 1) * kPi /
                              static_cast<LD>(2 * (n + 1))));
  }
  CheckSvd(Mat<T>::FromRef(bidiagonal, 1), sb);
  CheckSvd(Mat<T>::FromRef(Transpose(bidiagonal), 1), sb);
  // T_7 = tridiag(-1, 2, -1): sigma = 2 - 2 cos(k pi / 8), decreasing.
  const index_t t = 7;
  std::vector<LD> st;
  for (index_t k = t; k >= 1; --k) {
    st.push_back(2 - (2 * std::cos(static_cast<LD>(k) * kPi / (t + 1))));
  }
  CheckSvd(Mat<T>::FromRef(Tridiagonal(t, -1, 2, -1)), st);
  // Scaled by powers of two (exact): the values scale exactly.
  const int e = std::is_same_v<T, double> ? 400 : 50;
  for (const int sign : {1, -1}) {
    Ref scaled = Tridiagonal(t, -1, 2, -1);
    std::vector<LD> ss = st;
    for (auto& x : scaled.v) {
      x = std::ldexp(x, sign * e);
    }
    for (auto& x : ss) {
      x = std::ldexp(x, sign * e);
    }
    CheckSvd(Mat<T>::FromRef(scaled), ss);
  }
}

TYPED_TEST(Factor, SvdCompletesTheVectorsOfRankDeficientMatrices) {
  using T = TypeParam;
  Ref ones(3, 4);
  for (auto& x : ones.v) {
    x = 1;
  }
  CheckSvd(Mat<T>::FromRef(ones), {std::sqrt(12.0L), 0, 0});
  CheckSvd(Mat<T>::FromRef(Ref(3, 2)), {0, 0});
  CheckSvd(Mat<T>::FromRef(Ref(0, 3)), {});
}

TYPED_TEST(Factor, SvdMatchesChosenSingularValues) {
  using T = TypeParam;
  for (const auto& [m, n] :
       std::vector<std::pair<index_t, index_t>>{{9, 6}, {6, 9}, {12, 12}}) {
    std::vector<LD> sigma;
    sigma.reserve(std::min(m, n));
    for (index_t k = 0; k < std::min(m, n); ++k) {
      sigma.push_back(std::ldexp(1.0L, -static_cast<int>(k)) * 10);
    }
    CheckSvd(Mat<T>::FromRef(WithSingularValues(m, n, sigma, (3 * m) + n)),
             sigma);
  }
}

// ---------------------------------------------------- symmetric eigenvalues

template <class T>
void CheckSymmetricEigen(const Ref& sym, const std::vector<LD>& lambda) {
  const index_t n = sym.rows;
  const index_t big = std::max<index_t>(n, 1);
  LD top = 0;
  for (const LD x : lambda) {
    top = std::max(top, std::fabs(x));
  }
  Mat<T> a = Mat<T>::FromRef(sym, 1);
  for (index_t j = 0; j < n; ++j) {  // the upper triangle is not read
    for (index_t i = 0; i < j; ++i) {
      a(i, j) = std::numeric_limits<T>::quiet_NaN();
    }
  }
  Mat<T> values_only = a;
  Vec<T> w(n, 2);
  ASSERT_TRUE(SymmetricEigen<T>(EigenVectors::kYes, a.View(), w.View()).ok());
  Ref vl(n, n);
  for (index_t j = 0; j < n; ++j) {
    ExpectNear(static_cast<LD>(w[j]), lambda[static_cast<std::size_t>(j)],
               20 * big * kU<T> * top, "eigenvalue");
    for (index_t i = 0; i < n; ++i) {
      vl(i, j) = static_cast<LD>(a(i, j)) * static_cast<LD>(w[j]);
    }
  }
  const Ref v = a.ToRef();
  EXPECT_LE(OrthogonalityError(v), 20 * big * kU<T>);
  EXPECT_LE(Frobenius(Subtract(Multiply(Mat<T>::FromRef(sym).ToRef(), v), vl)),
            20 * big * kU<T> * std::max(Frobenius(sym), top));
  Vec<T> w2(n);
  ASSERT_TRUE(
      SymmetricEigen<T>(EigenVectors::kNo, values_only.View(), w2.View()).ok());
  for (index_t j = 0; j < n; ++j) {
    ExpectNear(static_cast<LD>(w2[j]), lambda[static_cast<std::size_t>(j)],
               20 * big * kU<T> * top, "eigenvalue (values only)");
    for (index_t i = 0; i < j; ++i) {
      EXPECT_TRUE(std::isnan(values_only(i, j))) << "upper triangle written";
    }
  }
}

TYPED_TEST(Factor, SymmetricEigenMatchesClosedFormEigenvalues) {
  using T = TypeParam;
  const index_t n = 9;
  std::vector<LD> lambda;
  for (index_t k = 1; k <= n; ++k) {
    lambda.push_back(2 - (2 * std::cos(static_cast<LD>(k) * kPi / (n + 1))));
  }
  CheckSymmetricEigen<T>(Tridiagonal(n, -1, 2, -1), lambda);
  const int e = std::is_same_v<T, double> ? 400 : 50;
  for (const int sign : {1, -1}) {
    Ref scaled = Tridiagonal(n, -1, 2, -1);
    std::vector<LD> ls = lambda;
    for (auto& x : scaled.v) {
      x = std::ldexp(x, sign * e);
    }
    for (auto& x : ls) {
      x = std::ldexp(x, sign * e);
    }
    CheckSymmetricEigen<T>(scaled, ls);
  }
  CheckSymmetricEigen<T>(Ref(0, 0), {});
}

TYPED_TEST(Factor, SymmetricEigenMatchesChosenAndRepeatedEigenvalues) {
  using T = TypeParam;
  const std::vector<LD> lambda = {-7, -2, -2, 0, 1, 1, 1, 3.5L, 10, 12};
  CheckSymmetricEigen<T>(WithEigenvalues(lambda, 77), lambda);
  Ref d(4, 4);  // diagonal: the eigenvalues are its elements, sorted
  const LD diag[4] = {3, -1, 2, 0};
  for (index_t i = 0; i < 4; ++i) {
    d(i, i) = diag[i];
  }
  Mat<T> a = Mat<T>::FromRef(d);
  Vec<T> w(4);
  ASSERT_TRUE(SymmetricEigen<T>(EigenVectors::kNo, a.View(), w.View()).ok());
  EXPECT_EQ(w[0], T{-1});
  EXPECT_EQ(w[1], T{0});
  EXPECT_EQ(w[2], T{2});
  EXPECT_EQ(w[3], T{3});
}

// ------------------------------------------------------ general eigenvalues

// Matches the computed eigenvalues to the exact ones (greedy nearest).
template <class T>
void CheckEigenvalues(const Ref& ar, const std::vector<std::complex<LD>>& exact,
                      LD condition) {
  const index_t n = ar.rows;
  Mat<T> a = Mat<T>::FromRef(ar, 1);
  Vec<T> wr(n, 2);
  Vec<T> wi(n);
  ASSERT_TRUE(GeneralEigenvalues<T>(a.View(), wr.View(), wi.View()).ok());
  const LD bound = 50 * std::max<index_t>(n, 1) * kU<T> * condition *
                   Frobenius(Mat<T>::FromRef(ar).ToRef());
  std::vector<bool> used(exact.size(), false);
  for (index_t i = 0; i < n; ++i) {
    const std::complex<LD> got(static_cast<LD>(wr[i]), static_cast<LD>(wi[i]));
    std::size_t best = 0;
    LD dist = std::numeric_limits<LD>::infinity();
    for (std::size_t j = 0; j < exact.size(); ++j) {
      if (!used[j] && std::abs(got - exact[j]) < dist) {
        dist = std::abs(got - exact[j]);
        best = j;
      }
    }
    used[best] = true;
    EXPECT_LE(dist, bound) << "eigenvalue " << static_cast<double>(got.real())
                           << " + " << static_cast<double>(got.imag()) << "i";
    if (i + 1 < n && wi[i] > 0) {
      EXPECT_EQ(wi[i + 1], -wi[i]) << "conjugate pair, positive first";
      EXPECT_EQ(wr[i + 1], wr[i]);
    }
  }
}

TYPED_TEST(Factor, GeneralEigenvaluesMatchClosedForms) {
  using T = TypeParam;
  CheckEigenvalues<T>(Ref([] {
                        Ref r(2, 2);
                        r(0, 0) = 1;
                        r(0, 1) = -2;
                        r(1, 0) = 2;
                        r(1, 1) = 1;
                        return r;
                      }()),
                      {{1, 2}, {1, -2}}, 1);
  // Tridiagonal Toeplitz (sub c, diag d, super e): d + 2 sqrt(c e)
  // cos(k pi / (n + 1)); similar to a symmetric matrix through a diagonal
  // matrix of condition (e / c)^((n-1)/2) = 2^(5/2) for n = 6.
  const index_t n = 6;
  for (const LD c : {1.0L, -1.0L}) {
    std::vector<std::complex<LD>> exact;
    for (index_t k = 1; k <= n; ++k) {
      const LD cs = std::cos(static_cast<LD>(k) * kPi / (n + 1));
      const std::complex<LD> root = std::sqrt(std::complex<LD>(c * 2, 0));
      exact.push_back(std::complex<LD>(0.5L, 0) + (2.0L * root * cs));
    }
    CheckEigenvalues<T>(Tridiagonal(n, c, 0.5L, 2), exact, 6);
  }
  // Upper triangular: the diagonal, exactly.
  Ref u(4, 4);
  const LD diag[4] = {3, -1, 2, 5};
  for (index_t j = 0; j < 4; ++j) {
    u(j, j) = diag[j];
    for (index_t i = 0; i < j; ++i) {
      u(i, j) = static_cast<LD>(i + j) - 2;
    }
  }
  Mat<T> a = Mat<T>::FromRef(u);
  Vec<T> wr(4);
  Vec<T> wi(4);
  ASSERT_TRUE(GeneralEigenvalues<T>(a.View(), wr.View(), wi.View()).ok());
  std::vector<T> got = {wr[0], wr[1], wr[2], wr[3]};
  std::sort(got.begin(), got.end());
  EXPECT_EQ(got, (std::vector<T>{-1, 2, 3, 5}));
  for (index_t i = 0; i < 4; ++i) {
    EXPECT_EQ(wi[i], T{0});
  }
}

TYPED_TEST(Factor, GeneralEigenvaluesOfNormalMatrices) {
  using T = TypeParam;
  // Q blockdiag(rotation-scalings, reals) Q^T: normal, eigenvector basis
  // unitary (condition 1).
  struct Block {
    LD re;
    LD im;
  };
  const std::vector<Block> blocks = {{1, 2},  {-3, 0.5L}, {4, 0},
                                     {-1, 0}, {0.25L, 3}, {2, 0}};
  index_t n = 0;
  for (const Block& b : blocks) {
    n += b.im == 0 ? 1 : 2;
  }
  Ref d(n, n);
  std::vector<std::complex<LD>> exact;
  index_t k = 0;
  for (const Block& b : blocks) {
    d(k, k) = b.re;
    exact.emplace_back(b.re, b.im);
    if (b.im != 0) {
      d(k + 1, k + 1) = b.re;
      d(k, k + 1) = -b.im;
      d(k + 1, k) = b.im;
      exact.emplace_back(b.re, -b.im);
      ++k;
    }
    ++k;
  }
  const Ref q = RandomOrthogonal(n, 123);
  const Ref ar = Multiply(Multiply(q, d), Transpose(q));
  CheckEigenvalues<T>(ar, exact, 2);
  const int e = std::is_same_v<T, double> ? 400 : 50;
  for (const int sign : {1, -1}) {
    Ref scaled = ar;
    std::vector<std::complex<LD>> es;
    for (auto& x : scaled.v) {
      x = std::ldexp(x, sign * e);
    }
    es.reserve(exact.size());
    for (const auto& z : exact) {
      es.emplace_back(std::ldexp(z.real(), sign * e),
                      std::ldexp(z.imag(), sign * e));
    }
    CheckEigenvalues<T>(scaled, es, 2);
  }
}

// ---------------------------------------------------- determinant, inverse

TYPED_TEST(Factor, DeterminantIsExactOnDyadicData) {
  using T = TypeParam;
  for (const index_t n : {1, 2, 3, 4, 6, 7}) {
    const LuData d = MakeLuData(n);
    LD want = PermutationSign(d.pi);
    for (index_t k = 0; k < n; ++k) {
      want *= d.u(k, k);
    }
    Mat<T> a = Mat<T>::FromRef(d.a);
    Vec<index_t> pivots(n);
    Result<T> det = Determinant<T>(a.View(), pivots.View());
    ASSERT_TRUE(det.ok()) << det.status().message();
    EXPECT_EQ(static_cast<LD>(*det), want) << n;
  }
  Mat<T> empty(0, 0);
  Vec<index_t> none(0);
  Result<T> one = Determinant<T>(empty.View(), none.View());
  ASSERT_TRUE(one.ok());
  EXPECT_EQ(*one, T{1});
}

TYPED_TEST(Factor, DeterminantReportsOverflowUnderflowAndSingularity) {
  using T = TypeParam;
  // Equal pivots (no singular report): 2^(3 e) overflows or underflows for
  // e = 342 (double) and 43 (float); 2^1023 and 2^127 = 2^(2 e - 2 + e - 1)
  // fit.
  const bool dbl = std::is_same_v<T, double>;
  const int e = dbl ? 342 : 43;
  auto diagonal = [](int e0, int e1, int e2) {
    Ref r(3, 3);
    r(0, 0) = std::ldexp(1.0L, e0);
    r(1, 1) = std::ldexp(1.0L, e1);
    r(2, 2) = std::ldexp(1.0L, e2);
    return r;
  };
  for (const Ref& r : {diagonal(e, e, e), diagonal(-e, -e, -e)}) {
    Mat<T> a = Mat<T>::FromRef(r);
    Vec<index_t> pivots(3);
    EXPECT_EQ(Determinant<T>(a.View(), pivots.View()).status().code(),
              ErrorCode::kNumerical);
  }
  const int fit = dbl ? 1023 : 127;
  Mat<T> a = Mat<T>::FromRef(diagonal(e - 1, e - 1, fit - (2 * (e - 1))));
  Vec<index_t> pivots(3);
  Result<T> det = Determinant<T>(a.View(), pivots.View());
  ASSERT_TRUE(det.ok()) << det.status().message();
  EXPECT_EQ(*det, std::ldexp(T{1}, fit));
  Mat<T> low = Mat<T>::FromRef(diagonal(1 - e, 1 - e, (2 * (e - 1)) - fit + 1));
  det = Determinant<T>(low.View(), pivots.View());
  ASSERT_TRUE(det.ok()) << det.status().message();
  EXPECT_EQ(*det, std::ldexp(T{1}, 1 - fit));
  Mat<T> singular = FromRows<T>({{1, 2}, {2, 4}});
  Vec<index_t> p2(2);
  EXPECT_EQ(Determinant<T>(singular.View(), p2.View()).status().code(),
            ErrorCode::kNumerical);
}

TYPED_TEST(Factor, InverseMatchesTheExactInverse) {
  using T = TypeParam;
  const index_t n = 5;
  // A = L U, both unit triangular with small integers: A^-1 is an integer
  // matrix, L^-1 and U^-1 found exactly by substitution in long double.
  Ref l = Identity(n);
  Ref u = Identity(n);
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = j + 1; i < n; ++i) {
      l(i, j) = static_cast<LD>(((i + (2 * j)) % 3) - 1);
      u(j, i) = static_cast<LD>((((2 * i) + j) % 3) - 1);
    }
  }
  auto invert_unit_lower = [](const Ref& m) {
    const index_t k = m.rows;
    Ref x = Identity(k);
    for (index_t c = 0; c < k; ++c) {
      for (index_t i = 0; i < k; ++i) {
        LD v = i == c ? 1 : 0;
        for (index_t j = 0; j < i; ++j) {
          v -= m(i, j) * x(j, c);
        }
        x(i, c) = v;
      }
    }
    return x;
  };
  const Ref ar = Multiply(l, u);
  const Ref inv = Multiply(Transpose(invert_unit_lower(Transpose(u))),
                           invert_unit_lower(l));
  ASSERT_LE(Frobenius(Subtract(Multiply(ar, inv), Identity(n))), 0.0L);
  Mat<T> a = Mat<T>::FromRef(ar, 1);
  Vec<index_t> pivots(n);
  Mat<T> x(n, n, 2);
  ASSERT_TRUE(Inverse<T>(a.View(), pivots.View(), x.View()).ok());
  const LD condition = Frobenius(ar) * Frobenius(inv);
  EXPECT_LE(Frobenius(Subtract(x.ToRef(), inv)),
            2 * condition * 10 * n * kU<T> * Frobenius(inv));
  const Mat<T> r0 = Mat<T>::FromRef(RandomMatrix(12, 12, 9));
  Mat<T> r = r0;
  Vec<index_t> p(12);
  Mat<T> xr(12, 12);
  ASSERT_TRUE(Inverse<T>(r.View(), p.View(), xr.View()).ok());
  EXPECT_LE(SolveBackwardError(r0.ToRef(), xr.ToRef(), Identity(12)),
            10 * 12 * kU<T>);
  Mat<T> singular = FromRows<T>({{1, 2}, {3, 6}});
  Vec<index_t> p2(2);
  Mat<T> x2(2, 2);
  EXPECT_EQ(Inverse<T>(singular.View(), p2.View(), x2.View()).code(),
            ErrorCode::kNumerical);
}

// ------------------------------------------- regressions of review 1

// The order-10 matrix of review 1 (finding 3): columns 0..8 with 1 on the
// diagonal, -1 below and 0 above; the last column (d, 1, -2, 0, ..., 0, -e)
// with d = 2^-25, e = 2^-17 (float) or d = 2^-54, e = 2^-46 (double). It is
// exactly singular (its determinant, computed in exact rational arithmetic,
// is 0), but rounding loses d in the elimination and leaves a last pivot of
// magnitude 2^-17 (2^-46), above the pivot threshold.
template <class T>
Mat<T> ExactlySingular() {
  const index_t n = 10;
  const bool f = std::is_same_v<T, float>;
  Ref a(n, n);
  for (index_t j = 0; j + 1 < n; ++j) {
    a(j, j) = 1;
    for (index_t i = j + 1; i < n; ++i) {
      a(i, j) = -1;
    }
  }
  a(0, n - 1) = std::ldexp(1.0L, f ? -25 : -54);
  a(1, n - 1) = 1;
  a(2, n - 1) = -2;
  a(n - 1, n - 1) = -std::ldexp(1.0L, f ? -17 : -46);
  return Mat<T>::FromRef(a, 1);
}

TYPED_TEST(Factor, LuReportsAnExactlySingularMatrixThatRoundingHides) {
  using T = TypeParam;
  const Mat<T> a0 = ExactlySingular<T>();
  Mat<T> a = a0;
  Vec<index_t> pivots(10);
  EXPECT_EQ(LuFactor<T>(a.View(), pivots.View()).code(), ErrorCode::kNumerical);
  a = a0;
  EXPECT_EQ(Determinant<T>(a.View(), pivots.View()).status().code(),
            ErrorCode::kNumerical);
  a = a0;
  Mat<T> inverse(10, 10);
  EXPECT_EQ(Inverse<T>(a.View(), pivots.View(), inverse.View()).code(),
            ErrorCode::kNumerical);
}

// Wilkinson's growth matrix of order n (finding 4): 1 on the diagonal, -1
// below, 0 above, last column 1, scaled by 2^scale; partial pivoting gives
// the growth 2^(n-1) in the last column of U.
template <class T>
Mat<T> Growth(index_t n, int scale) {
  Ref a(n, n);
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = 0; i < n; ++i) {
      LD v = 0;
      if (i == j || j == n - 1) {
        v = 1;
      } else if (i > j) {
        v = -1;
      }
      a(i, j) = std::ldexp(v, scale);
    }
  }
  return Mat<T>::FromRef(a, 1);
}

// Expects the normwise LU solve bound of dense_factor.h for the factor f
// of a0 (LuFactor) and the solution x of a0 x = b: ||b - a0 x||_F <=
// 2 gamma_3n || |L| |U| ||_F ||x||_F (Higham Theorem 9.4 holds for P A =
// L U; a permutation changes no Frobenius norm; the factor 2 allows for
// underflow), evaluated in long double from the returned factors.
template <class T>
void ExpectLuSolveBound(const Mat<T>& a0, const Mat<T>& f, const Ref& b,
                        const Mat<T>& x) {
  const index_t n = a0.rows();
  LD lu = 0;  // || |L| |U| ||_F^2, L unit lower
  for (index_t i = 0; i < n; ++i) {
    for (index_t j = 0; j < n; ++j) {
      LD sum = 0;
      for (index_t k = 0; k <= std::min(i, j); ++k) {
        const LD lik = k == i ? 1 : std::abs(static_cast<LD>(f(i, k)));
        sum += lik * std::abs(static_cast<LD>(f(k, j)));
      }
      lu += sum * sum;
    }
  }
  const LD gamma = 3 * n * kU<T> / (1 - (3 * n * kU<T>));
  const LD residual = Frobenius(Subtract(b, Multiply(a0.ToRef(), x.ToRef())));
  EXPECT_LE(residual, 2 * gamma * std::sqrt(lu) * Frobenius(x.ToRef()))
      << "n=" << n;
}

// Factors a0, solves a0 x = b and expects the normwise bound; `interchange`
// expects the first pivot to interchange rows.
template <class T>
void LuSolveWithinBound(const Mat<T>& a0, const Ref& b, bool interchange) {
  Mat<T> f = a0;
  Vec<index_t> pivots(a0.rows());
  const Status factored = LuFactor<T>(f.View(), pivots.View());
  ASSERT_TRUE(factored.ok()) << factored.message();
  EXPECT_EQ(pivots[0] != 0, interchange) << "pivots[0] = " << pivots[0];
  Mat<T> x = Mat<T>::FromRef(b);
  ASSERT_TRUE(LuSolve<T>(f.View(), pivots.View(), x.View()).ok());
  ExpectLuSolveBound(a0, f, b, x);
}

TYPED_TEST(Factor, LuSolveMeetsTheNormwiseBoundWithPivotingAndUnderflow) {
  using T = TypeParam;
  // A row interchange (review 2): [[0, 3], [1, 0]] x = (1, 0).
  LuSolveWithinBound(
      FromRows<T>({{0, 3}, {1, 0}}),
      [] {
        Ref b(2, 1);
        b(0, 0) = 1;
        return b;
      }(),
      true);
  // An update that underflows (review 2): [[2^E, 2^-E], [0, 2^E]] x =
  // (0, 2^-E), E = 60 (float) or 500 (double): x_2 = 2^-2E and the update
  // 2^-E x_2 underflows.
  constexpr int kE = std::is_same_v<T, float> ? 60 : 500;
  LuSolveWithinBound(
      FromRows<T>({{std::ldexp(1.0L, kE), std::ldexp(1.0L, -kE)},
                   {0, std::ldexp(1.0L, kE)}}),
      [] {
        Ref b(2, 1);
        b(1, 0) = std::ldexp(1.0L, -kE);
        return b;
      }(),
      false);
}

TYPED_TEST(Factor, LuReportsGrowthBeyondTheAccuracyOfTheType) {
  using T = TypeParam;
  // Order 27: growth 2^26. In float the backward error n u rho exceeds
  // ||A||, so the matrix is reported; in double (n u rho ~ 2^-23) it is
  // factored and the solve meets the normwise bound of dense_factor.h. The
  // pivots are the identity (every candidate of a pivot column has
  // magnitude 1 and the first is kept), so the componentwise bound of
  // Higham's Theorem 9.4, |b - A x| <= gamma_3n |L| |U| |x|, holds for A
  // itself; it is checked row by row, and the largest residual against
  // the largest row bound (the check of review round 1, kept).
  const index_t n = 27;
  const Mat<T> a0 = Growth<T>(n, 0);
  Mat<T> a = a0;
  Vec<index_t> pivots(n);
  const Status factored = LuFactor<T>(a.View(), pivots.View());
  if (std::is_same_v<T, float>) {
    EXPECT_EQ(factored.code(), ErrorCode::kNumerical);
  } else {
    ASSERT_TRUE(factored.ok()) << factored.message();
    Ref b0(n, 1);
    for (index_t i = 0; i < n; ++i) {
      b0(i, 0) = i + 1 == n ? -1 : 1;
    }
    Mat<T> x = Mat<T>::FromRef(b0);
    ASSERT_TRUE(LuSolve<T>(a.View(), pivots.View(), x.View()).ok());
    ExpectLuSolveBound(a0, a, b0, x);
    for (index_t k = 0; k < n; ++k) {
      ASSERT_EQ(pivots[k], k);
    }
    const Ref ax = Multiply(a0.ToRef(), x.ToRef());
    const LD gamma = 3 * n * kU<T> / (1 - (3 * n * kU<T>));
    LD residual = 0;
    LD bound = 0;
    for (index_t i = 0; i < n; ++i) {
      residual = std::max(residual, std::abs(b0(i, 0) - ax(i, 0)));
      LD row = 0;
      for (index_t j = 0; j < n; ++j) {
        LD lu = 0;  // (|L| |U|)_ij, L unit lower
        for (index_t k = 0; k <= std::min(i, j); ++k) {
          const LD lik = k == i ? 1 : std::abs(static_cast<LD>(a(i, k)));
          lu += lik * std::abs(static_cast<LD>(a(k, j)));
        }
        row += lu * std::abs(static_cast<LD>(x(j, 0)));
      }
      EXPECT_LE(std::abs(b0(i, 0) - ax(i, 0)), gamma * row) << "row " << i;
      bound = std::max(bound, gamma * row);
    }
    EXPECT_LE(residual, bound);
  }
  // Order 69 scaled by 2^60 (float) or 2^500 (double): the growth 2^68
  // overflows the last pivot in float, and in both types the matrix is
  // reported.
  Mat<T> big = Growth<T>(69, std::is_same_v<T, float> ? 60 : 500);
  Vec<index_t> big_pivots(69);
  EXPECT_EQ(LuFactor<T>(big.View(), big_pivots.View()).code(),
            ErrorCode::kNumerical);
}

// The upper bidiagonal matrix of order n with diagonal 2^-d and
// superdiagonal 1, and b = 2^beta e_n (finding 5): |x_1| = 2^(beta + n d),
// beyond the range of the type for the choices below.
template <class T>
void Bidiagonal(index_t n, int d, int beta, Mat<T>* a, Mat<T>* b) {
  Ref r(n, n);
  for (index_t i = 0; i < n; ++i) {
    r(i, i) = std::ldexp(1.0L, -d);
    if (i + 1 < n) {
      r(i, i + 1) = 1;
    }
  }
  Ref rhs(n, 1);
  rhs(n - 1, 0) = std::ldexp(1.0L, beta);
  *a = Mat<T>::FromRef(r, 1);
  *b = Mat<T>::FromRef(rhs, 1);
}

// Expects the report of a solution that is not finite (FiniteSolution), not
// an earlier report.
void ExpectOverflowReport(const Status& s) {
  EXPECT_EQ(s.code(), ErrorCode::kNumerical);
  EXPECT_NE(s.message().find("not finite"), std::string::npos) << s.message();
}

TYPED_TEST(Factor, SolvesReportASolutionThatOverflows) {
  using T = TypeParam;
  const bool f = std::is_same_v<T, float>;
  // LU: order 4, d = 20, beta = 60 (float) or d = 200, beta = 500 (double).
  // The factor is written even though LuFactor reports the matrix (its
  // reciprocal condition is far below the threshold); the solve with it
  // reports the overflow.
  Mat<T> a(4, 4);
  Mat<T> b(4, 1);
  Bidiagonal(4, f ? 20 : 200, f ? 60 : 500, &a, &b);
  Vec<index_t> pivots(4);
  static_cast<void>(LuFactor<T>(a.View(), pivots.View()));
  ExpectOverflowReport(LuSolve<T>(a.View(), pivots.View(), b.View()));
  // Least squares (review 2): every diagonal of R is 2^-d, above the rank
  // threshold n u (s = 1): order 4, 2^-20 > 4 u = 2^-22 (float, |x_1| =
  // 2^140) and order 12, 2^-45 > 12 u ~ 2^-49.4 (double, |x_1| = 2^1040);
  // the report comes from the overflowing solution.
  Mat<T> ls(1, 1);
  Mat<T> rhs(1, 1);
  Bidiagonal(f ? 4 : 12, f ? 20 : 45, f ? 60 : 500, &ls, &rhs);
  ExpectOverflowReport(LeastSquares<T>(ls.View(), rhs.View()));
  // A Cholesky factor L = [[d, 0], [g, 1]] and c = (0, beta): the solve of
  // L^T gives x_1 = -g beta / d, which overflows for d = 2^-20, g = beta =
  // 2^60 (float) and d = 2^-200, g = beta = 2^500 (double).
  const LD g = std::ldexp(1.0L, f ? 60 : 500);
  Mat<T> l = FromRows<T>({{std::ldexp(1.0L, f ? -20 : -200), 0}, {g, 1}});
  Mat<T> c = FromRows<T>({{0}, {g}});
  ExpectOverflowReport(CholeskySolve<T>(l.View(), c.View()));
}

TYPED_TEST(Factor, PivotedQrOfAMatrixWithoutRowsAddressesNoElement) {
  using T = TypeParam;
  // CreateArray gives a 0 x 3 array without memory (null data).
  Result<Array<T, 2>> a =
      CreateArray<T>(MemorySpace::kHost, *MakeExtents(0, 3));
  ASSERT_TRUE(a.ok());
  Vec<index_t> permutation(3, 1, -9);
  Vec<T> tau(0);
  ASSERT_TRUE(
      QrPivotedFactor<T>(a->view(), permutation.View(), tau.View()).ok());
  for (index_t j = 0; j < 3; ++j) {
    EXPECT_EQ(permutation[j], j);
  }
}

TYPED_TEST(Factor, SvdCompletesFromTheBestUnitVector) {
  using T = TypeParam;
  // The 8 x 8 Sylvester-Hadamard matrix with its last column zero (finding
  // 1): seven orthogonal columns of norm sqrt(8), so the singular values
  // are sqrt(8) (seven times) and 0, and every unit vector projects onto
  // the orthogonal complement with norm 1 / sqrt(8) only.
  Ref h(8, 8);
  for (index_t i = 0; i < 8; ++i) {
    for (index_t j = 0; j + 1 < 8; ++j) {
      h(i, j) = (std::popcount(static_cast<unsigned>(i & j)) % 2) == 0 ? 1 : -1;
    }
  }
  std::vector<LD> sigma(7, std::sqrt(8.0L));
  sigma.push_back(0);
  CheckSvd(Mat<T>::FromRef(h, 1), sigma);
  CheckSvd(Mat<T>::FromRef(Transpose(h), 1), sigma);
}

TYPED_TEST(Factor, SvdKeepsColumnsOfVeryDifferentSizes) {
  using T = TypeParam;
  // Columns 2^E e_1, 2^-E e_2, 2^-E (e_2 + e_3) with E = 60 (float) or 500
  // (double), inside the numeric domain (finding 2): the singular values
  // are 2^E and 2^-E times those of [[1, 1], [0, 1]], the golden ratio phi
  // and 1 / phi, each computed to relative precision, with orthonormal
  // vectors.
  const int e = std::is_same_v<T, float> ? 60 : 500;
  Ref a(3, 3);
  a(0, 0) = std::ldexp(1.0L, e);
  a(1, 1) = std::ldexp(1.0L, -e);
  a(1, 2) = std::ldexp(1.0L, -e);
  a(2, 2) = std::ldexp(1.0L, -e);
  const LD phi = std::numbers::phi_v<long double>;
  const std::vector<LD> sigma{std::ldexp(1.0L, e), std::ldexp(phi, -e),
                              std::ldexp(1 / phi, -e)};
  CheckSvd(Mat<T>::FromRef(a, 1), sigma);
  // Each value to its own relative precision, from SingularValues and from
  // Svd (review 2, finding 18).
  for (const bool vectors : {false, true}) {
    Mat<T> m = Mat<T>::FromRef(a, 1);
    Vec<T> s(3);
    Mat<T> u(3, 3);
    Mat<T> vt(3, 3);
    ASSERT_TRUE((vectors ? Svd<T>(m.View(), s.View(), u.View(), vt.View())
                         : SingularValues<T>(m.View(), s.View()))
                    .ok());
    for (index_t j = 0; j < 3; ++j) {
      const LD want = sigma[static_cast<std::size_t>(j)];
      ExpectNear(
          static_cast<LD>(s[j]), want, 20 * 3 * kU<T> * want,
          vectors ? "Svd value, relative" : "SingularValues value, relative");
    }
  }
}

TYPED_TEST(Factor, SvdVectorsOfSubnormalColumnsHaveUnitLength) {
  using T = TypeParam;
  // [[2^E, 0, 0], [0, d (1 + h), d], [0, d, d (1 + h)]] with d = 2^-E, h =
  // epsilon, E = 60 (float) or 500 (double) (review 2, finding 2): after
  // the scaling the small block is near the subnormal range, and the
  // difference column of its 45-degree rotation holds subnormal elements.
  // The singular values are 2^E, d (2 + h) and d h (eigenvalues of the
  // symmetric block); U and V must be orthonormal, for A and A^T.
  const int e = std::is_same_v<T, float> ? 60 : 500;
  const LD d = std::ldexp(1.0L, -e);
  const LD h = std::numeric_limits<T>::epsilon();
  Ref a(3, 3);
  a(0, 0) = std::ldexp(1.0L, e);
  a(1, 1) = d * (1 + h);
  a(1, 2) = d;
  a(2, 1) = d;
  a(2, 2) = d * (1 + h);
  const std::vector<LD> sigma{std::ldexp(1.0L, e), d * (2 + h), d * h};
  CheckSvd(Mat<T>::FromRef(a, 1), sigma);
  CheckSvd(Mat<T>::FromRef(Transpose(a), 1), sigma);
}

TYPED_TEST(Factor, SvdConvergesWhenARotatedColumnIsSubnormal) {
  using T = TypeParam;
  // [[2^E, 0, 0], [0, d (1 + g), d], [0, -d, -d]] with d = 2^-E, g = 7
  // epsilon, E = 60 (float) or 500 (double), in the numeric domain (CI,
  // 2026-12-26): after the scaling the first rotation of the small block
  // leaves a column of subnormal elements, on which the rotations used to
  // cycle between two roundings until the sweep limit (with and without
  // fused multiply-add). The singular values are 2^E and d times those of
  // M = [[1 + g, 1], [-1, -1]]: sigma_1^2 + sigma_2^2 = (1 + g)^2 + 3 and
  // sigma_1 sigma_2 = |det M| = g, evaluated in long double; U and V must be
  // orthonormal, for A and A^T.
  const int e = std::is_same_v<T, float> ? 60 : 500;
  const LD d = std::ldexp(1.0L, -e);
  const LD g = 7 * static_cast<LD>(std::numeric_limits<T>::epsilon());
  Ref a(3, 3);
  a(0, 0) = std::ldexp(1.0L, e);
  a(1, 1) = d * (1 + g);
  a(1, 2) = d;
  a(2, 1) = -d;
  a(2, 2) = -d;
  const LD trace = ((1 + g) * (1 + g)) + 3;
  const LD big =
      std::sqrt((trace + std::sqrt((trace * trace) - (4 * g * g))) / 2);
  const std::vector<LD> sigma{std::ldexp(1.0L, e), d * big, d * (g / big)};
  CheckSvd(Mat<T>::FromRef(a, 1), sigma);
  CheckSvd(Mat<T>::FromRef(Transpose(a), 1), sigma);
  // The column set to zero gives the smallest singular value exactly zero,
  // from SingularValues and from Svd, for A and A^T (review 7, finding
  // 21): the comparison above cannot tell zero from d g / big.
  for (const bool transposed : {false, true}) {
    for (const bool vectors : {false, true}) {
      Mat<T> m = Mat<T>::FromRef(transposed ? Transpose(a) : a, 1);
      Vec<T> s(3, 1, T{1});
      Mat<T> u(3, 3);
      Mat<T> vt(3, 3);
      ASSERT_TRUE((vectors ? Svd<T>(m.View(), s.View(), u.View(), vt.View())
                           : SingularValues<T>(m.View(), s.View()))
                      .ok());
      EXPECT_EQ(s[2], T{0}) << (vectors ? "Svd" : "SingularValues")
                            << (transposed ? ", A^T" : ", A");
    }
  }
}

}  // namespace
}  // namespace imce::internal_factor_test
