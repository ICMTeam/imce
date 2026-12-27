// SPDX-License-Identifier: Apache-2.0
// Tests of segment-hyperplane and segment-segment intersection of
// kernels.mesh.geometry (segment_intersection.h): kinds and points against
// the fixed reference cases (exact rational intersections), within the
// documented tolerance 2^-24 S; and hand-derived cases for the band, exact
// shared ends and refusals.
#include "imce/kernels/mesh/segment_intersection.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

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
void CheckPlane(const ref::SegmentPlaneCase& c, std::size_t i) {
  const Hyperplane<D> plane = Get(MakeHyperplane<D>(P<D>(c.normal), c.offset));
  // The stored plane against n / |n| and b / |n| from the generator.
  ExpectNear(plane.normal(), c.unit_normal, kTau, "unit normal", i);
  EXPECT_LE(std::fabs(plane.offset() - c.unit_offset),
            kTau * std::fabs(c.unit_offset))
      << i;
  const auto r = Get(IntersectSegmentPlane<D>(P<D>(c.p), P<D>(c.q), plane));
  EXPECT_EQ(r.kind, c.kind) << i;
  const double s = std::max(
      {MaxAbs(P<D>(c.p)), MaxAbs(P<D>(c.q)), std::fabs(c.unit_offset)});
  if (r.kind == c.kind && c.kind != IntersectionKind::kNone) {
    ExpectNear(r.points[0], c.points[0], kTau * s, "plane point", i);
    ExpectNear(r.points[1], c.points[1], kTau * s, "plane point", i);
  }
}

TEST(Reference, SegmentPlane) {
  std::size_t i = 0;
  for (const auto& c : ref::kSegmentPlaneCases) {
    if (c.dim == 1) {
      CheckPlane<1>(c, i);
    }
    if (c.dim == 2) {
      CheckPlane<2>(c, i);
    }
    if (c.dim == 3) {
      CheckPlane<3>(c, i);
    }
    ++i;
  }
  EXPECT_EQ(i, 72U);
}

template <std::size_t D>
void CheckPair(const ref::SegmentPairCase& c, std::size_t i) {
  const auto r =
      Get(IntersectSegments<D>(P<D>(c.p1), P<D>(c.q1), P<D>(c.p2), P<D>(c.q2)));
  EXPECT_EQ(r.kind, c.kind) << i;
  const double s = std::max({MaxAbs(P<D>(c.p1)), MaxAbs(P<D>(c.q1)),
                             MaxAbs(P<D>(c.p2)), MaxAbs(P<D>(c.q2))});
  if (r.kind == c.kind && c.kind != IntersectionKind::kNone) {
    ExpectNear(r.points[0], c.points[0], kTau * s, "pair point", i);
    ExpectNear(r.points[1], c.points[1], kTau * s, "pair point", i);
  }
}

TEST(Reference, SegmentPairs) {
  std::size_t i = 0;
  for (const auto& c : ref::kSegmentPairCases) {
    if (c.dim == 1) {
      CheckPair<1>(c, i);
    }
    if (c.dim == 2) {
      CheckPair<2>(c, i);
    }
    if (c.dim == 3) {
      CheckPair<3>(c, i);
    }
    ++i;
  }
  EXPECT_EQ(i, 90U);
}

// ------------------------------------------------------------- hand cases

TEST(SegmentPlane, KindsAndExactEnds) {
  const Hyperplane<2> x1 = Get(MakeHyperplane<2>({2.0, 0.0}, 2.0));  // x = 1
  EXPECT_EQ(x1.offset(), 1.0);
  EXPECT_EQ(Get(x1.SignedDistance({3.0, 5.0})), 2.0);
  auto r = Get(IntersectSegmentPlane<2>({0.0, 0.0}, {4.0, 2.0}, x1));
  EXPECT_EQ(r.kind, IntersectionKind::kPoint);
  EXPECT_EQ(r.points[0], (GeometryPoint<2>{1.0, 0.5}));
  EXPECT_EQ(r.first[0], 0.25);
  r = Get(IntersectSegmentPlane<2>({1.0, 0.0}, {1.0, 3.0}, x1));
  EXPECT_EQ(r.kind, IntersectionKind::kSegment);
  r = Get(IntersectSegmentPlane<2>({1.0, 7.0}, {3.0, 3.0}, x1));
  EXPECT_EQ(r.kind, IntersectionKind::kPoint);
  EXPECT_EQ(r.points[0], (GeometryPoint<2>{1.0, 7.0}));  // the end, exactly
  r = Get(IntersectSegmentPlane<2>({2.0, 0.0}, {3.0, 3.0}, x1));
  EXPECT_EQ(r.kind, IntersectionKind::kNone);
}

// The band tau S: S = 2^20 here, so 2^-4. On a steep segment (sine near
// 1) an end 2^-5 from the plane, the other on the same side, is on it; 2^-3
// away is not.
TEST(SegmentPlane, Band) {
  const Hyperplane<2> y0 = Get(MakeHyperplane<2>({0.0, 1.0}, 0.0));
  auto r = Get(IntersectSegmentPlane<2>({0.0, 0x1p-5}, {16.0, 0x1p20}, y0));
  EXPECT_EQ(r.kind, IntersectionKind::kPoint);
  EXPECT_EQ(r.points[0], (GeometryPoint<2>{0.0, 0x1p-5}));
  r = Get(IntersectSegmentPlane<2>({0.0, 0x1p-3}, {16.0, 0x1p20}, y0));
  EXPECT_EQ(r.kind, IntersectionKind::kNone);
}

// An end within the band is not the crossing of an oblique segment:
// y = 0 and p = (0, -2^-25), q = (1, 2^-10 - 2^-25) (sine about 2^-10)
// cross at (2^-15, 0), 2^-15 from p along x, far beyond the band 2^-24:
// the crossing is returned, in both orientations. A short segment with
// both ends within the band, p = (1, -2^-26), q = (1 + 2^-10, 2^-26) (sine
// 2^-15), crosses at its midpoint. A crossing within a quarter band of an
// end is that end, exactly.
TEST(SegmentPlane, CrossingBeforeEndPoints) {
  const Hyperplane<2> y0 = Get(MakeHyperplane<2>({0.0, 1.0}, 0.0));
  const GeometryPoint<2> p{0.0, -0x1p-25};
  const GeometryPoint<2> q{1.0, 0x1p-10 - 0x1p-25};
  const std::array<double, 2> x{0x1p-15, 0.0};
  for (const bool swap : {false, true}) {
    const auto r =
        Get(IntersectSegmentPlane<2>(swap ? q : p, swap ? p : q, y0));
    EXPECT_EQ(r.kind, IntersectionKind::kPoint) << swap;
    ExpectNear(r.points[0], x.data(), kTau, "oblique crossing", swap ? 1 : 0);
  }
  const GeometryPoint<2> a{1.0, -0x1p-26};
  const GeometryPoint<2> b{1.0 + 0x1p-10, 0x1p-26};
  for (const bool swap : {false, true}) {
    const auto r =
        Get(IntersectSegmentPlane<2>(swap ? b : a, swap ? a : b, y0));
    EXPECT_EQ(r.kind, IntersectionKind::kPoint) << swap;
    ExpectNear(r.points[0], std::array<double, 2>{1.0 + 0x1p-11, 0.0}.data(),
               kTau, "short crossing", swap ? 1 : 0);
  }
  const auto r = Get(IntersectSegmentPlane<2>({0.0, -0x1p-30}, {1.0, 1.0}, y0));
  EXPECT_EQ(r.kind, IntersectionKind::kPoint);
  EXPECT_EQ(r.points[0], (GeometryPoint<2>{0.0, -0x1p-30}));
}

// Review 9, finding 32: x + y = 1 and p = (1, -2^-80),
// q = (1 + 2^-11, -2^-11 + 2^-25) (sine about 2^-15). The exact distance of
// p, -2^-80 / sqrt 2, rounds to zero; the crossing, at t = 1 / (1 + 2^55),
// is within 2^-66 of p. The result is that contact, kPoint at p, not the
// whole segment, in both orientations. Control: p = (1, 0) on the plane
// exactly is returned exactly.
TEST(SegmentPlane, RoundedZeroDistanceIsAContact) {
  const Hyperplane<2> h = Get(MakeHyperplane<2>({1.0, 1.0}, 1.0));
  const GeometryPoint<2> q{1.0 + 0x1p-11, -0x1p-11 + 0x1p-25};
  for (const double py : {-0x1p-80, 0.0}) {
    const GeometryPoint<2> p{1.0, py};
    for (const bool swap : {false, true}) {
      const auto r =
          Get(IntersectSegmentPlane<2>(swap ? q : p, swap ? p : q, h));
      EXPECT_EQ(r.kind, IntersectionKind::kPoint) << py << " " << swap;
      EXPECT_EQ(r.points[0], p) << py << " " << swap;
      EXPECT_EQ(r.points[1], p) << py << " " << swap;
    }
  }
}

// Review 9, finding 41: x + 2y = 2 and P(j) = (1/2 + j 2^-25,
// 3/4 - j 2^-26), which all lie on it exactly. The segment from P(5) to
// P(10) is parallel (sine 0): kSegment with both ends exactly, in both
// orientations, although the two computed distances (+-2^-53 or so) may
// have opposite signs.
TEST(SegmentPlane, CoplanarSegmentStaysWhole) {
  const Hyperplane<2> h = Get(MakeHyperplane<2>({1.0, 2.0}, 2.0));
  const auto at = [](double j) {
    return GeometryPoint<2>{0.5 + (j * 0x1p-25), 0.75 - (j * 0x1p-26)};
  };
  const GeometryPoint<2> p = at(5.0);
  const GeometryPoint<2> q = at(10.0);
  for (const bool swap : {false, true}) {
    const auto r = Get(IntersectSegmentPlane<2>(swap ? q : p, swap ? p : q, h));
    EXPECT_EQ(r.kind, IntersectionKind::kSegment) << swap;
    EXPECT_EQ(r.points[0], swap ? q : p) << swap;
    EXPECT_EQ(r.points[1], swap ? p : q) << swap;
  }
}

// The hyperplane (3, 4) . x = 10 is stored as (0.6, 0.8) . x = 2, also at
// both ends of the domain; the signed distance of (3, 4) is 5 - 2 = 3.
TEST(Hyperplane, StoredNormalisedAndSignedDistance) {
  for (const double e : {1.0, 0x1p-150, 0x1p146}) {
    const Hyperplane<2> h = Get(MakeHyperplane<2>({3 * e, 4 * e}, 10 * e));
    ExpectNear(h.normal(), std::array<double, 2>{0.6, 0.8}.data(), kTau,
               "oblique normal", 0);
    EXPECT_LE(std::fabs(h.offset() - 2.0), 2 * kTau) << e;
    EXPECT_LE(std::fabs(Get(h.SignedDistance({3.0, 4.0})) - 3.0), 4 * kTau)
        << e;
  }
}

TEST(SegmentPair, CrossingsAndSharedEnds) {
  auto r =
      Get(IntersectSegments<2>({0.0, 0.0}, {2.0, 2.0}, {0.0, 2.0}, {2.0, 0.0}));
  EXPECT_EQ(r.kind, IntersectionKind::kPoint);
  EXPECT_EQ(r.points[0], (GeometryPoint<2>{1.0, 1.0}));
  EXPECT_EQ(r.first[0], 0.5);
  EXPECT_EQ(r.second[0], 0.5);
  // A shared end is returned exactly, though 0.1 and 0.3 are not dyadic.
  r = Get(
      IntersectSegments<2>({0.1, 0.3}, {1.0, 2.0}, {0.1, 0.3}, {-1.0, 5.0}));
  EXPECT_EQ(r.kind, IntersectionKind::kPoint);
  EXPECT_EQ(r.points[0], (GeometryPoint<2>{0.1, 0.3}));
  // Skew segments in 3D.
  auto r3 = Get(IntersectSegments<3>({0.0, 0.0, 0.0}, {1.0, 0.0, 0.0},
                                     {0.5, -1.0, 1.0}, {0.5, 1.0, 1.0}));
  EXPECT_EQ(r3.kind, IntersectionKind::kNone);
  r3 = Get(IntersectSegments<3>({0.0, 0.0, 0.0}, {1.0, 0.0, 0.0},
                                {0.5, -1.0, 0.0}, {0.5, 1.0, 0.0}));
  EXPECT_EQ(r3.kind, IntersectionKind::kPoint);
  EXPECT_EQ(r3.points[0], (GeometryPoint<3>{0.5, 0.0, 0.0}));
}

TEST(SegmentPair, CollinearOverlapTouchAndApart) {
  auto r =
      Get(IntersectSegments<2>({0.0, 0.0}, {4.0, 2.0}, {6.0, 3.0}, {2.0, 1.0}));
  EXPECT_EQ(r.kind, IntersectionKind::kSegment);
  EXPECT_EQ(r.points[0], (GeometryPoint<2>{2.0, 1.0}));
  EXPECT_EQ(r.points[1], (GeometryPoint<2>{4.0, 2.0}));
  EXPECT_EQ(r.first[0], 0.5);
  EXPECT_EQ(r.first[1], 1.0);
  auto r1 = Get(IntersectSegments<1>({0.0}, {1.0}, {1.0}, {3.0}));
  EXPECT_EQ(r1.kind, IntersectionKind::kPoint);
  EXPECT_EQ(r1.points[0], (GeometryPoint<1>{1.0}));
  r1 = Get(IntersectSegments<1>({0.0}, {1.0}, {1.5}, {3.0}));
  EXPECT_EQ(r1.kind, IntersectionKind::kNone);
  // A common part longer than the band, [-2^-24, 2^-55] inside [-1, 1]
  // (1D, S = 1), is a segment, though its second end's parameter rounds:
  // with the second segment reversed and with the two exchanged.
  const double lo = -0x1p-24;
  const double hi = 0x1p-55;
  const std::array<std::array<GeometryPoint<1>, 4>, 4> orders = {{
      {{{-1.0}, {1.0}, {lo}, {hi}}},
      {{{-1.0}, {1.0}, {hi}, {lo}}},
      {{{lo}, {hi}, {-1.0}, {1.0}}},
      {{{hi}, {lo}, {-1.0}, {1.0}}},
  }};
  for (std::size_t k = 0; k < orders.size(); ++k) {
    const auto& o = orders[k];
    r1 = Get(IntersectSegments<1>(o[0], o[1], o[2], o[3]));
    EXPECT_EQ(r1.kind, IntersectionKind::kSegment) << k;
    EXPECT_EQ(std::min(r1.points[0][0], r1.points[1][0]), lo) << k;
    EXPECT_EQ(std::max(r1.points[0][0], r1.points[1][0]), hi) << k;
  }
  // Parallel lines one unit apart.
  r = Get(IntersectSegments<2>({0.0, 0.0}, {4.0, 0.0}, {0.0, 1.0}, {4.0, 1.0}));
  EXPECT_EQ(r.kind, IntersectionKind::kNone);
}

// The band for two segments: S = 1, band 2^-24. A gap of 2^-26 counts as
// touching; a gap of 2^-22 (beyond twice the band) does not.
TEST(SegmentPair, Band) {
  auto r = Get(
      IntersectSegments<2>({0.0, 0.0}, {1.0, 0.0}, {0.5, 0x1p-26}, {0.5, 1.0}));
  EXPECT_EQ(r.kind, IntersectionKind::kPoint);
  r = Get(
      IntersectSegments<2>({0.0, 0.0}, {1.0, 0.0}, {0.5, 0x1p-22}, {0.5, 1.0}));
  EXPECT_EQ(r.kind, IntersectionKind::kNone);
  auto r1 = Get(IntersectSegments<1>({0.0}, {0.5}, {0.5 + 0x1p-26}, {1.0}));
  EXPECT_EQ(r1.kind, IntersectionKind::kPoint);
  r1 = Get(IntersectSegments<1>({0.0}, {0.5}, {0.5 + 0x1p-22}, {1.0}));
  EXPECT_EQ(r1.kind, IntersectionKind::kNone);
}

TEST(Refusal, SegmentFunctionsRefuseBadInput) {
  constexpr ErrorCode kBad = ErrorCode::kInvalidArgument;
  const Hyperplane<2> plane = Get(MakeHyperplane<2>({1.0, 0.0}, 0.0));
  for (const double z : kOutside) {
    EXPECT_EQ(Code(MakeHyperplane<2>({z, 1.0}, 0.0)), kBad) << z;
    EXPECT_EQ(Code(MakeHyperplane<2>({1.0, 0.0}, z)), kBad) << z;
    EXPECT_EQ(Code(plane.SignedDistance({z, 0.0})), kBad);
    EXPECT_EQ(Code(IntersectSegmentPlane<2>({z, 0.0}, {1.0, 1.0}, plane)),
              kBad);
    EXPECT_EQ(Code(IntersectSegmentPlane<2>({0.0, 0.0}, {1.0, z}, plane)),
              kBad);
    EXPECT_EQ(Code(IntersectSegments<2>({z, 0.0}, {1.0, 1.0}, {0.0, 1.0},
                                        {1.0, 0.0})),
              kBad);
    EXPECT_EQ(Code(IntersectSegments<2>({0.0, 0.0}, {1.0, 1.0}, {0.0, 1.0},
                                        {1.0, z})),
              kBad);
    // A coordinate outside the domain is reported before a zero length.
    EXPECT_EQ(Code(IntersectSegments<2>({1.0, 1.0}, {1.0, 1.0}, {z, 1.0},
                                        {1.0, 0.0})),
              kBad);
  }
  EXPECT_EQ(Code(MakeHyperplane<2>({0.0, 0.0}, 1.0)), kBad);
  EXPECT_EQ(Code(MakeHyperplane<2>({0x1p-3, 0.0}, 0x1p150)), kBad);
  EXPECT_TRUE(MakeHyperplane<2>({0x1p-2, 0.0}, 0x1p150).ok());
  // Segments of length zero are degenerate.
  EXPECT_EQ(Code(IntersectSegmentPlane<2>({1.0, 1.0}, {1.0, 1.0}, plane)),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(IntersectSegments<3>({1.0, 1.0, 1.0}, {1.0, 1.0, 1.0},
                                      {0.0, 0.0, 0.0}, {1.0, 0.0, 0.0})),
            ErrorCode::kNumerical);
  EXPECT_EQ(Code(IntersectSegments<1>({0.0}, {1.0}, {2.0}, {2.0})),
            ErrorCode::kNumerical);
  // The limits are accepted.
  EXPECT_TRUE(IntersectSegments<2>({-0x1p150, 0.0}, {0x1p150, 0.0},
                                   {0.0, -0x1p-150}, {0.0, 0x1p150})
                  .ok());
}

}  // namespace
}  // namespace imce
