// SPDX-License-Identifier: Apache-2.0
// The exact tests of BLAS level 3 (blas3.h, CTX-F-BLAS23): every routine,
// for each of its scalar types, on every path of the build (the host; the
// device through the IMCE implementation; the device through cuBLAS), for
// every option, for empty, square and rectangular shapes with padded
// matrices, and for the scalar factors of ScalarCases(). As in
// blas2_test.cc the data are small integers, the whole memory of each
// operand is compared exactly with the reference definitions
// (blas23_reference.h), and NaN stands for every element the routine must
// neither read nor write (and for C when beta = 0). The triangular solves
// are checked by solving op(A) X = alpha B for B made from a chosen X.
#include "imce/foundation/linalg/blas3.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <vector>

#include "blas23_cases.h"
#include "blas23_reference.h"
#include "blas23_test_support.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/parallel.h"

namespace {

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
using imce::internal_blas23_test::DrawDense;
using imce::internal_blas23_test::DrawSymmetric;
using imce::internal_blas23_test::Exact;
using imce::internal_blas23_test::ExpectSame;
using imce::internal_blas23_test::Factors;
using imce::internal_blas23_test::FromExact;
using imce::internal_blas23_test::InTriangle;
using imce::internal_blas23_test::MatMul;
using imce::internal_blas23_test::MatrixImage;
using imce::internal_blas23_test::MatrixOfValues;
using imce::internal_blas23_test::Name;
using imce::internal_blas23_test::NotANumber;
using imce::internal_blas23_test::Op;
using imce::internal_blas23_test::Path;
using imce::internal_blas23_test::Paths;
using imce::internal_blas23_test::Poisoned;
using imce::internal_blas23_test::RankK;
using imce::internal_blas23_test::ScalarCases;
using imce::internal_blas23_test::Scalars;
using imce::internal_blas23_test::Select;
using imce::internal_blas23_test::Set;
using imce::internal_blas23_test::Stored;
using imce::internal_blas23_test::TriangleImage;
using imce::internal_blas23_test::UpdateKind;
using imce::internal_blas23_test::WithNaNImaginaryPart;

template <class T>
class Level3 : public ::testing::Test {};

using AllTypes =
    ::testing::Types<float, double, Complex<float>, Complex<double>>;
TYPED_TEST_SUITE(Level3, AllTypes);

// The image of C: its values in `region` (NaN there when beta = 0, and 0
// in the reference), NaN elsewhere.
template <class T, class Region>
MatrixImage<T> OutputMatrix(Dense<Exact>& c, Factors f, const Region& region) {
  MatrixImage<T> image(c.rows, c.cols, 2);
  for (index_t j = 0; j < c.cols; ++j) {
    for (index_t i = 0; i < c.rows; ++i) {
      if (!region(i, j)) {
        continue;
      }
      if (f.beta_zero) {
        c(i, j) = Exact{};
      } else {
        image(i, j) = FromExact<T>(c(i, j));
      }
    }
  }
  return image;
}

// The expected memory of C: as before, with `region` set to `c` when the
// routine wrote.
template <class T, class Region>
std::vector<T> ExpectedMatrix(MatrixImage<T> before, bool wrote,
                              const Dense<Exact>& c, const Region& region) {
  if (wrote) {
    for (index_t j = 0; j < c.cols; ++j) {
      for (index_t i = 0; i < c.rows; ++i) {
        if (region(i, j)) {
          before(i, j) = FromExact<T>(c(i, j));
        }
      }
    }
  }
  return before.image;
}

bool Everywhere(index_t /*i*/, index_t /*j*/) { return true; }
constexpr auto kEverywhere = Everywhere;

// ---------------------------------------------------------------- xGEMM

template <class T>
void CheckGemm(const Path& path, Transpose ta, Transpose tb,
               const std::vector<index_t>& mnk, const Scalars& s, Draw& draw) {
  const index_t m = mnk[0];
  const index_t n = mnk[1];
  const index_t k = mnk[2];
  SCOPED_TRACE(path.Name() + " " + Name(ta) + Name(tb) +
               " m=" + std::to_string(m) + " n=" + std::to_string(n) +
               " k=" + std::to_string(k) + " " + s.Name());
  const bool plain_a = ta == Transpose::kNo;
  const bool plain_b = tb == Transpose::kNo;
  const Dense<Exact> a = DrawDense<T>(draw, plain_a ? m : k, plain_a ? k : m);
  const Dense<Exact> b = DrawDense<T>(draw, plain_b ? k : n, plain_b ? n : k);
  Dense<Exact> c = DrawDense<T>(draw, m, n);
  const Factors f = s.Flags();
  const MatrixImage<T> before = OutputMatrix<T>(c, f, kEverywhere);
  const auto a_image = Poisoned(MatrixOfValues<T>(a, 2), f.alpha_zero);
  const auto b_image = Poisoned(MatrixOfValues<T>(b, 1), f.alpha_zero);
  const auto pa = a_image.Put(path.space);
  const auto pb = b_image.Put(path.space);
  const auto pc = before.Put(path.space);
  Select(path);
  const Launched launched = imce::Gemm(ta, tb, FromExact<T>(s.alpha), pa.view,
                                       pb.view, FromExact<T>(s.beta), pc.view);
  ASSERT_TRUE(launched.ok()) << launched.status().message();
  const bool wrote = MatMul(Op(ta, a), Op(tb, b), s.alpha, s.beta, f, c);
  ExpectSame(Stored(pc), ExpectedMatrix(before, wrote, c, kEverywhere), "C");
  ExpectSame(Stored(pa), a_image.image, "A unchanged");
  ExpectSame(Stored(pb), b_image.image, "B unchanged");
}

TYPED_TEST(Level3, GemmMatchesTheDefinition) {
  using T = TypeParam;
  const std::vector<std::vector<index_t>> shapes{
      {0, 3, 2}, {3, 0, 2}, {3, 2, 0}, {1, 1, 1}, {4, 7, 5}, {33, 17, 9}};
  for (const Path& path : Paths()) {
    Draw draw(21);  // the same inputs on every path
    for (const Transpose ta : AllTransposes()) {
      for (const Transpose tb : AllTransposes()) {
        for (const auto& shape : shapes) {
          for (const Scalars& s : ScalarCases<T>()) {
            CheckGemm<T>(path, ta, tb, shape, s, draw);
          }
        }
      }
    }
  }
}

// ---------------------------------------------------------- xSYMM, xHEMM

template <class T>
void CheckSymm(const Path& path, bool hermitian, Side side, Triangle triangle,
               index_t m, index_t n, const Scalars& s, Draw& draw) {
  SCOPED_TRACE(path.Name() + (hermitian ? " hemm" : " symm") +
               (side == Side::kLeft ? " L" : " R") +
               (triangle == Triangle::kUpper ? "U" : "L") + " m=" +
               std::to_string(m) + " n=" + std::to_string(n) + " " + s.Name());
  const bool left = side == Side::kLeft;
  const bool upper = triangle == Triangle::kUpper;
  const index_t order = left ? m : n;
  const Dense<Exact> a = DrawSymmetric<T>(draw, order, order, hermitian);
  const Dense<Exact> b = DrawDense<T>(draw, m, n);
  Dense<Exact> c = DrawDense<T>(draw, m, n);
  const Factors f = s.Flags();
  const MatrixImage<T> before = OutputMatrix<T>(c, f, kEverywhere);
  const auto a_image =
      Poisoned(TriangleImage<T>(a, upper, hermitian, 2), f.alpha_zero);
  const auto b_image = Poisoned(MatrixOfValues<T>(b, 1), f.alpha_zero);
  const auto pa = a_image.Put(path.space);
  const auto pb = b_image.Put(path.space);
  const auto pc = before.Put(path.space);
  Select(path);
  const T alpha = FromExact<T>(s.alpha);
  const T beta = FromExact<T>(s.beta);
  Launched launched(imce::Status::Ok());
  if constexpr (ComplexBlasScalar<T>) {
    Set(launched, hermitian ? imce::Hemm(side, triangle, alpha, pa.view,
                                         pb.view, beta, pc.view)
                            : imce::Symm(side, triangle, alpha, pa.view,
                                         pb.view, beta, pc.view));
  } else {
    Set(launched,
        imce::Symm(side, triangle, alpha, pa.view, pb.view, beta, pc.view));
  }
  ASSERT_TRUE(launched.ok()) << launched.status().message();
  const bool wrote = left ? MatMul(a, b, s.alpha, s.beta, f, c)
                          : MatMul(b, a, s.alpha, s.beta, f, c);
  ExpectSame(Stored(pc), ExpectedMatrix(before, wrote, c, kEverywhere), "C");
  ExpectSame(Stored(pa), a_image.image, "A unchanged");
  ExpectSame(Stored(pb), b_image.image, "B unchanged");
}

TYPED_TEST(Level3, SymmAndHemmMatchTheDefinition) {
  using T = TypeParam;
  const std::vector<std::vector<index_t>> shapes{{0, 3}, {3, 0}, {1, 1},
                                                 {4, 7}, {7, 4}, {33, 9}};
  for (const Path& path : Paths()) {
    Draw draw(22);  // the same inputs on every path
    for (const bool hermitian : {false, true}) {
      if (hermitian && !ComplexBlasScalar<T>) {
        continue;
      }
      for (const Side side : {Side::kLeft, Side::kRight}) {
        for (const Triangle triangle : {Triangle::kUpper, Triangle::kLower}) {
          for (const auto& shape : shapes) {
            for (const Scalars& s : ScalarCases<T>()) {
              CheckSymm<T>(path, hermitian, side, triangle, shape[0], shape[1],
                           s, draw);
            }
          }
        }
      }
    }
  }
}

// ------------------------------- xSYRK, xHERK, xSYR2K, xHER2K

struct RankCase {
  bool two;
  bool hermitian;
  Triangle triangle;
  Transpose trans;

  [[nodiscard]] std::string Name() const {
    return std::string(hermitian ? "her" : "syr") + (two ? "2k " : "k ") +
           (triangle == Triangle::kUpper ? "U " : "L ") +
           imce::internal_blas23_test::Name(trans);
  }
};

template <class T, class A, class C>
Launched RankCall(const RankCase& c, const Scalars& s, const A& a, const A& b,
                  const C& out) {
  const T alpha = FromExact<T>(s.alpha);
  const T beta = FromExact<T>(s.beta);
  if constexpr (ComplexBlasScalar<T>) {
    if (c.hermitian) {
      return c.two ? imce::Her2k(c.triangle, c.trans, alpha, a, b, beta.real(),
                                 out)
                   : imce::Herk(c.triangle, c.trans, alpha.real(), a,
                                beta.real(), out);
    }
  }
  return c.two ? imce::Syr2k(c.triangle, c.trans, alpha, a, b, beta, out)
               : imce::Syrk(c.triangle, c.trans, alpha, a, beta, out);
}

template <class T>
void CheckRank(const Path& path, const RankCase& c, index_t n, index_t k,
               const Scalars& s, Draw& draw) {
  SCOPED_TRACE(path.Name() + " " + c.Name() + " n=" + std::to_string(n) +
               " k=" + std::to_string(k) + " " + s.Name());
  const bool plain = c.trans == Transpose::kNo;
  const bool upper = c.triangle == Triangle::kUpper;
  const Dense<Exact> a = DrawDense<T>(draw, plain ? n : k, plain ? k : n);
  const Dense<Exact> b = DrawDense<T>(draw, plain ? n : k, plain ? k : n);
  Dense<Exact> c_values = DrawDense<T>(draw, n, n);
  const auto region = [&](index_t i, index_t j) {
    return InTriangle(upper, n, i, j);
  };
  const Factors f = s.Flags();
  MatrixImage<T> before = OutputMatrix<T>(c_values, f, region);
  // The imaginary parts of a Hermitian diagonal must not be read.
  for (index_t i = 0; i < n && c.hermitian && !f.beta_zero; ++i) {
    c_values(i, i).im = 7;  // ignored by the reference (RealR)
    before(i, i) = WithNaNImaginaryPart(FromExact<T>(c_values(i, i)));
  }
  const auto a_image = Poisoned(MatrixOfValues<T>(a, 2), f.alpha_zero);
  const auto b_image = Poisoned(MatrixOfValues<T>(b, 1), f.alpha_zero);
  const auto pa = a_image.Put(path.space);
  const auto pb = b_image.Put(path.space);
  const auto pc = before.Put(path.space);
  Select(path);
  const Launched launched = RankCall<T>(c, s, pa.view, pb.view, pc.view);
  ASSERT_TRUE(launched.ok()) << launched.status().message();
  // P and Q are op(A) and op(B) as n x k matrices: A, or A^T (A^H for a
  // Hermitian update).
  Transpose op = Transpose::kNo;
  if (!plain) {
    op = c.hermitian ? Transpose::kConjugateTranspose : Transpose::kTranspose;
  }
  const Dense<Exact> p = Op(op, a);
  const Dense<Exact> q = Op(op, c.two ? b : a);
  UpdateKind kind;
  kind.upper = upper;
  kind.conjugate = c.hermitian;
  kind.hermitian = c.hermitian;
  kind.two = c.two;
  const bool wrote = RankK(kind, p, q, s.alpha, s.beta, f, c_values);
  ExpectSame(Stored(pc), ExpectedMatrix(before, wrote, c_values, region), "C");
  ExpectSame(Stored(pa), a_image.image, "A unchanged");
  ExpectSame(Stored(pb), b_image.image, "B unchanged");
}

// The transposes a rank-k update accepts: N and T for a symmetric update
// (and C for a real type, where it means T), N and C for a Hermitian one.
template <class T>
std::vector<Transpose> RankTransposes(bool hermitian) {
  if (hermitian) {
    return {Transpose::kNo, Transpose::kConjugateTranspose};
  }
  if (ComplexBlasScalar<T>) {
    return {Transpose::kNo, Transpose::kTranspose};
  }
  return AllTransposes();
}

TYPED_TEST(Level3, RankKUpdatesMatchTheDefinition) {
  using T = TypeParam;
  const std::vector<std::vector<index_t>> shapes{{0, 3}, {3, 0}, {1, 1},
                                                 {5, 3}, {4, 9}, {33, 7}};
  for (const Path& path : Paths()) {
    Draw draw(23);  // the same inputs on every path
    for (const bool two : {false, true}) {
      for (const bool hermitian : {false, true}) {
        if (hermitian && !ComplexBlasScalar<T>) {
          continue;
        }
        for (const Triangle triangle : {Triangle::kUpper, Triangle::kLower}) {
          for (const Transpose trans : RankTransposes<T>(hermitian)) {
            const RankCase c{two, hermitian, triangle, trans};
            // xHERK takes real factors; xHER2K a real beta.
            for (const Scalars& s : ScalarCases<T>(hermitian)) {
              for (const auto& shape : shapes) {
                CheckRank<T>(path, c, shape[0], shape[1], s, draw);
              }
            }
          }
        }
      }
    }
  }
}

TYPED_TEST(Level3, Her2kTakesAComplexAlpha) {
  using T = TypeParam;
  if constexpr (ComplexBlasScalar<T>) {
    for (const Path& path : Paths()) {
      Draw draw(24);  // the same inputs on every path
      for (const Triangle triangle : {Triangle::kUpper, Triangle::kLower}) {
        for (const Transpose trans :
             {Transpose::kNo, Transpose::kConjugateTranspose}) {
          const RankCase c{true, true, triangle, trans};
          CheckRank<T>(path, c, 5, 3, Scalars{{1, 2}, {-1, 0}}, draw);
          CheckRank<T>(path, c, 4, 6, Scalars{{0, -1}, {0, 0}}, draw);
        }
      }
    }
  }
}

// ------------------------------------------------------ xTRMM, xTRSM

struct TriangleCase {
  Side side;
  Triangle triangle;
  Transpose trans;
  Diagonal diagonal;
  bool solve;

  [[nodiscard]] std::string Name() const {
    return std::string(solve ? "trsm " : "trmm ") +
           (side == Side::kLeft ? "L" : "R") +
           (triangle == Triangle::kUpper ? "U " : "L ") +
           imce::internal_blas23_test::Name(trans) +
           (diagonal == Diagonal::kUnit ? " unit" : " non-unit");
  }
};

// A triangular matrix of the order of the side: the logical matrix (zero
// outside, 1 on a unit diagonal); for a solve, a non-unit diagonal holds
// powers of two, real or imaginary, so that each division is exact.
template <class T>
Dense<Exact> DrawTriangle(Draw& draw, const TriangleCase& c, index_t n) {
  const std::vector<Exact> real{{1, 0}, {-1, 0}, {2, 0}, {-2, 0}};
  const std::vector<Exact> complex{{1, 0}, {-2, 0}, {0, 1}, {0, -2}};
  const auto& pool = ComplexBlasScalar<T> ? complex : real;
  const bool upper = c.triangle == Triangle::kUpper;
  Dense<Exact> a(n, n);
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = 0; i < n; ++i) {
      if (!InTriangle(upper, n, i, j)) {
        continue;
      }
      if (i != j) {
        a(i, j) = draw.Value<T>();
      } else if (c.diagonal == Diagonal::kUnit) {
        a(i, j) = Exact{1, 0};
      } else {
        a(i, j) = c.solve ? pool[static_cast<std::size_t>(draw.Next(0, 3))]
                          : draw.Value<T>();
      }
    }
  }
  return a;
}

// alpha^-1 v for the factors of the solves (1, -1, 2 on even data, i).
Exact Unscale(const Exact& alpha, const Exact& v) {
  if (alpha == Exact{-1, 0}) {
    return Exact{-v.re, -v.im};
  }
  if (alpha == Exact{2, 0}) {
    return Exact{v.re / 2, v.im / 2};
  }
  if (alpha == Exact{0, 1}) {
    return Exact{v.im, -v.re};
  }
  return v;
}

template <class T>
void CheckTriangularMm(const Path& path, const TriangleCase& c, index_t m,
                       index_t n, const Exact& alpha, Draw& draw) {
  SCOPED_TRACE(path.Name() + " " + c.Name() + " m=" + std::to_string(m) +
               " n=" + std::to_string(n) + " alpha=(" +
               std::to_string(alpha.re) + "," + std::to_string(alpha.im) + ")");
  const bool left = c.side == Side::kLeft;
  const index_t order = left ? m : n;
  const Dense<Exact> a = DrawTriangle<T>(draw, c, order);
  const Dense<Exact> opa = Op(c.trans, a);
  // A product maps X to alpha op(A) X (X op(A) on the right); a solve maps
  // B = alpha^-1 op(A) X back to X (X even, so that alpha = 2 divides it).
  Dense<Exact> x = DrawDense<T>(draw, m, n);
  for (Exact& v : x.v) {
    v = Exact{2 * v.re, 2 * v.im};
  }
  Dense<Exact> product(m, n);
  const Factors plain{false, true, false};
  if (left) {
    MatMul(opa, x, Exact{1, 0}, Exact{}, plain, product);
  } else {
    MatMul(x, opa, Exact{1, 0}, Exact{}, plain, product);
  }
  Dense<Exact> given = c.solve ? product : x;
  Dense<Exact> result = c.solve ? x : product;
  for (Exact& v : (c.solve ? given : result).v) {
    v = c.solve ? Unscale(alpha, v) : Exact{alpha * v};
  }
  if (alpha == Exact{}) {
    result = Dense<Exact>(m, n);  // B becomes 0 without being read
  }
  const bool unread = alpha == Exact{};  // then neither A nor B is read
  auto a_image = Poisoned(
      TriangleImage<T>(a, c.triangle == Triangle::kUpper, false, 2), unread);
  for (index_t i = 0; i < order && c.diagonal == Diagonal::kUnit; ++i) {
    a_image(i, i) = NotANumber<T>();  // the unit diagonal is not read
  }
  const MatrixImage<T> before = Poisoned(MatrixOfValues<T>(given, 1), unread);
  const auto pa = a_image.Put(path.space);
  const auto pb = before.Put(path.space);
  Select(path);
  const T factor = FromExact<T>(alpha);
  const Launched launched =
      c.solve ? imce::Trsm(c.side, c.triangle, c.trans, c.diagonal, factor,
                           pa.view, pb.view)
              : imce::Trmm(c.side, c.triangle, c.trans, c.diagonal, factor,
                           pa.view, pb.view);
  ASSERT_TRUE(launched.ok()) << launched.status().message();
  ExpectSame(Stored(pb), MatrixOfValues<T>(result, 1).image, "B");
  ExpectSame(Stored(pa), a_image.image, "A unchanged");
}

TYPED_TEST(Level3, TrmmAndTrsmMatchTheDefinition) {
  using T = TypeParam;
  const std::vector<std::vector<index_t>> shapes{{0, 3}, {3, 0}, {1, 1},
                                                 {4, 7}, {7, 4}, {33, 9}};
  std::vector<Exact> factors{{1, 0}, {-1, 0}, {2, 0}, {0, 0}};
  if (ComplexBlasScalar<T>) {
    factors.push_back({0, 1});
  }
  for (const Path& path : Paths()) {
    Draw draw(25);  // the same inputs on every path
    for (const bool solve : {false, true}) {
      for (const Side side : {Side::kLeft, Side::kRight}) {
        for (const Triangle triangle : {Triangle::kUpper, Triangle::kLower}) {
          for (const Transpose trans : AllTransposes()) {
            for (const Diagonal diagonal :
                 {Diagonal::kNonUnit, Diagonal::kUnit}) {
              const TriangleCase c{side, triangle, trans, diagonal, solve};
              for (const auto& shape : shapes) {
                for (const Exact& alpha : factors) {
                  CheckTriangularMm<T>(path, c, shape[0], shape[1], alpha,
                                       draw);
                }
              }
            }
          }
        }
      }
    }
  }
}

}  // namespace
