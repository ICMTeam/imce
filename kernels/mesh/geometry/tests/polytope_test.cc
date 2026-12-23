// SPDX-License-Identifier: Apache-2.0
// Tests of the convex polytopes of kernels.mesh.geometry: measure by
// Lasserre's recursion, point classification, the radial coordinate map and
// the intersection of convex cells. The expected values are closed forms
// independent of the code under test: products of sides, the volume of the
// corner simplex and of cross-polytopes (2^D / D!), the volume of a unit
// cube below the hyperplane sum x = s (the Irwin-Hall distribution function
// sum_k (-1)^k C(D, k) (s - k)_+^D / D!), the regular octagon of a square
// and its rotation by 45 degrees (2 sqrt 2 - 2) and the regular hexagon of
// two opposite equilateral triangles (sqrt 3 / 2).
#include "imce/kernels/mesh/polytope.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <random>
#include <span>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/mesh/shapes.h"

namespace imce {
namespace {

// Volumes of order 1 summed over at most a few thousand facet terms of
// order 1, each with a few dozen roundings: 1e-12 absolute leaves a wide
// margin above the rounding (about 1e-14 observed scale).
constexpr double kVolume = 1e-12;

// Points from maps of order 1 composed with their inverse: a few roundings.
constexpr double kTight = 1e-13;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

template <std::size_t Dim>
Polytope<Dim> Make(const std::vector<Halfspace<Dim>>& h) {
  Result<Polytope<Dim>> p =
      MakePolytope<Dim>(std::span<const Halfspace<Dim>>(h.data(), h.size()));
  EXPECT_TRUE(p.ok()) << p.status().message();
  return *p;
}

template <std::size_t Dim>
Polytope<Dim> Box(double lower, double upper) {
  GeometryPoint<Dim> l{};
  GeometryPoint<Dim> u{};
  l.fill(lower);
  u.fill(upper);
  return ToPolytope(*MakeOrthotope<Dim>(l, u));
}

template <std::size_t Dim>
double Measure(const Polytope<Dim>& p) {
  Result<double> m = PolytopeMeasure(p);
  EXPECT_TRUE(m.ok()) << m.status().message();
  return m.ok() ? *m : kNaN;
}

double Factorial(std::size_t n) {
  double f = 1.0;
  for (std::size_t k = 2; k <= n; ++k) {
    f *= static_cast<double>(k);
  }
  return f;
}

double Binomial(std::size_t n, std::size_t k) {
  return Factorial(n) / (Factorial(k) * Factorial(n - k));
}

// The volume of {x in [0, 1]^D : sum x <= s}.
double IrwinHall(std::size_t dim, double s) {
  double sum = 0.0;
  for (std::size_t k = 0; k <= dim && static_cast<double>(k) < s; ++k) {
    const double sign = (k % 2 == 0) ? 1.0 : -1.0;
    sum += sign * Binomial(dim, k) *
           std::pow(s - static_cast<double>(k), static_cast<double>(dim));
  }
  return sum / Factorial(dim);
}

TEST(Polytope, RefusesInvalidHalfspaces) {
  std::vector<Halfspace<2>> h(65, Halfspace<2>{{1.0, 0.0}, 1.0});
  EXPECT_EQ(MakePolytope<2>(std::span<const Halfspace<2>>(h)).status().code(),
            ErrorCode::kShape);
  h.resize(2);
  h[1] = Halfspace<2>{{0.0, 0.0}, 1.0};
  EXPECT_EQ(MakePolytope<2>(std::span<const Halfspace<2>>(h)).status().code(),
            ErrorCode::kInvalidArgument);  // zero normal
  h[1] = Halfspace<2>{{kNaN, 1.0}, 1.0};
  EXPECT_EQ(MakePolytope<2>(std::span<const Halfspace<2>>(h)).status().code(),
            ErrorCode::kInvalidArgument);
  h[1] = Halfspace<2>{{0.0, 1.0}, std::numeric_limits<double>::infinity()};
  EXPECT_EQ(MakePolytope<2>(std::span<const Halfspace<2>>(h)).status().code(),
            ErrorCode::kInvalidArgument);
}

TEST(Polytope, NormalisesItsHalfspaces) {
  const Polytope<2> p = Make<2>({{{3.0, 4.0}, 10.0}, {{0.0, -2.0}, 1.0}});
  ASSERT_EQ(p.facet_count(), 2U);
  EXPECT_NEAR(p.Facet(0)->normal[0], 0.6, kTight);
  EXPECT_NEAR(p.Facet(0)->normal[1], 0.8, kTight);
  EXPECT_NEAR(p.Facet(0)->offset, 2.0, kTight);
  EXPECT_EQ(p.Facet(1)->normal[1], -1.0);
  EXPECT_EQ(p.Facet(1)->offset, 0.5);
  EXPECT_EQ(p.Facet(2).status().code(), ErrorCode::kIndex);
}

TEST(Polytope, MeasureOfBoxesAndSimplices) {
  EXPECT_NEAR(Measure(Box<1>(-0.5, 2.0)), 2.5, kVolume);
  EXPECT_NEAR(Measure(Box<2>(-0.5, 2.0)), 6.25, kVolume);
  EXPECT_NEAR(Measure(Box<3>(1.0, 2.5)), 3.375, kVolume);
  EXPECT_NEAR(Measure(Box<4>(-1.0, 1.0)), 16.0, kVolume);
  EXPECT_NEAR(
      Measure(ToPolytope(*MakeOrthotope<3>({0.5, -1.0, 2.0}, {1.5, 2.0, 2.5}))),
      1.5, kVolume);
  // Diagonal simplices: product of the legs over D!.
  EXPECT_NEAR(
      Measure(ToPolytope(*MakeSimplex<2>({{{0, 0}, {3, 0}, {0, 4}}}))), 6.0,
      kVolume);
  EXPECT_NEAR(Measure(ToPolytope(*MakeSimplex<3>(
                  {{{1, 1, 1}, {3, 1, 1}, {1, 4, 1}, {1, 1, 2.5}}}))),
              2.0 * 3.0 * 1.5 / 6.0, kVolume);
  EXPECT_NEAR(Measure(ToPolytope(*MakeSimplex<4>({{{0, 0, 0, 0},
                                                   {2, 0, 0, 0},
                                                   {0, 1, 0, 0},
                                                   {0, 0, 3, 0},
                                                   {0, 0, 0, 0.5}}}))),
              2.0 * 3.0 * 0.5 / 24.0, kVolume);
}

template <std::size_t Dim>
Polytope<Dim> CrossPolytope() {
  std::vector<Halfspace<Dim>> h;
  for (std::size_t signs = 0; signs < (std::size_t{1} << Dim); ++signs) {
    Halfspace<Dim> f;
    for (std::size_t k = 0; k < Dim; ++k) {
      f.normal[k] = ((signs >> k) & 1U) == 1U ? -1.0 : 1.0;
    }
    f.offset = 1.0;
    h.push_back(f);
  }
  return Make<Dim>(h);
}

TEST(Polytope, MeasureOfCrossPolytopes) {
  EXPECT_NEAR(Measure(CrossPolytope<2>()), 2.0, kVolume);
  EXPECT_NEAR(Measure(CrossPolytope<3>()), 8.0 / 6.0, kVolume);
  EXPECT_NEAR(Measure(CrossPolytope<4>()), 16.0 / 24.0, kVolume);
}

template <std::size_t Dim>
void CheckCubeBelowPlane(double s) {
  GeometryPoint<Dim> ones{};
  ones.fill(1.0);
  const Polytope<Dim> cut = Make<Dim>({{ones, s}});
  const Polytope<Dim> both = *IntersectPolytopes(Box<Dim>(0.0, 1.0), cut);
  EXPECT_NEAR(Measure(both), IrwinHall(Dim, s), kVolume)
      << "D = " << Dim << ", s = " << s;
}

TEST(Polytope, MeasureOfCubesCutByAPlane) {
  for (const double s : {0.25, 0.5, 1.0, 1.5, 1.75}) {
    CheckCubeBelowPlane<2>(s);
  }
  for (const double s : {0.5, 1.0, 1.5, 2.25, 2.75}) {
    CheckCubeBelowPlane<3>(s);
  }
  for (const double s : {0.75, 1.5, 2.0, 2.5, 3.5}) {
    CheckCubeBelowPlane<4>(s);
  }
}

TEST(Polytope, MeasureOfIntersectionsOfPolygons) {
  // [-1/2, 1/2]^2 and its rotation by 45 degrees, |x| + |y| <= sqrt 2 / 2.
  const double half_diagonal = std::numbers::sqrt2 / 2.0;
  const Polytope<2> rotated = Make<2>({{{1, 1}, half_diagonal},
                                       {{1, -1}, half_diagonal},
                                       {{-1, 1}, half_diagonal},
                                       {{-1, -1}, half_diagonal}});
  EXPECT_NEAR(Measure(*IntersectPolytopes(Box<2>(-0.5, 0.5), rotated)),
              (2.0 * std::numbers::sqrt2) - 2.0, kVolume);
  // Equilateral triangles inscribed in the unit circle, one with a vertex
  // up and one with a vertex down: inradius 1/2, outward normals at
  // 30, 150, 270 and 90, 210, 330 degrees.
  std::vector<Halfspace<2>> up;
  std::vector<Halfspace<2>> down;
  for (const double degrees : {30.0, 150.0, 270.0}) {
    const double a = degrees * std::numbers::pi / 180.0;
    up.push_back({{std::cos(a), std::sin(a)}, 0.5});
    down.push_back({{-std::cos(a), -std::sin(a)}, 0.5});
  }
  const double triangle = 3.0 * std::numbers::sqrt3 / 4.0;
  EXPECT_NEAR(Measure(Make<2>(up)), triangle, kVolume);
  EXPECT_NEAR(Measure(*IntersectPolytopes(Make<2>(up), Make<2>(down))),
              std::numbers::sqrt3 / 2.0, kVolume);
}

TEST(Polytope, RepeatedAndRedundantFacetsCountOnce) {
  // A cube intersected with itself repeats every facet.
  EXPECT_NEAR(Measure(*IntersectPolytopes(Box<3>(0.0, 2.0), Box<3>(0.0, 2.0))),
              8.0, kVolume);
  // The same hyperplanes written with other scales.
  const Polytope<2> scaled = Make<2>({{{2, 0}, 2}, {{0, 3}, 3}});
  EXPECT_NEAR(Measure(*IntersectPolytopes(Box<2>(0.0, 1.0), scaled)), 1.0,
              kVolume);
  // Constraints that do not touch, touch along an edge (x + y <= 2) or at
  // a vertex (x + y + z <= 3) of the unit cube.
  const Polytope<3> loose = Make<3>({{{1, 1, 1}, 10.0},
                                     {{1, 1, 0}, 2.0},
                                     {{1, 1, 1}, 3.0},
                                     {{-1, 0, 0}, 5.0}});
  EXPECT_NEAR(Measure(*IntersectPolytopes(Box<3>(0.0, 1.0), loose)), 1.0,
              kVolume);
}

TEST(Polytope, EmptyAndFlatPolytopesHaveMeasureZero) {
  // Disjoint boxes and boxes sharing a face.
  const Polytope<2> left = ToPolytope(*MakeOrthotope<2>({0, 0}, {1, 1}));
  const Polytope<2> far = ToPolytope(*MakeOrthotope<2>({2, 0}, {3, 1}));
  const Polytope<2> next = ToPolytope(*MakeOrthotope<2>({1, 0}, {2, 1}));
  EXPECT_EQ(Measure(*IntersectPolytopes(left, far)), 0.0);
  EXPECT_EQ(Measure(*IntersectPolytopes(left, next)), 0.0);
  // A point (x >= 0, y >= 0, x + y <= 0) with no opposite pair, a line in
  // three dimensions (unbounded but flat) and an empty triangle.
  EXPECT_EQ(Measure(Make<2>({{{-1, 0}, 0}, {{0, -1}, 0}, {{1, 1}, 0}})), 0.0);
  EXPECT_EQ(Measure(Make<3>({{{-1, 0, 0}, 0}, {{0, -1, 0}, 0},
                             {{1, 1, 0}, 0}})),
            0.0);
  std::vector<Halfspace<2>> negative;
  for (const double degrees : {30.0, 150.0, 270.0}) {
    const double a = degrees * std::numbers::pi / 180.0;
    negative.push_back({{std::cos(a), std::sin(a)}, -0.5});
  }
  EXPECT_EQ(Measure(Make<2>(negative)), 0.0);
  // One dimension: [1, 3] and an empty interval.
  EXPECT_NEAR(Measure(Make<1>({{{2.0}, 6.0}, {{-1.0}, -1.0}})), 2.0, kVolume);
  EXPECT_EQ(Measure(Make<1>({{{1.0}, 0.0}, {{-1.0}, -1.0}})), 0.0);
}

TEST(Polytope, RefusesUnboundedPolytopes) {
  const std::vector<Polytope<2>> unbounded{
      Make<2>({}),                                    // the plane
      Make<2>({{{1, 0}, 1}}),                         // a half-plane
      Make<2>({{{0, 1}, 1}, {{0, -1}, 0}}),           // a strip
      Make<2>({{{1, -1}, 0}, {{-1, -1}, 0}}),         // a cone at 0
      Make<2>({{{0, 1}, 1}, {{0, -1}, 0}, {{-1, 0}, 0}}),  // a half-strip
  };
  for (const Polytope<2>& p : unbounded) {
    EXPECT_EQ(PolytopeMeasure(p).status().code(), ErrorCode::kInvalidArgument);
  }
  EXPECT_EQ(PolytopeMeasure(Make<1>({{{1.0}, 0.0}})).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(PolytopeMeasure(Make<3>({{{0, 0, 1}, 1}, {{0, 0, -1}, 0},
                                     {{1, 0, 0}, 1}, {{-1, 0, 0}, 0}}))
                .status()
                .code(),
            ErrorCode::kInvalidArgument);  // a slab in y
}

TEST(Polytope, IntersectionRefusesTooManyFacets) {
  std::vector<Halfspace<2>> h(40, Halfspace<2>{{1.0, 0.0}, 1.0});
  const Polytope<2> p = Make<2>(h);
  EXPECT_EQ(IntersectPolytopes(p, p).status().code(), ErrorCode::kShape);
  EXPECT_EQ(IntersectPolytopes(p, Box<2>(0, 1))->facet_count(), 44U);
}

TEST(Polytope, ClassifiesByFacetDistances) {
  const Polytope<2> diamond = CrossPolytope<2>();  // |x| + |y| <= 1
  const double r = std::numbers::sqrt2 / 2.0;
  EXPECT_NEAR(diamond.Level({0.0, 0.0}), -r, kTight);
  EXPECT_NEAR(diamond.Level({1.0, 1.0}), r, kTight);
  EXPECT_EQ(*diamond.Classify({0.25, 0.25}, 0.0), PointLocation::kInside);
  EXPECT_EQ(*diamond.Classify({0.5, 0.5}, 1e-12), PointLocation::kBoundary);
  EXPECT_EQ(*diamond.Classify({1.0, 0.0}, 1e-12), PointLocation::kBoundary);
  EXPECT_EQ(*diamond.Classify({1.0, 1.0}, 0.5), PointLocation::kOutside);
  EXPECT_EQ(*diamond.Classify({1.0, 1.0}, 0.75), PointLocation::kBoundary);
  EXPECT_EQ(diamond.Classify({kNaN, 0.0}, 0.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(diamond.Classify({0.0, 0.0}, -1.0).status().code(),
            ErrorCode::kInvalidArgument);
}

TEST(PolytopeMap, RefusesBadCentresAndUnboundedPolytopes) {
  const Polytope<2> box = Box<2>(-1.0, 1.0);
  EXPECT_EQ(MakePolytopeMap<2>(box, {1.0, 0.0}).status().code(),
            ErrorCode::kInvalidArgument);  // on the boundary
  EXPECT_EQ(MakePolytopeMap<2>(box, {2.0, 0.0}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakePolytopeMap<2>(box, {kNaN, 0.0}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(
      MakePolytopeMap<2>(Make<2>({{{0, 1}, 1}, {{0, -1}, 1}}), {0.0, 0.0})
          .status()
          .code(),
      ErrorCode::kInvalidArgument);  // a strip
}

TEST(PolytopeMap, MapsAxesAndDiagonalsOfASquare) {
  const PolytopeMap<2> map = *MakePolytopeMap<2>(Box<2>(-1.0, 1.0), {0, 0});
  const double r = std::numbers::sqrt2 / 2.0;
  EXPECT_EQ(map.Map({0.0, 0.0}), (GeometryPoint<2>{0.0, 0.0}));
  const GeometryPoint<2> axis = map.Map({1.0, 0.0});
  const GeometryPoint<2> corner = map.Map({r, r});
  const GeometryPoint<2> half = map.Map({0.0, -0.5});
  EXPECT_NEAR(axis[0], 1.0, kTight);
  EXPECT_NEAR(axis[1], 0.0, kTight);
  EXPECT_NEAR(corner[0], 1.0, kTight);
  EXPECT_NEAR(corner[1], 1.0, kTight);
  EXPECT_NEAR(half[1], -0.5, kTight);
  EXPECT_EQ(map.Inverse({0.0, 0.0}), (GeometryPoint<2>{0.0, 0.0}));
}

template <std::size_t Dim>
void CheckRadialMap(const Polytope<Dim>& polytope,
                    const GeometryPoint<Dim>& centre) {
  const PolytopeMap<Dim> map = *MakePolytopeMap<Dim>(polytope, centre);
  EXPECT_EQ(map.centre(), centre);
  std::mt19937_64 engine(Dim);
  std::normal_distribution<double> normal;
  for (int trial = 0; trial < 100; ++trial) {
    GeometryPoint<Dim> y{};
    double length = 0.0;
    for (double& c : y) {
      c = normal(engine);
      length += c * c;
    }
    length = std::sqrt(length);
    for (double& c : y) {
      c /= length;  // on the unit sphere
    }
    const GeometryPoint<Dim> boundary = map.Map(y);
    EXPECT_NEAR(polytope.Level(boundary), 0.0, kTight);
    GeometryPoint<Dim> inner = y;
    for (double& c : inner) {
      c *= 0.5;
    }
    const GeometryPoint<Dim> x = map.Map(inner);
    EXPECT_EQ(*polytope.Classify(x, 1e-12), PointLocation::kInside);
    // Linear on the ray from the centre: halfway to the boundary point.
    for (std::size_t k = 0; k < Dim; ++k) {
      EXPECT_NEAR(x[k], 0.5 * (centre[k] + boundary[k]), kTight);
    }
    const GeometryPoint<Dim> back = map.Inverse(x);
    for (std::size_t k = 0; k < Dim; ++k) {
      EXPECT_NEAR(back[k], inner[k], kTight);
    }
  }
}

TEST(PolytopeMap, TakesTheUnitSphereOntoTheBoundary) {
  CheckRadialMap<2>(Box<2>(-1.0, 2.0), {0.25, 0.5});
  CheckRadialMap<3>(CrossPolytope<3>(), {0.1, -0.2, 0.3});
  CheckRadialMap<4>(ToPolytope(*MakeSimplex<4>({{{0, 0, 0, 0},
                                                 {2, 0, 0, 0},
                                                 {0, 1, 0, 0},
                                                 {0, 0, 3, 0},
                                                 {0, 0, 0, 0.5}}})),
                    {0.2, 0.1, 0.3, 0.05});
}

}  // namespace
}  // namespace imce
