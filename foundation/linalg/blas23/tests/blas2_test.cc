// SPDX-License-Identifier: Apache-2.0
// The exact tests of BLAS level 2 (blas2.h, CTX-F-BLAS23): every routine,
// for each of its scalar types, on every path of the build (the host; the
// device through the IMCE implementation; the device through cuBLAS), for
// every option, for empty and non-square shapes, strided vectors, padded
// matrices and band storage with an extra row, and for the scalar factors
// of ScalarCases(). The data are small integers, so the exact result is
// representable and computed exactly in every order of the operations: the
// tests compare the whole memory of each operand with the reference
// definitions (blas23_reference.h) exactly, NaN standing for every element
// the routine must neither read nor write (and for the output when beta =
// 0), so that a read of such an element shows as NaN in the result and a
// write as a changed element.
#include "imce/foundation/linalg/blas2.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "blas23_cases.h"
#include "blas23_reference.h"
#include "blas23_test_support.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/parallel.h"

namespace {

using imce::BlasScalar;
using imce::Complex;
using imce::ComplexBlasScalar;
using imce::Diagonal;
using imce::index_t;
using imce::Launched;
using imce::Transpose;
using imce::Triangle;
using imce::internal_blas23_test::AllTransposes;
using imce::internal_blas23_test::BandTriangleImage;
using imce::internal_blas23_test::Dense;
using imce::internal_blas23_test::Draw;
using imce::internal_blas23_test::DrawDense;
using imce::internal_blas23_test::DrawSymmetric;
using imce::internal_blas23_test::DrawVector;
using imce::internal_blas23_test::Exact;
using imce::internal_blas23_test::ExpectSame;
using imce::internal_blas23_test::Factors;
using imce::internal_blas23_test::FromExact;
using imce::internal_blas23_test::GeneralBandImage;
using imce::internal_blas23_test::InTriangle;
using imce::internal_blas23_test::MatrixOfValues;
using imce::internal_blas23_test::MatVec;
using imce::internal_blas23_test::Name;
using imce::internal_blas23_test::NotANumber;
using imce::internal_blas23_test::Op;
using imce::internal_blas23_test::PackedImage;
using imce::internal_blas23_test::Path;
using imce::internal_blas23_test::Paths;
using imce::internal_blas23_test::Place;
using imce::internal_blas23_test::Poisoned;
using imce::internal_blas23_test::RankUpdate;
using imce::internal_blas23_test::ScalarCases;
using imce::internal_blas23_test::Scalars;
using imce::internal_blas23_test::Select;
using imce::internal_blas23_test::Set;
using imce::internal_blas23_test::Stored;
using imce::internal_blas23_test::TriangleImage;
using imce::internal_blas23_test::UpdateKind;
using imce::internal_blas23_test::VectorImage;
using imce::internal_blas23_test::VectorOfValues;

template <class T>
class Level2 : public ::testing::Test {};
template <class T>
class RealLevel2 : public ::testing::Test {};
template <class T>
class ComplexLevel2 : public ::testing::Test {};

using AllTypes =
    ::testing::Types<float, double, Complex<float>, Complex<double>>;
using RealTypes = ::testing::Types<float, double>;
using ComplexTypes = ::testing::Types<Complex<float>, Complex<double>>;
TYPED_TEST_SUITE(Level2, AllTypes);
TYPED_TEST_SUITE(RealLevel2, RealTypes);
TYPED_TEST_SUITE(ComplexLevel2, ComplexTypes);

// The output vector y of a product: its values, or NaN (and 0 in the
// reference) when beta = 0.
template <class T>
VectorImage<T> OutputVector(std::vector<Exact>& y, index_t inc, Factors f) {
  VectorImage<T> image = VectorOfValues<T>(y, inc);
  if (f.beta_zero) {
    for (index_t i = 0; i < image.size; ++i) {
      image[i] = NotANumber<T>();
      y[static_cast<std::size_t>(i)] = Exact{};
    }
  }
  return image;
}

// The image `image` with its vector elements set to `values`.
template <class T>
std::vector<T> WithValues(VectorImage<T> image,
                          const std::vector<Exact>& values) {
  for (index_t i = 0; i < image.size; ++i) {
    image[i] = FromExact<T>(values[static_cast<std::size_t>(i)]);
  }
  return image.image;
}

// The expected memory of the output vector of a product.
template <class T>
std::vector<T> ExpectedOutput(const VectorImage<T>& before, bool wrote,
                              const std::vector<Exact>& y) {
  return wrote ? WithValues(before, y) : before.image;
}

// ------------------------------------------------------- xGEMV, xGBMV

template <class T>
void CheckGeneral(const Path& path, Transpose trans, index_t m, index_t n,
                  index_t kl, index_t ku, bool band, index_t inc,
                  const Scalars& s, Draw& draw) {
  SCOPED_TRACE(path.Name() + " " + Name(trans) + " m=" + std::to_string(m) +
               " n=" + std::to_string(n) + " kl=" + std::to_string(kl) +
               " ku=" + std::to_string(ku) + " inc=" + std::to_string(inc) +
               " " + s.Name());
  Dense<Exact> a = DrawDense<T>(draw, m, n);
  if (band) {
    for (index_t j = 0; j < n; ++j) {
      for (index_t i = 0; i < m; ++i) {
        if (i - j > kl || j - i > ku) {
          a(i, j) = Exact{};
        }
      }
    }
  }
  const bool plain = trans == Transpose::kNo;
  const std::vector<Exact> x = DrawVector<T>(draw, plain ? n : m);
  std::vector<Exact> y = DrawVector<T>(draw, plain ? m : n);
  const Factors f = s.Flags();
  const VectorImage<T> before = OutputVector<T>(y, inc, f);
  const auto a_image = Poisoned(
      band ? GeneralBandImage<T>(a, kl, ku, 1, 2) : MatrixOfValues<T>(a, 2),
      f.alpha_zero);
  const auto x_image = Poisoned(VectorOfValues<T>(x, inc), f.alpha_zero);
  const auto pa = a_image.Put(path.space);
  const auto px = x_image.Put(path.space);
  const auto py = before.Put(path.space);
  Select(path);
  const T alpha = FromExact<T>(s.alpha);
  const T beta = FromExact<T>(s.beta);
  const Launched launched =
      band
          ? imce::Gbmv(trans, m, kl, ku, alpha, pa.view, px.view, beta, py.view)
          : imce::Gemv(trans, alpha, pa.view, px.view, beta, py.view);
  ASSERT_TRUE(launched.ok()) << launched.status().message();
  const bool wrote = MatVec(Op(trans, a), x, s.alpha, s.beta, f, y);
  ExpectSame(Stored(py), ExpectedOutput(before, wrote, y), "y");
  ExpectSame(Stored(pa), a_image.image, "A unchanged");
  ExpectSame(Stored(px), x_image.image, "x unchanged");
}

TYPED_TEST(Level2, GemvMatchesTheDefinition) {
  using T = TypeParam;
  const std::vector<std::vector<index_t>> shapes{{0, 3}, {3, 0}, {1, 1},
                                                 {4, 7}, {7, 4}, {33, 17}};
  for (const Path& path : Paths()) {
    Draw draw(11);  // the same inputs on every path
    for (const Transpose trans : AllTransposes()) {
      for (const auto& shape : shapes) {
        for (const index_t inc : {1, 3}) {
          for (const Scalars& s : ScalarCases<T>()) {
            CheckGeneral<T>(path, trans, shape[0], shape[1], 0, 0, false, inc,
                            s, draw);
          }
        }
      }
    }
  }
}

TYPED_TEST(Level2, GbmvMatchesTheDefinition) {
  using T = TypeParam;
  // m, n, kl, ku: empty, a single element, square, wide and tall bands, a
  // band wider than the matrix.
  const std::vector<std::vector<index_t>> shapes{
      {0, 3, 1, 1}, {3, 0, 0, 2}, {1, 1, 0, 0},   {5, 5, 1, 2},
      {7, 4, 3, 0}, {4, 7, 2, 5}, {33, 17, 4, 3}, {6, 6, 8, 8}};
  for (const Path& path : Paths()) {
    Draw draw(12);  // the same inputs on every path
    for (const Transpose trans : AllTransposes()) {
      for (const auto& shape : shapes) {
        for (const index_t inc : {1, 2}) {
          for (const Scalars& s : ScalarCases<T>()) {
            CheckGeneral<T>(path, trans, shape[0], shape[1], shape[2], shape[3],
                            true, inc, s, draw);
          }
        }
      }
    }
  }
}

// ------------------------------------------ symmetric and Hermitian products

enum class Storage : std::uint8_t { kFull, kBand, kPacked };

const char* Name(Storage storage) {
  switch (storage) {
    case Storage::kFull:
      return "full";
    case Storage::kBand:
      return "band";
    case Storage::kPacked:
      return "packed";
  }
  return "?";
}

// The call of the symmetric (real T) or Hermitian (complex T) product in
// `storage`.
template <class T, class A, class X, class Y>
Launched SymmetricCall(Storage storage, Triangle triangle, index_t k, T alpha,
                       const A& matrix, const X& packed, const X& x, T beta,
                       const Y& y) {
  if constexpr (ComplexBlasScalar<T>) {
    switch (storage) {
      case Storage::kFull:
        return imce::Hemv(triangle, alpha, matrix, x, beta, y);
      case Storage::kBand:
        return imce::Hbmv(triangle, k, alpha, matrix, x, beta, y);
      case Storage::kPacked:
        return imce::Hpmv(triangle, alpha, packed, x, beta, y);
    }
  } else {
    switch (storage) {
      case Storage::kFull:
        return imce::Symv(triangle, alpha, matrix, x, beta, y);
      case Storage::kBand:
        return imce::Sbmv(triangle, k, alpha, matrix, x, beta, y);
      case Storage::kPacked:
        return imce::Spmv(triangle, alpha, packed, x, beta, y);
    }
  }
  return Launched(imce::Status(imce::ErrorCode::kInternal, "storage"));
}

template <class T>
void CheckSymmetricMv(const Path& path, Storage storage, Triangle triangle,
                      index_t n, index_t k, index_t inc, const Scalars& s,
                      Draw& draw) {
  SCOPED_TRACE(path.Name() + " " + Name(storage) +
               (triangle == Triangle::kUpper ? " U" : " L") +
               " n=" + std::to_string(n) + " k=" + std::to_string(k) +
               " inc=" + std::to_string(inc) + " " + s.Name());
  const bool hermitian = ComplexBlasScalar<T>;
  const bool upper = triangle == Triangle::kUpper;
  const index_t band = storage == Storage::kBand ? k : n;
  const Dense<Exact> a = DrawSymmetric<T>(draw, n, band, hermitian);
  const std::vector<Exact> x = DrawVector<T>(draw, n);
  std::vector<Exact> y = DrawVector<T>(draw, n);
  const Factors f = s.Flags();
  const VectorImage<T> before = OutputVector<T>(y, inc, f);
  const auto a_image =
      Poisoned(storage == Storage::kBand
                   ? BandTriangleImage<T>(a, upper, k, hermitian, 1, 2)
                   : TriangleImage<T>(a, upper, hermitian, 2),
               f.alpha_zero);
  const std::vector<T> p_image =
      Poisoned(PackedImage<T>(a, upper, hermitian), f.alpha_zero);
  const auto x_image = Poisoned(VectorOfValues<T>(x, inc), f.alpha_zero);
  const auto pa = a_image.Put(path.space);
  const auto pp = Place<T, 1>(path.space, p_image,
                              *imce::MakeExtents(n * (n + 1) / 2), {1});
  const auto px = x_image.Put(path.space);
  const auto py = before.Put(path.space);
  Select(path);
  const Launched launched =
      SymmetricCall<T>(storage, triangle, k, FromExact<T>(s.alpha), pa.view,
                       pp.view, px.view, FromExact<T>(s.beta), py.view);
  ASSERT_TRUE(launched.ok()) << launched.status().message();
  const bool wrote = MatVec(a, x, s.alpha, s.beta, f, y);
  ExpectSame(Stored(py), ExpectedOutput(before, wrote, y), "y");
  ExpectSame(Stored(pa), a_image.image, "A unchanged");
  ExpectSame(Stored(pp), p_image, "AP unchanged");
  ExpectSame(Stored(px), x_image.image, "x unchanged");
}

TYPED_TEST(Level2, SymmetricAndHermitianProductsMatchTheDefinition) {
  using T = TypeParam;
  for (const Path& path : Paths()) {
    Draw draw(13);  // the same inputs on every path
    for (const Storage storage :
         {Storage::kFull, Storage::kBand, Storage::kPacked}) {
      for (const Triangle triangle : {Triangle::kUpper, Triangle::kLower}) {
        for (const index_t n : {0, 1, 2, 5, 33}) {
          const std::vector<index_t> bands =
              storage == Storage::kBand ? std::vector<index_t>{0, 1, 3, 40}
                                        : std::vector<index_t>{0};
          for (const index_t k : bands) {
            for (const index_t inc : {1, 2}) {
              for (const Scalars& s : ScalarCases<T>()) {
                CheckSymmetricMv<T>(path, storage, triangle, n, k, inc, s,
                                    draw);
              }
            }
          }
        }
      }
    }
  }
}

// --------------------------------- triangular products and solves

struct TriangleCase {
  Storage storage;
  Triangle triangle;
  Transpose trans;
  Diagonal diagonal;
  bool solve;

  [[nodiscard]] std::string Name() const {
    return std::string(::Name(storage)) +
           (triangle == Triangle::kUpper ? " U " : " L ") +
           imce::internal_blas23_test::Name(trans) +
           (diagonal == Diagonal::kUnit ? " unit" : " non-unit") +
           (solve ? " solve" : " product");
  }
};

// The diagonal elements of a triangle to solve with: powers of two, real
// or imaginary, so that each division of an exact multiple is exact.
template <class T>
Exact SolveDiagonal(Draw& draw) {
  const std::vector<Exact> real{{1, 0}, {-1, 0}, {2, 0}, {-2, 0}};
  const std::vector<Exact> complex{{1, 0}, {-2, 0}, {0, 1}, {0, -2}};
  const auto& pool = ComplexBlasScalar<T> ? complex : real;
  return pool[static_cast<std::size_t>(draw.Next(0, 3))];
}

// A triangular n x n matrix with k off-diagonals: the logical matrix (zero
// outside, 1 on a unit diagonal) and the stored values (NaN on a unit
// diagonal, which must not be read).
template <class T>
Dense<Exact> DrawTriangle(Draw& draw, const TriangleCase& c, index_t n,
                          index_t k) {
  const bool upper = c.triangle == Triangle::kUpper;
  Dense<Exact> a(n, n);
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = 0; i < n; ++i) {
      if (!InTriangle(upper, k, i, j)) {
        continue;
      }
      if (i != j) {
        a(i, j) = draw.Value<T>();
      } else if (c.diagonal == Diagonal::kUnit) {
        a(i, j) = Exact{1, 0};
      } else {
        a(i, j) = c.solve ? SolveDiagonal<T>(draw) : draw.Value<T>();
      }
    }
  }
  return a;
}

template <class T, class A, class P, class X>
Launched TriangleCall(const TriangleCase& c, index_t k, const A& matrix,
                      const P& packed, const X& x) {
  switch (c.storage) {
    case Storage::kFull:
      return c.solve ? imce::Trsv(c.triangle, c.trans, c.diagonal, matrix, x)
                     : imce::Trmv(c.triangle, c.trans, c.diagonal, matrix, x);
    case Storage::kBand:
      return c.solve
                 ? imce::Tbsv(c.triangle, c.trans, c.diagonal, k, matrix, x)
                 : imce::Tbmv(c.triangle, c.trans, c.diagonal, k, matrix, x);
    case Storage::kPacked:
      return c.solve ? imce::Tpsv(c.triangle, c.trans, c.diagonal, packed, x)
                     : imce::Tpmv(c.triangle, c.trans, c.diagonal, packed, x);
  }
  return Launched(imce::Status(imce::ErrorCode::kInternal, "storage"));
}

template <class T>
void CheckTriangular(const Path& path, const TriangleCase& c, index_t n,
                     index_t k, index_t inc, Draw& draw) {
  SCOPED_TRACE(path.Name() + " " + c.Name() + " n=" + std::to_string(n) +
               " k=" + std::to_string(k) + " inc=" + std::to_string(inc));
  const bool upper = c.triangle == Triangle::kUpper;
  const index_t band = c.storage == Storage::kBand ? k : n;
  const Dense<Exact> a = DrawTriangle<T>(draw, c, n, band);
  // A product maps x to op(A) x; a solve maps b = op(A) x back to x.
  const std::vector<Exact> x = DrawVector<T>(draw, n);
  std::vector<Exact> product(x.size());
  MatVec(Op(c.trans, a), x, Exact{1, 0}, Exact{}, Factors{false, true, false},
         product);
  const std::vector<Exact>& given = c.solve ? product : x;
  const std::vector<Exact>& result = c.solve ? x : product;
  auto a_image = c.storage == Storage::kBand
                     ? BandTriangleImage<T>(a, upper, k, false, 1, 2)
                     : TriangleImage<T>(a, upper, false, 2);
  std::vector<T> p_image = PackedImage<T>(a, upper, false);
  if (c.diagonal == Diagonal::kUnit) {  // the unit diagonal is NaN
    for (index_t i = 0; i < n; ++i) {
      const index_t band_row = upper ? k : 0;
      const index_t row = c.storage != Storage::kBand ? i : band_row;
      a_image(row, i) = NotANumber<T>();
      p_image[static_cast<std::size_t>(
          upper ? i + (i * (i + 1) / 2) : i + (i * ((2 * n) - i - 1) / 2))] =
          NotANumber<T>();
    }
  }
  const VectorImage<T> before = VectorOfValues<T>(given, inc);
  const auto pa = a_image.Put(path.space);
  const auto pp = Place<T, 1>(path.space, p_image,
                              *imce::MakeExtents(n * (n + 1) / 2), {1});
  const auto px = before.Put(path.space);
  Select(path);
  const Launched launched = TriangleCall<T>(c, k, pa.view, pp.view, px.view);
  ASSERT_TRUE(launched.ok()) << launched.status().message();
  ExpectSame(Stored(px), ExpectedOutput(before, n > 0, result), "x");
  ExpectSame(Stored(pa), a_image.image, "A unchanged");
  ExpectSame(Stored(pp), p_image, "AP unchanged");
}

TYPED_TEST(Level2, TriangularProductsAndSolvesMatchTheDefinition) {
  using T = TypeParam;
  for (const Path& path : Paths()) {
    Draw draw(14);  // the same inputs on every path
    for (const Storage storage :
         {Storage::kFull, Storage::kBand, Storage::kPacked}) {
      for (const Triangle triangle : {Triangle::kUpper, Triangle::kLower}) {
        for (const Transpose trans : AllTransposes()) {
          for (const Diagonal diagonal :
               {Diagonal::kNonUnit, Diagonal::kUnit}) {
            for (const bool solve : {false, true}) {
              const TriangleCase c{storage, triangle, trans, diagonal, solve};
              const std::vector<index_t> bands =
                  storage == Storage::kBand ? std::vector<index_t>{0, 2, 40}
                                            : std::vector<index_t>{0};
              for (const index_t n : {0, 1, 2, 5, 33}) {
                for (const index_t k : bands) {
                  for (const index_t inc : {1, 2}) {
                    CheckTriangular<T>(path, c, n, k, inc, draw);
                  }
                }
              }
            }
          }
        }
      }
    }
  }
}

// ----------------------------------------------- xGER, xGERU, xGERC

template <class T>
void CheckGeneralRank1(const Path& path, bool conjugate, index_t m, index_t n,
                       index_t inc, const Exact& alpha, Draw& draw) {
  SCOPED_TRACE(path.Name() + (conjugate ? " gerc" : " ger/geru") +
               " m=" + std::to_string(m) + " n=" + std::to_string(n) +
               " inc=" + std::to_string(inc) + " alpha=(" +
               std::to_string(alpha.re) + "," + std::to_string(alpha.im) + ")");
  Dense<Exact> a = DrawDense<T>(draw, m, n);
  const std::vector<Exact> x = DrawVector<T>(draw, m);
  const std::vector<Exact> y = DrawVector<T>(draw, n);
  const bool unread = alpha == Exact{};
  const auto a_image = MatrixOfValues<T>(a, 2);
  const auto x_image = Poisoned(VectorOfValues<T>(x, inc), unread);
  const auto y_image = Poisoned(VectorOfValues<T>(y, inc + 1), unread);
  const auto pa = a_image.Put(path.space);
  const auto px = x_image.Put(path.space);
  const auto py = y_image.Put(path.space);
  Select(path);
  const T factor = FromExact<T>(alpha);
  Launched launched(imce::Status::Ok());
  if constexpr (ComplexBlasScalar<T>) {
    Set(launched, conjugate ? imce::Gerc(factor, px.view, py.view, pa.view)
                            : imce::Geru(factor, px.view, py.view, pa.view));
  } else {
    Set(launched, imce::Ger(factor, px.view, py.view, pa.view));
  }
  ASSERT_TRUE(launched.ok()) << launched.status().message();
  UpdateKind kind;
  kind.all = true;
  kind.conjugate = conjugate;
  RankUpdate(kind, alpha, x, y, Factors{alpha == Exact{}, false, false}, a);
  ExpectSame(Stored(pa), MatrixOfValues<T>(a, 2).image, "A");
  ExpectSame(Stored(px), x_image.image, "x unchanged");
  ExpectSame(Stored(py), y_image.image, "y unchanged");
}

TYPED_TEST(Level2, GeneralRankOneUpdatesMatchTheDefinition) {
  using T = TypeParam;
  const std::vector<std::vector<index_t>> shapes{
      {0, 3}, {3, 0}, {1, 1}, {4, 7}, {33, 17}};
  for (const Path& path : Paths()) {
    Draw draw(15);  // the same inputs on every path
    for (const bool conjugate : {false, true}) {
      if (conjugate && !ComplexBlasScalar<T>) {
        continue;
      }
      for (const auto& shape : shapes) {
        for (const index_t inc : {1, 2}) {
          for (const Scalars& s : ScalarCases<T>()) {
            CheckGeneralRank1<T>(path, conjugate, shape[0], shape[1], inc,
                                 s.alpha, draw);
          }
        }
      }
    }
  }
}

// ------------------------------- symmetric and Hermitian rank updates

template <class T, class A, class P, class X>
Launched UpdateCall(bool two, bool packed, Triangle triangle, const T& alpha,
                    const X& x, const X& y, const A& matrix,
                    const P& packed_view) {
  if constexpr (ComplexBlasScalar<T>) {
    if (two) {
      return packed ? imce::Hpr2(triangle, alpha, x, y, packed_view)
                    : imce::Her2(triangle, alpha, x, y, matrix);
    }
    return packed ? imce::Hpr(triangle, alpha.real(), x, packed_view)
                  : imce::Her(triangle, alpha.real(), x, matrix);
  } else {
    if (two) {
      return packed ? imce::Spr2(triangle, alpha, x, y, packed_view)
                    : imce::Syr2(triangle, alpha, x, y, matrix);
    }
    return packed ? imce::Spr(triangle, alpha, x, packed_view)
                  : imce::Syr(triangle, alpha, x, matrix);
  }
}

// The stored triangle after an update, in full and in packed storage: the
// triangle of `a` as stored (a Hermitian diagonal with imaginary part 7)
// when nothing was written, else the updated values.
template <class T>
void CheckSymmetricUpdate(const Path& path, bool two, bool packed,
                          Triangle triangle, index_t n, index_t inc,
                          const Exact& alpha, Draw& draw) {
  SCOPED_TRACE(path.Name() + (two ? " rank 2" : " rank 1") +
               (packed ? " packed" : " full") +
               (triangle == Triangle::kUpper ? " U" : " L") + " n=" +
               std::to_string(n) + " inc=" + std::to_string(inc) + " alpha=(" +
               std::to_string(alpha.re) + "," + std::to_string(alpha.im) + ")");
  const bool hermitian = ComplexBlasScalar<T>;
  const bool upper = triangle == Triangle::kUpper;
  Dense<Exact> a = DrawSymmetric<T>(draw, n, n, hermitian);
  const std::vector<Exact> x = DrawVector<T>(draw, n);
  const std::vector<Exact> y = DrawVector<T>(draw, n);
  const bool unread = alpha == Exact{};
  const auto a_image = TriangleImage<T>(a, upper, hermitian, 2);
  const std::vector<T> p_image = PackedImage<T>(a, upper, hermitian);
  const auto x_image = Poisoned(VectorOfValues<T>(x, inc), unread);
  const auto y_image = Poisoned(VectorOfValues<T>(y, inc + 1), unread);
  const auto pa = a_image.Put(path.space);
  const auto pp = Place<T, 1>(path.space, p_image,
                              *imce::MakeExtents(n * (n + 1) / 2), {1});
  const auto px = x_image.Put(path.space);
  const auto py = y_image.Put(path.space);
  Select(path);
  const Launched launched =
      UpdateCall(two, packed, triangle, FromExact<T>(alpha), px.view, py.view,
                 pa.view, pp.view);
  ASSERT_TRUE(launched.ok()) << launched.status().message();
  // The reference updates the stored triangle (the NaN imaginary parts of a
  // Hermitian diagonal stand as 7 here, which the reference drops).
  Dense<Exact> stored = a;
  for (index_t i = 0; i < n && hermitian; ++i) {
    stored(i, i).im = 7;
  }
  UpdateKind kind;
  kind.upper = upper;
  kind.conjugate = hermitian;
  kind.hermitian = hermitian;
  kind.two = two;
  const bool wrote = RankUpdate(
      kind, alpha, x, y, Factors{alpha == Exact{}, false, false}, stored);
  if (packed) {
    ExpectSame(Stored(pp),
               wrote ? PackedImage<T>(stored, upper, false) : p_image, "AP");
  } else {
    ExpectSame(
        Stored(pa),
        wrote ? TriangleImage<T>(stored, upper, false, 2).image : a_image.image,
        "A");
  }
  ExpectSame(Stored(px), x_image.image, "x unchanged");
  ExpectSame(Stored(py), y_image.image, "y unchanged");
}

TYPED_TEST(Level2, SymmetricAndHermitianUpdatesMatchTheDefinition) {
  using T = TypeParam;
  for (const Path& path : Paths()) {
    Draw draw(16);  // the same inputs on every path
    for (const bool two : {false, true}) {
      for (const bool packed : {false, true}) {
        for (const Triangle triangle : {Triangle::kUpper, Triangle::kLower}) {
          for (const index_t n : {0, 1, 2, 5, 33}) {
            for (const index_t inc : {1, 2}) {
              // A Hermitian rank-1 update takes a real factor.
              for (const Scalars& s :
                   ScalarCases<T>(ComplexBlasScalar<T> && !two)) {
                CheckSymmetricUpdate<T>(path, two, packed, triangle, n, inc,
                                        s.alpha, draw);
              }
            }
          }
        }
      }
    }
  }
}

}  // namespace
