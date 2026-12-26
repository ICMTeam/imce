// SPDX-License-Identifier: Apache-2.0
// Tests of segment-hyperplane and segment-segment intersection of
// kernels.mesh.geometry (segment_intersection.h): kinds and points against
// the fixed reference cases (exact rational intersections), within the
// documented tolerance 2^-24 S; and hand-derived cases for the band, exact
// shared ends and refusals.
#include "imce/kernels/mesh/segment_intersection.h"

#include <gtest/gtest.h>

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
  const auto r = Get(IntersectSegmentPlane<D>(P<D>(c.p), P<D>(c.q), plane));
  EXPECT_EQ(r.kind, c.kind) << i;
  const double s = std::max(
      {MaxAbs(P<D>(c.p)), MaxAbs(P<D>(c.q)), std::fabs(plane.offset())});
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

// The band tau S: S = 2^20 here, so 2^-4. An end 2^-5 from the plane is on
// it; 2^-3 away is not.
TEST(SegmentPlane, Band) {
  const Hyperplane<2> y0 = Get(MakeHyperplane<2>({0.0, 1.0}, 0.0));
  auto r = Get(IntersectSegmentPlane<2>({0.0, 0x1p-5}, {0x1p20, 1.0}, y0));
  EXPECT_EQ(r.kind, IntersectionKind::kPoint);
  EXPECT_EQ(r.points[0], (GeometryPoint<2>{0.0, 0x1p-5}));
  r = Get(IntersectSegmentPlane<2>({0.0, 0x1p-3}, {0x1p20, 1.0}, y0));
  EXPECT_EQ(r.kind, IntersectionKind::kNone);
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
