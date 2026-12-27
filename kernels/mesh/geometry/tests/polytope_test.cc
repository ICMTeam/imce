// SPDX-License-Identifier: Apache-2.0
// Tests of the convex polytopes of kernels.mesh.geometry (polytope.h):
// measures and radial maps against the fixed reference cases (measures from
// exact vertex enumeration and convex hulls, not Lasserre's recursion; maps
// from 60-digit decimals), within the documented tolerance of the documented
// scale; and hand-derived cases for classification, the convex-cell
// intersection, empty, flat, unbounded and duplicated cases, and refusals.
#include "imce/kernels/mesh/polytope.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <numbers>
#include <span>

#include "geometry_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/mesh/shapes.h"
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
namespace ref = geometry_reference;

template <std::size_t D>
Polytope<D> FromCase(const ref::PolytopeCase& c) {
  std::array<Halfspace<D>, kPolytopeMaxFacets> f{};
  for (int i = 0; i < c.count; ++i) {
    f[i].normal = P<D>(c.facets[i].normal);
    f[i].offset = c.facets[i].offset;
  }
  return Get(MakePolytope<D>(std::span<const Halfspace<D>>(
      f.data(), static_cast<std::size_t>(c.count))));
}

template <std::size_t D>
void CheckMeasure(const ref::PolytopeCase& c, std::size_t i) {
  const Polytope<D> p = FromCase<D>(c);
  // The stored half-spaces against n / |n| and b / |n| from the generator.
  EXPECT_LE(std::fabs(p.scale() - c.scale), kTau * c.scale) << i;
  for (int f = 0; f < c.count; ++f) {
    const Halfspace<D> h = Get(p.Facet(static_cast<std::size_t>(f)));
    ExpectNear(h.normal, c.unit[f].normal, kTau, "unit normal", i);
    EXPECT_LE(std::fabs(h.offset - c.unit[f].offset),
              kTau * std::fabs(c.unit[f].offset))
        << i << " facet " << f;
  }
  const double scale = std::pow(c.diameter, static_cast<double>(D));
  EXPECT_LE(std::fabs(Get(PolytopeMeasure(p)) - c.measure), kTau * scale)
      << i << " dim " << D << " count " << c.count << " ref " << c.measure;
}

TEST(Reference, PolytopeMeasure) {
  std::size_t i = 0;
  for (const auto& c : ref::kPolytopeCases) {
    if (c.dim == 1) {
      CheckMeasure<1>(c, i);
    }
    if (c.dim == 2) {
      CheckMeasure<2>(c, i);
    }
    if (c.dim == 3) {
      CheckMeasure<3>(c, i);
    }
    ++i;
  }
  EXPECT_EQ(i, 57U);
}

template <std::size_t D>
void CheckMap(const ref::PolytopeMapCase& m, std::size_t i) {
  const ref::PolytopeCase& c = ref::kPolytopeCases[m.polytope];
  const Polytope<D> p = FromCase<D>(c);
  const PolytopeMap<D> map = Get(MakePolytopeMap(p, P<D>(m.centre)));
  // S_m max(1, |u|) with S_m = max(|c|, d), both from the case data.
  const double s = std::max(MaxAbs(P<D>(m.centre)), c.diameter) *
                   std::max(1.0, MaxAbs(P<D>(m.u)));
  ExpectNear(Get(map.Map(P<D>(m.u))), m.map, kTau * s, "polytope map", i);
  ExpectNear(Get(map.Inverse(P<D>(m.x))), m.inverse,
             kTau * std::max(1.0, MaxAbs(P<D>(m.inverse))), "polytope inverse",
             i);
  // The level of the query, an oblique polytope's largest signed facet
  // distance (from the generator), within rho S, S = max(S_P, |x|).
  EXPECT_LE(std::fabs(Get(p.Level(P<D>(m.x))) - m.level),
            kRho * std::max(c.scale, MaxAbs(P<D>(m.x))))
      << i;
}

TEST(Reference, PolytopeMap) {
  std::size_t i = 0;
  for (const auto& m : ref::kPolytopeMapCases) {
    const int dim = ref::kPolytopeCases[m.polytope].dim;
    if (dim == 1) {
      CheckMap<1>(m, i);
    }
    if (dim == 2) {
      CheckMap<2>(m, i);
    }
    if (dim == 3) {
      CheckMap<3>(m, i);
    }
    ++i;
  }
  EXPECT_EQ(i, 57U);
}

// Each radial-map case comes unscaled and scaled by 2^-136 and 2^136: the
// reference point u and the inverse (dimensionless) are the same, the
// centre, the image and the query are scaled exactly.
TEST(Reference, PolytopeMapCasesAreScaledCopies) {
  const auto& m = ref::kPolytopeMapCases;
  ASSERT_EQ(std::size(m) % 3, 0U);
  for (std::size_t j = 0; j < std::size(m); j += 3) {
    EXPECT_EQ(m[j].polytope + 1, m[j + 1].polytope) << j;
    EXPECT_EQ(m[j].polytope + 2, m[j + 2].polytope) << j;
    for (std::size_t k = 0; k < 3; ++k) {
      for (std::size_t l = 0; l < 3; l += 2) {
        const int e = l == 0 ? -136 : 136;
        const auto& a = m[j + l];
        const auto& b = m[j + 1];
        EXPECT_EQ(a.u[k], b.u[k]) << j;
        EXPECT_EQ(a.inverse[k], b.inverse[k]) << j;
        EXPECT_EQ(a.centre[k], std::ldexp(b.centre[k], e)) << j;
        EXPECT_EQ(a.map[k], std::ldexp(b.map[k], e)) << j;
        EXPECT_EQ(a.x[k], std::ldexp(b.x[k], e)) << j;
      }
    }
  }
}

// ToPolytope of every reference simplex: the simplex's own unit normals,
// exactly, and offsets within tau max_j |v_j|_inf of the exact n_i . v
// (from the generator): the offset's accuracy scale is the vertex
// magnitude (shape margin L / max |v|; polytope.h).
template <std::size_t D>
void CheckSimplexAsPolytope(const ref::SimplexCase& c, std::size_t i) {
  std::array<GeometryPoint<D>, D + 1> v{};
  double s = 0.0;
  for (std::size_t j = 0; j <= D; ++j) {
    v[j] = P<D>(c.vertices[j]);
    s = std::max(s, MaxAbs(v[j]));
  }
  const Simplex<D> simplex = Get(MakeSimplex<D>(v));
  const Polytope<D> p = ToPolytope(simplex);
  ASSERT_EQ(p.facet_count(), D + 1) << i;
  for (std::size_t f = 0; f <= D; ++f) {
    const Halfspace<D> h = Get(p.Facet(f));
    EXPECT_EQ(h.normal, Get(simplex.Normal(f))) << i << " facet " << f;
    EXPECT_LE(std::fabs(h.offset - c.offsets[f]), kTau * s)
        << i << " facet " << f;
  }
}

TEST(Reference, SimplexAsPolytope) {
  std::size_t i = 0;
  for (const auto& c : ref::kSimplexCases) {
    if (c.dim == 1) {
      CheckSimplexAsPolytope<1>(c, i);
    }
    if (c.dim == 2) {
      CheckSimplexAsPolytope<2>(c, i);
    }
    if (c.dim == 3) {
      CheckSimplexAsPolytope<3>(c, i);
    }
    ++i;
  }
  EXPECT_EQ(i, 63U);
}

// ------------------------------------------------------------- hand cases

Polytope<2> Square(double lo, double hi) {
  return ToPolytope(Get(MakeOrthotope<2>({lo, lo}, {hi, hi})));
}

TEST(Polytope, BoxAndSimplexAsHalfspaces) {
  const Polytope<3> box =
      ToPolytope(Get(MakeOrthotope<3>({0.0, 0.0, 0.0}, {1.0, 2.0, 4.0})));
  EXPECT_EQ(box.facet_count(), 6U);
  EXPECT_EQ(Get(PolytopeMeasure(box)), 8.0);
  EXPECT_EQ(Get(box.Classify({0.5, 1.0, 2.0})), PointLocation::kInside);
  EXPECT_EQ(Get(box.Classify({1.0, 1.0, 2.0})), PointLocation::kBoundary);
  EXPECT_EQ(Get(box.Classify({1.5, 1.0, 2.0})), PointLocation::kOutside);
  EXPECT_EQ(Get(box.Level({0.5, 1.0, 2.0})), -0.5);
  EXPECT_EQ(Code(box.Facet(6)), ErrorCode::kIndex);
  const Simplex<3> tet = Get(MakeSimplex<3>(
      {{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}}}));
  EXPECT_NEAR(Get(PolytopeMeasure(ToPolytope(tet))), 1.0 / 6.0, 1e-15);
}

// Review 9, finding 43: the triangle (1, 1), (-e, 0), (0, 1), e = 2^-80,
// has facet 2 on x - (1 + e) y = -e, exact normalised offset
// -e / sqrt(1 + (1 + e)^2) (outward normal (1, -(1 + e)) / norm, since
// (0, 1) gives -(1 + e) < -e). Its magnitude is far below tau max |v|, so
// the offset (which may round to 0) is within tau max |v| = tau of it, the
// documented scale, not relative to its own magnitude. Control: with
// (0, 0) for (-e, 0) the facet passes through the origin, offset 0.
TEST(Polytope, SimplexOffsetsOnTheVertexScale) {
  const double e = 0x1p-80;
  const Simplex<2> t =
      Get(MakeSimplex<2>({{{1.0, 1.0}, {-e, 0.0}, {0.0, 1.0}}}));
  const double exact = -e / std::sqrt(1.0 + ((1.0 + e) * (1.0 + e)));
  EXPECT_LE(std::fabs(Get(ToPolytope(t).Facet(2)).offset - exact), kTau);
  const Simplex<2> z =
      Get(MakeSimplex<2>({{{1.0, 1.0}, {0.0, 0.0}, {0.0, 1.0}}}));
  EXPECT_LE(std::fabs(Get(ToPolytope(z).Facet(2)).offset), kTau);
}

// The convex-cell intersection: [0, 2]^2 and [1, 3]^2 meet in [1, 2]^2;
// a unit square and its copy rotated by 45 degrees about the centre meet
// in the regular octagon of area 2 (sqrt 2 - 1) (circumscribed by the
// rotated square's incircle of radius 1/2: area 8 r^2 tan(pi/8)).
TEST(Polytope, IntersectionOfConvexCells) {
  EXPECT_EQ(
      Get(PolytopeMeasure(Get(IntersectPolytopes(Square(0, 2), Square(1, 3))))),
      1.0);
  const double h = 0.5;
  const double r = std::numbers::sqrt2 / 2;
  const std::array<Halfspace<2>, 4> rotated = {
      {{{r, r}, h}, {{-r, r}, h}, {{-r, -r}, h}, {{r, -r}, h}}};
  const Polytope<2> diamond = Get(MakePolytope<2>(rotated));
  const Polytope<2> square = Square(-0.5, 0.5);
  const double octagon = 8 * h * h * std::tan(std::acos(-1.0) / 8);
  EXPECT_NEAR(Get(PolytopeMeasure(Get(IntersectPolytopes(square, diamond)))),
              octagon, 1e-14);
  EXPECT_NEAR(octagon, 2 * (std::numbers::sqrt2 - 1), 1e-15);
}

// Separated cells: empty, measure 0. Touching cells: flat, measure 0.
// Repeated and rescaled facets are counted once.
TEST(Polytope, EmptyFlatAndRepeated) {
  EXPECT_EQ(
      Get(PolytopeMeasure(Get(IntersectPolytopes(Square(0, 1), Square(2, 3))))),
      0.0);
  EXPECT_LE(
      Get(PolytopeMeasure(Get(IntersectPolytopes(Square(0, 1), Square(1, 2))))),
      1e-15);
  const std::array<Halfspace<2>, 6> repeated = {{{{1.0, 0.0}, 1.0},
                                                 {{2.0, 0.0}, 2.0},
                                                 {{-1.0, 0.0}, 0.0},
                                                 {{0.0, 1.0}, 1.0},
                                                 {{0.0, -4.0}, 0.0},
                                                 {{0.0, 0.5}, 0.5}}};
  EXPECT_EQ(Get(PolytopeMeasure(Get(MakePolytope<2>(repeated)))), 1.0);
  EXPECT_EQ(
      Get(PolytopeMeasure(Get(IntersectPolytopes(Square(0, 1), Square(0, 1))))),
      1.0);
}

// A chain of coincident bounds x <= 1 + 2h, 1 + h, 1 with h = 3 * 2^-42:
// neighbours are within the coincidence band 2^-40 S_P of each other, the
// outer two are not. The polytope is the unit square, area 1 (budget
// tau d^2 = 2 tau), in each of the six orders of the three bounds.
TEST(Polytope, ChainOfCoincidentBoundsInEveryOrder) {
  const double h = 3 * 0x1p-42;
  std::array<int, 3> order = {0, 1, 2};
  int orders = 0;
  do {
    std::array<Halfspace<2>, 6> f = {{{{-1.0, 0.0}, 0.0},
                                      {{0.0, -1.0}, 0.0},
                                      {{0.0, 1.0}, 1.0},
                                      {{1.0, 0.0}, 0.0},
                                      {{1.0, 0.0}, 0.0},
                                      {{1.0, 0.0}, 0.0}}};
    for (std::size_t k = 0; k < 3; ++k) {
      f[3 + k].offset = 1.0 + (order[k] * h);
    }
    EXPECT_LE(std::fabs(Get(PolytopeMeasure(Get(MakePolytope<2>(f)))) - 1.0),
              2 * kTau)
        << order[0] << order[1] << order[2];
    ++orders;
  } while (std::next_permutation(order.begin(), order.end()));
  EXPECT_EQ(orders, 6);
}

// Review 9, finding 8: the diamond |x| + |y| <= 1 (area 2, diameter 2)
// given by each normal (+-1, +-1) with offsets 1 and 1 + 2^-40 (gaps near
// the coincidence band). A looser parallel constraint never adds a face,
// whatever the order: area 2 within tau d^2 = 4 tau.
TEST(Polytope, LooserParallelCopiesAddNothing) {
  const std::array<GeometryPoint<2>, 4> n = {
      {{1.0, 1.0}, {1.0, -1.0}, {-1.0, 1.0}, {-1.0, -1.0}}};
  const double loose = 1.0 + 0x1p-40;
  std::array<Halfspace<2>, 8> tight_first{};
  std::array<Halfspace<2>, 8> loose_first{};
  std::array<Halfspace<2>, 8> interleaved{};
  std::array<Halfspace<2>, 8> interleaved_loose{};
  for (std::size_t k = 0; k < 4; ++k) {
    tight_first[k] = {n[k], 1.0};
    tight_first[4 + k] = {n[k], loose};
    loose_first[k] = {n[k], loose};
    loose_first[4 + k] = {n[k], 1.0};
    interleaved[2 * k] = {n[k], 1.0};
    interleaved[(2 * k) + 1] = {n[k], loose};
    interleaved_loose[2 * k] = {n[k], loose};
    interleaved_loose[(2 * k) + 1] = {n[k], 1.0};
  }
  int order = 0;
  for (auto f : {tight_first, loose_first, interleaved, interleaved_loose}) {
    for (const bool reverse : {false, true}) {
      if (reverse) {
        std::reverse(f.begin(), f.end());
      }
      EXPECT_LE(std::fabs(Get(PolytopeMeasure(Get(MakePolytope<2>(f)))) - 2.0),
                4 * kTau)
          << order << " " << reverse;
    }
    ++order;
  }
}

// A half-plane, a strip, a wedge, a prism and a 3D slab and half-space are
// unbounded: kNumerical for the measure and for the radial map.
TEST(Polytope, UnboundedIsRefused) {
  const std::array<Halfspace<2>, 1> half = {{{{1.0, 0.0}, 1.0}}};
  const std::array<Halfspace<2>, 2> strip = {
      {{{1.0, 0.0}, 1.0}, {{-1.0, 0.0}, 1.0}}};
  const std::array<Halfspace<2>, 2> wedge = {
      {{{1.0, 1.0}, 0.0}, {{1.0, -1.0}, 0.0}}};
  const std::array<Halfspace<3>, 4> prism = {{{{1.0, 0.0, 0.0}, 1.0},
                                              {{-1.0, 0.0, 0.0}, 1.0},
                                              {{0.0, 1.0, 0.0}, 1.0},
                                              {{0.0, -1.0, 0.0}, 1.0}}};
  const std::array<Halfspace<3>, 2> slab = {
      {{{0.0, 0.0, 1.0}, 1.0}, {{0.0, 0.0, -1.0}, 0.0}}};
  const std::array<Halfspace<3>, 1> half3 = {{{{0.0, 0.0, 1.0}, 1.0}}};
  EXPECT_EQ(Code(PolytopeMeasure(Get(MakePolytope<2>(half)))),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(PolytopeMeasure(Get(MakePolytope<2>(strip)))),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(PolytopeMeasure(Get(MakePolytope<2>(wedge)))),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(PolytopeMeasure(Get(MakePolytope<3>(prism)))),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(PolytopeMeasure(Get(MakePolytope<3>(slab)))),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(PolytopeMeasure(Get(MakePolytope<3>(half3)))),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(MakePolytopeMap(Get(MakePolytope<2>(wedge)), {-1.0, 0.0})),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(MakePolytopeMap(Get(MakePolytope<3>(slab)), {0.0, 0.0, 0.5})),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(MakePolytopeMap(Get(MakePolytope<3>(half3)), {0.0, 0.0, 0.0})),
            ErrorCode::kNumerical);
}

// The diamond |a x +- y| <= 1 with a = 0.625 * 2^-40 has smallest facet
// sine 2a / (1 + a^2), far below theta: it is ill-shaped by the documented
// measure sigma delta min(1, d / S_P), and the measure may take it as
// unbounded, which it does.
TEST(Polytope, IllShapedDiamondMayBeTakenAsUnbounded) {
  const double a = 0.625 * 0x1p-40;
  EXPECT_LT(2 * a, kTheta);
  const std::array<Halfspace<2>, 4> diamond = {
      {{{a, 1.0}, 1.0}, {{-a, -1.0}, 1.0}, {{a, -1.0}, 1.0}, {{-a, 1.0}, 1.0}}};
  EXPECT_EQ(Code(PolytopeMeasure(Get(MakePolytope<2>(diamond)))),
            ErrorCode::kNumerical);
}

// The band is the sum tau_c + tau S (here tau_c = tau, S = 1: 2 tau): 1.5
// tau from the side x = 0 is on the boundary, 2.5 tau is outside (inside).
TEST(Polytope, CallerToleranceIsAdded) {
  const Polytope<2> square = Square(0, 1);
  EXPECT_EQ(Get(square.Classify({-1.5 * kTau, 0.5}, kTau)),
            PointLocation::kBoundary);
  EXPECT_EQ(Get(square.Classify({-2.5 * kTau, 0.5}, kTau)),
            PointLocation::kOutside);
  EXPECT_EQ(Get(square.Classify({1.5 * kTau, 0.5}, kTau)),
            PointLocation::kBoundary);
  EXPECT_EQ(Get(square.Classify({2.5 * kTau, 0.5}, kTau)),
            PointLocation::kInside);
}

// Stored half-spaces are n / |n| and b / |n|: the oblique normal (3, 4)
// with offset 10, also at both ends of the domain.
TEST(Polytope, StoredHalfspacesAreNormalised) {
  for (const double e : {1.0, 0x1p-150, 0x1p146}) {
    const std::array<Halfspace<2>, 1> f = {{{{3 * e, 4 * e}, 10 * e}}};
    const Halfspace<2> h = Get(Get(MakePolytope<2>(f)).Facet(0));
    ExpectNear(h.normal, std::array<double, 2>{0.6, 0.8}.data(), kTau,
               "oblique normal", 0);
    EXPECT_LE(std::fabs(h.offset - 2.0), 2 * kTau) << e;
  }
}

// The radial map of the square [-1, 1]^2 about the origin: the unit circle
// goes onto the boundary, linearly on each ray.
TEST(PolytopeMap, SquareAboutTheOrigin) {
  const PolytopeMap<2> map = Get(MakePolytopeMap(Square(-1, 1), {0.0, 0.0}));
  const double r = std::numbers::sqrt2 / 2;
  ExpectNear(Get(map.Map({r, r})), std::array<double, 2>{1.0, 1.0}.data(),
             1e-15, "corner", 0);
  EXPECT_EQ(Get(map.Map({0.5, 0.0})), (GeometryPoint<2>{0.5, 0.0}));
  EXPECT_EQ(Get(map.Map({0.0, 0.0})), (GeometryPoint<2>{0.0, 0.0}));
  ExpectNear(Get(map.Inverse({0.5, 0.5})),
             std::array<double, 2>{r / 2, r / 2}.data(), 1e-15, "inverse", 0);
  EXPECT_EQ(Get(map.Inverse({0.0, 0.0})), (GeometryPoint<2>{0.0, 0.0}));
  // A centre on a facet, outside, or within the band of a facet is refused.
  EXPECT_EQ(Code(MakePolytopeMap(Square(-1, 1), {1.0, 0.0})),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(Code(MakePolytopeMap(Square(-1, 1), {2.0, 0.0})),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(Code(MakePolytopeMap(Square(-1, 1), {1.0 - 0x1p-26, 0.0})),
            ErrorCode::kInvalidArgument);
  EXPECT_TRUE(MakePolytopeMap(Square(-1, 1), {1.0 - 0x1p-22, 0.0}).ok());
}

// A centre coordinate beyond the domain is refused for that reason even
// when the centre is inside: the interval [-3M, 3M] (M = 2^150, given as
// +-x / 4 <= 3M / 4) refuses the interior centre 2M = 2^151 and accepts M
// (shape measure 1/3), mapping u = 1 to the end 3M.
TEST(PolytopeMap, CentreBeyondTheDomainThoughInside) {
  const double m = 0x1p150;
  const std::array<Halfspace<1>, 2> wide = {
      {{{0.25}, 0.75 * m}, {{-0.25}, 0.75 * m}}};
  const Polytope<1> p = Get(MakePolytope<1>(wide));
  EXPECT_EQ(Code(MakePolytopeMap(p, {2 * m})), ErrorCode::kInvalidArgument);
  const PolytopeMap<1> map = Get(MakePolytopeMap(p, {m}));
  EXPECT_EQ(Get(map.Map({1.0}))[0], 3 * m);
}

// Extrapolation of the radial map is covered by S_m max(1, |u|): [-A, A]
// with A = 2^40 + 2^13 about 0 takes u = A to A^2 (nearest double
// 2^80 + 2^54), budget tau max(|c|, d) |u| = 2 tau A^2.
TEST(PolytopeMap, ExtrapolationIsCoveredByTheScale) {
  const double a = 0x1p40 + 0x1p13;
  const std::array<Halfspace<1>, 2> f = {{{{1.0}, a}, {{-1.0}, a}}};
  const PolytopeMap<1> map =
      Get(MakePolytopeMap(Get(MakePolytope<1>(f)), {0.0}));
  EXPECT_LE(std::fabs(Get(map.Map({a}))[0] - (0x1p80 + 0x1p54)),
            2 * kTau * a * a);
}

// At the ends of the domain: a cube of side 2^150 measures 2^450, one of
// side 2^-150 measures 2^-450.
TEST(Polytope, MeasuresAtTheEnds) {
  for (const double l : {0x1p150, 0x1p-150}) {
    const Polytope<3> cube =
        ToPolytope(Get(MakeOrthotope<3>({0.0, 0.0, 0.0}, {l, l, l})));
    EXPECT_EQ(Get(PolytopeMeasure(cube)), l * l * l) << l;
  }
}

TEST(Refusal, PolytopeFunctionsRefuseBadInput) {
  constexpr ErrorCode kBad = ErrorCode::kInvalidArgument;
  const Polytope<2> square = Square(-1, 1);
  const PolytopeMap<2> map = Get(MakePolytopeMap(square, {0.0, 0.0}));
  for (const double z : kOutside) {
    const std::array<Halfspace<2>, 3> n = {
        {{{z, 0.0}, 1.0}, {{0.0, 1.0}, 1.0}, {{-1.0, -1.0}, 1.0}}};
    const std::array<Halfspace<2>, 3> b = {
        {{{1.0, 0.0}, z}, {{0.0, 1.0}, 1.0}, {{-1.0, -1.0}, 1.0}}};
    EXPECT_EQ(Code(MakePolytope<2>(n)), kBad) << z;
    EXPECT_EQ(Code(MakePolytope<2>(b)), kBad) << z;
    EXPECT_EQ(Code(square.Level({z, 0.0})), kBad);
    EXPECT_EQ(Code(square.Classify({0.0, z})), kBad);
    EXPECT_EQ(Code(square.Classify({0.0, 0.0}, z)), kBad);
    EXPECT_EQ(Code(MakePolytopeMap(square, {z, 0.0})), kBad);
    EXPECT_EQ(Code(map.Map({z, 0.0})), kBad);
    EXPECT_EQ(Code(map.Inverse({0.0, z})), kBad);
  }
  // A zero normal; a normalised offset beyond 2^152 (offset 2^150 over a
  // normal of length 2^-3); no half-space; more than 32.
  const std::array<Halfspace<2>, 1> zero = {{{{0.0, 0.0}, 1.0}}};
  EXPECT_EQ(Code(MakePolytope<2>(zero)), kBad);
  const std::array<Halfspace<2>, 1> far = {{{{0x1p-3, 0.0}, 0x1p150}}};
  EXPECT_EQ(Code(MakePolytope<2>(far)), kBad);
  const std::array<Halfspace<2>, 1> near = {{{{0x1p-2, 0.0}, 0x1p150}}};
  EXPECT_TRUE(MakePolytope<2>(near).ok());
  EXPECT_EQ(Code(MakePolytope<2>(std::span<const Halfspace<2>>())),
            ErrorCode::kShape);
  std::array<Halfspace<2>, 33> many{};
  for (auto& h : many) {
    h = {{1.0, 0.0}, 1.0};
  }
  EXPECT_EQ(Code(MakePolytope<2>(many)), ErrorCode::kShape);
  EXPECT_TRUE(
      MakePolytope<2>(std::span<const Halfspace<2>>(many.data(), 32)).ok());
  // Intersections with more than 32 half-spaces together.
  const Polytope<2> p32 =
      Get(MakePolytope<2>(std::span<const Halfspace<2>>(many.data(), 32)));
  EXPECT_EQ(Code(IntersectPolytopes(p32, square)), ErrorCode::kShape);
}

}  // namespace
}  // namespace imce
