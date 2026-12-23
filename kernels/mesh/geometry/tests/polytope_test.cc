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

#include <algorithm>
#include <array>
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

// -1 <= x <= 1 (each bound given three times, at offsets 1 + 2d, 1 + d
// and 1 with d = 3 2^-49) and y >= -1: unbounded towards +y.
Polytope<2> HalfStripOfRepeatedBounds() {
  constexpr double kD = 3.0 * 0x1p-49;
  std::vector<Halfspace<2>> h;
  for (const double sign : {1.0, -1.0}) {
    for (const double offset : {1.0 + (2.0 * kD), 1.0 + kD, 1.0}) {
      h.push_back({{sign, 0}, offset});
    }
  }
  h.push_back({{0, -1}, 1});
  return Make<2>(h);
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

TEST(Polytope, NormalisesExtremeNormalsWithoutOverflow) {
  constexpr double kMax = std::numeric_limits<double>::max();
  const Polytope<2> p = Make<2>({{{kMax, kMax}, kMax}});
  const double h = std::numbers::sqrt2 / 2.0;
  EXPECT_NEAR(p.Facet(0)->normal[0], h, kTight);
  EXPECT_NEAR(p.Facet(0)->normal[1], h, kTight);
  EXPECT_NEAR(p.Facet(0)->offset, h, kTight);
  // Normal (m, m) and offset m with m the smallest subnormal: the plane
  // x + y = 1, offset 1 / sqrt 2, through (1, 0).
  constexpr double kM = std::numeric_limits<double>::denorm_min();
  const Polytope<2> tiny = Make<2>({{{kM, kM}, kM}});
  EXPECT_NEAR(tiny.Facet(0)->offset, h, kTight);
  EXPECT_NEAR(tiny.Level({1.0, 0.0}), 0.0, kTight);
  // x <= m: the offset is m exactly, the origin strictly inside at zero
  // tolerance; the normal (1, m) keeps its component m.
  const Polytope<2> sub = Make<2>({{{1.0, 0.0}, kM}, {{1.0, kM}, 0.0}});
  EXPECT_EQ(sub.Facet(0)->offset, kM);
  EXPECT_EQ(*sub.Classify({0.0, -1.0}, 0.0), PointLocation::kInside);
  EXPECT_EQ(sub.Facet(1)->normal[1], kM);
  // A tiny normal with a large offset: the normalised offset overflows.
  const std::vector<Halfspace<2>> bad{{{1e-300, 0.0}, 1e300}};
  EXPECT_EQ(MakePolytope<2>(std::span<const Halfspace<2>>(bad)).status().code(),
            ErrorCode::kInvalidArgument);
  // Normal (0.75, 0.75), norm 0.75 sqrt 2: offset 0.75 sqrt 2 2^500 gives
  // 2^500, the limit, without overflow in between; the largest double as
  // offset gives a normalised offset beyond the limit, refused.
  const double norm = 0.75 * std::numbers::sqrt2;
  const Polytope<2> limit = Make<2>({{{0.75, 0.75}, norm * 0x1p500}});
  EXPECT_NEAR(limit.Facet(0)->offset / 0x1p500, 1.0, kTight);
  const std::vector<Halfspace<2>> beyond{{{0.75, 0.75}, kMax}};
  EXPECT_EQ(
      MakePolytope<2>(std::span<const Halfspace<2>>(beyond)).status().code(),
      ErrorCode::kInvalidArgument);
  const std::vector<Halfspace<2>> far{{{1.0, 0.0}, 0x1p501}};
  EXPECT_EQ(MakePolytope<2>(std::span<const Halfspace<2>>(far)).status().code(),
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
  EXPECT_NEAR(Measure(ToPolytope(*MakeSimplex<2>({{{0, 0}, {3, 0}, {0, 4}}}))),
              6.0, kVolume);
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

TEST(Polytope, TranslatedCellsKeepTheirMeasure) {
  // The right triangle x >= C, y >= C, 3x + 4y <= 7C + 12 with legs 4 and
  // 3 (area 6), C = 2^29: 7C + 12 is exact, its normalisation (/ 5) is
  // rounded by about 2^-53 * 7.5e8 = 1e-7, and the area moves by about the
  // perimeter (12) times that: 1e-5 absolute is a safe bound.
  constexpr double kC = 0x1p29;
  constexpr double kTranslatedTriangle = 1e-5;
  const Polytope<2> t =
      Make<2>({{{-1, 0}, -kC}, {{0, -1}, -kC}, {{3, 4}, (7.0 * kC) + 12.0}});
  EXPECT_NEAR(Measure(t), 6.0, kTranslatedTriangle);
  // The unit cube at 2^40 (offsets exact): volume 1.
  EXPECT_NEAR(Measure(Box<3>(0x1p40, 0x1p40 + 1.0)), 1.0, kVolume);
  // The cross-polytope moved by (1000, -2000, 3000): 8 / 6.
  std::vector<Halfspace<3>> moved;
  const GeometryPoint<3> shift{1000.0, -2000.0, 3000.0};
  for (int signs = 0; signs < 8; ++signs) {
    Halfspace<3> f;
    for (std::size_t k = 0; k < 3; ++k) {
      f.normal[k] = ((signs >> k) & 1) == 1 ? -1.0 : 1.0;
      f.offset += f.normal[k] * shift[k];
    }
    f.offset += 1.0;
    moved.push_back(f);
  }
  EXPECT_NEAR(Measure(Make<3>(moved)), 8.0 / 6.0, 1e-9);
}

// x >= 0, y >= 0 and the two lines x + y <= 1 and (1 + d) x + (1 - d) y <= 1,
// which cross at (1/2, 1/2): the quadrilateral (0, 0), (1 / (1 + d), 0),
// (1/2, 1/2), (0, 1) of area (1 / (1 + d) + 1) / 4 (shoelace). The crossing
// of two lines at an angle theta moves by about the rounding of the offsets
// (1e-16) over sin theta, about d: for d >= 2^-20 at most about 1e-10 in
// the area, so 1e-9 is the tolerance; for d <= 2^-40 the normals are
// parallel to the measure's tolerance and the lines count as one, which
// changes the area by about d / 4.
constexpr double kNearlyParallel = 1e-9;

void CheckNearCoincidentPair(double d) {
  const Halfspace<2> line{{1.0, 1.0}, 1.0};
  const Halfspace<2> tilted{{1.0 + d, 1.0 - d}, 1.0};
  const double expected = ((1.0 / (1.0 + d)) + 1.0) / 4.0;
  EXPECT_NEAR(Measure(Make<2>({{{-1, 0}, 0}, {{0, -1}, 0}, line, tilted})),
              expected, kNearlyParallel)
      << d;
  EXPECT_NEAR(Measure(Make<2>({{{-1, 0}, 0}, {{0, -1}, 0}, tilted, line})),
              expected, kNearlyParallel)
      << d;
}

TEST(Polytope, NearlyCoincidentFacetsInBothOrders) {
  CheckNearCoincidentPair(0x1p-10);
  CheckNearCoincidentPair(0x1p-20);
  CheckNearCoincidentPair(0x1p-40);  // parallel to the tolerance
  CheckNearCoincidentPair(0x1p-45);
}

TEST(Polytope, FarRedundantConstraintsChangeNothing) {
  const Polytope<2> far = Make<2>({{{1, 0}, 0x1p40}});
  EXPECT_NEAR(Measure(*IntersectPolytopes(Box<2>(0.0, 1.0), far)), 1.0,
              kVolume);
  const Polytope<2> strip =
      Make<2>({{{1, 0}, 1}, {{-1, 0}, 0}, {{1, 0}, 0x1p40}});
  EXPECT_EQ(PolytopeMeasure(strip).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakePolytopeMap<2>(strip, {0.5, 0.0}).status().code(),
            ErrorCode::kInvalidArgument);
}

TEST(Polytope, SimplexFarFromTheOriginConverts) {
  // The triangle (0.9 2^500, 0), (2^500, 0), (0.9 2^500, 1): its facet offsets
  // are near the limit. The conversion keeps its unit normals and offsets
  // as they are (no renormalisation).
  constexpr double kFar = 0x1p500;
  const Result<Simplex<2>> s =
      MakeSimplex<2>({{{0.9 * kFar, 0.0}, {kFar, 0.0}, {0.9 * kFar, 1.0}}});
  ASSERT_TRUE(s.ok()) << s.status().message();
  const Polytope<2> p = ToPolytope(*s);
  ASSERT_EQ(p.facet_count(), 3U);
  for (std::size_t i = 0; i < 3; ++i) {
    EXPECT_EQ(p.Facet(i)->normal, *s->FacetNormal(i)) << i;
    EXPECT_EQ(p.Facet(i)->offset, *s->FacetOffset(i)) << i;
  }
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
  EXPECT_EQ(
      Measure(Make<3>({{{-1, 0, 0}, 0}, {{0, -1, 0}, 0}, {{1, 1, 0}, 0}})),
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
      Make<2>({}),                                         // the plane
      Make<2>({{{1, 0}, 1}}),                              // a half-plane
      Make<2>({{{0, 1}, 1}, {{0, -1}, 0}}),                // a strip
      Make<2>({{{1, -1}, 0}, {{-1, -1}, 0}}),              // a cone at 0
      Make<2>({{{0, 1}, 1}, {{0, -1}, 0}, {{-1, 0}, 0}}),  // a half-strip
      HalfStripOfRepeatedBounds(),
  };
  for (const Polytope<2>& p : unbounded) {
    EXPECT_EQ(PolytopeMeasure(p).status().code(), ErrorCode::kInvalidArgument);
  }
  EXPECT_EQ(PolytopeMeasure(Make<1>({{{1.0}, 0.0}})).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(PolytopeMeasure(Make<3>({{{0, 0, 1}, 1}, {{0, 0, -1}, 0}}))
                .status()
                .code(),
            ErrorCode::kInvalidArgument);  // a slab 0 <= z <= 1
  EXPECT_EQ(PolytopeMeasure(Make<3>({{{0, 0, 1}, 1},
                                     {{0, 0, -1}, 0},
                                     {{1, 0, 0}, 1},
                                     {{-1, 0, 0}, 0}}))
                .status()
                .code(),
            ErrorCode::kInvalidArgument);  // an infinite prism along y
}

TEST(Polytope, ThreeNearlyCoincidentBoundsKeepTheTightest) {
  // x <= 1 + 2d, 1 + d, 1 with d = 3 2^-49 (within the offset uncertainty
  // of one another) and the other sides of the unit square: area 1, in
  // every order of the three bounds.
  constexpr double kD = 3.0 * 0x1p-49;
  const std::vector<double> offsets{1.0 + (2.0 * kD), 1.0 + kD, 1.0};
  const std::vector<std::vector<std::size_t>> orders{
      {0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
  for (const auto& order : orders) {
    std::vector<Halfspace<2>> h{{{-1, 0}, 0}, {{0, -1}, 0}, {{0, 1}, 1}};
    for (const std::size_t i : order) {
      h.push_back({{1, 0}, offsets[i]});
    }
    EXPECT_NEAR(Measure(Make<2>(h)), 1.0, kVolume) << order[0] << order[1];
  }
}

TEST(Polytope, ThinTriangleFarFromTheOrigin) {
  // y >= 0, y <= 0.01 (x - C), x <= C + 1 with C = 2^29: the triangle
  // (C, 0), (C + 1, 0), (C + 1, 0.01), area 0.005. The normalised offset
  // of the slanted side is about 2^22.4, whose rounding (about 2^-30) is
  // the expected error of a facet of length about 1.
  constexpr double kC = 0x1p29;
  const Polytope<2> p =
      Make<2>({{{0, -1}, 0}, {{-0.01, 1}, -0.01 * kC}, {{1, 0}, kC + 1.0}});
  EXPECT_NEAR(Measure(p), 0.005, 1e-8);
}

TEST(Polytope, BoundednessOfTheNormalsIsIndependentOfTheVolume) {
  // The polar test alone, without the recursion: bounded for a box, a
  // triangle and a cross-polytope; unbounded for a half-strip (also with
  // repeated bounds), a cone and a slab.
  namespace in = internal_kernels_polytope;
  EXPECT_TRUE(in::NormalsBound(Box<2>(0.0, 1.0)));
  EXPECT_TRUE(
      in::NormalsBound(Make<2>({{{-1, 0}, 0}, {{0, -1}, 0}, {{1, 1}, 1}})));
  EXPECT_TRUE(in::NormalsBound(CrossPolytope<3>()));
  EXPECT_FALSE(in::NormalsBound(HalfStripOfRepeatedBounds()));
  EXPECT_FALSE(in::NormalsBound(Make<2>({{{1, -1}, 0}, {{-1, -1}, 0}})));
  EXPECT_FALSE(in::NormalsBound(Make<3>({{{0, 0, 1}, 1}, {{0, 0, -1}, 0}})));
}

TEST(Polytope, MergeKeepsTheTightestOfEachGroup) {
  // The three bounds of ThreeNearlyCoincidentBoundsKeepTheTightest, as
  // constraints: one is kept, with offset exactly 1, in every order.
  namespace in = internal_kernels_polytope;
  constexpr double kD = 3.0 * 0x1p-49;
  const std::array<double, 3> offsets{1.0 + (2.0 * kD), 1.0 + kD, 1.0};
  std::array<std::size_t, 3> order{0, 1, 2};
  do {
    in::ConstraintList<2> list;
    for (const std::size_t i : order) {
      list.items[list.count++] = {{1.0, 0.0}, offsets[i], 0.0};
    }
    const in::ConstraintList<2> kept = in::Merge(list);
    ASSERT_EQ(kept.count, 1U);
    EXPECT_EQ(kept.items[0].offset, 1.0);
  } while (std::ranges::next_permutation(order).found);
}

TEST(Polytope, MergeGroupsChainsOfAlignedNormals) {
  // x >= 0, -1/2 <= y <= 1/2 and x + a y <= 1 + 2^-38, x - a y <= 1,
  // x <= 1 with a = 3 2^-42: the first two normals are not aligned, the
  // third is aligned with both, so the three are one group, in every
  // order. The area is 1 - a/8; keeping any one of the three bounds
  // changes it by at most 2^-38 (about 3.6e-12), keeping two would add
  // about 1/6.
  namespace in = internal_kernels_polytope;
  constexpr double kA = 3.0 * 0x1p-42;
  const std::array<Halfspace<2>, 3> bounds{
      {{{1.0, kA}, 1.0 + 0x1p-38}, {{1.0, -kA}, 1.0}, {{1.0, 0.0}, 1.0}}};
  std::array<std::size_t, 3> order{0, 1, 2};
  do {
    std::vector<Halfspace<2>> h{{{-1, 0}, 0}, {{0, -1}, 0.5}, {{0, 1}, 0.5}};
    for (const std::size_t i : order) {
      h.push_back(bounds[i]);
    }
    const Polytope<2> p = Make<2>(h);
    EXPECT_NEAR(Measure(p), 1.0 - (kA / 8.0), 1e-11);
    in::ConstraintList<2> list;
    for (std::size_t i = 0; i < p.facet_count(); ++i) {
      list.items[list.count++] = {p.Facet(i)->normal, p.Facet(i)->offset, 0.0};
    }
    EXPECT_EQ(in::Merge(list).count, 4U);
  } while (std::ranges::next_permutation(order).found);
}

TEST(Polytope, FarRectangleWithARedundantBound) {
  // 0 <= x <= 1, 2^100 <= y <= 2^101: area 2^100, also with the redundant
  // bound x <= 2^60.
  const std::vector<Halfspace<2>> rectangle{
      {{-1, 0}, 0}, {{1, 0}, 1}, {{0, -1}, -0x1p100}, {{0, 1}, 0x1p101}};
  EXPECT_NEAR(Measure(Make<2>(rectangle)) / 0x1p100, 1.0, kVolume);
  std::vector<Halfspace<2>> redundant = rectangle;
  redundant.push_back({{1, 0}, 0x1p60});
  EXPECT_NEAR(Measure(Make<2>(redundant)) / 0x1p100, 1.0, kVolume);
  // A redundant bound x + 2^-30 y <= 2^71 + 2^60 that is not parallel to
  // x <= 1: it meets y = 2^101 at x = 2^60, which violates x <= 1 by 2^60,
  // far beyond the rounding of that evaluation (about 2^-40 2^60), so it
  // is not a vertex.
  std::vector<Halfspace<2>> slanted = rectangle;
  slanted.push_back({{1, 0x1p-30}, 0x1p71 + 0x1p60});
  EXPECT_NEAR(Measure(Make<2>(slanted)) / 0x1p100, 1.0, kVolume);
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
  EXPECT_EQ(MakePolytopeMap<2>(Make<2>({{{0, 1}, 1}, {{0, -1}, 1}}), {0.0, 0.0})
                .status()
                .code(),
            ErrorCode::kInvalidArgument);  // a strip
  EXPECT_EQ(MakePolytopeMap<2>(HalfStripOfRepeatedBounds(), {0.0, 0.0})
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

TEST(PolytopeMap, RefusesCentresBeyondTheRange) {
  // The diamond |x| + |y| <= 1.25 2^500 (normalised offsets about
  // 0.884 2^500) contains (1.125 2^500, 0), which is beyond the limit.
  constexpr double kM = 0x1p500;
  std::vector<Halfspace<2>> h;
  for (const double a : {1.0, -1.0}) {
    for (const double b : {1.0, -1.0}) {
      h.push_back({{a, b}, 1.25 * kM});
    }
  }
  const Polytope<2> diamond = Make<2>(h);
  EXPECT_EQ(MakePolytopeMap<2>(diamond, {1.125 * kM, 0.0}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_TRUE(MakePolytopeMap<2>(diamond, {0.5 * kM, 0.0}).ok());
}

TEST(PolytopeMap, CentresNearAFacetAndSmallDirectionComponents) {
  // [-1, 2^-1050] about 0 (distance 2^-1050 < 2^-500): refused.
  EXPECT_EQ(
      MakePolytopeMap<1>(Make<1>({{{1.0}, 0x1p-1050}, {{-1.0}, 1.0}}), {0.0})
          .status()
          .code(),
      ErrorCode::kInvalidArgument);
  // [-1, 2^-500] about 0, at the least distance: 1 maps to 2^-500 and back.
  const PolytopeMap<1> near =
      *MakePolytopeMap<1>(Make<1>({{{1.0}, 0x1p-500}, {{-1.0}, 1.0}}), {0.0});
  EXPECT_EQ(near.Map({1.0})[0], 0x1p-500);
  EXPECT_EQ(near.Inverse({0x1p-500})[0], 1.0);
  // -4 <= x <= 4, -1 <= y <= 2^-499 about 0: the ray along (1, 2^-500)
  // leaves through the top y = 2^-499 at (2, 2^-499), before the side
  // x = 4.
  const PolytopeMap<2> flat = *MakePolytopeMap<2>(
      Make<2>({{{1, 0}, 4}, {{-1, 0}, 4}, {{0, 1}, 0x1p-499}, {{0, -1}, 1}}),
      {0.0, 0.0});
  const GeometryPoint<2> exit = flat.Map({1.0, 0x1p-500});
  EXPECT_EQ(exit, (GeometryPoint<2>{2.0, 0x1p-499}));
  EXPECT_EQ(flat.Inverse({2.0, 0x1p-499}), (GeometryPoint<2>{1.0, 0x1p-500}));
  // The same with the subnormal top 2m: refused.
  constexpr double kM = std::numeric_limits<double>::denorm_min();
  EXPECT_EQ(
      MakePolytopeMap<2>(
          Make<2>({{{1, 0}, 4}, {{-1, 0}, 4}, {{0, 1}, 2 * kM}, {{0, -1}, 1}}),
          {0.0, 0.0})
          .status()
          .code(),
      ErrorCode::kInvalidArgument);
}

TEST(PolytopeMap, SmallReferenceCoordinatesOfALargeCell) {
  // [-2^500, 2^500] about 0: y = 2^-600 maps to 2^-100 and back (the gauge
  // 2^-1100 of y itself is below every double).
  const PolytopeMap<1> map = *MakePolytopeMap<1>(
      Make<1>({{{1.0}, 0x1p500}, {{-1.0}, 0x1p500}}), {0.0});
  EXPECT_EQ(map.Map({0x1p-600})[0], 0x1p-100);
  EXPECT_EQ(map.Inverse({0x1p-100})[0], 0x1p-600);
  EXPECT_EQ(map.Map({-0x1p-600})[0], -0x1p-100);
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

// The boundary point on the ray p + t u (u a unit vector) of a polytope
// written out in the test as half-spaces a . x <= b (not normalised): the
// smallest t = (b - a . p) / (a . u) over a . u > 0.
template <std::size_t Dim>
GeometryPoint<Dim> RayExit(const std::vector<Halfspace<Dim>>& raw,
                           const GeometryPoint<Dim>& p,
                           const GeometryPoint<Dim>& u) {
  double t = std::numeric_limits<double>::infinity();
  for (const Halfspace<Dim>& h : raw) {
    double au = 0.0;
    double ap = 0.0;
    for (std::size_t k = 0; k < Dim; ++k) {
      au += h.normal[k] * u[k];
      ap += h.normal[k] * p[k];
    }
    if (au > 0.0) {
      t = std::fmin(t, (h.offset - ap) / au);
    }
  }
  GeometryPoint<Dim> x{};
  for (std::size_t k = 0; k < Dim; ++k) {
    x[k] = p[k] + (t * u[k]);
  }
  return x;
}

// The same for the cross-polytope |x|_1 <= 1, by bisection on the convex
// function t -> |p + t u|_1, which is below 1 at 0 and above at 2.
template <std::size_t Dim>
GeometryPoint<Dim> CrossExit(const GeometryPoint<Dim>& p,
                             const GeometryPoint<Dim>& u) {
  double low = 0.0;
  double high = 2.0;
  for (int i = 0; i < 200; ++i) {
    const double mid = 0.5 * (low + high);
    double l1 = 0.0;
    for (std::size_t k = 0; k < Dim; ++k) {
      l1 += std::fabs(p[k] + (mid * u[k]));
    }
    (l1 <= 1.0 ? low : high) = mid;
  }
  GeometryPoint<Dim> x{};
  for (std::size_t k = 0; k < Dim; ++k) {
    x[k] = p[k] + (low * u[k]);
  }
  return x;
}

// Checks the radial map against independently computed boundary points: a
// unit y maps to the exit point of the ray from the centre in direction y,
// 0.5 y to the midpoint of the centre and that point, and the inverse
// returns 0.5 y.
template <std::size_t Dim, typename Exit>
void CheckRadialMap(const Polytope<Dim>& polytope,
                    const GeometryPoint<Dim>& centre, Exit exit) {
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
    const GeometryPoint<Dim> expected = exit(centre, y);
    const GeometryPoint<Dim> boundary = map.Map(y);
    GeometryPoint<Dim> inner = y;
    for (double& c : inner) {
      c *= 0.5;
    }
    const GeometryPoint<Dim> x = map.Map(inner);
    const GeometryPoint<Dim> back = map.Inverse(x);
    for (std::size_t k = 0; k < Dim; ++k) {
      EXPECT_NEAR(boundary[k], expected[k], kTight);
      EXPECT_NEAR(x[k], 0.5 * (centre[k] + expected[k]), kTight);
      EXPECT_NEAR(back[k], inner[k], kTight);
    }
  }
}

TEST(PolytopeMap, TakesTheUnitSphereOntoTheBoundary) {
  const std::vector<Halfspace<2>> box{
      {{-1, 0}, 1}, {{1, 0}, 2}, {{0, -1}, 1}, {{0, 1}, 2}};  // [-1, 2]^2
  CheckRadialMap<2>(
      Box<2>(-1.0, 2.0), {0.25, 0.5},
      [&box](const GeometryPoint<2>& p, const GeometryPoint<2>& u) {
        return RayExit<2>(box, p, u);
      });
  CheckRadialMap<3>(CrossPolytope<3>(), {0.1, -0.2, 0.3},
                    [](const GeometryPoint<3>& p, const GeometryPoint<3>& u) {
                      return CrossExit<3>(p, u);
                    });
  // x_k >= 0 and x / 2 + y + z / 3 + 2 w <= 1.
  const std::vector<Halfspace<4>> simplex{{{-1, 0, 0, 0}, 0},
                                          {{0, -1, 0, 0}, 0},
                                          {{0, 0, -1, 0}, 0},
                                          {{0, 0, 0, -1}, 0},
                                          {{0.5, 1, 1.0 / 3.0, 2}, 1}};
  CheckRadialMap<4>(
      ToPolytope(*MakeSimplex<4>({{{0, 0, 0, 0},
                                   {2, 0, 0, 0},
                                   {0, 1, 0, 0},
                                   {0, 0, 3, 0},
                                   {0, 0, 0, 0.5}}})),
      {0.2, 0.1, 0.3, 0.05},
      [&simplex](const GeometryPoint<4>& p, const GeometryPoint<4>& u) {
        return RayExit<4>(simplex, p, u);
      });
}

}  // namespace
}  // namespace imce
