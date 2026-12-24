// SPDX-License-Identifier: Apache-2.0
// The provider parity of foundation/linalg/factor (CTX-F-FACTOR, ADR 0016):
// on the same inputs the LAPACK provider (host calls, IMCE_WITH_LAPACK)
// and the cuSOLVER provider (device calls, IMCE_WITH_CUSOLVER) give
// results within the bounds of factor_test.cc, as the IMCE implementation
// does, and the two agree within the bounds those imply; the factors of
// either can be passed to the solves of the other; the singular and
// indefinite reports agree on singular and indefinite matrices. The inputs
// are matrices with chosen singular values or eigenvalues (condition at
// most 10), so the agreement bounds are explicit:
//   solutions, inverses                ||X1 - X2|| <= 4 k eta ||X1||
//   least squares (inconsistent)       ||x1 - x2|| <= 4 (k eta ||x1||
//                                      + k^2 eta ||r|| / ||A||)
//   R of QR                            ||R1 - R2|| <= 4 k eta ||A||
//   determinants                       |d1 - d2| <= 4 n k eta |d1|
//   singular values, eigenvalues       |v1 - v2| <= 2 (20 n u) s
// with eta = 10 n u (20 n u for QR), k = ||A||_F ||A^-1||_F and s the
// largest exact value. In a build without a provider its part checks that
// the provider is not built in, and nothing else.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <tuple>
#include <utility>
#include <vector>

#include "factor_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/dense_factor.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce::internal_factor_test {
namespace {

// The implementation a call runs.
enum class Which : std::uint8_t { kImce, kLapack, kCusolver };

const char* Name(Which w) {
  switch (w) {
    case Which::kImce:
      return "imce";
    case Which::kLapack:
      return "lapack";
    case Which::kCusolver:
      return "cusolver";
  }
  return "?";
}

// The providers this build must compare with the IMCE implementation.
std::vector<Which> Providers() {
  std::vector<Which> w;
  if (kLapackBuild) {
    w.push_back(Which::kLapack);
  }
  if (kCusolverBuild) {
    w.push_back(Which::kCusolver);
  }
  return w;
}

template <class T>
class FactorParity : public ::testing::Test {
 protected:
  void SetUp() override {
    EXPECT_EQ(FactorProviderBuilt(FactorProvider::kLapack), kLapackBuild);
    EXPECT_EQ(FactorProviderBuilt(FactorProvider::kCusolver), kCusolverBuild);
    if (kCusolverBuild) {
      ASSERT_TRUE(SelectFactorProvider(MemorySpace::kDevice,
                                       FactorProvider::kCusolver)
                      .ok());
    }
  }
  void TearDown() override { SelectHost(FactorProvider::kImce); }
};

using Types = ::testing::Types<float, double>;
TYPED_TEST_SUITE(FactorParity, Types);

// Selects the host provider of `w` (the IMCE implementation for the
// device path, whose host calls are not made).
void Host(Which w) {
  SelectHost(w == Which::kLapack ? FactorProvider::kLapack
                                 : FactorProvider::kImce);
}

// ------------------------------------------------------------- runners

// Each runner calls the routine on the path `w` with copies of the host
// operands (on the device for cuSOLVER) and writes the results back.
template <class T>
Status RunLu(Which w, Mat<T>& a, Vec<index_t>& p) {
  Host(w);
  if (w != Which::kCusolver) {
    return LuFactor<T>(a.View(), p.View());
  }
  OnDevice<T> da(a.data());
  OnDevice<index_t> dp(p.data());
  const Status s = LuFactor<T>(da.Matrix(a.rows(), a.cols(), a.ld()),
                               dp.Vector(p.size(), 1));
  da.Get(a.data());
  dp.Get(p.data());
  return s;
}

template <class T>
Status RunLuSolve(Which w, Mat<T>& lu, Vec<index_t>& p, Mat<T>& b) {
  Host(w);
  if (w != Which::kCusolver) {
    return LuSolve<T>(lu.View(), p.View(), b.View());
  }
  OnDevice<T> dlu(lu.data());
  OnDevice<index_t> dp(p.data());
  OnDevice<T> db(b.data());
  const Status s = LuSolve<T>(dlu.Matrix(lu.rows(), lu.cols(), lu.ld()),
                              dp.Vector(p.size(), 1),
                              db.Matrix(b.rows(), b.cols(), b.ld()));
  db.Get(b.data());
  return s;
}

template <class T>
Status RunCholesky(Which w, Mat<T>& a) {
  Host(w);
  if (w != Which::kCusolver) {
    return CholeskyFactor<T>(a.View());
  }
  OnDevice<T> da(a.data());
  const Status s = CholeskyFactor<T>(da.Matrix(a.rows(), a.cols(), a.ld()));
  da.Get(a.data());
  return s;
}

template <class T>
Status RunCholeskySolve(Which w, Mat<T>& l, Mat<T>& b) {
  Host(w);
  if (w != Which::kCusolver) {
    return CholeskySolve<T>(l.View(), b.View());
  }
  OnDevice<T> dl(l.data());
  OnDevice<T> db(b.data());
  const Status s = CholeskySolve<T>(dl.Matrix(l.rows(), l.cols(), l.ld()),
                                    db.Matrix(b.rows(), b.cols(), b.ld()));
  db.Get(b.data());
  return s;
}

template <class T>
Status RunQr(Which w, Mat<T>& a, Vec<T>& tau) {
  Host(w);
  if (w != Which::kCusolver) {
    return QrFactor<T>(a.View(), tau.View());
  }
  OnDevice<T> da(a.data());
  OnDevice<T> dt(tau.data());
  const Status s = QrFactor<T>(da.Matrix(a.rows(), a.cols(), a.ld()),
                               dt.Vector(tau.size(), 1));
  da.Get(a.data());
  dt.Get(tau.data());
  return s;
}

template <class T>
Status RunApplyQ(Which w, QrOperation op, Mat<T>& qr, Vec<T>& tau,
                 Mat<T>& c) {
  Host(w);
  if (w != Which::kCusolver) {
    return QrApplyQ<T>(op, qr.View(), tau.View(), c.View());
  }
  OnDevice<T> dq(qr.data());
  OnDevice<T> dt(tau.data());
  OnDevice<T> dc(c.data());
  const Status s = QrApplyQ<T>(op, dq.Matrix(qr.rows(), qr.cols(), qr.ld()),
                               dt.Vector(tau.size(), 1),
                               dc.Matrix(c.rows(), c.cols(), c.ld()));
  dc.Get(c.data());
  return s;
}

template <class T>
Status RunSvd(Which w, Mat<T>& a, Vec<T>& s, Mat<T>& u, Mat<T>& vt) {
  Host(w);
  if (w != Which::kCusolver) {
    return Svd<T>(a.View(), s.View(), u.View(), vt.View());
  }
  OnDevice<T> da(a.data());
  OnDevice<T> ds(s.data());
  OnDevice<T> du(u.data());
  OnDevice<T> dv(vt.data());
  const Status st = Svd<T>(da.Matrix(a.rows(), a.cols(), a.ld()),
                           ds.Vector(s.size(), 1),
                           du.Matrix(u.rows(), u.cols(), u.ld()),
                           dv.Matrix(vt.rows(), vt.cols(), vt.ld()));
  ds.Get(s.data());
  du.Get(u.data());
  dv.Get(vt.data());
  return st;
}

template <class T>
Status RunSingularValues(Which w, Mat<T>& a, Vec<T>& s) {
  Host(w);
  if (w != Which::kCusolver) {
    return SingularValues<T>(a.View(), s.View());
  }
  OnDevice<T> da(a.data());
  OnDevice<T> ds(s.data());
  const Status st = SingularValues<T>(da.Matrix(a.rows(), a.cols(), a.ld()),
                                      ds.Vector(s.size(), 1));
  ds.Get(s.data());
  return st;
}

template <class T>
Status RunSymmetric(Which w, EigenVectors v, Mat<T>& a, Vec<T>& lambda) {
  Host(w);
  if (w != Which::kCusolver) {
    return SymmetricEigen<T>(v, a.View(), lambda.View());
  }
  OnDevice<T> da(a.data());
  OnDevice<T> dl(lambda.data());
  const Status s = SymmetricEigen<T>(
      v, da.Matrix(a.rows(), a.cols(), a.ld()), dl.Vector(lambda.size(), 1));
  da.Get(a.data());
  dl.Get(lambda.data());
  return s;
}

// --------------------------------------------------------------- inputs

std::vector<LD> Spread(index_t n, LD low, LD high) {
  std::vector<LD> v;
  for (index_t k = 0; k < n; ++k) {
    v.push_back(n == 1 ? high
                       : high - ((high - low) * static_cast<LD>(k) /
                                 static_cast<LD>(n - 1)));
  }
  return v;
}

// k = ||A||_F ||A^-1||_F for singular values `sigma`.
LD Condition(const std::vector<LD>& sigma) {
  LD s = 0;
  LD r = 0;
  for (const LD x : sigma) {
    s += x * x;
    r += 1 / (x * x);
  }
  return std::sqrt(s * r);
}

Ref RandomMatrix(index_t m, index_t n, std::uint64_t seed) {
  Draw draw(seed);
  Ref a(m, n);
  for (auto& x : a.v) {
    x = draw.Next();
  }
  return a;
}

template <class T>
LD Distance(const Mat<T>& x, const Mat<T>& y) {
  return Frobenius(Subtract(x.ToRef(), y.ToRef()));
}

// ---------------------------------------------------------------- tests

TYPED_TEST(FactorParity, LuSolutionsAgreeAndFactorsCross) {
  using T = TypeParam;
  for (const Which w : Providers()) {
    for (const index_t n : {1, 5, 33}) {
      const std::vector<LD> sigma = Spread(n, 1, 10);
      const LD k = Condition(sigma);
      const LD eta = 10 * n * kU<T>;
      const Mat<T> a0 = Mat<T>::FromRef(WithSingularValues(n, n, sigma, n), 1);
      const Mat<T> b0 = Mat<T>::FromRef(RandomMatrix(n, 2, 3 + n), 1);
      Mat<T> f1 = a0;
      Mat<T> f2 = a0;
      Vec<index_t> p1(n);
      Vec<index_t> p2(n);
      ASSERT_TRUE(RunLu(Which::kImce, f1, p1).ok());
      ASSERT_TRUE(RunLu(w, f2, p2).ok()) << Name(w);
      for (const auto& [fa, pa, fb, pb] :
           {std::tuple{&f1, &p1, Which::kImce, Which::kImce},
            std::tuple{&f2, &p2, w, w}, std::tuple{&f1, &p1, w, w},
            std::tuple{&f2, &p2, Which::kImce, Which::kImce}}) {
        static_cast<void>(pb);
        Mat<T> x = b0;
        ASSERT_TRUE(RunLuSolve(fb, *fa, *pa, x).ok());
        EXPECT_LE(SolveBackwardError(a0.ToRef(), x.ToRef(), b0.ToRef()), eta)
            << Name(w) << " n=" << n;
      }
      Mat<T> x1 = b0;
      Mat<T> x2 = b0;
      ASSERT_TRUE(RunLuSolve(Which::kImce, f1, p1, x1).ok());
      ASSERT_TRUE(RunLuSolve(w, f2, p2, x2).ok());
      EXPECT_LE(Distance(x1, x2), 4 * k * eta * Frobenius(x1.ToRef()))
          << Name(w) << " n=" << n;
    }
  }
}

TYPED_TEST(FactorParity, CholeskySolutionsAgreeAndFactorsCross) {
  using T = TypeParam;
  for (const Which w : Providers()) {
    for (const index_t n : {1, 6, 30}) {
      const std::vector<LD> lambda = Spread(n, 1, 10);
      const LD k = Condition(lambda);
      const LD eta = 10 * n * kU<T>;
      const Mat<T> a0 = Mat<T>::FromRef(WithEigenvalues(lambda, 2 * n), 1);
      const Mat<T> b0 = Mat<T>::FromRef(RandomMatrix(n, 2, 5 + n));
      Mat<T> l1 = a0;
      Mat<T> l2 = a0;
      ASSERT_TRUE(RunCholesky(Which::kImce, l1).ok());
      ASSERT_TRUE(RunCholesky(w, l2).ok()) << Name(w);
      Mat<T> x1 = b0;
      Mat<T> x2 = b0;
      Mat<T> x12 = b0;
      Mat<T> x21 = b0;
      ASSERT_TRUE(RunCholeskySolve(Which::kImce, l1, x1).ok());
      ASSERT_TRUE(RunCholeskySolve(w, l2, x2).ok());
      ASSERT_TRUE(RunCholeskySolve(w, l1, x12).ok());
      ASSERT_TRUE(RunCholeskySolve(Which::kImce, l2, x21).ok());
      for (const Mat<T>* x : {&x1, &x2, &x12, &x21}) {
        EXPECT_LE(SolveBackwardError(a0.ToRef(), x->ToRef(), b0.ToRef()), eta)
            << Name(w) << " n=" << n;
      }
      EXPECT_LE(Distance(x1, x2), 4 * k * eta * Frobenius(x1.ToRef()));
    }
  }
}

TYPED_TEST(FactorParity, LdltSolutionsAgreeAndFactorsCross) {
  using T = TypeParam;
  for (const Which w : Providers()) {
    if (w == Which::kCusolver) {
      continue;  // not a cuSOLVER routine
    }
    for (const index_t n : {1, 7, 30}) {
      std::vector<LD> lambda = Spread(n, 1, 10);
      for (std::size_t i = 0; i < lambda.size(); i += 2) {
        lambda[i] = -lambda[i];
      }
      const LD k = Condition(lambda);
      const LD eta = 10 * n * kU<T>;
      const Mat<T> a0 = Mat<T>::FromRef(WithEigenvalues(lambda, 9 + n), 1);
      const Mat<T> b0 = Mat<T>::FromRef(RandomMatrix(n, 2, 1 + n));
      Mat<T> f1 = a0;
      Mat<T> f2 = a0;
      Vec<index_t> p1(n);
      Vec<index_t> p2(n);
      Host(Which::kImce);
      ASSERT_TRUE(LdltFactor<T>(f1.View(), p1.View()).ok());
      Host(w);
      ASSERT_TRUE(LdltFactor<T>(f2.View(), p2.View()).ok());
      Mat<T> x[4] = {b0, b0, b0, b0};
      const struct {
        Mat<T>* f;
        Vec<index_t>* p;
        Which solve;
      } runs[4] = {{&f1, &p1, Which::kImce},
                   {&f2, &p2, w},
                   {&f1, &p1, w},
                   {&f2, &p2, Which::kImce}};
      for (int r = 0; r < 4; ++r) {
        Host(runs[r].solve);
        ASSERT_TRUE(
            LdltSolve<T>(runs[r].f->View(), runs[r].p->View(), x[r].View())
                .ok());
        EXPECT_LE(SolveBackwardError(a0.ToRef(), x[r].ToRef(), b0.ToRef()),
                  eta)
            << Name(w) << " n=" << n << " run " << r;
      }
      EXPECT_LE(Distance(x[0], x[1]), 4 * k * eta * Frobenius(x[0].ToRef()));
    }
  }
}

TYPED_TEST(FactorParity, QrFactorsAgreeAndCross) {
  using T = TypeParam;
  for (const Which w : Providers()) {
    for (const auto& [m, n] : std::vector<std::pair<index_t, index_t>>{
             {12, 7}, {7, 12}, {16, 16}, {1, 3}}) {
      const index_t kk = std::min(m, n);
      const std::vector<LD> sigma = Spread(kk, 1, 10);
      const LD k = Condition(sigma);
      const index_t big = std::max(m, n);
      const LD eta = 20 * big * kU<T>;
      const Mat<T> a0 =
          Mat<T>::FromRef(WithSingularValues(m, n, sigma, m + 3 * n), 1);
      Mat<T> f[2] = {a0, a0};
      Vec<T> tau[2] = {Vec<T>(kk), Vec<T>(kk)};
      ASSERT_TRUE(RunQr(Which::kImce, f[0], tau[0]).ok());
      ASSERT_TRUE(RunQr(w, f[1], tau[1]).ok()) << Name(w);
      Ref r[2];
      for (int i = 0; i < 2; ++i) {
        r[i] = Ref(m, n);
        for (index_t j = 0; j < n; ++j) {
          for (index_t row = 0; row <= std::min(j, m - 1); ++row) {
            r[i](row, j) = static_cast<LD>(f[i](row, j));
          }
        }
        for (const Which apply : {Which::kImce, w}) {  // factors cross
          Mat<T> q = Mat<T>::FromRef(Identity(m));
          ASSERT_TRUE(RunApplyQ(apply, QrOperation::kQ, f[i], tau[i], q).ok());
          EXPECT_LE(Frobenius(Subtract(Multiply(q.ToRef(), r[i]),
                                       a0.ToRef())),
                    eta * Frobenius(a0.ToRef()))
              << Name(w) << " " << m << "x" << n;
          EXPECT_LE(OrthogonalityError(q.ToRef()), eta);
          Mat<T> c = a0;
          ASSERT_TRUE(
              RunApplyQ(apply, QrOperation::kQTranspose, f[i], tau[i], c)
                  .ok());
          EXPECT_LE(Frobenius(Subtract(c.ToRef(), r[i])),
                    eta * Frobenius(a0.ToRef()));
        }
      }
      EXPECT_LE(Frobenius(Subtract(r[0], r[1])),
                4 * k * eta * Frobenius(a0.ToRef()))
          << Name(w) << " " << m << "x" << n;
    }
  }
}

TYPED_TEST(FactorParity, PivotedQrPermutationsAndFactorsAgree) {
  using T = TypeParam;
  for (const Which w : Providers()) {
    if (w == Which::kCusolver) {
      continue;
    }
    const index_t m = 10;
    const index_t n = 6;
    Ref a = RandomMatrix(m, n, 71);
    // Column j scaled by 4^((5 j) % 6): the pivot order is unambiguous.
    for (index_t j = 0; j < n; ++j) {
      for (index_t i = 0; i < m; ++i) {
        a(i, j) = std::ldexp(a(i, j), 2 * static_cast<int>((5 * j) % 6));
      }
    }
    const Mat<T> a0 = Mat<T>::FromRef(a, 1);
    Mat<T> f[2] = {a0, a0};
    Vec<index_t> p[2] = {Vec<index_t>(n), Vec<index_t>(n)};
    Vec<T> tau[2] = {Vec<T>(n), Vec<T>(n)};
    for (int i = 0; i < 2; ++i) {
      Host(i == 0 ? Which::kImce : w);
      ASSERT_TRUE(QrPivotedFactor<T>(f[i].View(), p[i].View(), tau[i].View())
                      .ok());
    }
    for (index_t j = 0; j < n; ++j) {
      EXPECT_EQ(p[0][j], p[1][j]) << j;
    }
    for (int i = 0; i < 2; ++i) {  // A P = Q R, Q applied by both paths
      Ref ap(m, n);
      Ref r(m, n);
      for (index_t j = 0; j < n; ++j) {
        for (index_t row = 0; row < m; ++row) {
          ap(row, j) = static_cast<LD>(a0(row, p[i][j]));
          r(row, j) = row <= j ? static_cast<LD>(f[i](row, j)) : 0;
        }
      }
      for (const Which apply : {Which::kImce, w}) {
        Mat<T> q = Mat<T>::FromRef(Identity(m));
        ASSERT_TRUE(RunApplyQ(apply, QrOperation::kQ, f[i], tau[i], q).ok());
        EXPECT_LE(Frobenius(Subtract(Multiply(q.ToRef(), r), ap)),
                  20 * m * kU<T> * Frobenius(a0.ToRef()))
            << Name(w) << " factor " << i;
      }
    }
  }
}

TYPED_TEST(FactorParity, SingularValuesAndVectorsAgree) {
  using T = TypeParam;
  for (const Which w : Providers()) {
    for (const auto& [m, n] : std::vector<std::pair<index_t, index_t>>{
             {12, 7}, {7, 12}, {16, 16}}) {
      if (w == Which::kCusolver && m < n) {
        continue;  // cuSOLVER serves rows >= columns
      }
      const index_t kk = std::min(m, n);
      const index_t big = std::max(m, n);
      std::vector<LD> sigma = Spread(kk, 0.5L, 10);
      sigma.back() = 0;  // rank deficient
      const Mat<T> a0 =
          Mat<T>::FromRef(WithSingularValues(m, n, sigma, 5 * m + n), 1);
      Vec<T> s[2] = {Vec<T>(kk), Vec<T>(kk)};
      for (int i = 0; i < 2; ++i) {
        const Which path = i == 0 ? Which::kImce : w;
        Mat<T> a = a0;
        Mat<T> u(m, kk, 1);
        Mat<T> vt(kk, n, 1);
        ASSERT_TRUE(RunSvd(path, a, s[i], u, vt).ok()) << Name(path);
        Ref us(m, kk);
        for (index_t j = 0; j < kk; ++j) {
          ExpectNear(static_cast<LD>(s[i][j]),
                     sigma[static_cast<std::size_t>(j)], 20 * big * kU<T> * 10,
                     "singular value");
          for (index_t r = 0; r < m; ++r) {
            us(r, j) = static_cast<LD>(u(r, j)) * static_cast<LD>(s[i][j]);
          }
        }
        EXPECT_LE(OrthogonalityError(u.ToRef()), 20 * big * kU<T>);
        EXPECT_LE(OrthogonalityError(Transpose(vt.ToRef())), 20 * big * kU<T>);
        EXPECT_LE(Frobenius(Subtract(Multiply(us, vt.ToRef()), a0.ToRef())),
                  20 * big * kU<T> * Frobenius(a0.ToRef()));
        Mat<T> a2 = a0;
        Vec<T> s2(kk);
        ASSERT_TRUE(RunSingularValues(path, a2, s2).ok());
        for (index_t j = 0; j < kk; ++j) {
          ExpectNear(static_cast<LD>(s2[j]),
                     sigma[static_cast<std::size_t>(j)], 20 * big * kU<T> * 10,
                     "singular value (values only)");
        }
      }
      for (index_t j = 0; j < kk; ++j) {
        ExpectNear(static_cast<LD>(s[1][j]), static_cast<LD>(s[0][j]),
                   2 * 20 * big * kU<T> * 10, "agreement");
      }
    }
  }
}

TYPED_TEST(FactorParity, SymmetricEigenvaluesAndVectorsAgree) {
  using T = TypeParam;
  for (const Which w : Providers()) {
    for (const index_t n : {1, 8, 24}) {
      std::vector<LD> lambda = Spread(n, -10, 10);
      std::reverse(lambda.begin(), lambda.end());  // increasing
      if (n > 3) {
        lambda[1] = lambda[2];  // a repeated eigenvalue
      }
      const Ref sym = WithEigenvalues(lambda, 13 * n);
      Vec<T> l[2] = {Vec<T>(n), Vec<T>(n)};
      for (int i = 0; i < 2; ++i) {
        const Which path = i == 0 ? Which::kImce : w;
        Mat<T> a = Mat<T>::FromRef(sym, 1);
        ASSERT_TRUE(RunSymmetric(path, EigenVectors::kYes, a, l[i]).ok());
        Ref vl(n, n);
        for (index_t j = 0; j < n; ++j) {
          ExpectNear(static_cast<LD>(l[i][j]),
                     lambda[static_cast<std::size_t>(j)], 20 * n * kU<T> * 10,
                     "eigenvalue");
          for (index_t r = 0; r < n; ++r) {
            vl(r, j) = static_cast<LD>(a(r, j)) * static_cast<LD>(l[i][j]);
          }
        }
        EXPECT_LE(OrthogonalityError(a.ToRef()), 20 * n * kU<T>);
        EXPECT_LE(Frobenius(Subtract(
                      Multiply(Mat<T>::FromRef(sym).ToRef(), a.ToRef()), vl)),
                  20 * n * kU<T> * 10 * std::sqrt(static_cast<LD>(n)));
        Mat<T> a2 = Mat<T>::FromRef(sym);
        Vec<T> l2(n);
        ASSERT_TRUE(RunSymmetric(path, EigenVectors::kNo, a2, l2).ok());
        for (index_t j = 0; j < n; ++j) {
          ExpectNear(static_cast<LD>(l2[j]),
                     lambda[static_cast<std::size_t>(j)], 20 * n * kU<T> * 10,
                     "eigenvalue (values only)");
        }
      }
      for (index_t j = 0; j < n; ++j) {
        ExpectNear(static_cast<LD>(l[1][j]), static_cast<LD>(l[0][j]),
                   2 * 20 * n * kU<T> * 10, "agreement");
      }
    }
  }
}

TYPED_TEST(FactorParity, HostOnlyRoutinesAgreeWithLapack) {
  using T = TypeParam;
  if (!kLapackBuild) {
    EXPECT_FALSE(FactorProviderBuilt(FactorProvider::kLapack));
    return;
  }
  const index_t n = 9;
  const std::vector<LD> sigma = Spread(n, 1, 10);
  const LD k = Condition(sigma);
  const LD eta = 10 * n * kU<T>;
  const Mat<T> a0 = Mat<T>::FromRef(WithSingularValues(n, n, sigma, 31), 1);
  // Least squares: tall inconsistent, wide.
  for (const auto& [m, c] :
       std::vector<std::pair<index_t, index_t>>{{14, 6}, {6, 14}}) {
    const std::vector<LD> sg = Spread(std::min(m, c), 1, 10);
    const LD kl = Condition(sg);
    const Mat<T> l0 = Mat<T>::FromRef(WithSingularValues(m, c, sg, 3 * m), 1);
    const Mat<T> b0 = Mat<T>::FromRef(RandomMatrix(std::max(m, c), 1, 8), 1);
    Mat<T> x[2] = {b0, b0};
    for (int i = 0; i < 2; ++i) {
      Host(i == 0 ? Which::kImce : Which::kLapack);
      Mat<T> a = l0;
      ASSERT_TRUE(LeastSquares<T>(a.View(), x[i].View()).ok());
    }
    LD dx = 0;
    LD nx = 0;
    for (index_t i = 0; i < c; ++i) {
      dx += std::pow(static_cast<LD>(x[1](i, 0)) - static_cast<LD>(x[0](i, 0)),
                     2);
      nx += std::pow(static_cast<LD>(x[0](i, 0)), 2);
    }
    const LD el = 20 * std::max(m, c) * kU<T>;
    EXPECT_LE(std::sqrt(dx),
              4 * ((kl * el * std::sqrt(nx)) +
                   (kl * kl * el * Frobenius(b0.ToRef()) /
                    Frobenius(l0.ToRef()))))
        << m << "x" << c;
  }
  // General eigenvalues of a normal matrix: each within its bound of the
  // exact values, so the two agree.
  {
    Ref d(4, 4);
    d(0, 0) = 1;
    d(0, 1) = -2;
    d(1, 0) = 2;
    d(1, 1) = 1;
    d(2, 2) = -3;
    d(3, 3) = 0.5L;
    const Ref q = RandomOrthogonal(4, 5);
    const Ref ar = Multiply(Multiply(q, d), Transpose(q));
    const std::vector<std::complex<LD>> exact = {{1, 2}, {1, -2}, {-3, 0},
                                                 {0.5L, 0}};
    for (const Which path : {Which::kImce, Which::kLapack}) {
      Host(path);
      Mat<T> a = Mat<T>::FromRef(ar);
      Vec<T> wr(4);
      Vec<T> wi(4);
      ASSERT_TRUE(GeneralEigenvalues<T>(a.View(), wr.View(), wi.View()).ok());
      for (index_t i = 0; i < 4; ++i) {
        LD best = std::numeric_limits<LD>::infinity();
        for (const auto& z : exact) {
          best = std::min(best, std::abs(std::complex<LD>(wr[i], wi[i]) - z));
        }
        EXPECT_LE(best, 50 * 4 * kU<T> * 2 * Frobenius(ar)) << Name(path);
      }
    }
  }
  // Determinant and inverse.
  Result<T> det[2] = {T{0}, T{0}};
  Mat<T> inv[2] = {Mat<T>(n, n), Mat<T>(n, n)};
  for (int i = 0; i < 2; ++i) {
    Host(i == 0 ? Which::kImce : Which::kLapack);
    Mat<T> a = a0;
    Mat<T> a2 = a0;
    Vec<index_t> p(n);
    det[i] = Determinant<T>(a.View(), p.View());
    ASSERT_TRUE(det[i].ok());
    ASSERT_TRUE(Inverse<T>(a2.View(), p.View(), inv[i].View()).ok());
    EXPECT_LE(SolveBackwardError(a0.ToRef(), inv[i].ToRef(), Identity(n)),
              eta);
  }
  ExpectNear(static_cast<LD>(*det[1]), static_cast<LD>(*det[0]),
             4 * n * k * eta * std::fabs(static_cast<LD>(*det[0])),
             "determinant");
  EXPECT_LE(Distance(inv[0], inv[1]), 4 * k * eta * Frobenius(inv[0].ToRef()));
}

TYPED_TEST(FactorParity, SingularAndIndefiniteReportsAgree) {
  using T = TypeParam;
  for (const Which w : Providers()) {
    const std::vector<std::vector<std::vector<LD>>> singular = {
        {{1, 2}, {3, 6}}, {{1, 2, 3}, {4, 5, 6}, {7, 8, 9}}, {{0, 0}, {0, 0}}};
    for (const auto& rows : singular) {
      Ref r(static_cast<index_t>(rows.size()),
            static_cast<index_t>(rows.size()));
      for (index_t i = 0; i < r.rows; ++i) {
        for (index_t j = 0; j < r.cols; ++j) {
          r(i, j) =
              rows[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
        }
      }
      for (const Which path : {Which::kImce, w}) {
        Mat<T> a = Mat<T>::FromRef(r);
        Vec<index_t> p(r.rows);
        EXPECT_EQ(RunLu(path, a, p).code(), ErrorCode::kNumerical)
            << Name(path);
        Mat<T> c = Mat<T>::FromRef(r);
        EXPECT_EQ(RunCholesky(path, c).code(), ErrorCode::kNumerical)
            << Name(path);
      }
    }
    for (const Which path : {Which::kImce, w}) {  // indefinite
      Mat<T> c = Mat<T>::FromRef(WithEigenvalues({3, -1, 2}, 4));
      const Status s = RunCholesky(path, c);
      EXPECT_EQ(s.code(), ErrorCode::kNumerical) << Name(path);
      if (w == Which::kLapack) {
        Host(path);
        Mat<T> l = Mat<T>::FromRef(Ref([] {
          Ref r(2, 2);
          r(0, 0) = 1;
          r(0, 1) = 1;
          r(1, 0) = 1;
          r(1, 1) = 1;
          return r;
        }()));
        Vec<index_t> p(2);
        EXPECT_EQ(LdltFactor<T>(l.View(), p.View()).code(),
                  ErrorCode::kNumerical)
            << Name(path);
      }
    }
  }
}

}  // namespace
}  // namespace imce::internal_factor_test
