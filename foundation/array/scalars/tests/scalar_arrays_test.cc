// SPDX-License-Identifier: Apache-2.0
// Tests of arrays of float, double, Complex<float> and Complex<double>
// (CTX-F-SCALARS A1, the scalar types) on the host: creation, the
// element-wise operations of foundation.array, conversions between the
// types and the sums. Every expected value is stated by hand from the
// definitions (small integers and halves, exact in every type), or is the
// value std::complex gives for the same expression.
#include <gtest/gtest.h>

#include <complex>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/element_wise.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/array/scalars/sums.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"

namespace {

using imce::Array;
using imce::ArrayView;
using imce::Complex;
using imce::index_t;
using imce::LayoutRight;
using imce::MemorySpace;

template <class T>
Array<T, 2> Create(index_t rows, index_t columns) {
  imce::Result<Array<T, 2>> array = imce::CreateArray<T>(
      MemorySpace::kHost, *imce::MakeExtents(rows, columns), LayoutRight{});
  EXPECT_TRUE(array.ok());
  return std::move(array).value();
}

// The value v(i, j) = i + j/2 as T: real for the real types, with
// imaginary part i - j for the complex ones.
template <class T>
T Value(index_t i, index_t j) {
  const double real = static_cast<double>(i) + (0.5 * static_cast<double>(j));
  if constexpr (imce::RealScalar<T>) {
    return static_cast<T>(real);
  } else {
    using Part = typename T::value_type;
    return T(static_cast<Part>(real), static_cast<Part>(i - j));
  }
}

// Sets v(i, j) = Value(i, j) through the coordinate subscripts.
template <class T>
void SetValues(const ArrayView<T, 2>& view) {
  for (index_t i = 0; i < view.extent(0); ++i) {
    for (index_t j = 0; j < view.extent(1); ++j) {
      view(i, j) = Value<T>(i, j);
    }
  }
}

// Doubles its argument.
struct Twice {
  template <class T>
  T operator()(const T& x) const noexcept {
    return x + x;
  }
};

// a * b + 1 in the element type.
struct MultiplyAddOne {
  template <class T>
  T operator()(const T& a, const T& b) const noexcept {
    return (a * b) + T(1);
  }
};

template <class T>
class ScalarArrays : public ::testing::Test {};

using Scalars =
    ::testing::Types<float, double, Complex<float>, Complex<double>>;
TYPED_TEST_SUITE(ScalarArrays, Scalars);

TYPED_TEST(ScalarArrays, ANewArrayIsZero) {
  using T = TypeParam;
  const Array<T, 2> array = Create<T>(2, 3);
  const ArrayView<T, 2> view = *array.HostView();
  for (index_t k = 0; k < view.size(); ++k) {
    EXPECT_EQ(view.AtLinear(k), T(0)) << k;
  }
}

TYPED_TEST(ScalarArrays, FillAndTransformSetTheElements) {
  using T = TypeParam;
  const Array<T, 2> a = Create<T>(2, 3);
  const ArrayView<T, 2> view = *a.HostView();
  ASSERT_TRUE(imce::Fill(view, Value<T>(1, 1)).ok());
  for (index_t k = 0; k < view.size(); ++k) {
    EXPECT_EQ(view.AtLinear(k), Value<T>(1, 1));
  }
  SetValues(view);
  const Array<T, 2> out = Create<T>(2, 3);
  ASSERT_TRUE(imce::Transform(*out.HostView(), Twice{}, view).ok());
  for (index_t i = 0; i < 2; ++i) {
    for (index_t j = 0; j < 3; ++j) {
      // 2 v(i, j) = v(2i, 2j): real part 2i + j, imaginary part 2i - 2j.
      EXPECT_EQ((*out.HostView())(i, j), Value<T>(2 * i, 2 * j));
    }
  }
}

TYPED_TEST(ScalarArrays, CopyKeepsTheElements) {
  using T = TypeParam;
  const Array<T, 2> a = Create<T>(2, 3);
  SetValues(*a.HostView());
  Array<T, 2> b = Create<T>(2, 3);
  ASSERT_TRUE(imce::Copy(a, b).ok());
  for (index_t i = 0; i < 2; ++i) {
    for (index_t j = 0; j < 3; ++j) {
      EXPECT_EQ((*b.HostView())(i, j), Value<T>(i, j));
    }
  }
}

TYPED_TEST(ScalarArrays, SumAddsEveryElement) {
  using T = TypeParam;
  const Array<T, 2> a = Create<T>(2, 3);
  SetValues(*a.HostView());
  // Real parts, the sum over i < 2 and j < 3 of i + j/2: i contributes
  // 0 * 3 + 1 * 3 = 3 and j/2 contributes 2 * (0 + 0.5 + 1) = 3, so 6.
  // Imaginary parts, the sum of i - j: 3 - 2 * (0 + 1 + 2) = -3.
  if constexpr (imce::RealScalar<T>) {
    const imce::Result<double> sum = imce::Sum(*a.HostView());
    ASSERT_TRUE(sum.ok());
    EXPECT_EQ(*sum, 6.0);
  } else {
    const imce::Result<Complex<double>> sum = imce::Sum(*a.HostView());
    ASSERT_TRUE(sum.ok());
    EXPECT_EQ(*sum, Complex<double>(6.0, -3.0));
  }
  // No elements: 0.
  const Array<T, 2> empty = Create<T>(0, 3);
  const auto none = imce::Sum(*empty.HostView());
  ASSERT_TRUE(none.ok());
  EXPECT_EQ(*none, std::remove_cvref_t<decltype(*none)>{});
}

TEST(ComplexSum, AccumulatesInDouble) {
  // 2^24 + 1 is not a float: a float accumulator would give 2^24 in each
  // part, the double sum gives 16777217 exactly.
  const Array<Complex<float>, 2> a = Create<Complex<float>>(1, 2);
  (*a.HostView())(0, 0) = Complex<float>(16777216.0F, 16777216.0F);
  (*a.HostView())(0, 1) = Complex<float>(1.0F, 1.0F);
  const imce::Result<Complex<double>> sum = imce::Sum(*a.HostView());
  ASSERT_TRUE(sum.ok());
  EXPECT_EQ(*sum, Complex<double>(16777217.0, 16777217.0));
  const imce::Result<Complex<double>> read_sum =
      imce::Sum(imce::AsReadOnly(*a.HostView()));
  ASSERT_TRUE(read_sum.ok());
  EXPECT_EQ(*read_sum, Complex<double>(16777217.0, 16777217.0));
}

TEST(ScalarConversions, AssignConvertsBetweenTheScalarTypes) {
  const Array<float, 2> f = Create<float>(2, 3);
  SetValues(*f.HostView());
  const Array<double, 2> d = Create<double>(2, 3);
  ASSERT_TRUE(imce::Assign(*d.HostView(), *f.HostView()).ok());
  const Array<Complex<double>, 2> z = Create<Complex<double>>(2, 3);
  // A real converts to the complex number with imaginary part 0.
  ASSERT_TRUE(imce::Assign(*z.HostView(), *d.HostView()).ok());
  const Array<Complex<float>, 2> w = Create<Complex<float>>(2, 3);
  // Between precisions, each part is converted.
  ASSERT_TRUE(imce::Assign(*w.HostView(), *z.HostView()).ok());
  for (index_t i = 0; i < 2; ++i) {
    for (index_t j = 0; j < 3; ++j) {
      const double v = static_cast<double>(i) + (0.5 * static_cast<double>(j));
      EXPECT_EQ((*d.HostView())(i, j), v);
      EXPECT_EQ((*z.HostView())(i, j), Complex<double>(v, 0.0));
      EXPECT_EQ((*w.HostView())(i, j),
                Complex<float>(static_cast<float>(v), 0.0F));
    }
  }
}

TEST(ComplexExpressions, TransformEvaluatesComplexExpressionsAsStdComplex) {
  const Array<Complex<double>, 2> a = Create<Complex<double>>(2, 3);
  const Array<Complex<double>, 2> b = Create<Complex<double>>(2, 3);
  SetValues(*a.HostView());
  ASSERT_TRUE(imce::Transform(
                  *b.HostView(),
                  [](const Complex<double>& x) { return imce::Conj(x); },
                  *a.HostView())
                  .ok());
  const Array<Complex<double>, 2> out = Create<Complex<double>>(2, 3);
  ASSERT_TRUE(imce::Transform(*out.HostView(), MultiplyAddOne{}, *a.HostView(),
                              *b.HostView())
                  .ok());
  for (index_t i = 0; i < 2; ++i) {
    for (index_t j = 0; j < 3; ++j) {
      // v conj(v) + 1 = |v|^2 + 1, real, exact for these parts; the
      // reference is built from the coordinates, not from Complex.
      const std::complex<double> v(
          static_cast<double>(i) + (0.5 * static_cast<double>(j)),
          static_cast<double>(i - j));
      const std::complex<double> expected = (v * std::conj(v)) + 1.0;
      EXPECT_EQ((*out.HostView())(i, j).real(), expected.real());
      EXPECT_EQ((*out.HostView())(i, j).imag(), expected.imag());
      EXPECT_EQ(expected.imag(), 0.0);
    }
  }
}

}  // namespace
