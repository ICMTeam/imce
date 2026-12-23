// SPDX-License-Identifier: Apache-2.0
// The rounding tests of BLAS levels 2 and 3 (CTX-F-BLAS23, ADR 0016): on
// data that are not exact in the scalar type, every path of the build (the
// host, the device through the IMCE implementation, the device through
// cuBLAS) must agree with the reference definitions (blas23_reference.h),
// evaluated in long double on the same rounded inputs, within the standard
// error bound of the computation: for an element that is a sum of K
// products scaled by alpha, plus beta times the old value,
//
//   |computed - exact| <= c * gamma(K + 6) * M,   gamma(n) = n u / (1 - n u),
//
// where M is the same definition evaluated on the magnitudes (the sum of
// the magnitudes of its terms), u the unit roundoff of the real type, and
// c = 1 for real and sqrt(2) for complex arithmetic (Higham, Accuracy and
// Stability of Numerical Algorithms, 2nd ed., sections 3.1 and 3.6; the 6
// covers the products, the scaling by alpha and beta and the final sum, for
// any order of the summation, fused or not). Two paths that both meet the
// bound differ by at most twice it, which is the parity of the provider
// with the IMCE implementation. The bound is far below the effect of a
// wrong index, a missing conjugate or a lost term (of the order of M).
//
// The triangular solves are left out: their forward error depends on the
// condition of the matrix, not on a bound of this form; the exact tests
// check them on every path.
#include <gtest/gtest.h>

#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

#include "blas23_cases.h"
#include "blas23_reference.h"
#include "blas23_test_support.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas2.h"
#include "imce/foundation/linalg/blas3.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/parallel.h"

namespace {

using imce::BlasReal;
using imce::Complex;
using imce::ComplexBlasScalar;
using imce::Diagonal;
using imce::index_t;
using imce::Launched;
using imce::Side;
using imce::Transpose;
using imce::Triangle;
using imce::internal_blas23_test::AllTransposes;
using imce::internal_blas23_test::Dense;
using imce::internal_blas23_test::Draw;
using imce::internal_blas23_test::Factors;
using imce::internal_blas23_test::InTriangle;
using imce::internal_blas23_test::MatMul;
using imce::internal_blas23_test::MatrixImage;
using imce::internal_blas23_test::MatVec;
using imce::internal_blas23_test::Name;
using imce::internal_blas23_test::NotANumber;
using imce::internal_blas23_test::Op;
using imce::internal_blas23_test::Path;
using imce::internal_blas23_test::Paths;
using imce::internal_blas23_test::RankK;
using imce::internal_blas23_test::Same;
using imce::internal_blas23_test::Select;
using imce::internal_blas23_test::Set;
using imce::internal_blas23_test::Stored;
using imce::internal_blas23_test::UpdateKind;
using imce::internal_blas23_test::VectorImage;

using L = std::complex<long double>;
using M = long double;

template <class T>
class Parity : public ::testing::Test {};

using AllTypes =
    ::testing::Types<float, double, Complex<float>, Complex<double>>;
TYPED_TEST_SUITE(Parity, AllTypes);

// ------------------------------------------------------------- values

// A value in (-1, 1) that is not a short binary fraction, rounded to T.
template <class T>
T Value(Draw& draw) {
  constexpr int kSpan = 1000000;
  constexpr long double kScale = 999983.0L;  // a prime: inexact quotients
  const auto part = [&] {
    return static_cast<long double>(draw.Next(-kSpan, kSpan)) / kScale;
  };
  if constexpr (ComplexBlasScalar<T>) {
    using R = typename T::value_type;
    const long double re = part();
    const long double im = part();
    return T(static_cast<R>(re), static_cast<R>(im));
  } else {
    return static_cast<T>(part());
  }
}

// The exact value of `v` in the wide types.
template <class T>
L Wide(const T& v) {
  if constexpr (ComplexBlasScalar<T>) {
    return {static_cast<long double>(v.real()),
            static_cast<long double>(v.imag())};
  } else {
    return {static_cast<long double>(v), 0.0L};
  }
}

template <class T>
Dense<T> RandomDense(Draw& draw, index_t rows, index_t cols) {
  Dense<T> a(rows, cols);
  for (T& v : a.v) {
    v = Value<T>(draw);
  }
  return a;
}

// A Hermitian (complex T) or symmetric matrix of order n.
template <class T>
Dense<T> RandomSymmetric(Draw& draw, index_t n, bool hermitian) {
  Dense<T> a = RandomDense<T>(draw, n, n);
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = 0; i < j; ++i) {
      if constexpr (ComplexBlasScalar<T>) {
        a(i, j) = hermitian ? imce::Conj(a(j, i)) : a(j, i);
      } else {
        a(i, j) = a(j, i);
      }
    }
    if constexpr (ComplexBlasScalar<T>) {
      if (hermitian) {
        a(j, j) = T(a(j, j).real(), 0);
      }
    }
  }
  return a;
}

template <class T>
Dense<L> WideOf(const Dense<T>& a) {
  Dense<L> w(a.rows, a.cols);
  for (std::size_t k = 0; k < a.v.size(); ++k) {
    w.v[k] = Wide(a.v[k]);
  }
  return w;
}

template <class T>
Dense<M> MagnitudeOf(const Dense<T>& a) {
  Dense<M> w(a.rows, a.cols);
  for (std::size_t k = 0; k < a.v.size(); ++k) {
    w.v[k] = std::abs(Wide(a.v[k]));
  }
  return w;
}

template <class T>
std::vector<L> WideOf(const std::vector<T>& x) {
  std::vector<L> w;
  w.reserve(x.size());
  for (const T& v : x) {
    w.push_back(Wide(v));
  }
  return w;
}

template <class T>
std::vector<M> MagnitudeOf(const std::vector<T>& x) {
  std::vector<M> w;
  w.reserve(x.size());
  for (const T& v : x) {
    w.push_back(std::abs(Wide(v)));
  }
  return w;
}

// `a` in full (`region` = all) or the triangle `upper` of it, NaN elsewhere
// and in one padding row.
template <class T>
MatrixImage<T> ImageOf(const Dense<T>& a, bool all, bool upper) {
  MatrixImage<T> image(a.rows, a.cols, 1);
  for (index_t j = 0; j < a.cols; ++j) {
    for (index_t i = 0; i < a.rows; ++i) {
      if (all || InTriangle(upper, a.rows, i, j)) {
        image(i, j) = a(i, j);
      }
    }
  }
  return image;
}

template <class T>
VectorImage<T> ImageOf(const std::vector<T>& x, index_t inc) {
  VectorImage<T> image(static_cast<index_t>(x.size()), inc);
  for (std::size_t i = 0; i < x.size(); ++i) {
    image[static_cast<index_t>(i)] = x[i];
  }
  return image;
}

// ------------------------------------------------------------- bounds

// c * gamma(terms + 6) for T.
template <class T>
long double Bound(index_t terms) {
  using R = BlasReal<T>;
  const long double u = std::numeric_limits<R>::epsilon() / 2.0L;
  const long double n = static_cast<long double>(terms + 6);
  const long double c =
      ComplexBlasScalar<T> ? std::numbers::sqrt2_v<long double> : 1.0L;
  return c * n * u / (1.0L - (n * u));
}

// Expects element `got` within the bound of `exact` (magnitude `size`).
template <class T>
void ExpectNear(const T& got, const L& exact, M size, index_t terms,
                const std::string& label) {
  const long double error = std::abs(Wide(got) - exact);
  const long double allowed = Bound<T>(terms) * size;
  EXPECT_LE(error, allowed)
      << label << ": got (" << Wide(got).real() << ", " << Wide(got).imag()
      << "), exact (" << exact.real() << ", " << exact.imag() << ")";
}

// Expects the stored matrix `got` (leading dimension ld) near `exact` in
// `region` and the rest of its image, padding rows included, unchanged
// (NaN).
template <class T>
void ExpectMatrixNear(const std::vector<T>& got, index_t ld,
                      const Dense<L>& exact, const Dense<M>& size,
                      index_t terms, bool all, bool upper) {
  for (index_t j = 0; j < exact.cols; ++j) {
    for (index_t i = 0; i < ld; ++i) {  // the padding rows included
      const T& value = got[static_cast<std::size_t>(i + (j * ld))];
      const std::string label =
          "(" + std::to_string(i) + ", " + std::to_string(j) + ")";
      if (i < exact.rows && (all || InTriangle(upper, exact.rows, i, j))) {
        ExpectNear(value, exact(i, j), size(i, j), terms, label);
      } else {
        EXPECT_TRUE(Same(value, NotANumber<T>())) << label << " written";
      }
    }
  }
}

template <class T>
void ExpectVectorNear(const std::vector<T>& got, index_t inc,
                      const std::vector<L>& exact, const std::vector<M>& size,
                      index_t terms) {
  for (std::size_t i = 0; i < exact.size(); ++i) {
    ExpectNear(got[i * static_cast<std::size_t>(inc)], exact[i], size[i], terms,
               "element " + std::to_string(i));
  }
}

// The scalars of a call and their magnitudes.
template <class T>
struct Scalar {
  T value;
  L wide;
  M size;
};

template <class T>
Scalar<T> ScalarOf(const T& v) {
  return {v, Wide(v), std::abs(Wide(v))};
}

template <class T>
Scalar<T> ScalarOf(Draw& draw) {
  return ScalarOf<T>(Value<T>(draw) + T(BlasReal<T>(1.5)));  // away from 0
}

// The real part of `s`, as a scalar of type T.
template <class T>
Scalar<T> RealPartOf(const Scalar<T>& s) {
  return ScalarOf<T>(T(static_cast<BlasReal<T>>(s.wide.real())));
}

constexpr Factors kGeneral{};  // alpha != 0, beta not 0 or 1

// ------------------------------------------------------------ level 2

TYPED_TEST(Parity, GemvAndTrmvMeetTheErrorBound) {
  using T = TypeParam;
  for (const Path& path : Paths()) {
    Draw draw(101);  // the same inputs on every path
    for (const Transpose trans : AllTransposes()) {
      SCOPED_TRACE(path.Name() + " gemv " + Name(trans));
      const index_t m = 37;
      const index_t n = 23;
      const bool no = trans == Transpose::kNo;
      const Dense<T> a = RandomDense<T>(draw, m, n);
      const std::vector<T> x = RandomDense<T>(draw, no ? n : m, 1).v;
      const std::vector<T> y = RandomDense<T>(draw, no ? m : n, 1).v;
      const Scalar<T> alpha = ScalarOf<T>(draw);
      const Scalar<T> beta = ScalarOf<T>(draw);
      const auto pa = ImageOf(a, true, true).Put(path.space);
      const auto px = ImageOf(x, 2).Put(path.space);
      const auto py = ImageOf(y, 3).Put(path.space);
      Select(path);
      const Launched launched =
          imce::Gemv(trans, alpha.value, pa.view, px.view, beta.value, py.view);
      ASSERT_TRUE(launched.ok()) << launched.status().message();
      std::vector<L> exact = WideOf(y);
      std::vector<M> size = MagnitudeOf(y);
      MatVec(Op(trans, WideOf(a)), WideOf(x), alpha.wide, beta.wide, kGeneral,
             exact);
      MatVec(Op(trans, MagnitudeOf(a)), MagnitudeOf(x), alpha.size, beta.size,
             kGeneral, size);
      ExpectVectorNear(Stored(py), 3, exact, size, no ? n : m);
    }
    for (const Transpose trans : AllTransposes()) {
      for (const bool upper : {true, false}) {
        SCOPED_TRACE(path.Name() + " trmv " + Name(trans) +
                     (upper ? " U" : " L"));
        const index_t n = 50;
        Dense<T> a = RandomDense<T>(draw, n, n);
        for (index_t j = 0; j < n; ++j) {
          for (index_t i = 0; i < n; ++i) {
            a(i, j) = InTriangle(upper, n, i, j) ? a(i, j) : T{};
          }
        }
        const std::vector<T> x = RandomDense<T>(draw, n, 1).v;
        const auto pa = ImageOf(a, false, upper).Put(path.space);
        const auto px = ImageOf(x, 2).Put(path.space);
        Select(path);
        const Launched launched =
            imce::Trmv(upper ? Triangle::kUpper : Triangle::kLower, trans,
                       Diagonal::kNonUnit, pa.view, px.view);
        ASSERT_TRUE(launched.ok()) << launched.status().message();
        std::vector<L> exact(static_cast<std::size_t>(n));
        std::vector<M> size(static_cast<std::size_t>(n));
        const Factors product{false, true, false};
        MatVec(Op(trans, WideOf(a)), WideOf(x), L{1.0L}, L{}, product, exact);
        MatVec(Op(trans, MagnitudeOf(a)), MagnitudeOf(x), M{1.0L}, M{}, product,
               size);
        ExpectVectorNear(Stored(px), 2, exact, size, n);
      }
    }
  }
}

// ------------------------------------------------------------ level 3

TYPED_TEST(Parity, GemmMeetsTheErrorBound) {
  using T = TypeParam;
  const index_t m = 19;
  const index_t n = 13;
  const index_t k = 211;
  for (const Path& path : Paths()) {
    Draw draw(102);  // the same inputs on every path
    for (const Transpose ta : AllTransposes()) {
      for (const Transpose tb : AllTransposes()) {
        SCOPED_TRACE(path.Name() + " gemm " + Name(ta) + Name(tb));
        const Dense<T> a = ta == Transpose::kNo ? RandomDense<T>(draw, m, k)
                                                : RandomDense<T>(draw, k, m);
        const Dense<T> b = tb == Transpose::kNo ? RandomDense<T>(draw, k, n)
                                                : RandomDense<T>(draw, n, k);
        const Dense<T> c = RandomDense<T>(draw, m, n);
        const Scalar<T> alpha = ScalarOf<T>(draw);
        const Scalar<T> beta = ScalarOf<T>(draw);
        const auto image = ImageOf(c, true, true);
        const auto pa = ImageOf(a, true, true).Put(path.space);
        const auto pb = ImageOf(b, true, true).Put(path.space);
        const auto pc = image.Put(path.space);
        Select(path);
        const Launched launched = imce::Gemm(ta, tb, alpha.value, pa.view,
                                             pb.view, beta.value, pc.view);
        ASSERT_TRUE(launched.ok()) << launched.status().message();
        Dense<L> exact = WideOf(c);
        Dense<M> size = MagnitudeOf(c);
        MatMul(Op(ta, WideOf(a)), Op(tb, WideOf(b)), alpha.wide, beta.wide,
               kGeneral, exact);
        MatMul(Op(ta, MagnitudeOf(a)), Op(tb, MagnitudeOf(b)), alpha.size,
               beta.size, kGeneral, size);
        ExpectMatrixNear(Stored(pc), image.ld, exact, size, k, true, true);
      }
    }
  }
}

template <class T>
void CheckSymm(const Path& path, bool hermitian, Side side, bool upper,
               Draw& draw) {
  SCOPED_TRACE(path.Name() + (hermitian ? " hemm " : " symm ") +
               (side == Side::kLeft ? "L" : "R") + (upper ? "U" : "L"));
  const index_t m = 17;
  const index_t n = 11;
  const bool left = side == Side::kLeft;
  const Dense<T> a = RandomSymmetric<T>(draw, left ? m : n, hermitian);
  const Dense<T> b = RandomDense<T>(draw, m, n);
  const Dense<T> c = RandomDense<T>(draw, m, n);
  const Scalar<T> alpha = ScalarOf<T>(draw);
  const Scalar<T> beta = ScalarOf<T>(draw);
  const auto image = ImageOf(c, true, true);
  const auto pa = ImageOf(a, false, upper).Put(path.space);
  const auto pb = ImageOf(b, true, true).Put(path.space);
  const auto pc = image.Put(path.space);
  Select(path);
  const Triangle triangle = upper ? Triangle::kUpper : Triangle::kLower;
  Launched launched(imce::Status::Ok());
  if constexpr (ComplexBlasScalar<T>) {
    Set(launched, hermitian ? imce::Hemm(side, triangle, alpha.value, pa.view,
                                         pb.view, beta.value, pc.view)
                            : imce::Symm(side, triangle, alpha.value, pa.view,
                                         pb.view, beta.value, pc.view));
  } else {
    Set(launched, imce::Symm(side, triangle, alpha.value, pa.view, pb.view,
                             beta.value, pc.view));
  }
  ASSERT_TRUE(launched.ok()) << launched.status().message();
  Dense<L> exact = WideOf(c);
  Dense<M> size = MagnitudeOf(c);
  if (left) {
    MatMul(WideOf(a), WideOf(b), alpha.wide, beta.wide, kGeneral, exact);
    MatMul(MagnitudeOf(a), MagnitudeOf(b), alpha.size, beta.size, kGeneral,
           size);
  } else {
    MatMul(WideOf(b), WideOf(a), alpha.wide, beta.wide, kGeneral, exact);
    MatMul(MagnitudeOf(b), MagnitudeOf(a), alpha.size, beta.size, kGeneral,
           size);
  }
  ExpectMatrixNear(Stored(pc), image.ld, exact, size, left ? m : n, true, true);
}

TYPED_TEST(Parity, SymmAndHemmMeetTheErrorBound) {
  using T = TypeParam;
  for (const Path& path : Paths()) {
    Draw draw(103);  // the same inputs on every path
    for (const bool hermitian : {false, true}) {
      if (hermitian && !ComplexBlasScalar<T>) {
        continue;
      }
      for (const Side side : {Side::kLeft, Side::kRight}) {
        for (const bool upper : {true, false}) {
          CheckSymm<T>(path, hermitian, side, upper, draw);
        }
      }
    }
  }
}

template <class T>
void CheckRankK(const Path& path, bool two, bool hermitian, Transpose trans,
                bool upper, Draw& draw) {
  SCOPED_TRACE(path.Name() + (hermitian ? " her" : " syr") +
               (two ? "2k " : "k ") + Name(trans) + (upper ? " U" : " L"));
  const index_t n = 15;
  const index_t k = 97;
  const bool no = trans == Transpose::kNo;
  const Dense<T> a =
      no ? RandomDense<T>(draw, n, k) : RandomDense<T>(draw, k, n);
  const Dense<T> b =
      no ? RandomDense<T>(draw, n, k) : RandomDense<T>(draw, k, n);
  const Dense<T> c = RandomSymmetric<T>(draw, n, hermitian);
  Scalar<T> alpha = ScalarOf<T>(draw);
  Scalar<T> beta = ScalarOf<T>(draw);
  if (hermitian) {  // real beta, and a real alpha for xHERK
    beta = RealPartOf(beta);
    if (!two) {
      alpha = RealPartOf(alpha);
    }
  }
  const auto image = ImageOf(c, false, upper);
  const auto pa = ImageOf(a, true, true).Put(path.space);
  const auto pb = ImageOf(b, true, true).Put(path.space);
  const auto pc = image.Put(path.space);
  Select(path);
  const Triangle triangle = upper ? Triangle::kUpper : Triangle::kLower;
  Launched launched(imce::Status::Ok());
  if constexpr (ComplexBlasScalar<T>) {
    using R = BlasReal<T>;
    const R real_alpha = alpha.value.real();
    const R real_beta = beta.value.real();
    if (hermitian) {
      Set(launched, two ? imce::Her2k(triangle, trans, alpha.value, pa.view,
                                      pb.view, real_beta, pc.view)
                        : imce::Herk(triangle, trans, real_alpha, pa.view,
                                     real_beta, pc.view));
    } else {
      Set(launched, two ? imce::Syr2k(triangle, trans, alpha.value, pa.view,
                                      pb.view, beta.value, pc.view)
                        : imce::Syrk(triangle, trans, alpha.value, pa.view,
                                     beta.value, pc.view));
    }
  } else {
    Set(launched, two ? imce::Syr2k(triangle, trans, alpha.value, pa.view,
                                    pb.view, beta.value, pc.view)
                      : imce::Syrk(triangle, trans, alpha.value, pa.view,
                                   beta.value, pc.view));
  }
  ASSERT_TRUE(launched.ok()) << launched.status().message();
  // P = op(A) and Q = op(B) are the logical n x k operands; with D the
  // conjugate for a Hermitian update, P D(P)^T is A^H A for trans = C.
  UpdateKind kind;
  kind.upper = upper;
  kind.conjugate = hermitian;
  kind.hermitian = hermitian;
  kind.two = two;
  Dense<L> exact = WideOf(c);
  Dense<M> size = MagnitudeOf(c);
  const Dense<L> p = Op(trans, WideOf(a));
  const Dense<M> ps = Op(trans, MagnitudeOf(a));
  const Dense<L> q = two ? Op(trans, WideOf(b)) : p;
  const Dense<M> qs = two ? Op(trans, MagnitudeOf(b)) : ps;
  RankK(kind, p, q, alpha.wide, beta.wide, kGeneral, exact);
  RankK(kind, ps, qs, alpha.size, beta.size, kGeneral, size);
  ExpectMatrixNear(Stored(pc), image.ld, exact, size, two ? 2 * k : k, false,
                   upper);
}

TYPED_TEST(Parity, RankKUpdatesMeetTheErrorBound) {
  using T = TypeParam;
  for (const Path& path : Paths()) {
    Draw draw(104);  // the same inputs on every path
    for (const bool two : {false, true}) {
      for (const bool upper : {true, false}) {
        CheckRankK<T>(path, two, false, Transpose::kNo, upper, draw);
        CheckRankK<T>(path, two, false, Transpose::kTranspose, upper, draw);
        if constexpr (ComplexBlasScalar<T>) {
          CheckRankK<T>(path, two, true, Transpose::kNo, upper, draw);
          CheckRankK<T>(path, two, true, Transpose::kConjugateTranspose, upper,
                        draw);
        }
      }
    }
  }
}

template <class T>
void CheckTrmm(const Path& path, Side side, bool upper, Transpose trans,
               Draw& draw) {
  SCOPED_TRACE(path.Name() + " trmm " + (side == Side::kLeft ? "L" : "R") +
               (upper ? "U " : "L ") + Name(trans));
  const index_t m = 16;
  const index_t n = 12;
  const bool left = side == Side::kLeft;
  const index_t order = left ? m : n;
  Dense<T> a = RandomDense<T>(draw, order, order);
  for (index_t j = 0; j < order; ++j) {
    for (index_t i = 0; i < order; ++i) {
      a(i, j) = InTriangle(upper, order, i, j) ? a(i, j) : T{};
    }
  }
  const Dense<T> b = RandomDense<T>(draw, m, n);
  const Scalar<T> alpha = ScalarOf<T>(draw);
  const auto image = ImageOf(b, true, true);
  const auto pa = ImageOf(a, false, upper).Put(path.space);
  const auto pb = image.Put(path.space);
  Select(path);
  const Launched launched =
      imce::Trmm(side, upper ? Triangle::kUpper : Triangle::kLower, trans,
                 Diagonal::kNonUnit, alpha.value, pa.view, pb.view);
  ASSERT_TRUE(launched.ok()) << launched.status().message();
  Dense<L> exact(m, n);
  Dense<M> size(m, n);
  const Factors product{false, true, false};
  if (left) {
    MatMul(Op(trans, WideOf(a)), WideOf(b), alpha.wide, L{}, product, exact);
    MatMul(Op(trans, MagnitudeOf(a)), MagnitudeOf(b), alpha.size, M{}, product,
           size);
  } else {
    MatMul(WideOf(b), Op(trans, WideOf(a)), alpha.wide, L{}, product, exact);
    MatMul(MagnitudeOf(b), Op(trans, MagnitudeOf(a)), alpha.size, M{}, product,
           size);
  }
  ExpectMatrixNear(Stored(pb), image.ld, exact, size, order, true, true);
}

TYPED_TEST(Parity, TrmmMeetsTheErrorBound) {
  using T = TypeParam;
  for (const Path& path : Paths()) {
    Draw draw(105);  // the same inputs on every path
    for (const Side side : {Side::kLeft, Side::kRight}) {
      for (const bool upper : {true, false}) {
        for (const Transpose trans : AllTransposes()) {
          CheckTrmm<T>(path, side, upper, trans, draw);
        }
      }
    }
  }
}

}  // namespace
