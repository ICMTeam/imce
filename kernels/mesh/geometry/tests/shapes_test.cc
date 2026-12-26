// SPDX-License-Identifier: Apache-2.0
// Tests of the orthotope, simplex, ball and sphere of kernels.mesh.geometry.
// The expected values are independent of the code under test: products of
// dyadic sides, the shoelace and triple-product formulas, the volume of a
// diagonal simplex and of its image under an integer shear of determinant 1,
// the closed-form volumes of balls and areas of spheres written out for
// each dimension, cross products, finite-difference tangents and
// Gauss-Legendre quadrature of the area element (kernels.quadrature, an
// input node).
#include "imce/kernels/mesh/shapes.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <random>
#include <utility>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/quadrature/rule.h"

namespace imce {
namespace {

// The value of a result that the test expects to be OK; a refusal fails the
// test and gives a value-initialised T.
template <typename T>
T Get(const Result<T>& r) {
  EXPECT_TRUE(r.ok()) << r.status().message();
  return r.ok() ? *r : T{};
}

using std::numbers::pi;

// Values of order 1 to 10 combined in at most a few dozen operations: a
// rounding error of a few 1e-15 relative; 1e-13 leaves a wide margin.
constexpr double kTight = 1e-13;

// Central differences with step 1e-6 on functions of order 1: truncation
// error about 1e-12 and cancellation about 1e-10; 1e-7 relative is safe.
constexpr double kDifference = 1e-7;

// Gauss-Legendre of 32 points per angle on integrands sin^m (m <= 2) over
// [0, pi] and constants over [0, 2 pi]: exact to about 1e-15 relative.
constexpr double kQuadrature = 1e-12;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

template <std::size_t Dim>
double Distance(const GeometryPoint<Dim>& a, const GeometryPoint<Dim>& b) {
  double sum = 0.0;
  for (std::size_t k = 0; k < Dim; ++k) {
    sum += (a[k] - b[k]) * (a[k] - b[k]);
  }
  return std::sqrt(sum);
}

template <std::size_t Dim>
double DotOf(const GeometryPoint<Dim>& a, const GeometryPoint<Dim>& b) {
  double sum = 0.0;
  for (std::size_t k = 0; k < Dim; ++k) {
    sum += a[k] * b[k];
  }
  return sum;
}

template <std::size_t Dim>
GeometryPoint<Dim> RandomPoint(std::mt19937_64& engine, double low,
                               double high) {
  std::uniform_real_distribution<double> u(low, high);
  GeometryPoint<Dim> p{};
  for (double& c : p) {
    c = u(engine);
  }
  return p;
}

// ---------------------------------------------------------------- Orthotope

TEST(Orthotope, RefusesInvalidCorners) {
  EXPECT_EQ(MakeOrthotope<2>({0.0, 0.0}, {1.0, 0.0}).status().code(),
            ErrorCode::kInvalidArgument);  // empty side
  EXPECT_EQ(MakeOrthotope<2>({0.0, 2.0}, {1.0, 1.0}).status().code(),
            ErrorCode::kInvalidArgument);  // reversed side
  EXPECT_EQ(MakeOrthotope<2>({0.0, kNaN}, {1.0, 1.0}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeOrthotope<1>({0.0}, {kInf}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeOrthotope<1>({-1e308}, {1e308}).status().code(),
            ErrorCode::kInvalidArgument);  // the side overflows
}

TEST(Orthotope, MeasureIsTheProductOfTheSides) {
  // Dyadic sides: every product is exact.
  EXPECT_EQ(MakeOrthotope<1>({-0.5}, {2.25})->Measure(), 2.75);
  EXPECT_EQ(MakeOrthotope<2>({-0.5, 1.0}, {2.25, 1.5})->Measure(), 1.375);
  EXPECT_EQ(MakeOrthotope<3>({0.0, 0.0, 0.0}, {2.0, 0.25, 3.0})->Measure(),
            1.5);
  EXPECT_EQ(MakeOrthotope<4>({0, 0, 0, -1}, {2, 0.5, 3, 1})->Measure(), 6.0);
}

TEST(Orthotope, FacetNormalsAreSignedAxes) {
  const Orthotope<3> box = *MakeOrthotope<3>({0, 0, 0}, {1, 2, 3});
  ASSERT_EQ(box.facet_count(), 6U);
  for (std::size_t f = 0; f < 6; ++f) {
    GeometryPoint<3> expected{};
    expected[f / 2] = (f % 2 == 0) ? -1.0 : 1.0;
    EXPECT_EQ(*box.FacetNormal(f), expected) << f;
  }
  EXPECT_EQ(box.FacetNormal(6).status().code(), ErrorCode::kIndex);
}

TEST(Orthotope, MapTakesTheReferenceCubeOntoTheBox) {
  const GeometryPoint<3> lower{-1.3, 0.7, 2.1};
  const GeometryPoint<3> upper{0.4, 1.9, 5.3};
  const Orthotope<3> box = *MakeOrthotope<3>(lower, upper);
  for (int corner = 0; corner < 8; ++corner) {
    GeometryPoint<3> xi{};
    GeometryPoint<3> expected{};
    for (std::size_t k = 0; k < 3; ++k) {
      const bool high = ((corner >> k) & 1) == 1;
      xi[k] = high ? 1.0 : 0.0;
      expected[k] = high ? upper[k] : lower[k];
    }
    EXPECT_EQ(Get(box.Map(xi)), expected) << corner;  // exact at the corners
  }
  std::mt19937_64 engine(11);
  for (int trial = 0; trial < 100; ++trial) {
    const GeometryPoint<3> xi = RandomPoint<3>(engine, 0.0, 1.0);
    const GeometryPoint<3> x = Get(box.Map(xi));
    for (std::size_t k = 0; k < 3; ++k) {
      EXPECT_NEAR(x[k], lower[k] + (xi[k] * (upper[k] - lower[k])), kTight);
    }
    EXPECT_LT(Distance(Get(box.Inverse(x)), xi), kTight);
  }
}

TEST(Orthotope, ClassifiesByTheLargestAxisDistance) {
  const Orthotope<2> box = *MakeOrthotope<2>({0, 0}, {2, 1});
  EXPECT_EQ(Get(box.Level({1.0, 0.5})), -0.5);  // centre: half the short side
  EXPECT_EQ(Get(box.Level({2.0, 0.5})), 0.0);
  EXPECT_EQ(Get(box.Level({3.0, 0.25})), 1.0);
  EXPECT_EQ(Get(box.Level({2.5, 3.0})), 2.0);  // the larger axis excess
  EXPECT_EQ(*box.Classify({1.0, 0.5}, 0.0), PointLocation::kInside);
  EXPECT_EQ(*box.Classify({2.0, 0.5}, 0.0), PointLocation::kBoundary);
  EXPECT_EQ(*box.Classify({0.0, 0.0}, 0.0), PointLocation::kBoundary);
  EXPECT_EQ(*box.Classify({2.0625, 0.5}, 0.0), PointLocation::kOutside);
  EXPECT_EQ(*box.Classify({2.0625, 0.5}, 0.125), PointLocation::kBoundary);
  EXPECT_EQ(*box.Classify({1.9375, 0.5}, 0.125), PointLocation::kBoundary);
  EXPECT_EQ(*box.Classify({1.75, 0.5}, 0.125), PointLocation::kInside);
  EXPECT_EQ(box.Classify({kNaN, 0.5}, 0.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(box.Classify({1.0, 0.5}, -1.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(box.Classify({1.0, 0.5}, kInf).status().code(),
            ErrorCode::kInvalidArgument);
}

// ------------------------------------------------------------------ Simplex

TEST(Simplex, RefusesInvalidAndDegenerateVertices) {
  EXPECT_EQ(MakeSimplex<2>({{{0, 0}, {1, 0}, {kNaN, 1}}}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeSimplex<2>({{{0, 0}, {0, 0}, {0, 1}}}).status().code(),
            ErrorCode::kInvalidArgument);  // a zero edge
  EXPECT_EQ(MakeSimplex<2>({{{0, 0}, {1, 1}, {2, 2}}}).status().code(),
            ErrorCode::kInvalidArgument);  // collinear
  EXPECT_EQ(MakeSimplex<3>({{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}}})
                .status()
                .code(),
            ErrorCode::kInvalidArgument);  // coplanar
  EXPECT_EQ(MakeSimplex<1>({{{1.0}, {1.0}}}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeSimplex<1>({{{-1e308}, {1e308}}}).status().code(),
            ErrorCode::kInvalidArgument);  // the edge overflows
}

TEST(Simplex, MeasureMatchesIndependentFormulas) {
  // Triangle: the shoelace formula.
  const std::array<GeometryPoint<2>, 3> t{
      {{0.3, -1.2}, {2.7, 0.4}, {-0.6, 1.9}}};
  const double shoelace = 0.5 * std::fabs((t[0][0] * (t[1][1] - t[2][1])) +
                                          (t[1][0] * (t[2][1] - t[0][1])) +
                                          (t[2][0] * (t[0][1] - t[1][1])));
  EXPECT_NEAR(MakeSimplex<2>(t)->Measure(), shoelace, kTight * shoelace);
  // Tetrahedron: |a . (b x c)| / 6 for the edges from v0.
  const std::array<GeometryPoint<3>, 4> v{
      {{0.1, 0.2, 0.3}, {1.4, 0.1, -0.2}, {0.3, 1.7, 0.5}, {-0.2, 0.4, 2.2}}};
  std::array<GeometryPoint<3>, 3> e{};
  for (std::size_t j = 0; j < 3; ++j) {
    for (std::size_t k = 0; k < 3; ++k) {
      e[j][k] = v[j + 1][k] - v[0][k];
    }
  }
  const double triple =
      (e[0][0] * ((e[1][1] * e[2][2]) - (e[1][2] * e[2][1]))) -
      (e[0][1] * ((e[1][0] * e[2][2]) - (e[1][2] * e[2][0]))) +
      (e[0][2] * ((e[1][0] * e[2][1]) - (e[1][1] * e[2][0])));
  EXPECT_NEAR(MakeSimplex<3>(v)->Measure(), std::fabs(triple) / 6.0,
              kTight * std::fabs(triple));
  EXPECT_NEAR(MakeSimplex<3>(v)->Determinant(), triple,
              kTight * std::fabs(triple));
}

TEST(Simplex, MeasureInFourDimensionsUnderAShear) {
  // Diagonal simplex 0, a e1, b e2, c e3, d e4: volume abcd / 24. Its image
  // under x -> S x with S integer unit upper triangular (det 1) keeps it.
  const std::array<double, 4> sides{1.5, 0.75, 2.0, 1.25};
  const double expected = 1.5 * 0.75 * 2.0 * 1.25 / 24.0;
  const std::array<std::array<double, 4>, 4> shear{
      {{1, 2, -1, 3}, {0, 1, 1, -2}, {0, 0, 1, 1}, {0, 0, 0, 1}}};
  std::array<GeometryPoint<4>, 5> diagonal{};
  std::array<GeometryPoint<4>, 5> sheared{};
  for (std::size_t j = 0; j < 4; ++j) {
    diagonal[j + 1][j] = sides[j];
    for (std::size_t k = 0; k < 4; ++k) {
      sheared[j + 1][k] = shear[k][j] * sides[j];
    }
  }
  EXPECT_NEAR(MakeSimplex<4>(diagonal)->Measure(), expected, kTight);
  EXPECT_NEAR(MakeSimplex<4>(sheared)->Measure(), expected, kTight);
  // Exchanging two vertices reverses the orientation.
  std::swap(sheared[1], sheared[2]);
  EXPECT_NEAR(MakeSimplex<4>(sheared)->Determinant(), -24.0 * expected,
              kTight * 24.0);
}

TEST(Simplex, TriangleNormalsAreRotatedEdges) {
  const std::array<GeometryPoint<2>, 3> v{{{0.0, 0.0}, {3.0, 0.0}, {0.0, 4.0}}};
  const Simplex<2> s = *MakeSimplex<2>(v);
  // Facet 0 is the hypotenuse (3,0)-(0,4): outward normal (4, 3) / 5,
  // offset 12 / 5. Facet 1 is x = 0 (normal -e1), facet 2 is y = 0 (-e2).
  const std::array<GeometryPoint<2>, 3> normals{
      {{0.8, 0.6}, {-1.0, 0.0}, {0.0, -1.0}}};
  const std::array<double, 3> offsets{2.4, 0.0, 0.0};
  for (std::size_t i = 0; i < 3; ++i) {
    EXPECT_LT(Distance(*s.FacetNormal(i), normals[i]), kTight) << i;
    EXPECT_NEAR(*s.FacetOffset(i), offsets[i], kTight) << i;
  }
  EXPECT_EQ(s.FacetNormal(3).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(s.FacetOffset(3).status().code(), ErrorCode::kIndex);
}

TEST(Simplex, TetrahedronNormalsAreCrossProducts) {
  const std::array<GeometryPoint<3>, 4> v{
      {{0.1, 0.2, 0.3}, {1.4, 0.1, -0.2}, {0.3, 1.7, 0.5}, {-0.2, 0.4, 2.2}}};
  const Simplex<3> s = *MakeSimplex<3>(v);
  for (std::size_t i = 0; i < 4; ++i) {
    // The three vertices of facet i and the cross product of two edges,
    // oriented away from v_i.
    std::array<GeometryPoint<3>, 3> f{};
    for (std::size_t j = 0, m = 0; j < 4; ++j) {
      if (j != i) {
        f[m++] = v[j];
      }
    }
    GeometryPoint<3> a{};
    GeometryPoint<3> b{};
    for (std::size_t k = 0; k < 3; ++k) {
      a[k] = f[1][k] - f[0][k];
      b[k] = f[2][k] - f[0][k];
    }
    GeometryPoint<3> n{(a[1] * b[2]) - (a[2] * b[1]),
                       (a[2] * b[0]) - (a[0] * b[2]),
                       (a[0] * b[1]) - (a[1] * b[0])};
    const double length = std::sqrt(DotOf(n, n));
    GeometryPoint<3> to_opposite{};
    for (std::size_t k = 0; k < 3; ++k) {
      to_opposite[k] = v[i][k] - f[0][k];
    }
    const double sign = DotOf(n, to_opposite) > 0.0 ? -1.0 : 1.0;
    for (double& c : n) {
      c *= sign / length;
    }
    EXPECT_LT(Distance(*s.FacetNormal(i), n), kTight) << i;
    EXPECT_NEAR(*s.FacetOffset(i), DotOf(n, f[0]), kTight) << i;
  }
}

TEST(Simplex, MapAndBarycentricCoordinates) {
  const std::array<GeometryPoint<4>, 5> v{{{0.2, -0.1, 0.4, 1.0},
                                           {1.3, 0.2, 0.1, 0.9},
                                           {0.1, 1.1, -0.3, 1.2},
                                           {0.5, 0.3, 1.6, 0.8},
                                           {-0.4, 0.2, 0.6, 2.1}}};
  const Simplex<4> s = *MakeSimplex<4>(v);
  GeometryPoint<4> centroid{};
  for (std::size_t j = 0; j < 5; ++j) {
    GeometryPoint<4> xi{};
    if (j > 0) {
      xi[j - 1] = 1.0;
    }
    EXPECT_EQ(Get(s.Map(xi)), v[j]) << j;  // exact at every reference vertex
    EXPECT_LT(Distance(Get(s.Inverse(v[j])), xi), kTight) << j;
    const std::array<double, 5> lambda = Get(s.Barycentric(v[j]));
    for (std::size_t m = 0; m < 5; ++m) {
      EXPECT_NEAR(lambda[m], m == j ? 1.0 : 0.0, kTight) << j << " " << m;
    }
    for (std::size_t k = 0; k < 4; ++k) {
      centroid[k] += v[j][k] / 5.0;
    }
  }
  for (const double l : Get(s.Barycentric(centroid))) {
    EXPECT_NEAR(l, 0.2, kTight);
  }
  std::mt19937_64 engine(5);
  for (int trial = 0; trial < 100; ++trial) {
    const GeometryPoint<4> xi = RandomPoint<4>(engine, -1.0, 2.0);
    EXPECT_LT(Distance(Get(s.Inverse(Get(s.Map(xi)))), xi), kTight);
  }
}

TEST(Simplex, NormalsAreOrthogonalToFacetsInFourDimensions) {
  const std::array<GeometryPoint<4>, 5> v{{{0.2, -0.1, 0.4, 1.0},
                                           {1.3, 0.2, 0.1, 0.9},
                                           {0.1, 1.1, -0.3, 1.2},
                                           {0.5, 0.3, 1.6, 0.8},
                                           {-0.4, 0.2, 0.6, 2.1}}};
  const Simplex<4> s = *MakeSimplex<4>(v);
  for (std::size_t i = 0; i < 5; ++i) {
    const GeometryPoint<4> n = *s.FacetNormal(i);
    EXPECT_NEAR(DotOf(n, n), 1.0, kTight);
    for (std::size_t j = 0; j < 5; ++j) {
      const double distance = DotOf(n, v[j]) - *s.FacetOffset(i);
      if (j == i) {
        EXPECT_LT(distance, -0.1) << i;  // the opposite vertex is inside
      } else {
        EXPECT_NEAR(distance, 0.0, kTight) << i << " " << j;
      }
    }
  }
}

// The vertex 0 and the columns of a 16 x 16 matrix: in the first 15
// columns (first = true) or 14 columns (false), ones on the diagonal,
// minus ones below it and zeros above it; the other columns all ones, but
// for first = false the last entry of the last column is 2. Partial-pivot
// elimination doubles the last column at every step (growth 2^14).
std::array<GeometryPoint<16>, 17> GrowthSimplex(bool first) {
  std::array<GeometryPoint<16>, 17> v{};
  const std::size_t rule = first ? 15 : 14;
  for (std::size_t c = 0; c < 16; ++c) {
    for (std::size_t r = 0; r < 16; ++r) {
      double value = 1.0;
      if (c < rule && r > c) {
        value = -1.0;
      } else if (c < rule && r < c) {
        value = 0.0;
      }
      v[c + 1][r] = value;
    }
  }
  if (!first) {
    v[16][15] = 2.0;
  }
  return v;
}

TEST(Simplex, NoGrowthAtTheLargestDimension) {
  // v0 = 0 and v_k the columns of J (GrowthSimplex(true)). Gaussian
  // elimination solves J xi = e1 + e16 exactly in rational arithmetic (done
  // offline): xi_1 = 1/2 - 2^-15, xi_k = -2^(k-16) for
  // k = 2..15 and xi_16 = 1/2 + 2^-15; det J = 2^15, so the volume is
  // 2^15 / 16!. The residual J xi - b of the computed solution is checked
  // as well (it does not depend on the reference values).
  const Result<Simplex<16>> s = MakeSimplex<16>(GrowthSimplex(true));
  ASSERT_TRUE(s.ok()) << s.status().message();
  constexpr double kFactorial16 = 20922789888000.0;
  EXPECT_NEAR(s->Measure() / (0x1p15 / kFactorial16), 1.0, kTight);
  GeometryPoint<16> b{};
  b[0] = 1.0;
  b[15] = 1.0;
  const GeometryPoint<16> xi = Get(s->Inverse(b));
  GeometryPoint<16> expected{};
  expected[0] = 0.5 - 0x1p-15;
  for (std::size_t k = 1; k < 15; ++k) {
    expected[k] = -std::ldexp(1.0, static_cast<int>(k) - 15);
  }
  expected[15] = 0.5 + 0x1p-15;
  EXPECT_LT(Distance(xi, expected), kTight);
  const GeometryPoint<16> back = Get(s->Map(xi));
  EXPECT_LT(Distance(back, b), kTight);
  // The second matrix (det 2^14, also by exact elimination) is far from
  // degenerate although elimination with partial pivoting meets two last
  // entries 2^14 and 2^14 + 1 that a larger growth would round together.
  const Result<Simplex<16>> t = MakeSimplex<16>(GrowthSimplex(false));
  ASSERT_TRUE(t.ok()) << t.status().message();
  EXPECT_NEAR(t->Measure() / (0x1p14 / kFactorial16), 1.0, kTight);
}

TEST(Simplex, FacetOfNearlyCollinearVerticesKeepsItsVertices) {
  // (0, 0, 0), (1, 0, 0), (1, 1, 0.75), (1, -0.5, -0.375 + h) with
  // h = 3 2^-31: facet 0 (opposite v0) is the plane x = 1, outward normal
  // (1, 0, 0), offset 1; its three vertices lie on it exactly and v0 is 1
  // inside it. The two facet edges from v1 are parallel to within h, so
  // the plane through them is ill conditioned: moving the vertices by the
  // backward error (D + 1)^2 2^-49 tilts it by up to about that over h
  // (2e-5), the tolerance of the normal and the offset. The vertices
  // themselves must classify as on the boundary at zero tolerance.
  constexpr double kH = 3.0 * 0x1p-31;
  const std::array<GeometryPoint<3>, 4> v{
      {{0, 0, 0}, {1, 0, 0}, {1, 1, 0.75}, {1, -0.5, -0.375 + kH}}};
  const Result<Simplex<3>> s = MakeSimplex<3>(v);
  ASSERT_TRUE(s.ok()) << s.status().message();
  const GeometryPoint<3> n = Get(s->FacetNormal(0));
  const double tilt = GeometryBackwardError(3) / kH;
  EXPECT_NEAR(n[0], 1.0, tilt);
  EXPECT_NEAR(n[1], 0.0, tilt);
  EXPECT_NEAR(n[2], 0.0, tilt);
  const double c = Get(s->FacetOffset(0));
  EXPECT_NEAR(c, 1.0, tilt);
  // The residuals n . v_j - c at its vertices are within the band 2^-40.
  for (std::size_t j = 1; j < 4; ++j) {
    EXPECT_LE(std::fabs(DotOf(n, v[j]) - c), 0x1p-40) << j;
  }
  for (std::size_t j = 0; j < 4; ++j) {
    EXPECT_EQ(Get(s->Classify(v[j], 0.0)), PointLocation::kBoundary) << j;
  }
  EXPECT_EQ(Get(s->Classify({2.0, 0.0, 0.0}, 0.0)), PointLocation::kOutside);
}

TEST(Simplex, ClassifiesByFacetDistances) {
  const Simplex<2> s = *MakeSimplex<2>({{{0.0, 0.0}, {3.0, 0.0}, {0.0, 4.0}}});
  // At (1, 1): distances -1 to x = 0 and y = 0, (4 + 3 - 12) / 5 = -1 to
  // the hypotenuse.
  EXPECT_NEAR(Get(s.Level({1.0, 1.0})), -1.0, kTight);
  EXPECT_NEAR(Get(s.Level({1.5, 2.0})), 0.0, kTight);  // on the hypotenuse
  EXPECT_NEAR(Get(s.Level({-0.5, 1.0})), 0.5, kTight);
  EXPECT_EQ(*s.Classify({1.0, 1.0}, 0.0), PointLocation::kInside);
  EXPECT_EQ(*s.Classify({1.5, 2.0}, 1e-12), PointLocation::kBoundary);
  EXPECT_EQ(*s.Classify({0.0, 0.0}, 1e-12), PointLocation::kBoundary);
  EXPECT_EQ(*s.Classify({-0.5, 1.0}, 0.25), PointLocation::kOutside);
  EXPECT_EQ(*s.Classify({-0.5, 1.0}, 0.5), PointLocation::kBoundary);
  EXPECT_EQ(s.Classify({1.0, kInf}, 0.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(s.Classify({1.0, 1.0}, kNaN).status().code(),
            ErrorCode::kInvalidArgument);
}

TEST(Shapes, MeasuresOfExtremeScalesDoNotOverflowInBetween) {
  // Sides 2^500, 2^500, 2^500, 2^-500, 2^-500: volume 2^500 exactly, while
  // the product of the first three sides (2^1500) is not a double.
  constexpr double kBig = 0x1p500;
  constexpr double kSmall = 0x1p-500;
  const Orthotope<5> box =
      *MakeOrthotope<5>({0, 0, 0, 0, 0}, {kBig, kBig, kBig, kSmall, kSmall});
  EXPECT_EQ(box.Measure(), kBig);
  // The diagonal simplex with the same legs has heights 2^-500 within the
  // band 2^-40 * 2^500 of the numeric contract: it is refused as degenerate.
  std::array<GeometryPoint<5>, 6> legs{};
  const GeometryPoint<5> sides{kBig, kBig, kBig, kSmall, kSmall};
  for (std::size_t k = 0; k < 5; ++k) {
    legs[k + 1][k] = sides[k];
  }
  EXPECT_EQ(MakeSimplex<5>(legs).status().code(), ErrorCode::kInvalidArgument);
  // Legs 2^200, 2^200, 2^200, 2^180, 2^180 (least height 2^180 above the
  // band 2^160): determinant 2^960 and volume 2^960 / 120.
  const GeometryPoint<5> thick{0x1p200, 0x1p200, 0x1p200, 0x1p180, 0x1p180};
  for (std::size_t k = 0; k < 5; ++k) {
    legs[k + 1] = GeometryPoint<5>{};
    legs[k + 1][k] = thick[k];
  }
  const Result<Simplex<5>> s = MakeSimplex<5>(legs);
  ASSERT_TRUE(s.ok()) << s.status().message();
  EXPECT_NEAR(s->Measure() / 0x1p960, 1.0 / 120.0, kTight);
  EXPECT_NEAR(s->Determinant() / 0x1p960, 1.0, kTight);
  // A ball of radius 2^204 in five dimensions: (8 pi^2 / 15) 2^1020.
  EXPECT_NEAR(MakeBall<5>({0, 0, 0, 0, 0}, 0x1p204)->Measure() / 0x1p1020,
              8.0 * pi * pi / 15.0, kTight);
  EXPECT_NEAR(MakeSphere<4>({0, 0, 0, 0}, 0x1p339)->Measure() / 0x1p1017,
              2.0 * pi * pi, kTight);
}

// Whether the factories exist for a dimension (they are limited to
// kGeometryMaxDimension = 16).
template <std::size_t D>
concept MakesBalls = requires { MakeBall<D>(GeometryPoint<D>{}, 1.0); };
template <std::size_t D>
concept MakesSimplices =
    requires { MakeSimplex<D>(std::array<GeometryPoint<D>, D + 1>{}); };

TEST(Shapes, MeasuresAtTheLargestDimension) {
  // pi^8 / 8! for the unit ball in 16 dimensions, and 16 pi^8 / 8! for the
  // unit sphere there (the derivative of r^16 pi^8 / 8! at r = 1); pi^8
  // and 8! = 40320 are evaluated here independently of the code.
  const double pi8 = std::pow(pi, 8);
  const GeometryPoint<16> origin{};
  EXPECT_NEAR(MakeBall<16>(origin, 1.0)->Measure() / (pi8 / 40320.0), 1.0,
              kTight);
  EXPECT_NEAR(MakeSphere<16>(origin, 1.0)->Measure() / (16.0 * pi8 / 40320.0),
              1.0, kTight);
  static_assert(MakesBalls<16> && MakesSimplices<16>);
  static_assert(!MakesBalls<17> && !MakesSimplices<17>);
}

TEST(Shapes, DataBeyondTheRangeAreRefused) {
  constexpr double kMax = std::numeric_limits<double>::max();
  constexpr double kBeyond = 0x1p501;
  EXPECT_EQ(MakeOrthotope<2>({0, 0}, {kBeyond, 1}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeSimplex<2>({{{0, 0}, {1, 0}, {0, -kBeyond}}}).status().code(),
            ErrorCode::kInvalidArgument);
  // Gaussian elimination on this triangle would overflow.
  EXPECT_EQ(
      MakeSimplex<2>({{{0, 0}, {0.5, 0.5}, {1e308, -1e308}}}).status().code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeBall<2>({-kMax, 0.0}, 1.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeBall<2>({0.0, 0.0}, kBeyond).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeSphere<2>({-kMax, 0.0}, 1.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeSphere<2>({0.0, 0.0}, kBeyond).status().code(),
            ErrorCode::kInvalidArgument);
  // The limit itself is accepted.
  EXPECT_TRUE(MakeBall<2>({0x1p500, -0x1p500}, 0x1p500).ok());
}

TEST(Shapes, ExtremeFiniteDataGiveUnitNormals) {
  constexpr double kMax = std::numeric_limits<double>::max();
  const double h = std::numbers::sqrt2 / 2.0;
  const Ball<2> ball = *MakeBall<2>({0.0, 0.0}, 1.0);
  const GeometryPoint<2> n = Get(ball.Normal({0x1p500, 0x1p500}));
  EXPECT_NEAR(n[0], h, kTight);
  EXPECT_NEAR(n[1], h, kTight);
  EXPECT_EQ(ball.Normal({kMax, kMax}).status().code(),
            ErrorCode::kInvalidArgument);
  // The difference 2^501 of a centre and a point at the limits.
  const Sphere<2> sphere = *MakeSphere<2>({-0x1p500, -0x1p500}, 1.0);
  const GeometryPoint<2> m = Get(sphere.Normal({0x1p500, 0x1p500}));
  EXPECT_NEAR(m[0], h, kTight);
  EXPECT_NEAR(m[1], h, kTight);
  EXPECT_EQ(sphere.Normal({kMax, kMax}).status().code(),
            ErrorCode::kInvalidArgument);
  // A valid triangle near 2^500 with facet offsets near 2^500: every normal
  // is a finite unit vector and every offset finite.
  constexpr double kFar = 0x1p500;
  const Result<Simplex<2>> far = MakeSimplex<2>(
      {{{0.9 * kFar, 0.0}, {kFar, 0.0}, {0.9 * kFar, 0.1 * kFar}}});
  ASSERT_TRUE(far.ok()) << far.status().message();
  for (std::size_t i = 0; i < 3; ++i) {
    const GeometryPoint<2> u = *far->FacetNormal(i);
    EXPECT_NEAR(DotOf(u, u), 1.0, kTight) << i;
    EXPECT_TRUE(std::isfinite(*far->FacetOffset(i))) << i;
  }
}

// --------------------------------------------------------------------- Ball

TEST(Ball, RefusesInvalidData) {
  EXPECT_EQ(MakeBall<2>({0.0, kNaN}, 1.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeBall<2>({0.0, 0.0}, 0.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeBall<2>({0.0, 0.0}, -1.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeBall<2>({0.0, 0.0}, kInf).status().code(),
            ErrorCode::kInvalidArgument);
}

TEST(Ball, MeasureMatchesClosedForms) {
  const double r = 1.5;
  EXPECT_NEAR(MakeBall<1>({0.3}, r)->Measure(), 2.0 * r, kTight);
  EXPECT_NEAR(MakeBall<2>({0.3, 1.0}, r)->Measure(), pi * r * r, kTight);
  EXPECT_NEAR(MakeBall<3>({0, 0, 0}, r)->Measure(), 4.0 / 3.0 * pi * r * r * r,
              kTight);
  EXPECT_NEAR(MakeBall<4>({0, 0, 0, 0}, r)->Measure(),
              pi * pi / 2.0 * r * r * r * r, kTight);
  EXPECT_NEAR(MakeBall<5>({0, 0, 0, 0, 0}, r)->Measure(),
              8.0 * pi * pi / 15.0 * r * r * r * r * r, kTight);
}

TEST(Ball, NormalMapAndClassification) {
  const Ball<3> ball = *MakeBall<3>({1.0, -2.0, 0.5}, 2.0);
  const GeometryPoint<3> n = *ball.Normal({4.0, 2.0, 0.5});  // offset (3,4,0)
  EXPECT_LT(Distance(n, GeometryPoint<3>{0.6, 0.8, 0.0}), kTight);
  EXPECT_EQ(ball.Normal({1.0, -2.0, 0.5}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(ball.Normal({kNaN, 0.0, 0.0}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(Get(ball.Map({0.0, 0.0, 0.0})), ball.centre());
  EXPECT_LT(Distance(Get(ball.Map({0.6, 0.0, 0.8})),
                     GeometryPoint<3>{2.2, -2.0, 2.1}),
            kTight);
  EXPECT_LT(Distance(Get(ball.Inverse({2.2, -2.0, 2.1})),
                     GeometryPoint<3>{0.6, 0.0, 0.8}),
            kTight);
  EXPECT_NEAR(Get(ball.Level({4.0, 2.0, 0.5})), 3.0, kTight);
  EXPECT_EQ(*ball.Classify({1.0, -2.0, 0.5}, 0.0), PointLocation::kInside);
  EXPECT_EQ(*ball.Classify({2.2, -2.0, 2.1}, 1e-12), PointLocation::kBoundary);
  EXPECT_EQ(*ball.Classify({4.0, 2.0, 0.5}, 1.0), PointLocation::kOutside);
  EXPECT_EQ(*ball.Classify({4.0, 2.0, 0.5}, 3.0), PointLocation::kBoundary);
  EXPECT_EQ(ball.Classify({0.0, 0.0, 0.0}, -0.5).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(ball.Classify({kNaN, 0.0, 0.0}, 0.0).status().code(),
            ErrorCode::kInvalidArgument);
}

// ------------------------------------------------------------------- Sphere

TEST(Sphere, RefusesInvalidData) {
  EXPECT_EQ(MakeSphere<2>({kInf, 0.0}, 1.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeSphere<3>({0, 0, 0}, 0.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeSphere<3>({0, 0, 0}, kNaN).status().code(),
            ErrorCode::kInvalidArgument);
}

TEST(Sphere, MeasureMatchesClosedForms) {
  const double r = 1.5;
  EXPECT_NEAR(MakeSphere<2>({0, 0}, r)->Measure(), 2.0 * pi * r, kTight);
  EXPECT_NEAR(MakeSphere<3>({0, 0, 0}, r)->Measure(), 4.0 * pi * r * r, kTight);
  EXPECT_NEAR(MakeSphere<4>({0, 0, 0, 0}, r)->Measure(),
              2.0 * pi * pi * r * r * r, kTight);
  EXPECT_NEAR(MakeSphere<5>({0, 0, 0, 0, 0}, r)->Measure(),
              8.0 * pi * pi / 3.0 * r * r * r * r, kTight);
}

// The hyperspherical parametrisation written out independently of the code
// under test: x_k = c_k + r cos(phi_k) prod_{j<k} sin(phi_j) for k < D and
// x_D = c_D + r prod_{j<D} sin(phi_j) (1-based).
template <std::size_t Dim>
GeometryPoint<Dim> ReferenceSpherePoint(
    const GeometryPoint<Dim>& centre, double r,
    const std::array<double, Dim - 1>& phi) {
  GeometryPoint<Dim> x{};
  for (std::size_t k = 0; k < Dim; ++k) {
    double value = r;
    for (std::size_t j = 0; j < k && j + 1 < Dim; ++j) {
      value *= std::sin(phi[j]);
    }
    if (k + 1 < Dim) {
      value *= std::cos(phi[k]);
    }
    x[k] = centre[k] + value;
  }
  return x;
}

template <std::size_t Dim>
void CheckSphereMap(const GeometryPoint<Dim>& centre, double r) {
  const Sphere<Dim> sphere = *MakeSphere<Dim>(centre, r);
  std::mt19937_64 engine(Dim);
  std::uniform_real_distribution<double> polar(0.05, pi - 0.05);
  std::uniform_real_distribution<double> azimuth(0.05, (2.0 * pi) - 0.05);
  for (int trial = 0; trial < 50; ++trial) {
    typename Sphere<Dim>::Angles phi{};
    for (std::size_t k = 0; k + 2 < Dim; ++k) {
      phi[k] = polar(engine);
    }
    phi[Dim - 2] = azimuth(engine);
    const GeometryPoint<Dim> x = Get(sphere.Map(phi));
    EXPECT_LT(Distance(x, ReferenceSpherePoint<Dim>(centre, r, phi)), kTight);
    EXPECT_NEAR(Distance(x, centre), r, kTight);
    EXPECT_EQ(*sphere.Classify(x, 1e-12), PointLocation::kBoundary);
    const typename Sphere<Dim>::Angles back = Get(sphere.Inverse(x));
    for (std::size_t k = 0; k + 1 < Dim; ++k) {
      EXPECT_NEAR(back[k], phi[k], kTight);
    }
    // The area element equals the square root of the Gram determinant of
    // the tangents, here by central differences of the reference
    // parametrisation (the tangents of hyperspherical coordinates are
    // orthogonal, so the Gram matrix is diagonal up to the difference error
    // and its determinant is the product of the squared lengths).
    double gram = 1.0;
    for (std::size_t k = 0; k + 1 < Dim; ++k) {
      constexpr double kStep = 1e-6;
      typename Sphere<Dim>::Angles plus = phi;
      typename Sphere<Dim>::Angles minus = phi;
      plus[k] += kStep;
      minus[k] -= kStep;
      const double length =
          Distance(ReferenceSpherePoint<Dim>(centre, r, plus),
                   ReferenceSpherePoint<Dim>(centre, r, minus)) /
          (2.0 * kStep);
      gram *= length * length;
    }
    EXPECT_NEAR(Get(sphere.AreaElement(phi)), std::sqrt(gram),
                kDifference * std::sqrt(gram));
  }
}

TEST(Sphere, MapIsOnTheSphereAndInvertible) {
  CheckSphereMap<2>({0.5, -1.0}, 2.0);
  CheckSphereMap<3>({0.5, -1.0, 0.25}, 1.5);
  CheckSphereMap<4>({0.5, -1.0, 0.25, 2.0}, 0.75);
  CheckSphereMap<5>({0.0, 0.0, 0.0, 0.0, 0.0}, 1.0);
}

// The integral of the area element over the angle box, by tensor
// Gauss-Legendre quadrature.
template <std::size_t Dim>
double IntegrateArea(const Sphere<Dim>& sphere) {
  const QuadratureRule rule = *MakeGaussLegendreRule(32);
  const int n = rule.points();
  std::array<int, Dim - 1> index{};
  double total = 0.0;
  while (true) {
    typename Sphere<Dim>::Angles phi{};
    double weight = 1.0;
    for (std::size_t k = 0; k + 1 < Dim; ++k) {
      const double half = (k + 2 < Dim) ? pi / 2.0 : pi;
      phi[k] = half * (1.0 + rule.node(index[k]));
      weight *= half * rule.weight(index[k]);
    }
    total += weight * Get(sphere.AreaElement(phi));
    std::size_t k = 0;
    while (k + 1 < Dim && ++index[k] == n) {
      index[k++] = 0;
    }
    if (k + 1 == Dim) {
      return total;
    }
  }
}

TEST(Sphere, AreaElementIntegratesToTheArea) {
  const double r = 1.25;
  EXPECT_NEAR(IntegrateArea(*MakeSphere<2>({0, 0}, r)), 2.0 * pi * r,
              kQuadrature);
  EXPECT_NEAR(IntegrateArea(*MakeSphere<3>({0, 0, 0}, r)), 4.0 * pi * r * r,
              kQuadrature);
  EXPECT_NEAR(IntegrateArea(*MakeSphere<4>({0, 0, 0, 0}, r)),
              2.0 * pi * pi * r * r * r, kQuadrature);
}

TEST(Sphere, AreaElementAtExtremeScales) {
  // r^3 sin^2(phi_1) sin(phi_2) with r = 2^300, phi_1 = phi_2 = 2^-400
  // (sin x = x to double precision): 2^900 2^-800 2^-400 = 2^-300, while
  // the product of the sines alone (2^-1200) is below every double.
  const Sphere<4> sphere = *MakeSphere<4>({0, 0, 0, 0}, 0x1p300);
  EXPECT_NEAR(Get(sphere.AreaElement({0x1p-400, 0x1p-400, 0.0})) / 0x1p-300,
              1.0, kTight);
  // At a pole the element is 0, also when the radius factors alone would
  // exceed every double: radius 2^500 in ten dimensions, (2^500)^9.
  EXPECT_EQ(Get(sphere.AreaElement({0.0, 1.0, 0.0})), 0.0);
  const Sphere<10> big = *MakeSphere<10>(GeometryPoint<10>{}, 0x1p500);
  EXPECT_EQ(Get(big.AreaElement(Sphere<10>::Angles{})), 0.0);
}

TEST(Sphere, NormalAndClassification) {
  const Sphere<2> circle = *MakeSphere<2>({1.0, 1.0}, 5.0);
  EXPECT_LT(Distance(*circle.Normal({4.0, 5.0}), GeometryPoint<2>{0.6, 0.8}),
            kTight);
  EXPECT_EQ(circle.Normal({1.0, 1.0}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(circle.Normal({kNaN, 1.0}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(circle.Classify({kInf, 1.0}, 0.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(circle.Classify({1.0, 1.0}, -1.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(circle.Classify({1.0, 1.0}, kNaN).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(circle.Inverse({1.0, 1.0}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(circle.Inverse({kNaN, 1.0}).status().code(),
            ErrorCode::kInvalidArgument);
  // The azimuth is taken in [0, 2 pi): (1, 1) + 5 (0.6, -0.8).
  EXPECT_NEAR(Get(circle.Inverse({4.0, -3.0}))[0],
              (2.0 * pi) - std::atan2(0.8, 0.6), kTight);
  EXPECT_EQ(*circle.Classify({1.0, 1.0}, 0.0), PointLocation::kInside);
  EXPECT_EQ(*circle.Classify({4.0, 5.0}, 1e-12), PointLocation::kBoundary);
  EXPECT_EQ(*circle.Classify({7.0, 9.0}, 0.0), PointLocation::kOutside);
}

// ---------------------------------------------------------- Numeric contract

// The numbers outside the domain of the numeric contract: not finite, or not
// zero and of magnitude outside [2^-500, 2^500] (each sign).
std::array<double, 9> OutsideDomain() {
  return {kNaN,
          kInf,
          -kInf,
          0x1p501,
          -0x1p501,
          0x1p-501,
          -0x1p-501,
          std::numeric_limits<double>::denorm_min(),
          std::numeric_limits<double>::max()};
}

// Whether a result is the refusal of the numeric contract.
template <typename T>
bool Refused(const Result<T>& r) {
  return !r.ok() && r.status().code() == ErrorCode::kInvalidArgument;
}

TEST(NumericContract, ShapeFactoriesRefuseNumbersOutsideTheDomain) {
  for (const double b : OutsideDomain()) {
    EXPECT_TRUE(Refused(MakeOrthotope<2>({b, 0.0}, {0x1p500, 1.0}))) << b;
    EXPECT_TRUE(Refused(MakeOrthotope<2>({-0x1p500, 0.0}, {b, 1.0}))) << b;
    EXPECT_TRUE(Refused(MakeSimplex<2>({{{0, 0}, {1, 0}, {b, 1}}}))) << b;
    EXPECT_TRUE(Refused(MakeBall<2>({b, 0.0}, 1.0))) << b;
    EXPECT_TRUE(Refused(MakeBall<2>({0.0, 0.0}, b))) << b;
    EXPECT_TRUE(Refused(MakeSphere<2>({0.0, b}, 1.0))) << b;
    EXPECT_TRUE(Refused(MakeSphere<2>({0.0, 0.0}, b))) << b;
  }
  // The limits and zero are in the domain.
  EXPECT_TRUE(MakeOrthotope<2>({-0x1p500, 0.0}, {0x1p500, 0x1p-500}).ok());
  EXPECT_TRUE(MakeBall<2>({0x1p-500, -0x1p500}, 0x1p-500).ok());
  EXPECT_TRUE(MakeSphere<2>({0.0, 0x1p500}, 0x1p500).ok());
}

TEST(NumericContract, ShapeFunctionsRefuseNumbersOutsideTheDomain) {
  const Orthotope<2> box = *MakeOrthotope<2>({0, 0}, {1, 2});
  const Simplex<2> simplex = *MakeSimplex<2>({{{0, 0}, {1, 0}, {0, 1}}});
  const Ball<2> ball = *MakeBall<2>({0, 0}, 1.0);
  const Sphere<3> sphere = *MakeSphere<3>({0, 0, 0}, 1.0);
  for (const double b : OutsideDomain()) {
    const GeometryPoint<2> x{0.5, b};
    const GeometryPoint<3> y{0.5, 0.5, b};
    const Sphere<3>::Angles phi{0.5, b};
    EXPECT_TRUE(Refused(box.Map(x))) << b;
    EXPECT_TRUE(Refused(box.Inverse(x))) << b;
    EXPECT_TRUE(Refused(box.Level(x))) << b;
    EXPECT_TRUE(Refused(box.Classify(x, 0.0))) << b;
    EXPECT_TRUE(Refused(simplex.Map(x))) << b;
    EXPECT_TRUE(Refused(simplex.Inverse(x))) << b;
    EXPECT_TRUE(Refused(simplex.Barycentric(x))) << b;
    EXPECT_TRUE(Refused(simplex.Level(x))) << b;
    EXPECT_TRUE(Refused(simplex.Classify(x, 0.0))) << b;
    EXPECT_TRUE(Refused(ball.Normal(x))) << b;
    EXPECT_TRUE(Refused(ball.Map(x))) << b;
    EXPECT_TRUE(Refused(ball.Inverse(x))) << b;
    EXPECT_TRUE(Refused(ball.Level(x))) << b;
    EXPECT_TRUE(Refused(ball.Classify(x, 0.0))) << b;
    EXPECT_TRUE(Refused(sphere.Normal(y))) << b;
    EXPECT_TRUE(Refused(sphere.Map(phi))) << b;
    EXPECT_TRUE(Refused(sphere.Inverse(y))) << b;
    EXPECT_TRUE(Refused(sphere.AreaElement(phi))) << b;
    EXPECT_TRUE(Refused(sphere.Level(y))) << b;
    EXPECT_TRUE(Refused(sphere.Classify(y, 0.0))) << b;
    // The tolerance of a classification (negative values included).
    EXPECT_TRUE(Refused(box.Classify({0.5, 0.5}, b))) << b;
    EXPECT_TRUE(Refused(simplex.Classify({0.2, 0.2}, b))) << b;
    EXPECT_TRUE(Refused(ball.Classify({0.0, 0.0}, b))) << b;
    EXPECT_TRUE(Refused(sphere.Classify({0.0, 0.0, 0.0}, b))) << b;
  }
  EXPECT_TRUE(Refused(box.Classify({0.5, 0.5}, -1.0)));
  // The limits are accepted.
  EXPECT_TRUE(box.Map({0x1p500, 0x1p-500}).ok());
  EXPECT_TRUE(simplex.Inverse({-0x1p500, 0x1p-500}).ok());
  EXPECT_TRUE(sphere.AreaElement({0x1p-500, 0x1p500}).ok());
  EXPECT_TRUE(ball.Classify({0x1p500, 0.0}, 0x1p500).ok());
}

TEST(NumericContract, ClassificationBandScalesWithTheLargestInput) {
  // The box [0, 2^20] x [0, 1]: S = 2^20 for points of size up to 2^20, so
  // the band at zero tolerance is 2^-40 2^20 = 2^-20.
  const Orthotope<2> box = *MakeOrthotope<2>({0, 0}, {0x1p20, 1});
  EXPECT_EQ(*box.Classify({0x1p20 + 0x1p-21, 0.5}, 0.0),
            PointLocation::kBoundary);
  EXPECT_EQ(*box.Classify({0x1p20 - 0x1p-21, 0.5}, 0.0),
            PointLocation::kBoundary);
  EXPECT_EQ(*box.Classify({0x1p20 + 0x1p-19, 0.5}, 0.0),
            PointLocation::kOutside);
  EXPECT_EQ(*box.Classify({0x1p20 - 0x1p-19, 0.5}, 0.0),
            PointLocation::kInside);
  // A caller's tolerance adds to the band: 2^-20 + 2^-19 covers 2^-19.
  EXPECT_EQ(*box.Classify({0x1p20 + 0x1p-19, 0.5}, 0x1p-19),
            PointLocation::kBoundary);
  const Ball<2> disc = *MakeBall<2>({0, 0}, 0x1p40);
  // The disc of radius 2^40 (S = 2^40, band 1): a point 0.5 outside the
  // circle is on the boundary, a point 2 outside is outside.
  EXPECT_EQ(*disc.Classify({0x1p40 + 0.5, 0.0}, 0.0), PointLocation::kBoundary);
  EXPECT_EQ(*disc.Classify({0x1p40 + 2.0, 0.0}, 0.0), PointLocation::kOutside);
  EXPECT_EQ(*disc.Classify({0x1p40 - 2.0, 0.0}, 0.0), PointLocation::kInside);
}

TEST(NumericContract, CallerToleranceAddsToTheBand) {
  // The unit square: S is about 1 and the band 2^-40 = e. With tolerance
  // e the allowance is about 2e (sum), not e (maximum): a point 1.5e
  // above the top side is on the boundary, 2.5e above it outside.
  constexpr double kE = 0x1p-40;
  const Orthotope<2> box = *MakeOrthotope<2>({0, 0}, {1, 1});
  EXPECT_EQ(*box.Classify({0.5, 1.0 + (1.5 * kE)}, kE),
            PointLocation::kBoundary);
  EXPECT_EQ(*box.Classify({0.5, 1.0 + (2.5 * kE)}, kE),
            PointLocation::kOutside);
  const Simplex<2> triangle = *MakeSimplex<2>({{{0, 0}, {1, 0}, {0, 1}}});
  EXPECT_EQ(*triangle.Classify({0.5, -1.5 * kE}, kE), PointLocation::kBoundary);
  EXPECT_EQ(*triangle.Classify({0.5, -2.5 * kE}, kE), PointLocation::kOutside);
  const Ball<2> disc = *MakeBall<2>({0, 0}, 1.0);
  EXPECT_EQ(*disc.Classify({1.0 + (1.5 * kE), 0.0}, kE),
            PointLocation::kBoundary);
  EXPECT_EQ(*disc.Classify({1.0 + (2.5 * kE), 0.0}, kE),
            PointLocation::kOutside);
}

TEST(NumericContract, ResultsWithinTheBackwardError) {
  // Each result is compared with the change that perturbing the inputs by
  // the documented backward error b = GeometryBackwardError(D) S can make,
  // derived by hand, and (for maps) through residuals that do not depend
  // on reference values.
  // The interval of radius 1.5 about 0.3: S = 1.5 and the length 2r moves
  // by at most 2 b.
  const double b1 = GeometryBackwardError(1) * 1.5;
  EXPECT_LE(std::fabs(MakeBall<1>({0.3}, 1.5)->Measure() - 3.0), 2.0 * b1);
  // The ball of radius 1.25 in three dimensions: (4/3) pi r^3 moves by at
  // most 4 pi r^2 b (to first order) plus the rounding of the closed form
  // here (a few ulp of 8.2, below 1e-14).
  const double r = 1.25;
  const double b3 = GeometryBackwardError(3) * r;
  EXPECT_LE(std::fabs(MakeBall<3>({0, 0, 0}, r)->Measure() -
                      (4.0 / 3.0 * pi * r * r * r)),
            (4.0 * pi * r * r * b3) + 1e-14);
  // The box [0.25, 1.5] x [-1, 0.75]: each side moves by at most 2 b, the
  // area by at most 2 b times the sum of the other sides.
  const double b2 = GeometryBackwardError(2) * 1.5;
  EXPECT_LE(std::fabs(MakeOrthotope<2>({0.25, -1}, {1.5, 0.75})->Measure() -
                      (1.25 * 1.75)),
            2.0 * b2 * (1.25 + 1.75));
  // A tetrahedron: its facet equations hold at the facet's vertices to
  // the backward error (n . v_j - c_i), and its inverse map is a residual
  // solution: Map(Inverse(x)) - x is within b.
  const std::array<GeometryPoint<3>, 4> v{
      {{0.2, -0.1, 0.4}, {1.3, 0.2, 0.1}, {0.1, 1.1, -0.3}, {0.5, 0.3, 1.6}}};
  const Simplex<3> s = *MakeSimplex<3>(v);
  const double bs = GeometryBackwardError(3) * 1.6;
  for (std::size_t i = 0; i < 4; ++i) {
    const GeometryPoint<3> n = Get(s.FacetNormal(i));
    const double c = Get(s.FacetOffset(i));
    for (std::size_t j = 0; j < 4; ++j) {
      if (j != i) {
        EXPECT_LE(std::fabs(DotOf(n, v[j]) - c), bs) << i << " " << j;
      }
    }
  }
  std::mt19937_64 engine(23);
  for (int trial = 0; trial < 100; ++trial) {
    const GeometryPoint<3> x = RandomPoint<3>(engine, -1.0, 1.5);
    EXPECT_LE(Distance(Get(s.Map(Get(s.Inverse(x)))), x), bs);
  }
}

TEST(NumericContract, DegenerateSimplexBand) {
  // The triangle (0, 0), (1, 0), (1/2, h): S = 1 and band 2^-40. Its least
  // height is h; h = 2^-41 is within the band (refused), h = 2^-39 is
  // above it (accepted, area 2^-40).
  EXPECT_TRUE(Refused(MakeSimplex<2>({{{0, 0}, {1, 0}, {0.5, 0x1p-41}}})));
  const Result<Simplex<2>> thin =
      MakeSimplex<2>({{{0, 0}, {1, 0}, {0.5, 0x1p-39}}});
  ASSERT_TRUE(thin.ok()) << thin.status().message();
  EXPECT_NEAR(thin->Measure() / 0x1p-40, 1.0, kTight);
  // The same shape translated to x = 2^20 (S = 2^20, band 2^-20): the
  // height 2^-39 is now within the band.
  EXPECT_TRUE(Refused(MakeSimplex<2>(
      {{{0x1p20, 0}, {0x1p20 + 1, 0}, {0x1p20 + 0.5, 0x1p-39}}})));
  // A height of 2^-19 at x = 2^20 is accepted.
  EXPECT_TRUE(
      MakeSimplex<2>({{{0x1p20, 0}, {0x1p20 + 1, 0}, {0x1p20 + 0.5, 0x1p-19}}})
          .ok());
  // The documented backward error is (D + 1)^2 2^-49.
  EXPECT_EQ(GeometryBackwardError(2), 9.0 * 0x1p-49);
  EXPECT_EQ(GeometryBackwardError(3), 16.0 * 0x1p-49);
}

}  // namespace
}  // namespace imce
