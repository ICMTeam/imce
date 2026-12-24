// SPDX-License-Identifier: Apache-2.0
// Tests of the segment-hyperplane and segment-segment intersections of
// kernels.mesh.geometry. Every expected parameter and point is derived by
// hand in the comments (linear equations in dyadic or small integer data),
// or built in: segments drawn through a chosen point with chosen
// parameters, and skew segments at a chosen distance.
#include "imce/kernels/mesh/segment_intersection.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/mesh/shapes.h"

namespace imce {
namespace {

// The value of a result that the test expects to be OK; a refusal fails the
// test and gives a value-initialised T.
template <typename T>
T Get(const Result<T>& r) {
  EXPECT_TRUE(r.ok()) << r.status().message();
  return r.ok() ? *r : T{};
}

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

// A common segment [begin, end] of the first segment [p, q]: the end points
// are p + s (q - p) at both parameters.
template <std::size_t Dim>
void ExpectSegment(const SegmentIntersection<Dim>& r, double begin, double end,
                   const GeometryPoint<Dim>& p, const GeometryPoint<Dim>& q) {
  EXPECT_EQ(r.kind, IntersectionKind::kSegment);
  EXPECT_NEAR(r.begin, begin, kTight);
  EXPECT_NEAR(r.end, end, kTight);
  for (std::size_t k = 0; k < Dim; ++k) {
    EXPECT_NEAR(r.begin_point[k], p[k] + (begin * (q[k] - p[k])), kTight);
    EXPECT_NEAR(r.end_point[k], p[k] + (end * (q[k] - p[k])), kTight);
  }
}

TEST(Hyperplane, NormalisesDataAtTheDomainLimits) {
  // Normal (a, a) and offset a for a = 2^500 and a = 2^-500: the plane
  // x + y = 1, unit normal (1, 1) / sqrt 2 and offset 1 / sqrt 2.
  const double h = std::numbers::sqrt2 / 2.0;
  for (const double a : {0x1p500, 0x1p-500}) {
    const Hyperplane<2> plane = *MakeHyperplane<2>({a, a}, a);
    EXPECT_NEAR(plane.normal()[0], h, kTight) << a;
    EXPECT_NEAR(plane.normal()[1], h, kTight) << a;
    EXPECT_NEAR(plane.offset(), h, kTight) << a;
    EXPECT_NEAR(Get(plane.SignedDistance({1.0, 0.0})), 0.0, kTight) << a;
  }
  // The smallest subnormal is outside the domain: refused.
  constexpr double kM = std::numeric_limits<double>::denorm_min();
  EXPECT_EQ(MakeHyperplane<2>({kM, kM}, kM).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeHyperplane<2>({1.0, 0.0}, kM).status().code(),
            ErrorCode::kInvalidArgument);
}

TEST(Hyperplane, KeepsSmallOffsetsAndComponents) {
  // x = 2^-500 (a unit normal and the smallest offset of the domain): the
  // offset is 2^-500 exactly and the origin is strictly on the negative
  // side.
  const Hyperplane<2> plane = *MakeHyperplane<2>({1.0, 0.0}, 0x1p-500);
  EXPECT_EQ(plane.offset(), 0x1p-500);
  EXPECT_EQ(Get(plane.SignedDistance({0.0, 0.0})), -0x1p-500);
  // The normal (1, 2^-500): its unit normal is (1, 2^-500) exactly.
  const Hyperplane<2> tilted = *MakeHyperplane<2>({1.0, 0x1p-500}, 0.0);
  EXPECT_EQ(tilted.normal()[0], 1.0);
  EXPECT_EQ(tilted.normal()[1], 0x1p-500);
}

TEST(Hyperplane, NormalisesAndRefuses) {
  const Hyperplane<2> plane = *MakeHyperplane<2>({3.0, 4.0}, 10.0);
  EXPECT_NEAR(plane.normal()[0], 0.6, kTight);
  EXPECT_NEAR(plane.normal()[1], 0.8, kTight);
  EXPECT_NEAR(plane.offset(), 2.0, kTight);
  EXPECT_NEAR(Get(plane.SignedDistance({3.0, 4.0})), 3.0, kTight);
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
                                           *MakeHyperplane<1>({2.0}, 1.0), 0.0),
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
                   1.0, {-1, 1}, {4, 1});
  // Parallel at distance 1/64: inside a tolerance of 1/32, not of 1/128.
  const double y = 1.0 + (1.0 / 64.0);
  ExpectSegment<2>(*IntersectSegmentPlane<2>({0, y}, {1, y}, plane, 1.0 / 32),
                   0.0, 1.0, {0, y}, {1, y});
  EXPECT_EQ(IntersectSegmentPlane<2>({0, y}, {1, y}, plane, 1.0 / 128)->kind,
            IntersectionKind::kNone);
  // An end within the tolerance is the point.
  ExpectPoint<2>(*IntersectSegmentPlane<2>({0, y}, {0, 3}, plane, 1.0 / 32),
                 0.0, {0, y});
}

TEST(SegmentPlane, RefusesInvalidSegments) {
  const Hyperplane<2> plane = *MakeHyperplane<2>({0.0, 1.0}, 1.0);
  EXPECT_EQ(
      IntersectSegmentPlane<2>({1, 1}, {1, 1}, plane, 0.0).status().code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(
      IntersectSegmentPlane<2>({1, kNaN}, {1, 1}, plane, 0.0).status().code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(
      IntersectSegmentPlane<2>({0, 0}, {1, 1}, plane, -1.0).status().code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntersectSegmentPlane<2>({-1e308, 0}, {1e308, 0}, plane, 0.0)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);  // beyond kGeometryMaxMagnitude
  // The plane x + y = 1.6e308 (normalised offset about 1.13e308, beyond the
  // limit), whose distances from these ends would overflow, is refused.
  EXPECT_EQ(MakeHyperplane<2>({1.0, 1.0}, 1.6e308).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeHyperplane<2>({1.0, 0.0}, 0x1p501).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntersectSegmentPlane<2>({0x1p501, 0}, {0, 0}, plane, 0.0)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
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
                   0.75, 1.0, {0, 0}, {4, 0});
  ExpectSegment<2>(*IntersectSegments<2>({0, 0}, {4, 0}, {6, 0}, {3, 0}, 0.0),
                   0.75, 1.0, {0, 0}, {4, 0});
  ExpectSegment<2>(*IntersectSegments<2>({0, 0}, {4, 0}, {1, 0}, {2, 0}, 0.0),
                   0.25, 0.5, {0, 0}, {4, 0});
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
      0.5, {0, 0}, {4, 0});
  // A gap of 1/4 along the line (s from 1 to 17/16) is a point within a
  // tolerance of 1/2: the middle of the gap clamped to s = 1.
  ExpectPoint<2>(*IntersectSegments<2>({0, 0}, {4, 0}, {4.25, 0}, {5, 0}, 0.5),
                 1.0, {4, 0});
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
  EXPECT_EQ(
      IntersectSegments<3>({0, 0, 0}, {2, 0, 0}, {1, -1, 0}, {1, -0.5, 0}, 0.25)
          ->kind,
      IntersectionKind::kNone);
  ExpectPoint<3>(*IntersectSegments<3>({0, 0, 0}, {2, 0, 0}, {1, -1, 0},
                                       {1, -0.5, 0}, 0.75),
                 0.5, {1, 0, 0});
}

TEST(Rounding, IncidencesOfExactDataAtZeroTolerance) {
  // 3x + 4y = 9 through (3, 0): the stored unit normal (0.6, 0.8) and
  // offset 1.8 are rounded, so 0.6 * 3 - 1.8 is not exactly 0; the end lies
  // within the rounding allowance 2^-40 * 3 (the largest coordinate).
  ExpectPoint<2>(*IntersectSegmentPlane<2>({3, 0}, {0, 0},
                                           *MakeHyperplane<2>({3, 4}, 9), 0.0),
                 0.0, {3, 0});
  // (0, 0)-(1, 0) and (0, 1)-(1, -2) cross at (1/3, 0), t = 1/3; the
  // interpolated second point has a rounded ordinate.
  ExpectPoint<2>(*IntersectSegments<2>({0, 0}, {1, 0}, {0, 1}, {1, -2}, 0.0),
                 1.0 / 3.0, {1.0 / 3.0, 0.0});
}

TEST(Rounding, SmallAnglesAndExtremeScales) {
  // Directions at an angle of about 2^-29 (squared sine 2^-58, above the
  // parallel threshold 2^-80): they cross at s = 1/2.
  ExpectPoint<2>(
      *IntersectSegments<2>({0, 0}, {1, 0}, {0, -0x1p-30}, {1, 0x1p-30}, 1e-12),
      0.5, {0.5, 0.0});
  // The same with the second segment reversed: the directions are nearly
  // opposite and the crossing is still found.
  ExpectPoint<2>(
      *IntersectSegments<2>({0, 0}, {1, 0}, {1, 0x1p-30}, {0, -0x1p-30}, 1e-12),
      0.5, {0.5, 0.0});
  // And with the first segment reversed: s = 1/2 again.
  ExpectPoint<2>(
      *IntersectSegments<2>({1, 0}, {0, 0}, {0, -0x1p-30}, {1, 0x1p-30}, 1e-12),
      0.5, {0.5, 0.0});
  // A crossing at (1/2, 1/2) of directions (1, 1) and (1, 1 + 2d) with
  // d = 2^-30, nearly opposite as given: both parameters are 1/2, with
  // either segment reversed and with the segments exchanged.
  constexpr double kD = 0x1p-30;
  const GeometryPoint<2> a0{0, 0};
  const GeometryPoint<2> a1{1, 1};
  const GeometryPoint<2> b0{1, 1 + kD};
  const GeometryPoint<2> b1{0, -kD};
  const GeometryPoint<2> half{0.5, 0.5};
  ExpectPoint<2>(*IntersectSegments<2>(a0, a1, b0, b1, 1e-12), 0.5, half);
  ExpectPoint<2>(*IntersectSegments<2>(a1, a0, b0, b1, 1e-12), 0.5, half);
  ExpectPoint<2>(*IntersectSegments<2>(a0, a1, b1, b0, 1e-12), 0.5, half);
  ExpectPoint<2>(*IntersectSegments<2>(b0, b1, a0, a1, 1e-12), 0.5, half);
  ExpectPoint<2>(*IntersectSegments<2>(b1, b0, a1, a0, 1e-12), 0.5, half);
  // The same with direction (0.3, 0.7), whose products round: the
  // segments (0, 0)-(0.3, 0.7) and (0.3, b)-(0, 0.7 - b) with
  // b = 0.7 + 2^-30 (0.7 - b is exact) both have (0.15, 0.35) at 1/2.
  const double b = 0.7 + kD;
  const GeometryPoint<2> mid{0.15, 0.35};
  ExpectPoint<2>(
      *IntersectSegments<2>({0, 0}, {0.3, 0.7}, {0.3, b}, {0, 0.7 - b}, 1e-12),
      0.5, mid);
  ExpectPoint<2>(
      *IntersectSegments<2>({0.3, b}, {0, 0.7 - b}, {0.3, 0.7}, {0, 0}, 1e-12),
      0.5, mid);
  // Perpendicular segments through the origin at scales 2^300 and 2^-300,
  // and a pair at distance L, far beyond the allowance 2^-40 * 2L.
  for (const double l : {0x1p300, 0x1p-300}) {
    const Result<SegmentIntersection<2>> cross =
        IntersectSegments<2>({-l, 0}, {l, 0}, {0, -l}, {0, l}, 0.0);
    ASSERT_TRUE(cross.ok());
    EXPECT_EQ(cross->kind, IntersectionKind::kPoint);
    EXPECT_NEAR(cross->begin, 0.5, kTight);
    EXPECT_EQ(
        IntersectSegments<2>({-l, 0}, {l, 0}, {0, l}, {0, 2 * l}, 0.0)->kind,
        IntersectionKind::kNone);
  }
  // The limit 2^500 itself: the diagonals of the square [-2^500, 2^500]^2.
  constexpr double kLimit = 0x1p500;
  const Result<SegmentIntersection<2>> limit =
      IntersectSegments<2>({-kLimit, -kLimit}, {kLimit, kLimit},
                           {-kLimit, kLimit}, {kLimit, -kLimit}, 0.0);
  ASSERT_TRUE(limit.ok());
  EXPECT_EQ(limit->kind, IntersectionKind::kPoint);
  EXPECT_NEAR(limit->begin, 0.5, kTight);
  // Ends beyond the limit are refused.
  EXPECT_EQ(IntersectSegments<1>({-1e308}, {0.0}, {1e308}, {1.5e308}, 0.0)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

TEST(Segments, ParallelGapUsesTheDistanceOfTheEnds) {
  // (0, 0)-(1, 0) and (1.75, 0.75)-(2.75, 0.75): the nearest ends (1, 0)
  // and (1.75, 0.75) are sqrt(1.125) = 1.0607 apart.
  EXPECT_EQ(
      IntersectSegments<2>({0, 0}, {1, 0}, {1.75, 0.75}, {2.75, 0.75}, 1.0)
          ->kind,
      IntersectionKind::kNone);
  ExpectPoint<2>(
      *IntersectSegments<2>({0, 0}, {1, 0}, {1.75, 0.75}, {2.75, 0.75}, 1.0625),
      1.0, {1, 0});
  // The mirror case before the start: nearest ends (0, 0) and (-0.75, 0.75).
  EXPECT_EQ(
      IntersectSegments<2>({0, 0}, {1, 0}, {-0.75, 0.75}, {-1.75, 0.75}, 1.0)
          ->kind,
      IntersectionKind::kNone);
  ExpectPoint<2>(*IntersectSegments<2>({0, 0}, {1, 0}, {-0.75, 0.75},
                                       {-1.75, 0.75}, 1.0625),
                 0.0, {0, 0});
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

TEST(Segments, SharedEndsAreExact) {
  // (0, 0)-(1, 1) and (0, -a)-(1, 1) with a = 2^-30 - 2^-53 (the difference
  // 1 + a rounds to 1 + 2^-30) share the end (1, 1), which is returned
  // exactly, with reversal and exchange.
  constexpr double kA = 0x1p-30 - 0x1p-53;
  const GeometryPoint<2> a0{0, 0};
  const GeometryPoint<2> a1{1, 1};
  const GeometryPoint<2> b0{0, -kA};
  for (const double tol : {0.0, 1e-12}) {
    const auto check = [](const Result<SegmentIntersection<2>>& r, double s) {
      ASSERT_TRUE(r.ok());
      EXPECT_EQ(r->kind, IntersectionKind::kPoint);
      EXPECT_EQ(r->begin, s);
      EXPECT_EQ(r->begin_point, (GeometryPoint<2>{1, 1}));
    };
    check(IntersectSegments<2>(a0, a1, b0, a1, tol), 1.0);
    check(IntersectSegments<2>(a1, a0, b0, a1, tol), 0.0);
    check(IntersectSegments<2>(a1, a0, a1, b0, tol), 0.0);
    check(IntersectSegments<2>(b0, a1, a0, a1, tol), 1.0);
    check(IntersectSegments<2>(a1, b0, a1, a0, tol), 0.0);
  }
}

TEST(Segments, MixedScalesWithinTheBandAreDegenerate) {
  // (0, 0)-(2^-400, 0) and (2^-401, -2^500)-(2^-401, 2^500): the first
  // segment is shorter than the band 2^-40 2^500 of the call and is
  // refused as degenerate, in every order.
  const GeometryPoint<2> p0{0, 0};
  const GeometryPoint<2> p1{0x1p-400, 0};
  const GeometryPoint<2> q0{0x1p-401, -0x1p500};
  const GeometryPoint<2> q1{0x1p-401, 0x1p500};
  EXPECT_EQ(IntersectSegments<2>(p0, p1, q0, q1, 0.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntersectSegments<2>(p1, p0, q1, q0, 0.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(IntersectSegments<2>(q0, q1, p0, p1, 0.0).status().code(),
            ErrorCode::kInvalidArgument);
  // The same for a segment and a plane: [(0, 0), (2^-400, 0)] and the
  // plane x = 2^500.
  const Hyperplane<2> plane = *MakeHyperplane<2>({1.0, 0.0}, 0x1p500);
  EXPECT_EQ(IntersectSegmentPlane<2>(p0, p1, plane, 0.0).status().code(),
            ErrorCode::kInvalidArgument);
  // Above the band: (0, 0)-(2^470, 0) crosses (2^469, -2^500)-(2^469, 2^500)
  // at (2^469, 0), parameter 1/2 on the first and on the second segment.
  const GeometryPoint<2> a0{0, 0};
  const GeometryPoint<2> a1{0x1p470, 0};
  const GeometryPoint<2> b0{0x1p469, -0x1p500};
  const GeometryPoint<2> b1{0x1p469, 0x1p500};
  for (const auto& r : {IntersectSegments<2>(a0, a1, b0, b1, 0.0),
                        IntersectSegments<2>(a1, a0, b1, b0, 0.0),
                        IntersectSegments<2>(b0, b1, a0, a1, 0.0)}) {
    ASSERT_TRUE(r.ok()) << r.status().message();
    EXPECT_EQ(r->kind, IntersectionKind::kPoint);
    EXPECT_NEAR(r->begin, 0.5, kTight);
    EXPECT_NEAR(r->begin_point[0] / 0x1p469, 1.0, kTight);
    EXPECT_EQ(r->begin_point[1], 0.0);
  }
}

TEST(Segments, RefusesInvalidSegments) {
  EXPECT_EQ(
      IntersectSegments<2>({0, 0}, {0, 0}, {0, 1}, {1, 0}, 0.0).status().code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(
      IntersectSegments<2>({0, 0}, {1, 1}, {1, 0}, {1, 0}, 0.0).status().code(),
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

// ---------------------------------------------------------- Numeric contract

TEST(NumericContract, SegmentFunctionsRefuseNumbersOutsideTheDomain) {
  const std::array<double, 9> outside{kNaN,
                                      std::numeric_limits<double>::infinity(),
                                      -std::numeric_limits<double>::infinity(),
                                      0x1p501,
                                      -0x1p501,
                                      0x1p-501,
                                      -0x1p-501,
                                      std::numeric_limits<double>::denorm_min(),
                                      std::numeric_limits<double>::max()};
  const Hyperplane<2> plane = *MakeHyperplane<2>({0.0, 1.0}, 0.5);
  const auto refused = [](const Status& s) {
    return s.code() == ErrorCode::kInvalidArgument;
  };
  for (const double b : outside) {
    EXPECT_TRUE(refused(MakeHyperplane<2>({b, 1.0}, 0.5).status())) << b;
    EXPECT_TRUE(refused(MakeHyperplane<2>({0.0, 1.0}, b).status())) << b;
    EXPECT_TRUE(refused(plane.SignedDistance({b, 0.0}).status())) << b;
    EXPECT_TRUE(
        refused(IntersectSegmentPlane<2>({0, 0}, {1, b}, plane, 0.0).status()))
        << b;
    EXPECT_TRUE(
        refused(IntersectSegmentPlane<2>({0, 0}, {0, 1}, plane, b).status()))
        << b;
    EXPECT_TRUE(refused(
        IntersectSegments<2>({b, 0}, {1, 1}, {0, 1}, {1, 0}, 0.0).status()))
        << b;
    EXPECT_TRUE(refused(
        IntersectSegments<2>({0, 0}, {1, 1}, {0, 1}, {1, b}, 0.0).status()))
        << b;
    EXPECT_TRUE(refused(
        IntersectSegments<2>({0, 0}, {1, 1}, {0, 1}, {1, 0}, b).status()))
        << b;
  }
  EXPECT_TRUE(refused(
      IntersectSegments<2>({0, 0}, {1, 1}, {0, 1}, {1, 0}, -1.0).status()));
}

TEST(NumericContract, SegmentBandsForDistanceAndParallelism) {
  // [(0, 0), (1, 0)] and [(0, d), (1, d)]: parallel; with S = 1 the band
  // is 2^-40, so d = 2^-41 meets (the whole segment) and d = 2^-39 does
  // not, at zero tolerance.
  const auto at = [](double d) {
    return *IntersectSegments<2>({0, 0}, {1, 0}, {0, d}, {1, d}, 0.0);
  };
  EXPECT_EQ(at(0x1p-41).kind, IntersectionKind::kSegment);
  EXPECT_EQ(at(0x1p-39).kind, IntersectionKind::kNone);
  // Directions at a sine of about 2^-41 (within the parallel band 2^-40)
  // are treated as parallel: [(0, 0), (1, 0)] and [(0, 0), (1, 2^-41)]
  // overlap along the whole first segment within the band; at a sine of
  // 2^-20 they cross only at the shared start.
  ExpectSegment<2>(
      *IntersectSegments<2>({0, 0}, {1, 0}, {0, 0}, {1, 0x1p-41}, 0.0), 0.0,
      1.0, {0, 0}, {1, 0});
  const SegmentIntersection<2> across =
      *IntersectSegments<2>({0, 0}, {1, 0}, {0, 0}, {1, 0x1p-20}, 0.0);
  EXPECT_EQ(across.kind, IntersectionKind::kPoint);
  EXPECT_EQ(across.begin, 0.0);
  // A segment not longer than the band is refused: [(0, 0), (2^-41, 0)]
  // with S = 1 (the other segment reaches 1).
  EXPECT_EQ(IntersectSegments<2>({0, 0}, {0x1p-41, 0}, {0, -1}, {0, 1}, 0.0)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

TEST(Segments, NearlyParallelSegmentsKeepASharedEnd) {
  // (-1, 0)-(1, 0) and (-1, 1.5e)-(1, 0), e = 2^-40 (S = 1, band e): the
  // sine of the angle is about 0.75 e, within the parallel band. The
  // segments share (1, 0). A point (x, 0) of the first is
  // 1.5 e (1 - x) / 2 from the second (to first order), within the band
  // for x >= -1/3, parameter s = (x + 1) / 2 >= 1/3. The common segment is
  // therefore s in [1/3, 1] of the first and t in [1/3, 1] of the second
  // (the same computation), ending exactly at the shared point; the band
  // decides the begin only to about its own width relative to the angle,
  // so 1e-3 is the tolerance of the begin.
  constexpr double kE = 0x1p-40;
  const GeometryPoint<2> p0{-1, 0};
  const GeometryPoint<2> p1{1, 0};
  const GeometryPoint<2> q0{-1, 1.5 * kE};
  const GeometryPoint<2> q1{1, 0};
  const auto check = [](const Result<SegmentIntersection<2>>& r, bool forward,
                        const GeometryPoint<2>& shared) {
    ASSERT_TRUE(r.ok()) << r.status().message();
    EXPECT_EQ(r->kind, IntersectionKind::kSegment);
    const double near = forward ? r->end : r->begin;
    const double far = forward ? r->begin : r->end;
    const GeometryPoint<2>& at = forward ? r->end_point : r->begin_point;
    EXPECT_EQ(near, forward ? 1.0 : 0.0);
    EXPECT_EQ(at, shared);
    EXPECT_NEAR(far, forward ? 1.0 / 3.0 : 2.0 / 3.0, 1e-3);
  };
  check(IntersectSegments<2>(p0, p1, q0, q1, 0.0), true, p1);
  check(IntersectSegments<2>(p0, p1, q1, q0, 0.0), true, p1);
  check(IntersectSegments<2>(p1, p0, q0, q1, 0.0), false, p1);
  check(IntersectSegments<2>(q0, q1, p0, p1, 0.0), true, q1);
  check(IntersectSegments<2>(q1, q0, p1, p0, 0.0), false, q1);
  // Exactly parallel controls: at distance 1.5 e (beyond the band) no
  // intersection; at 0.5 e the whole segment.
  EXPECT_EQ(
      IntersectSegments<2>(p0, p1, {-1, 1.5 * kE}, {1, 1.5 * kE}, 0.0)->kind,
      IntersectionKind::kNone);
  ExpectSegment<2>(
      *IntersectSegments<2>(p0, p1, {-1, 0.5 * kE}, {1, 0.5 * kE}, 0.0), 0.0,
      1.0, p0, p1);
}

TEST(NumericContract, SegmentCallerToleranceAddsToTheBand) {
  // S = 1, band e = 2^-40, tolerance e: the allowance is about 2e (sum),
  // not e (maximum). Gaps 1.5 e meet, 2.5 e do not, for a segment parallel
  // to the plane y = 1 and for two parallel segments; the whole first
  // segment is the common part (both parameters and both points).
  constexpr double kE = 0x1p-40;
  const Hyperplane<2> plane = *MakeHyperplane<2>({0.0, 1.0}, 1.0);
  const double in = 1.0 + (1.5 * kE);
  const double out = 1.0 + (2.5 * kE);
  ExpectSegment<2>(*IntersectSegmentPlane<2>({0, in}, {1, in}, plane, kE), 0.0,
                   1.0, {0, in}, {1, in});
  EXPECT_EQ(IntersectSegmentPlane<2>({0, out}, {1, out}, plane, kE)->kind,
            IntersectionKind::kNone);
  ExpectSegment<2>(
      *IntersectSegments<2>({0, 0}, {1, 0}, {0, 1.5 * kE}, {1, 1.5 * kE}, kE),
      0.0, 1.0, {0, 0}, {1, 0});
  EXPECT_EQ(
      IntersectSegments<2>({0, 0}, {1, 0}, {0, 2.5 * kE}, {1, 2.5 * kE}, kE)
          ->kind,
      IntersectionKind::kNone);
}

}  // namespace
}  // namespace imce
