// SPDX-License-Identifier: Apache-2.0
// Tests of Complex<T> (CTX-F-SCALARS A1, the complex types of float and
// double). Expected values are exact results stated by hand (parts that are
// small integers or dyadic fractions, exact in binary) or, for products and
// quotients over a grid, std::complex<T>, an independent implementation.
#include "imce/foundation/array/scalars/complex.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <cstring>
#include <limits>
#include <type_traits>

#include "imce/foundation/runtime/buffer.h"

namespace {

using imce::Complex;

// The element types of arrays the node adds or covers are BufferElements,
// unlike std::complex (its default constructor is not trivial).
static_assert(imce::BufferElement<float>);
static_assert(imce::BufferElement<double>);
static_assert(imce::BufferElement<Complex<float>>);
static_assert(imce::BufferElement<Complex<double>>);
static_assert(!imce::BufferElement<std::complex<double>>);
static_assert(imce::RealScalar<float> && imce::RealScalar<double>);
static_assert(!imce::RealScalar<int> && !imce::RealScalar<long double>);

// The storage is the two parts, as std::complex and the vendor complex
// types store them.
static_assert(sizeof(Complex<float>) == 2 * sizeof(float));
static_assert(sizeof(Complex<double>) == 2 * sizeof(double));
static_assert(alignof(Complex<float>) == 2 * sizeof(float));
static_assert(alignof(Complex<double>) == 2 * sizeof(double));
static_assert(std::is_standard_layout_v<Complex<double>>);

// Conversions: a real number converts implicitly, another precision and
// std::complex only explicitly, and a Complex never converts to a real.
static_assert(std::is_convertible_v<double, Complex<double>>);
static_assert(!std::is_convertible_v<Complex<float>, Complex<double>>);
static_assert(std::is_constructible_v<Complex<double>, Complex<float>>);
static_assert(!std::is_convertible_v<std::complex<double>, Complex<double>>);
static_assert(!std::is_convertible_v<Complex<double>, double>);

template <class T>
class ComplexTest : public ::testing::Test {};

using PartTypes = ::testing::Types<float, double>;
TYPED_TEST_SUITE(ComplexTest, PartTypes);

TYPED_TEST(ComplexTest, ValueInitialisationAndConstructionGiveTheParts) {
  using T = TypeParam;
  const Complex<T> zero{};
  EXPECT_EQ(zero.real(), T(0));
  EXPECT_EQ(zero.imag(), T(0));
  const Complex<T> real(T(2.5));
  EXPECT_EQ(real.real(), T(2.5));
  EXPECT_EQ(real.imag(), T(0));
  const Complex<T> z(T(1.5), T(-0.25));
  EXPECT_EQ(z.real(), T(1.5));
  EXPECT_EQ(z.imag(), T(-0.25));
  // constexpr construction and arithmetic.
  constexpr Complex<T> kSum = Complex<T>(T(1), T(2)) + Complex<T>(T(3), T(4));
  static_assert(kSum == Complex<T>(T(4), T(6)));
}

TYPED_TEST(ComplexTest, StorageIsRealThenImaginaryAsStdComplex) {
  using T = TypeParam;
  const std::array<Complex<T>, 2> ours = {Complex<T>(T(1), T(2)),
                                          Complex<T>(T(-3), T(0.5))};
  std::array<T, 4> parts{};
  std::memcpy(parts.data(), ours.data(), sizeof(parts));
  EXPECT_EQ(parts, (std::array<T, 4>{T(1), T(2), T(-3), T(0.5)}));
  const std::array<std::complex<T>, 2> standard = {
      std::bit_cast<std::complex<T>>(ours[0]),
      std::bit_cast<std::complex<T>>(ours[1])};
  EXPECT_EQ(standard[0], std::complex<T>(T(1), T(2)));
  EXPECT_EQ(standard[1], std::complex<T>(T(-3), T(0.5)));
  EXPECT_EQ(Complex<T>(standard[1]), ours[1]);
  EXPECT_EQ(ours[0].ToStd(), standard[0]);
}

TYPED_TEST(ComplexTest, ArithmeticOfExactPartsIsExact) {
  using T = TypeParam;
  const Complex<T> a(T(1), T(2));
  const Complex<T> b(T(3), T(-4));
  EXPECT_EQ(a + b, Complex<T>(T(4), T(-2)));
  EXPECT_EQ(a - b, Complex<T>(T(-2), T(6)));
  // (1 + 2i)(3 - 4i) = 3 - 4i + 6i + 8 = 11 + 2i.
  EXPECT_EQ(a * b, Complex<T>(T(11), T(2)));
  // (11 + 2i) / (3 - 4i) = 1 + 2i, with |c| < |d| (the second branch).
  EXPECT_EQ(Complex<T>(T(11), T(2)) / b, a);
  // (11 + 2i) / (1 + 2i) = 3 - 4i, with |c| < |d| as well; and with
  // |c| >= |d|: (8 + 4i) / (2 + 1i) = 4.
  EXPECT_EQ(Complex<T>(T(11), T(2)) / a, b);
  EXPECT_EQ(Complex<T>(T(8), T(4)) / Complex<T>(T(2), T(1)),
            Complex<T>(T(4), T(0)));
  EXPECT_EQ(-a, Complex<T>(T(-1), T(-2)));
  EXPECT_EQ(imce::Conj(a), Complex<T>(T(1), T(-2)));
  EXPECT_EQ(imce::Norm(b), T(25));
  EXPECT_EQ(imce::Abs(b), T(5));
  // A real operand on either side converts.
  EXPECT_EQ(a * T(2), Complex<T>(T(2), T(4)));
  EXPECT_EQ(T(2) * a, Complex<T>(T(2), T(4)));
  EXPECT_EQ(a + T(1), Complex<T>(T(2), T(2)));
  // i * i = -1.
  EXPECT_EQ(Complex<T>(T(0), T(1)) * Complex<T>(T(0), T(1)),
            Complex<T>(T(-1), T(0)));
  Complex<T> c = a;
  c += b;
  c -= a;
  EXPECT_EQ(c, b);
  c *= a;
  c /= a;
  EXPECT_EQ(c, b);
}

TYPED_TEST(ComplexTest, EqualityComparesBothParts) {
  using T = TypeParam;
  EXPECT_EQ(Complex<T>(T(0), T(-0.0)), Complex<T>(T(0), T(0)));
  EXPECT_FALSE(Complex<T>(T(1), T(2)) == Complex<T>(T(1), T(-2)));
  EXPECT_FALSE(Complex<T>(T(1), T(2)) == Complex<T>(T(2), T(2)));
  const T nan = std::numeric_limits<T>::quiet_NaN();
  EXPECT_FALSE(Complex<T>(nan, T(0)) == Complex<T>(nan, T(0)));
}

// Four units in the last place of `scale`: four times the spacing of T
// just above it. Each part of a product is two products and a sum (three
// roundings, each within half a unit of the scale |ac| + |bd| or
// |ad| + |bc|), and Smith's quotient and std::complex's (which scales by a
// power of two) round differently, each within a few units of |x / y|.
template <class T>
T FourUlps(T scale) {
  constexpr int kUlps = 4;
  return T(kUlps) *
         (std::nextafter(scale, std::numeric_limits<T>::infinity()) - scale);
}

TYPED_TEST(ComplexTest, ProductsAndQuotientsAgreeWithStdComplex) {
  using T = TypeParam;
  const std::array<T, 7> values = {T(-3.5), T(-1),   T(-0.1), T(0.3),
                                   T(1),    T(2.75), T(1e3)};
  for (const T a : values) {
    for (const T b : values) {
      for (const T c : values) {
        for (const T d : values) {
          const Complex<T> x(a, b);
          const Complex<T> y(c, d);
          const std::complex<T> sx(a, b);
          const std::complex<T> sy(c, d);
          const std::complex<T> product = sx * sy;
          const std::complex<T> quotient = sx / sy;
          const Complex<T> ours_product = x * y;
          const Complex<T> ours_quotient = x / y;
          const T product_scale = std::max(std::abs(a * c) + std::abs(b * d),
                                           std::abs(a * d) + std::abs(b * c));
          EXPECT_NEAR(ours_product.real(), product.real(),
                      FourUlps(product_scale));
          EXPECT_NEAR(ours_product.imag(), product.imag(),
                      FourUlps(product_scale));
          const T quotient_scale = std::abs(quotient);
          EXPECT_NEAR(ours_quotient.real(), quotient.real(),
                      FourUlps(quotient_scale))
              << a << " " << b << " " << c << " " << d;
          EXPECT_NEAR(ours_quotient.imag(), quotient.imag(),
                      FourUlps(quotient_scale))
              << a << " " << b << " " << c << " " << d;
        }
      }
    }
  }
}

TYPED_TEST(ComplexTest, DivisionDoesNotOverflowThroughTheSquaredMagnitude) {
  using T = TypeParam;
  // |c|^2 + |d|^2 overflows for c = d = largest / 2, yet (c + ic)/(c + ic)
  // is 1 and (c + ic) / (2c + 2ic) is 1/2, both exact with Smith's scaling.
  const T big = std::numeric_limits<T>::max() / T(2);
  const Complex<T> z(big, big);
  EXPECT_EQ(z / z, Complex<T>(T(1), T(0)));
  EXPECT_EQ(Complex<T>(big / T(2), big / T(2)) / z, Complex<T>(T(0.5), T(0)));
  EXPECT_TRUE(std::isinf((big * big) + (big * big)));
  EXPECT_TRUE(std::isfinite(imce::Abs(z)));
}

TEST(ComplexPrecision, ConversionsBetweenPrecisionsRoundThePartsOnly) {
  const Complex<double> wide(Complex<float>(0.5F, -0.25F));
  EXPECT_EQ(wide, Complex<double>(0.5, -0.25));
  // 0.1 is not a float: the narrowed part is the float nearest to it.
  const Complex<float> narrow(Complex<double>(0.1, 3.0));
  EXPECT_EQ(narrow.real(), 0.1F);
  EXPECT_EQ(narrow.imag(), 3.0F);
}

}  // namespace
