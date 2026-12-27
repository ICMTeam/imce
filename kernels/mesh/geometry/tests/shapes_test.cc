// SPDX-License-Identifier: Apache-2.0
// Tests of the orthotope, simplex, ball and sphere of kernels.mesh.geometry
// (shapes.h). Accuracy is checked against the fixed reference cases of
// reference_cases.h, whose expected values tests/reference/make_reference.py
// computes independently (exact rationals or 60-digit decimals), within the
// documented tolerance 2^-24 of the documented scale; the other expected
// values are written out by hand from the definitions.
#include "imce/kernels/mesh/shapes.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

#include "geometry_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "reference_cases.h"

namespace imce {
namespace {

using geometry_test::Code;
using geometry_test::ExpectNear;
using geometry_test::Get;
using geometry_test::kOutside;
using geometry_test::kRho;
using geometry_test::kTau;
using geometry_test::kTheta;
using geometry_test::MaxAbs;
using geometry_test::P;
using std::numbers::pi;
namespace ref = geometry_reference;

// ------------------------------------------------------------- dimensions

template <std::size_t D>
concept OrthotopeMakeable =
    requires(GeometryPoint<D> p) { MakeOrthotope<D>(p, p); };
template <std::size_t D>
concept SimplexMakeable =
    requires(std::array<GeometryPoint<D>, D + 1> v) { MakeSimplex<D>(v); };
template <std::size_t D>
concept BallMakeable = requires(GeometryPoint<D> p) { MakeBall<D>(p, 1.0); };
template <std::size_t D>
concept SphereMakeable =
    requires(GeometryPoint<D> p) { MakeSphere<D>(p, 1.0); };

// A2: dimensions 1 to 3 only; another dimension is refused (does not
// compile). The sphere needs at least 2.
TEST(Dimension, OnlyOneToThreeAreAccepted) {
  static_assert(!GeometryDimension<0> && GeometryDimension<1> &&
                GeometryDimension<2> && GeometryDimension<3> &&
                !GeometryDimension<4>);
  static_assert(OrthotopeMakeable<1> && OrthotopeMakeable<3>);
  static_assert(!OrthotopeMakeable<0> && !OrthotopeMakeable<4>);
  static_assert(SimplexMakeable<1> && SimplexMakeable<3>);
  static_assert(!SimplexMakeable<4>);
  static_assert(BallMakeable<1> && BallMakeable<3> && !BallMakeable<4>);
  static_assert(!SphereMakeable<1> && SphereMakeable<2> && SphereMakeable<3> &&
                !SphereMakeable<4>);
  SUCCEED();
}

// ------------------------------------------------------------- reference cases

template <std::size_t D>
void CheckOrthotope(const ref::OrthotopeCase& c, std::size_t i) {
  const Orthotope<D> box = Get(MakeOrthotope<D>(P<D>(c.lower), P<D>(c.upper)));
  EXPECT_LE(std::fabs(box.Measure() - c.measure), kTau * c.measure) << i;
  const GeometryPoint<D> x = Get(box.Map(P<D>(c.t)));
  // Forward map: S_m max(1, |t|) with S_m the data's largest magnitude.
  const double s = std::max(MaxAbs(P<D>(c.lower)), MaxAbs(P<D>(c.upper))) *
                   std::max(1.0, MaxAbs(P<D>(c.t)));
  ExpectNear(x, c.map, kTau * s, "orthotope map", i);
  const GeometryPoint<D> t = Get(box.Inverse(P<D>(c.x)));
  ExpectNear(t, c.inverse, kTau * std::max(1.0, MaxAbs(P<D>(c.inverse))),
             "orthotope inverse", i);
}

TEST(Reference, Orthotope) {
  std::size_t i = 0;
  for (const auto& c : ref::kOrthotopeCases) {
    if (c.dim == 1) {
      CheckOrthotope<1>(c, i);
    }
    if (c.dim == 2) {
      CheckOrthotope<2>(c, i);
    }
    if (c.dim == 3) {
      CheckOrthotope<3>(c, i);
    }
    ++i;
  }
  EXPECT_EQ(i, 54U);
}

template <std::size_t D>
void CheckSimplex(const ref::SimplexCase& c, std::size_t i) {
  std::array<GeometryPoint<D>, D + 1> v{};
  double s = 0.0;
  for (std::size_t j = 0; j <= D; ++j) {
    v[j] = P<D>(c.vertices[j]);
    s = std::max(s, MaxAbs(v[j]));
  }
  const Simplex<D> simplex = Get(MakeSimplex<D>(v));
  EXPECT_GE(simplex.shape_measure(), (1 - kTau) * kTheta) << i;
  EXPECT_LE(std::fabs(simplex.Measure() - c.measure), kTau * c.measure) << i;
  for (std::size_t f = 0; f <= D; ++f) {
    ExpectNear(Get(simplex.Normal(f)), c.normals[f], kTau, "simplex normal", i);
  }
  ExpectNear(Get(simplex.Map(P<D>(c.xi))), c.map,
             kTau * s * std::max(1.0, MaxAbs(P<D>(c.xi))), "simplex map", i);
  const double sx = std::max(s, MaxAbs(P<D>(c.x)));
  ExpectNear(Get(simplex.Inverse(P<D>(c.x))), c.inverse,
             kTau * std::max(1.0, MaxAbs(P<D>(c.inverse))), "simplex inverse",
             i);
  // Barycentric coordinates: the budget of a reference coordinate,
  // tau max(1, |xi|_inf) with xi the inverse-map coordinates (not lambda).
  const auto lambda = Get(simplex.Barycentric(P<D>(c.x)));
  ExpectNear(lambda, c.barycentric,
             kTau * std::max(1.0, MaxAbs(P<D>(c.inverse))),
             "simplex barycentric", i);
  // The level within the documented rounding bound rho S.
  EXPECT_LE(std::fabs(Get(simplex.Level(P<D>(c.x))) - c.level), kRho * sx) << i;
  EXPECT_EQ(Get(simplex.Classify(P<D>(c.x))), c.location) << i;
  EXPECT_EQ(Get(simplex.Classify(P<D>(c.on_facet0))), PointLocation::kBoundary)
      << i;
  for (std::size_t j = 0; j <= D; ++j) {
    EXPECT_EQ(Get(simplex.Classify(v[j])), PointLocation::kBoundary) << i;
  }
}

TEST(Reference, Simplex) {
  std::size_t i = 0;
  for (const auto& c : ref::kSimplexCases) {
    if (c.dim == 1) {
      CheckSimplex<1>(c, i);
    }
    if (c.dim == 2) {
      CheckSimplex<2>(c, i);
    }
    if (c.dim == 3) {
      CheckSimplex<3>(c, i);
    }
    ++i;
  }
  EXPECT_EQ(i, 63U);
}

template <std::size_t D>
void CheckRound(const ref::RoundCase& c, std::size_t i) {
  const GeometryPoint<D> centre = P<D>(c.centre);
  const Ball<D> ball = Get(MakeBall<D>(centre, c.radius));
  EXPECT_LE(std::fabs(ball.Measure() - c.ball_measure), kTau * c.ball_measure)
      << i;
  const double s = std::max({MaxAbs(centre), c.radius, MaxAbs(P<D>(c.x))});
  ExpectNear(Get(ball.Map(P<D>(c.u))), c.ball_map,
             kTau * std::max(MaxAbs(centre), c.radius) *
                 std::max(1.0, MaxAbs(P<D>(c.u))),
             "ball map", i);
  ExpectNear(Get(ball.Inverse(P<D>(c.x))), c.ball_inverse,
             kTau * std::max(1.0, MaxAbs(P<D>(c.ball_inverse))), "ball inverse",
             i);
  ExpectNear(Get(ball.Normal(P<D>(c.x))), c.normal, kTau, "ball normal", i);
  EXPECT_LE(std::fabs(Get(ball.Level(P<D>(c.x))) - c.level), kRho * s) << i;
  EXPECT_EQ(Get(ball.Classify(P<D>(c.x))), c.location) << i;
  if constexpr (D >= 2) {
    const Sphere<D> sphere = Get(MakeSphere<D>(centre, c.radius));
    EXPECT_LE(std::fabs(sphere.Measure() - c.sphere_measure),
              kTau * c.sphere_measure)
        << i;
    typename Sphere<D>::Angles a{};
    for (std::size_t k = 0; k + 1 < D; ++k) {
      a[k] = c.angles[k];
    }
    ExpectNear(Get(sphere.Map(a)), c.sphere_map,
               kTau * std::max({MaxAbs(centre), c.radius}), "sphere map", i);
    ExpectNear(Get(sphere.Inverse(P<D>(c.x))), c.sphere_inverse, kTau,
               "sphere inverse", i);
    const double r1 = D == 2 ? c.radius : c.radius * c.radius;
    EXPECT_LE(std::fabs(Get(sphere.AreaElement(a)) - c.area_element), kTau * r1)
        << i;
    ExpectNear(Get(sphere.Normal(P<D>(c.x))), c.normal, kTau, "sphere normal",
               i);
    // The sphere's level is the ball's, |x - c| - r.
    EXPECT_LE(std::fabs(Get(sphere.Level(P<D>(c.x))) - c.level), kRho * s) << i;
    EXPECT_EQ(Get(sphere.Classify(P<D>(c.x))), c.location) << i;
  }
}

TEST(Reference, BallAndSphere) {
  std::size_t i = 0;
  for (const auto& c : ref::kRoundCases) {
    if (c.dim == 1) {
      CheckRound<1>(c, i);
    }
    if (c.dim == 2) {
      CheckRound<2>(c, i);
    }
    if (c.dim == 3) {
      CheckRound<3>(c, i);
    }
    ++i;
  }
  EXPECT_EQ(i, 45U);
}

// ------------------------------------------------------------- hand cases

TEST(Orthotope, MeasureNormalsAndCornersExactly) {
  const Orthotope<3> box =
      Get(MakeOrthotope<3>({-1.0, 0.5, 2.0}, {3.0, 0.75, 6.0}));
  EXPECT_EQ(box.Measure(), 4.0 * 0.25 * 4.0);
  EXPECT_EQ(Get(box.Normal(0)), (GeometryPoint<3>{-1.0, 0.0, 0.0}));
  EXPECT_EQ(Get(box.Normal(5)), (GeometryPoint<3>{0.0, 0.0, 1.0}));
  EXPECT_EQ(Code(box.Normal(6)), ErrorCode::kIndex);
  EXPECT_EQ(Get(box.Map({1.0, 0.0, 1.0})), (GeometryPoint<3>{3.0, 0.5, 6.0}));
  EXPECT_EQ(Get(box.Inverse({1.0, 0.625, 4.0})),
            (GeometryPoint<3>{0.5, 0.5, 0.5}));
  EXPECT_EQ(Get(box.Level({1.0, 0.625, 4.0})), -0.125);
  EXPECT_EQ(Get(box.Level({4.0, 0.625, 4.0})), 1.0);
}

// The band: tau S plus the caller tolerance. Box [0, 2^20]^2, so S = 2^20
// for points of at most that size and the band is 2^-4.
TEST(Orthotope, ClassifiesWithTheBand) {
  const Orthotope<2> box = Get(MakeOrthotope<2>({0.0, 0.0}, {0x1p20, 0x1p20}));
  EXPECT_EQ(Get(box.Classify({0x1p19, 0x1p19})), PointLocation::kInside);
  EXPECT_EQ(Get(box.Classify({0x1p20, 0x1p19})), PointLocation::kBoundary);
  EXPECT_EQ(Get(box.Classify({0x1p20 - 0x1p-5, 0x1p19})),
            PointLocation::kBoundary);
  EXPECT_EQ(Get(box.Classify({0x1p20 - 0x1p-3, 0x1p19})),
            PointLocation::kInside);
  EXPECT_EQ(Get(box.Classify({-0x1p-3, 0x1p19})), PointLocation::kOutside);
  EXPECT_EQ(Get(box.Classify({-0x1p-3, 0x1p19}, 0.25)),
            PointLocation::kBoundary);
}

// The band is the sum tau_c + tau S, not the larger of the two: with
// tau_c = tau and S = 1 it is 2 tau, so a point 1.5 tau outside the side
// x = 0 is on the boundary and one 2.5 tau outside is outside (with the
// larger of the two, 1.5 tau would be outside); the same inside.
TEST(Band, CallerToleranceIsAdded) {
  const Orthotope<2> box = Get(MakeOrthotope<2>({0.0, 0.0}, {1.0, 1.0}));
  const Simplex<2> tri =
      Get(MakeSimplex<2>({{{0.0, 0.0}, {1.0, 0.0}, {0.0, 1.0}}}));
  for (const double sign : {1.0, -1.0}) {
    const PointLocation far =
        sign > 0 ? PointLocation::kOutside : PointLocation::kInside;
    EXPECT_EQ(Get(box.Classify({-sign * 1.5 * kTau, 0.5}, kTau)),
              PointLocation::kBoundary);
    EXPECT_EQ(Get(box.Classify({-sign * 2.5 * kTau, 0.5}, kTau)), far);
    EXPECT_EQ(Get(tri.Classify({-sign * 1.5 * kTau, 0.25}, kTau)),
              PointLocation::kBoundary);
    EXPECT_EQ(Get(tri.Classify({-sign * 2.5 * kTau, 0.25}, kTau)), far);
  }
  // The unit ball: S = |x| just above 1, so the band is 2 tau up to tau^2.
  const Ball<2> ball = Get(MakeBall<2>({0.0, 0.0}, 1.0));
  EXPECT_EQ(Get(ball.Classify({1.0 + (1.5 * kTau), 0.0}, kTau)),
            PointLocation::kBoundary);
  EXPECT_EQ(Get(ball.Classify({1.0 + (2.5 * kTau), 0.0}, kTau)),
            PointLocation::kOutside);
  EXPECT_EQ(Get(ball.Classify({1.0 - (1.5 * kTau), 0.0}, kTau)),
            PointLocation::kBoundary);
  EXPECT_EQ(Get(ball.Classify({1.0 - (2.5 * kTau), 0.0}, kTau)),
            PointLocation::kInside);
}

// Rounding of the level must not move a point outside the band into it:
// for [2^-80, 1] and x = -2^-24 the exact level 2^-24 + 2^-80 exceeds the
// band tau (S = 1) but rounds to 2^-24; the point is outside. Controls:
// 2^-25 outside the lower end and the end itself are on the boundary,
// 2^-23 inside is inside, 2^-24 + 2^-50 beyond the upper end is outside.
TEST(Band, RoundingOfTheLevelAtTheBandEdge) {
  const Orthotope<1> box = Get(MakeOrthotope<1>({0x1p-80}, {1.0}));
  EXPECT_EQ(Get(box.Classify({-0x1p-24})), PointLocation::kOutside);
  EXPECT_EQ(Get(box.Classify({-0x1p-25})), PointLocation::kBoundary);
  EXPECT_EQ(Get(box.Classify({0x1p-80})), PointLocation::kBoundary);
  EXPECT_EQ(Get(box.Classify({0x1p-80 + 0x1p-23})), PointLocation::kInside);
  EXPECT_EQ(Get(box.Classify({1.0 + 0x1p-24 + 0x1p-50})),
            PointLocation::kOutside);
}

// The level of a simplex at the shape threshold, within the documented
// rounding bound rho S (S = 1, and 2 for the query (2, 0); the checks use
// rho alone): the triangle (0, 0), (1, 0), (1/2, h), h = 2^-16, has
// q = h / 1^2 = theta. With n = sqrt(1/4 + h^2) the side facets have
// outward normals (-+h, 1/2) / n, so the exact level is -h / (4 n) at
// (1/2, h/2) (inside; the base gives only -h/2), (1 - h) / (2 n) at
// (1/2, 1) and h / n at (2, 0) (each from a side).
TEST(Simplex, LevelAtTheShapeThreshold) {
  const double h = 0x1p-16;
  const Simplex<2> t =
      Get(MakeSimplex<2>({{{0.0, 0.0}, {1.0, 0.0}, {0.5, h}}}));
  EXPECT_EQ(t.shape_measure() >= (1 - kTau) * kTheta, true);
  const double n = std::sqrt(0.25 + (h * h));
  EXPECT_LE(std::fabs(Get(t.Level({0.5, h / 2})) + (h / (4 * n))), kRho);
  EXPECT_LE(std::fabs(Get(t.Level({0.5, 1.0})) - ((1 - h) / (2 * n))), kRho);
  EXPECT_LE(std::fabs(Get(t.Level({2.0, 0.0})) - (h / n)), kRho);
}

TEST(Simplex, UnitTriangleExactly) {
  const Simplex<2> t =
      Get(MakeSimplex<2>({{{0.0, 0.0}, {1.0, 0.0}, {0.0, 1.0}}}));
  EXPECT_EQ(t.Measure(), 0.5);
  EXPECT_DOUBLE_EQ(t.shape_measure(),
                   0.5);  // det 1 over (longest edge sqrt 2)^2
  EXPECT_EQ(Get(t.Normal(2)), (GeometryPoint<2>{0.0, -1.0}));
  EXPECT_EQ(Get(t.Normal(1)), (GeometryPoint<2>{-1.0, 0.0}));
  EXPECT_EQ(Code(t.Normal(3)), ErrorCode::kIndex);
  EXPECT_EQ(Get(t.Inverse({0.25, 0.5})), (GeometryPoint<2>{0.25, 0.5}));
  EXPECT_EQ(Get(t.Barycentric({0.25, 0.5})),
            (std::array<double, 3>{0.25, 0.25, 0.5}));
  EXPECT_EQ(Get(t.Classify({0.25, 0.25})), PointLocation::kInside);
  EXPECT_EQ(Get(t.Classify({0.5, 0.5})), PointLocation::kBoundary);
  EXPECT_EQ(Get(t.Classify({1.0, 1.0})), PointLocation::kOutside);
}

// The shape measure |det| / L^D: a triangle with q = 2^-16 exactly (the
// threshold) is accepted, one with q = 2^-17 is refused as degenerate, as
// are coincident and collinear vertices.
TEST(Simplex, RefusesBelowTheShapeThreshold) {
  // Vertices (0, 0), (1, 0), (1/2, h): det = h, L = 1 for h <= 0.8.
  const auto make = [](double h) {
    return MakeSimplex<2>({{{0.0, 0.0}, {1.0, 0.0}, {0.5, h}}});
  };
  EXPECT_EQ(Get(make(0x1p-16)).shape_measure(), 0x1p-16);
  EXPECT_EQ(Code(make(0x1p-17)), ErrorCode::kNumerical);
  EXPECT_EQ(Code(MakeSimplex<2>({{{0.0, 0.0}, {0.0, 0.0}, {1.0, 1.0}}})),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(MakeSimplex<3>({{{0.0, 0.0, 0.0},
                                  {1.0, 0.0, 0.0},
                                  {2.0, 0.0, 0.0},
                                  {0.0, 1.0, 0.0}}})),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(MakeSimplex<1>({{{2.0}, {2.0}}})), ErrorCode::kNumerical);
}

TEST(BallAndSphere, ClosedForms) {
  const Ball<3> b = Get(MakeBall<3>({1.0, 2.0, 3.0}, 2.0));
  EXPECT_NEAR(b.Measure(), 32.0 * pi / 3.0, 1e-13);
  EXPECT_EQ(Get(b.Map({0.5, 0.0, -1.0})), (GeometryPoint<3>{2.0, 2.0, 1.0}));
  EXPECT_EQ(Get(b.Normal({1.0, 2.0, 7.0})), (GeometryPoint<3>{0.0, 0.0, 1.0}));
  EXPECT_EQ(Code(b.Normal({1.0, 2.0, 3.0})), ErrorCode::kNumerical);
  const Sphere<3> s = Get(MakeSphere<3>({0.0, 0.0, 0.0}, 2.0));
  EXPECT_NEAR(s.Measure(), 16.0 * pi, 1e-13);
  const auto north = Get(s.Inverse({0.0, 0.0, 5.0}));
  EXPECT_EQ(north[0], 0.0);
  EXPECT_EQ(north[1], 0.0);
  EXPECT_EQ(Code(s.Inverse({0.0, 0.0, 0.0})), ErrorCode::kNumerical);
  EXPECT_EQ(Code(s.Normal({0.0, 0.0, 0.0})), ErrorCode::kNumerical);
  EXPECT_EQ(Get(s.Classify({0.0, 2.0, 0.0})), PointLocation::kBoundary);
  EXPECT_EQ(Get(s.Classify({0.0, 1.0, 0.0})), PointLocation::kInside);
  const Sphere<2> c = Get(MakeSphere<2>({0.0, 0.0}, 3.0));
  EXPECT_EQ(Get(c.AreaElement({1.0})), 3.0);
  EXPECT_EQ(Code(c.Map({8.5})), ErrorCode::kInvalidArgument);
  EXPECT_EQ(Code(c.AreaElement({-8.5})), ErrorCode::kInvalidArgument);
  EXPECT_EQ(Get(c.Map({8.0}))[0], 3.0 * std::cos(8.0));
}

// On the polar axis the azimuth is 0 and at the poles the polar angle is 0
// or pi, for every sign of the zero components; on the circle's cut the
// angle is +pi.
TEST(Sphere, PolesAndCutForEitherSignOfZero) {
  const Sphere<3> s = Get(MakeSphere<3>({0.0, 0.0, 0.0}, 1.0));
  for (const double a : {0.0, -0.0}) {
    for (const double b : {0.0, -0.0}) {
      const auto north = Get(s.Inverse({a, b, 1.0}));
      EXPECT_EQ(north[0], 0.0) << a << " " << b;
      EXPECT_EQ(north[1], 0.0) << a << " " << b;
      const auto south = Get(s.Inverse({a, b, -1.0}));
      EXPECT_NEAR(south[0], pi, kTau) << a << " " << b;
      EXPECT_EQ(south[1], 0.0) << a << " " << b;
    }
  }
  const Sphere<2> c = Get(MakeSphere<2>({0.0, 0.0}, 1.0));
  for (const double b : {0.0, -0.0}) {
    EXPECT_NEAR(Get(c.Inverse({-1.0, b}))[0], pi, kTau) << b;
    EXPECT_EQ(Get(c.Inverse({1.0, b}))[0], 0.0) << b;
  }
}

// Forward maps are accurate relative to S_m max(1, |xi|), which covers
// extrapolation: [0, A] with A = 2^40 + 2^13 at xi = A gives
// A^2 = 2^80 + 2^54 + 2^26, whose nearest double is 2^80 + 2^54; the
// budget is tau A^2 (tau A alone would be below the rounding of A^2).
TEST(Map, ExtrapolationIsCoveredByTheScale) {
  const double a = 0x1p40 + 0x1p13;
  const double nearest = 0x1p80 + 0x1p54;
  const double budget = kTau * a * a;
  EXPECT_LE(
      std::fabs(Get(Get(MakeOrthotope<1>({0.0}, {a})).Map({a}))[0] - nearest),
      budget);
  EXPECT_LE(
      std::fabs(Get(Get(MakeSimplex<1>({{{0.0}, {a}}})).Map({a}))[0] - nearest),
      budget);
  EXPECT_LE(std::fabs(Get(Get(MakeBall<1>({0.0}, a)).Map({a}))[0] - nearest),
            budget);
}

// ------------------------------------------------------------- refusals

TEST(Refusal, FactoriesRefuseBadData) {
  EXPECT_EQ(Code(MakeOrthotope<2>({0.0, 1.0}, {1.0, 1.0})),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(Code(MakeOrthotope<1>({2.0}, {1.0})), ErrorCode::kInvalidArgument);
  EXPECT_EQ(Code(MakeBall<2>({0.0, 0.0}, 0.0)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(Code(MakeBall<2>({0.0, 0.0}, -1.0)), ErrorCode::kInvalidArgument);
  EXPECT_EQ(Code(MakeSphere<3>({0.0, 0.0, 0.0}, -1.0)),
            ErrorCode::kInvalidArgument);
}

// A2: each function refuses every number outside [2^-150, 2^150] (and not
// zero) with kInvalidArgument, and accepts zero and both limits.
TEST(Refusal, EveryFunctionRefusesNumbersOutsideTheDomain) {
  const Orthotope<2> box = Get(MakeOrthotope<2>({0.0, 0.0}, {1.0, 1.0}));
  const Simplex<2> tri =
      Get(MakeSimplex<2>({{{0.0, 0.0}, {1.0, 0.0}, {0.0, 1.0}}}));
  const Ball<2> ball = Get(MakeBall<2>({0.0, 0.0}, 1.0));
  const Sphere<2> circle = Get(MakeSphere<2>({0.0, 0.0}, 1.0));
  const Sphere<3> sphere = Get(MakeSphere<3>({0.0, 0.0, 0.0}, 1.0));
  constexpr ErrorCode kBad = ErrorCode::kInvalidArgument;
  for (const double z : kOutside) {
    const GeometryPoint<2> p{0.5, z};
    EXPECT_EQ(Code(MakeOrthotope<2>({z, 0.0}, {1.0, 1.0})), kBad) << z;
    EXPECT_EQ(Code(MakeOrthotope<2>({0.0, 0.0}, {1.0, z})), kBad) << z;
    EXPECT_EQ(Code(box.Map(p)), kBad);
    EXPECT_EQ(Code(box.Inverse(p)), kBad);
    EXPECT_EQ(Code(box.Level(p)), kBad);
    EXPECT_EQ(Code(box.Classify(p)), kBad);
    EXPECT_EQ(Code(box.Classify({0.5, 0.5}, z)), kBad);
    EXPECT_EQ(Code(MakeSimplex<2>({{{0.0, 0.0}, {1.0, 0.0}, {z, 1.0}}})), kBad);
    EXPECT_EQ(Code(tri.Map(p)), kBad);
    EXPECT_EQ(Code(tri.Inverse(p)), kBad);
    EXPECT_EQ(Code(tri.Barycentric(p)), kBad);
    EXPECT_EQ(Code(tri.Level(p)), kBad);
    EXPECT_EQ(Code(tri.Classify(p)), kBad);
    EXPECT_EQ(Code(tri.Classify({0.1, 0.1}, z)), kBad);
    EXPECT_EQ(Code(MakeBall<2>({z, 0.0}, 1.0)), kBad);
    EXPECT_EQ(Code(MakeBall<2>({0.0, 0.0}, z)), kBad);
    EXPECT_EQ(Code(ball.Map(p)), kBad);
    EXPECT_EQ(Code(ball.Inverse(p)), kBad);
    EXPECT_EQ(Code(ball.Normal(p)), kBad);
    EXPECT_EQ(Code(ball.Level(p)), kBad);
    EXPECT_EQ(Code(ball.Classify(p)), kBad);
    EXPECT_EQ(Code(ball.Classify({0.5, 0.5}, z)), kBad);
    EXPECT_EQ(Code(MakeSphere<2>({0.0, z}, 1.0)), kBad);
    EXPECT_EQ(Code(MakeSphere<3>({0.0, 0.0, 0.0}, z)), kBad);
    EXPECT_EQ(Code(circle.Map({z})), kBad);
    EXPECT_EQ(Code(circle.AreaElement({z})), kBad);
    EXPECT_EQ(Code(sphere.Map({1.0, z})), kBad);
    EXPECT_EQ(Code(sphere.AreaElement({z, 1.0})), kBad);
    EXPECT_EQ(Code(circle.Inverse(p)), kBad);
    EXPECT_EQ(Code(circle.Normal(p)), kBad);
    EXPECT_EQ(Code(circle.Level(p)), kBad);
    EXPECT_EQ(Code(circle.Classify(p)), kBad);
    EXPECT_EQ(Code(circle.Classify({0.5, 0.5}, z)), kBad);
  }
  EXPECT_EQ(Code(box.Classify({0.5, 0.5}, -1.0)), kBad);
  // Zero and the limits are accepted.
  for (const double z : {0.0, 0x1p150, -0x1p150, 0x1p-150, -0x1p-150}) {
    EXPECT_TRUE(box.Map({z, 0.5}).ok()) << z;
    EXPECT_TRUE(tri.Inverse({0.5, z}).ok()) << z;
    EXPECT_TRUE(ball.Classify({z, 0.0}).ok()) << z;
    EXPECT_TRUE(circle.Level({0.5, z}).ok()) << z;
  }
  EXPECT_TRUE(MakeOrthotope<1>({-0x1p150}, {0x1p150}).ok());
  EXPECT_TRUE(MakeBall<3>({0x1p150, 0.0, 0.0}, 0x1p-150).ok());
  EXPECT_TRUE(box.Classify({0.5, 0.5}, 0x1p150).ok());
}

// At the ends of the domain nothing overflows or underflows: the volume of
// [0, 2^150]^3 is 2^450 exactly, of [0, 2^-150]^3 is 2^-450, and a simplex
// with legs 2^150 and one with legs 2^-150 keep their measures.
TEST(Domain, MeasuresAtTheEnds) {
  EXPECT_EQ(Get(MakeOrthotope<3>({0.0, 0.0, 0.0}, {0x1p150, 0x1p150, 0x1p150}))
                .Measure(),
            0x1p450);
  EXPECT_EQ(
      Get(MakeOrthotope<3>({0.0, 0.0, 0.0}, {0x1p-150, 0x1p-150, 0x1p-150}))
          .Measure(),
      0x1p-450);
  for (const double l : {0x1p150, 0x1p-150}) {
    const Simplex<3> s = Get(MakeSimplex<3>(
        {{{0.0, 0.0, 0.0}, {l, 0.0, 0.0}, {0.0, l, 0.0}, {0.0, 0.0, l}}}));
    EXPECT_EQ(s.Measure(), l * l * l / 6.0);
    ExpectNear(
        Get(s.Normal(0)),
        std::array<double, 3>{std::numbers::inv_sqrt3, std::numbers::inv_sqrt3,
                              std::numbers::inv_sqrt3}
            .data(),
        kTau, "corner normal", 0);
    ExpectNear(Get(s.Inverse({l, l, l})),
               std::array<double, 3>{1.0, 1.0, 1.0}.data(), kTau,
               "corner inverse", 0);
  }
  const Ball<3> big = Get(MakeBall<3>({0x1p150, -0x1p150, 0.0}, 0x1p150));
  EXPECT_NEAR(big.Measure() / 0x1p450, 4.0 * pi / 3.0, 1e-13);
  EXPECT_EQ(Get(big.Classify({0x1p150, 0.0, 0.0})), PointLocation::kBoundary);
}

}  // namespace
}  // namespace imce
