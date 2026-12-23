// SPDX-License-Identifier: Apache-2.0
// Tests of the segment-hyperplane and segment-segment intersections of
// kernels.mesh.geometry. Every expected parameter and point is derived by
// hand in the comments (linear equations in dyadic or small integer data),
// or built in: segments drawn through a chosen point with chosen
// parameters, and skew segments at a chosen distance.
#include "imce/kernels/mesh/segment_intersection.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <limits>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/mesh/shapes.h"

namespace imce {
namespace {

// Parameters and points of order 1 from a few roundings.
constexpr double kTight = 1e-14;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

template <std::size_t Dim>
void ExpectPoint(const SegmentIntersection<Dim>& r, double s,
                 const GeometryPoint<Dim>& x) {
  EXPECT_EQ(r.kind, IntersectionKind::kPoint);
  EXPECT_NEAR(r.begin, s, kTight);
  EXPECT_EQ(r.begin, r.end);
  for (std::size_t k = 0; k < Dim; ++k) {
    EXPECT_NEAR(r.begin_point[k], x[k], kTight);
    EXPECT_EQ(r.begin_point[k], r.end_point[k]);
  }
}

template <std::size_t Dim>
void ExpectSegment(const SegmentIntersection<Dim>& r, double begin,
                   double end) {
  EXPECT_EQ(r.kind, IntersectionKind::kSegment);
  EXPECT_NEAR(r.begin, begin, kTight);
  EXPECT_NEAR(r.end, end, kTight);
}

TEST(Hyperplane, NormalisesAndRefuses) {
  const Hyperplane<2> plane = *MakeHyperplane<2>({3.0, 4.0}, 10.0);
  EXPECT_NEAR(plane.normal()[0], 0.6, kTight);
  EXPECT_NEAR(plane.normal()[1], 0.8, kTight);
  EXPECT_NEAR(plane.offset(), 2.0, kTight);
  EXPECT_NEAR(plane.SignedDistance({3.0, 4.0}), 3.0, kTight);
  EXPECT_EQ(MakeHyperplane<2>({0.0, 0.0}, 1.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeHyperplane<2>({kNaN, 1.0}, 1.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeHyperplane<2>({1.0, 1.0}, kNaN).status().code(),
            ErrorCode::kInvalidArgument);
}

TEST(SegmentPlane, CrossingPoint) {
  // x + y + z = 1 and [0, (1, 1, 1)]: 3s = 1, s = 1/3.
  const Hyperplane<3> plane = *MakeHyperplane<3>({1, 1, 1}, 1.0);
  ExpectPoint<3>(*IntersectSegmentPlane<3>({0, 0, 0}, {1, 1, 1}, plane, 0.0),
                 1.0 / 3.0, {1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0});
  // Reversed: 3 (1 - s) = 1, s = 2/3.
  ExpectPoint<3>(*IntersectSegmentPlane<3>({1, 1, 1}, {0, 0, 0}, plane, 0.0),
                 2.0 / 3.0, {1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0});
  // One dimension: x = 0.5 on [0, 2] at s = 1/4.
  ExpectPoint<1>(*IntersectSegmentPlane<1>({0.0}, {2.0},
                                           *MakeHyperplane<1>({2.0}, 1.0),
                                           0.0),
                 0.25, {0.5});
}

TEST(SegmentPlane, EndsSidesAndContainment) {
  const Hyperplane<2> plane = *MakeHyperplane<2>({0.0, 1.0}, 1.0);  // y = 1
  EXPECT_EQ(IntersectSegmentPlane<2>({0, 2}, {3, 5}, plane, 0.0)->kind,
            IntersectionKind::kNone);
  EXPECT_EQ(IntersectSegmentPlane<2>({0, -2}, {3, 0.5}, plane, 0.0)->kind,
            IntersectionKind::kNone);
  ExpectPoint<2>(*IntersectSegmentPlane<2>({0, 1}, {3, 5}, plane, 0.0), 0.0,
                 {0, 1});
  ExpectPoint<2>(*IntersectSegmentPlane<2>({0, -1}, {3, 1}, plane, 0.0), 1.0,
                 {3, 1});
  ExpectSegment<2>(*IntersectSegmentPlane<2>({-1, 1}, {4, 1}, plane, 0.0), 0.0,
                   1.0);
  // Parallel at distance 1/64: inside a tolerance of 1/32, not of 1/128.
  const double y = 1.0 + (1.0 / 64.0);
  ExpectSegment<2>(*IntersectSegmentPlane<2>({0, y}, {1, y}, plane, 1.0 / 32),
                   0.0, 1.0);
  EXPECT_EQ(IntersectSegmentPlane<2>({0, y}, {1, y}, plane, 1.0 / 128)->kind,
            IntersectionKind::kNone);
  // An end within the tolerance is the point.
  ExpectPoint<2>(*IntersectSegmentPlane<2>({0, y}, {0, 3}, plane, 1.0 / 32),
                 0.0, {0, y});
}

TEST(SegmentPlane, RefusesInvalidSegments) {
  const Hyperplane<2> plane = *MakeHyperplane<2>({0.0, 1.0}, 1.0);
  EXPECT_EQ(IntersectSegmentPlane<2>({1, 1}, {1, 1}, plane, 0.0)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntersectSegmentPlane<2>({1, kNaN}, {1, 1}, plane, 0.0)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntersectSegmentPlane<2>({0, 0}, {1, 1}, plane, -1.0)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntersectSegmentPlane<2>({-1e308, 0}, {1e308, 0}, plane, 0.0)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);  // the direction overflows
}

TEST(Segments, CrossingInThePlane) {
  // (4s, 2s) on x + y = 3: s = 1/2 at (2, 1); on the second segment
  // (3t, 3 - 3t), t = 2/3.
  ExpectPoint<2>(*IntersectSegments<2>({0, 0}, {4, 2}, {0, 3}, {3, 0}, 0.0),
                 0.5, {2, 1});
  // The lines cross at (2, 1), beyond the end of the first segment.
  EXPECT_EQ(IntersectSegments<2>({0, 0}, {1, 0.5}, {0, 3}, {3, 0}, 0.0)->kind,
            IntersectionKind::kNone);
  // A T junction: the second starts on the first at s = 1/2.
  ExpectPoint<2>(*IntersectSegments<2>({0, 0}, {2, 0}, {1, 0}, {1, 1}, 0.0),
                 0.5, {1, 0});
  // A shared end.
  ExpectPoint<2>(*IntersectSegments<2>({0, 0}, {1, 0}, {1, 0}, {2, 5}, 0.0),
                 1.0, {1, 0});
}

TEST(Segments, ParallelAndCollinear) {
  // [0, 4] x {0} with [3, 6]: s in [3/4, 1], also with the second reversed.
  ExpectSegment<2>(*IntersectSegments<2>({0, 0}, {4, 0}, {3, 0}, {6, 0}, 0.0),
                   0.75, 1.0);
  ExpectSegment<2>(*IntersectSegments<2>({0, 0}, {4, 0}, {6, 0}, {3, 0}, 0.0),
                   0.75, 1.0);
  ExpectSegment<2>(*IntersectSegments<2>({0, 0}, {4, 0}, {1, 0}, {2, 0}, 0.0),
                   0.25, 0.5);
  ExpectPoint<2>(*IntersectSegments<2>({0, 0}, {4, 0}, {4, 0}, {5, 0}, 0.0),
                 1.0, {4, 0});
  EXPECT_EQ(IntersectSegments<2>({0, 0}, {4, 0}, {5, 0}, {6, 0}, 0.0)->kind,
            IntersectionKind::kNone);
  // Parallel at distance 1/2: apart for tolerances below it.
  EXPECT_EQ(
      IntersectSegments<2>({0, 0}, {4, 0}, {1, 0.5}, {2, 0.5}, 0.25)->kind,
      IntersectionKind::kNone);
  ExpectSegment<2>(
      *IntersectSegments<2>({0, 0}, {4, 0}, {1, 0.5}, {2, 0.5}, 0.75), 0.25,
      0.5);
  // A gap of 1/4 along the line (s from 1 to 17/16) is a point within a
  // tolerance of 1/2: the middle of the gap clamped to s = 1.
  ExpectPoint<2>(
      *IntersectSegments<2>({0, 0}, {4, 0}, {4.25, 0}, {5, 0}, 0.5), 1.0,
      {4, 0});
}

TEST(Segments, SkewInThreeDimensions) {
  // (2s, 0, 0) and (1, 2t - 1, h): closest points (1, 0, 0) and (1, 0, h),
  // at s = t = 1/2 and distance h.
  ExpectPoint<3>(
      *IntersectSegments<3>({0, 0, 0}, {2, 0, 0}, {1, -1, 0}, {1, 1, 0}, 0.0),
      0.5, {1, 0, 0});
  EXPECT_EQ(IntersectSegments<3>({0, 0, 0}, {2, 0, 0}, {1, -1, 0.125},
                                 {1, 1, 0.125}, 0.0625)
                ->kind,
            IntersectionKind::kNone);
  ExpectPoint<3>(*IntersectSegments<3>({0, 0, 0}, {2, 0, 0}, {1, -1, 0.125},
                                       {1, 1, 0.125}, 0.25),
                 0.5, {1, 0, 0});
  // Skew with the closest points beyond the second segment's end
  // (t = 1/2 needs y from -1 to 1; this one ends at y = -1/2): the nearest
  // pair is then (1, 0, 0) and (1, -1/2, 0), at distance 1/2.
  EXPECT_EQ(IntersectSegments<3>({0, 0, 0}, {2, 0, 0}, {1, -1, 0},
                                 {1, -0.5, 0}, 0.25)
                ->kind,
            IntersectionKind::kNone);
  ExpectPoint<3>(*IntersectSegments<3>({0, 0, 0}, {2, 0, 0}, {1, -1, 0},
                                       {1, -0.5, 0}, 0.75),
                 0.5, {1, 0, 0});
}

TEST(Segments, NearestPairAtAnEndOfTheSecond) {
  // [0, 4] x {0} and the segment from (1, 3) to (2, 1), whose line meets
  // the axis beyond (2, 1): the nearest pair is (2, 0) at s = 1/2 and the
  // end (2, 1), at distance 1 (the other end, (1, 3), is at s = 1/4 and
  // distance 3). Both orders of the second segment's ends.
  ExpectPoint<2>(*IntersectSegments<2>({0, 0}, {4, 0}, {1, 3}, {2, 1}, 1.0),
                 0.5, {2, 0});
  ExpectPoint<2>(*IntersectSegments<2>({0, 0}, {4, 0}, {2, 1}, {1, 3}, 1.0),
                 0.5, {2, 0});
  EXPECT_EQ(IntersectSegments<2>({0, 0}, {4, 0}, {1, 3}, {2, 1}, 0.5)->kind,
            IntersectionKind::kNone);
}

TEST(Segments, ThroughAChosenPointInFourDimensions) {
  // Both segments pass through X: the first at s = 1/4, the second at
  // t = 5/8.
  const GeometryPoint<4> x{0.5, -1.0, 2.0, 0.25};
  const GeometryPoint<4> d1{1.0, 2.0, -1.0, 0.5};
  const GeometryPoint<4> d2{-2.0, 0.5, 1.0, 1.0};
  GeometryPoint<4> p0{};
  GeometryPoint<4> p1{};
  GeometryPoint<4> q0{};
  GeometryPoint<4> q1{};
  for (std::size_t k = 0; k < 4; ++k) {
    p0[k] = x[k] - (0.25 * d1[k]);
    p1[k] = x[k] + (0.75 * d1[k]);
    q0[k] = x[k] - (0.625 * d2[k]);
    q1[k] = x[k] + (0.375 * d2[k]);
  }
  ExpectPoint<4>(*IntersectSegments<4>(p0, p1, q0, q1, 1e-12), 0.25, x);
  // The second segment moved by 1/8 along the unit vector of
  // w = (-2.5, -1, -4.5, 0), orthogonal to both directions
  // (d1 . w = -2.5 - 2 + 4.5 = 0, d2 . w = 5 - 0.5 - 4.5 = 0): the
  // segments are then 1/8 apart, nearest at X on the first.
  const GeometryPoint<4> w{-2.5, -1.0, -4.5, 0.0};
  const double length = std::sqrt((2.5 * 2.5) + 1.0 + (4.5 * 4.5));
  GeometryPoint<4> r0 = q0;
  GeometryPoint<4> r1 = q1;
  for (std::size_t k = 0; k < 4; ++k) {
    r0[k] += 0.125 * w[k] / length;
    r1[k] += 0.125 * w[k] / length;
  }
  EXPECT_EQ(IntersectSegments<4>(p0, p1, r0, r1, 0.0625)->kind,
            IntersectionKind::kNone);
  ExpectPoint<4>(*IntersectSegments<4>(p0, p1, r0, r1, 0.25), 0.25, x);
}

TEST(Segments, RefusesInvalidSegments) {
  EXPECT_EQ(IntersectSegments<2>({0, 0}, {0, 0}, {0, 1}, {1, 0}, 0.0)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntersectSegments<2>({0, 0}, {1, 1}, {1, 0}, {1, 0}, 0.0)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntersectSegments<2>({0, 0}, {1, 1}, {0, kNaN}, {1, 0}, 0.0)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntersectSegments<2>({0, 0}, {1, 1}, {0, 1}, {1, 0}, kNaN)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

}  // namespace
}  // namespace imce
