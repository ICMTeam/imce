// SPDX-License-Identifier: Apache-2.0
// Tests of the convex polytopes of kernels.mesh.geometry (polytope.h):
// measures and radial maps against the fixed reference cases (measures from
// exact vertex enumeration and convex hulls, not Lasserre's recursion; maps
// from 60-digit decimals), within the documented tolerance of the documented
// scale; and hand-derived cases for classification, the convex-cell
// intersection, empty, flat, unbounded and duplicated cases, and refusals.
#include "imce/kernels/mesh/polytope.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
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
using geometry_test::kTau;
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
  const double s = std::max({MaxAbs(P<D>(m.centre)), p.scale(), c.diameter});
  ExpectNear(Get(map.Map(P<D>(m.u))), m.map, kTau * s, "polytope map", i);
  ExpectNear(Get(map.Inverse(P<D>(m.x))), m.inverse,
             kTau * std::max(1.0, MaxAbs(P<D>(m.inverse))), "polytope inverse",
             i);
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
  EXPECT_GE(i, 40U);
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

// A half-plane, a strip, a wedge and a 3D slab are unbounded: kNumerical.
TEST(Polytope, UnboundedIsRefused) {
  const std::array<Halfspace<2>, 1> half = {{{{1.0, 0.0}, 1.0}}};
  const std::array<Halfspace<2>, 2> strip = {
      {{{1.0, 0.0}, 1.0}, {{-1.0, 0.0}, 1.0}}};
  const std::array<Halfspace<2>, 2> wedge = {
      {{{1.0, 1.0}, 0.0}, {{1.0, -1.0}, 0.0}}};
  const std::array<Halfspace<3>, 4> slab = {{{{1.0, 0.0, 0.0}, 1.0},
                                             {{-1.0, 0.0, 0.0}, 1.0},
                                             {{0.0, 1.0, 0.0}, 1.0},
                                             {{0.0, -1.0, 0.0}, 1.0}}};
  EXPECT_EQ(Code(PolytopeMeasure(Get(MakePolytope<2>(half)))),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(PolytopeMeasure(Get(MakePolytope<2>(strip)))),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(PolytopeMeasure(Get(MakePolytope<2>(wedge)))),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(PolytopeMeasure(Get(MakePolytope<3>(slab)))),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(MakePolytopeMap(Get(MakePolytope<2>(wedge)), {-1.0, 0.0})),
            ErrorCode::kNumerical);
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
