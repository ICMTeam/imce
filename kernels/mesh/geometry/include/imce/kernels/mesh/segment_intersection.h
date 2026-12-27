// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Intersection of a segment with a hyperplane and of two segments, in
 *   one to three dimensions.
 *
 * Written from the definitions. The numeric contract of shapes.h applies;
 * @f$S@f$ is the largest magnitude of the numbers of the call (the
 * segments' end points and the hyperplane's normalised offset) and
 * @f$\beta = \tau S@f$ the band.
 *
 * - **Hyperplane.** MakeHyperplane, Hyperplane::normal, offset and
 *   SignedDistance: shape measure 1 (every input is well-shaped). The
 *   stored normal agrees with @f$n / |n|@f$ absolutely and the stored
 *   offset with @f$b / |n|@f$ relative to its magnitude, within @f$\tau@f$;
 *   the signed distance agrees with @f$\hat n \cdot x - \hat b@f$ within
 *   @f$\tau \max(|\hat b|, |x|_\infty)@f$. The refusals of a zero normal
 *   and of an offset beyond kHyperplaneMaxOffset are structural checks of
 *   validity, not numerical degeneracy.
 * - **Segment and hyperplane.** Shape measure: the smaller of the sine
 *   @f$s@f$ of the angle between the segment and the hyperplane,
 *   @f$|\hat n \cdot (q - p)| / |q - p|@f$, taken as 1 when @f$s = 0@f$
 *   (parallel), and the distance margins @f$|d_p| / S@f$ and
 *   @f$|d_q| / S@f$ of the ends, each taken as 1 when it is 0 (an end on
 *   the hyperplane), where @f$d_p, d_q@f$ are the exact signed distances of
 *   the ends; well-shaped when it is at least @f$\theta@f$. So in a
 *   well-shaped input the segment is parallel or its sine is at least
 *   @f$\theta@f$, and each end lies on the hyperplane or at least
 *   @f$\theta S@f$ from it. The decision: the segment is parallel when the
 *   computed @f$|\hat n \cdot (q - p)|@f$ is at most @f$2^{-30} |q - p|@f$
 *   (computed from the direction itself, not from the two distances).
 *   With @f$\tilde d_p, \tilde d_q@f$ the computed distances: a parallel
 *   segment is kSegment when both ends are within @f$\beta@f$ of the
 *   hyperplane, kPoint (that end, exactly) when one is, kNone otherwise; a
 *   non-parallel segment is kPoint at the crossing @f$p + t(q - p)@f$,
 *   @f$t = \tilde d_p / (\tilde d_p - \tilde d_q)@f$, when the computed
 *   distances have strictly opposite signs (replaced by an end point
 *   itself, exactly, when it lies within @f$\beta / 4@f$ of it), and
 *   otherwise kPoint at the end within @f$\beta@f$ of the hyperplane (the
 *   nearer one when both are; exactly), kNone when neither is. So a
 *   segment that meets the hyperplane is never reported as kNone, an end
 *   whose computed distance rounds to zero is a contact, not a reason to
 *   report the whole segment, and kNone is certain when every point of the
 *   segment is farther than @f$\beta@f$ from it (up to rounding, far below
 *   @f$\beta@f$).
 * - **Two segments.** Shape measure: the sine @f$s@f$ of the angle between
 *   them; well-shaped when @f$s \ge \theta@f$ or @f$s = 0@f$ (parallel,
 *   which includes every pair in 1D). Segments that meet are reported as
 *   kPoint or kSegment; segments farther apart than @f$2\beta@f$ as kNone;
 *   in between either. A common part longer than @f$\beta@f$ is kSegment,
 *   one shorter than @f$\beta / 2@f$ is kPoint (in between either; the
 *   length is measured between the end points that bound it, in the given
 *   coordinates); segments that only touch (common part of length 0) are
 *   kPoint. For parallel segments the ends of the common part are end
 *   points of the given segments, exactly; a crossing point within
 *   @f$\beta / 4@f$ of an end point along a segment is that end point,
 *   exactly.
 *
 * The points agree with the exact intersection within @f$\tau S@f$ for
 * well-shaped inputs. The parameters are those of the reported points,
 * clamped to @f$[0, 1]@f$; no separate accuracy is claimed for them. A
 * coordinate outside the domain is reported (kInvalidArgument) before a
 * segment of length zero (kNumerical).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_SEGMENT_INTERSECTION_H_
#define IMCE_KERNELS_MESH_SEGMENT_INTERSECTION_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/mesh/shapes.h"

namespace imce {

/**
 * @brief The largest normalised offset @f$|b| / |n|@f$ of a hyperplane,
 *   @f$2^{152}@f$.
 * @ingroup imce_kernels
 */
inline constexpr double kHyperplaneMaxOffset = 0x1p152;

/**
 * @brief What two sets have in common.
 * @ingroup imce_kernels
 */
enum class IntersectionKind : std::uint8_t {
  kNone,     ///< Nothing.
  kPoint,    ///< One point.
  kSegment,  ///< A segment of positive length.
};

/**
 * @brief The common part of a segment @f$p + t(q - p)@f$, @f$t \in [0,
 *   1]@f$, with a hyperplane or a second segment @f$p' + s(q' - p')@f$.
 * @tparam Dim The dimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
struct SegmentIntersection {
  IntersectionKind kind = IntersectionKind::kNone;  ///< The kind.
  /// The parameters @f$t@f$ of the ends of the common part on the first
  /// segment (equal for kPoint).
  std::array<double, 2> first{};
  /// The parameters @f$s@f$ of the same ends on the second segment (zero
  /// for a hyperplane).
  std::array<double, 2> second{};
  /// The ends of the common part (equal for kPoint).
  std::array<GeometryPoint<Dim>, 2> points{};
};

/**
 * @brief The hyperplane @f$\{x : \hat n \cdot x = \hat b\}@f$, stored with
 *   a unit normal.
 * @tparam Dim The dimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
class Hyperplane {
 public:
  /** @return The unit normal @f$\hat n@f$. */
  [[nodiscard]] const GeometryPoint<Dim>& normal() const noexcept {
    return normal_;
  }
  /** @return The normalised offset @f$\hat b@f$. */
  [[nodiscard]] double offset() const noexcept { return offset_; }

  /**
   * @brief The signed distance @f$\hat n \cdot x - \hat b@f$.
   * @param[in] x The point.
   * @return The distance, or kInvalidArgument.
   */
  [[nodiscard]] Result<double> SignedDistance(
      const GeometryPoint<Dim>& x) const noexcept {
    const Status s = internal_kernels_geometry::CheckPoint(x);
    if (!s.ok()) {
      return s;
    }
    return internal_kernels_geometry::Dot(normal_, x) - offset_;
  }

 private:
  template <std::size_t D>
    requires GeometryDimension<D>
  friend Result<Hyperplane<D>> MakeHyperplane(const GeometryPoint<D>& normal,
                                              double offset) noexcept;

  GeometryPoint<Dim> normal_{};
  double offset_ = 0.0;
};

/**
 * @brief Makes the hyperplane @f$n \cdot x = b@f$.
 * @param[in] normal The normal @f$n@f$, nonzero.
 * @param[in] offset The offset @f$b@f$.
 * @return The hyperplane, or kInvalidArgument for a number outside the
 *   domain, a zero normal or @f$|b| / |n|@f$ beyond kHyperplaneMaxOffset.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<Hyperplane<Dim>> MakeHyperplane(
    const GeometryPoint<Dim>& normal, double offset) noexcept {
  namespace g = internal_kernels_geometry;
  if (!g::InDomain(normal) || !InGeometryDomain(offset)) {
    return g::OutOfDomain("the normal or the offset is outside the domain");
  }
  const double n = g::Norm(normal);
  if (n == 0.0) {
    return Status(ErrorCode::kInvalidArgument, "the normal is zero");
  }
  Hyperplane<Dim> h;
  h.normal_ = g::Scale(normal, 1.0 / n);
  h.offset_ = offset / n;
  if (std::fabs(h.offset_) > kHyperplaneMaxOffset) {
    return Status(ErrorCode::kInvalidArgument,
                  "the normalised offset is beyond kHyperplaneMaxOffset");
  }
  return h;
}

namespace internal_kernels_geometry {

/**
 * @brief The sine below which two directions are taken as parallel,
 *   @f$2^{-30}@f$ (inside the ill-shaped range).
 */
inline constexpr double kParallelSegments = 0x1p-30;

/**
 * @brief Checks the end points of a segment.
 * @param[in] p The first end.
 * @param[in] q The second end.
 * @return OK; kInvalidArgument outside the domain; kNumerical when
 *   @f$p = q@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline Status CheckSegment(const GeometryPoint<Dim>& p,
                                         const GeometryPoint<Dim>& q) noexcept {
  if (!InDomain(p) || !InDomain(q)) {
    return OutOfDomain("an end point coordinate is outside the domain");
  }
  if (p == q) {
    return Degenerate("the segment has length zero");
  }
  return Status::Ok();
}

/**
 * @brief The norm of the component of @f$w@f$ orthogonal to @f$d@f$, times
 *   @f$|d|@f$: @f$|w \times d|@f$ (2D: the scalar cross product; 1D: 0).
 * @param[in] w The vector.
 * @param[in] d The direction.
 * @return @f$|w \times d|@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline double CrossNorm(const GeometryPoint<Dim>& w,
                                      const GeometryPoint<Dim>& d) noexcept {
  if constexpr (Dim == 1) {
    return 0.0;
  } else if constexpr (Dim == 2) {
    return std::fabs((w[0] * d[1]) - (w[1] * d[0]));
  } else {
    return Norm(Cross(w, d));
  }
}

/**
 * @brief The parameter of a point's projection on the line @f$p + t d@f$.
 * @param[in] x The point.
 * @param[in] p The base point.
 * @param[in] d The direction.
 * @param[in] dd @f$d \cdot d@f$.
 * @return @f$(x - p) \cdot d / (d \cdot d)@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline double Parameter(const GeometryPoint<Dim>& x,
                                      const GeometryPoint<Dim>& p,
                                      const GeometryPoint<Dim>& d,
                                      double dd) noexcept {
  return Dot(Sub(x, p), d) / dd;
}

}  // namespace internal_kernels_geometry

/**
 * @brief The intersection of the segment from @f$p@f$ to @f$q@f$ with a
 *   hyperplane (see the file description).
 * @param[in] p The first end.
 * @param[in] q The second end.
 * @param[in] plane The hyperplane.
 * @return The intersection; kInvalidArgument for a coordinate outside the
 *   domain; kNumerical for @f$p = q@f$.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<SegmentIntersection<Dim>> IntersectSegmentPlane(
    const GeometryPoint<Dim>& p, const GeometryPoint<Dim>& q,
    const Hyperplane<Dim>& plane) noexcept {
  namespace g = internal_kernels_geometry;
  const Status s = g::CheckSegment(p, q);
  if (!s.ok()) {
    return s;
  }
  const double scale =
      std::max({g::MaxAbs(p), g::MaxAbs(q), std::fabs(plane.offset())});
  const double band = kGeometryTolerance * scale;
  const double dp = g::Dot(plane.normal(), p) - plane.offset();
  const double dq = g::Dot(plane.normal(), q) - plane.offset();
  const bool on_p = std::fabs(dp) <= band;
  const bool on_q = std::fabs(dq) <= band;
  const GeometryPoint<Dim> d = g::Sub(q, p);
  // Parallelism from the direction itself: the difference of two rounded
  // distances carries the rounding of the end points' coordinates, far above
  // the segment's own normal component when the segment is short.
  const bool parallel =
      std::fabs(g::Dot(plane.normal(), d)) <= g::kParallelSegments * g::Norm(d);
  const bool opposite = (dp < 0.0 && dq > 0.0) || (dp > 0.0 && dq < 0.0);
  SegmentIntersection<Dim> r;
  const auto end = [&r, &p, &q](bool first_end) {
    r.kind = IntersectionKind::kPoint;
    r.first = first_end ? std::array<double, 2>{0.0, 0.0}
                        : std::array<double, 2>{1.0, 1.0};
    r.points = first_end ? std::array<GeometryPoint<Dim>, 2>{p, p}
                         : std::array<GeometryPoint<Dim>, 2>{q, q};
  };
  if (parallel) {
    if (on_p && on_q) {
      r.kind = IntersectionKind::kSegment;
      r.first = {0.0, 1.0};
      r.points = {p, q};
    } else if (on_p || on_q) {
      end(on_p);
    }
  } else if (opposite) {
    const double t = std::clamp(dp / (dp - dq), 0.0, 1.0);
    GeometryPoint<Dim> x{};
    for (std::size_t k = 0; k < Dim; ++k) {
      x[k] = p[k] + (t * d[k]);
    }
    if (g::MaxAbs(g::Sub(x, p)) <= band / 4) {
      end(true);
    } else if (g::MaxAbs(g::Sub(x, q)) <= band / 4) {
      end(false);
    } else {
      r.kind = IntersectionKind::kPoint;
      r.first = {t, t};
      r.points = {x, x};
    }
  } else if (on_p || on_q) {
    end(on_p && (!on_q || std::fabs(dp) <= std::fabs(dq)));
  }
  return r;
}

namespace internal_kernels_geometry {

/**
 * @brief Two segments with their directions and lengths, and the band.
 */
template <std::size_t Dim>
struct SegmentPair {
  GeometryPoint<Dim> p1{};  ///< The first end of the first segment.
  GeometryPoint<Dim> q1{};  ///< The second end of the first segment.
  GeometryPoint<Dim> p2{};  ///< The first end of the second segment.
  GeometryPoint<Dim> q2{};  ///< The second end of the second segment.
  GeometryPoint<Dim> d1{};  ///< @f$q_1 - p_1@f$.
  GeometryPoint<Dim> d2{};  ///< @f$q_2 - p_2@f$.
  double dd1 = 0.0;         ///< @f$|d_1|^2@f$.
  double dd2 = 0.0;         ///< @f$|d_2|^2@f$.
  double l1 = 0.0;          ///< @f$|d_1|@f$.
  double l2 = 0.0;          ///< @f$|d_2|@f$.
  double band = 0.0;        ///< @f$\tau S@f$.
};

/**
 * @brief The intersection of two parallel segments: the distance of the
 *   second line from the first, then the overlap of the parameter
 *   intervals on the first segment; each end of the common part is an end
 *   point of one of the segments.
 * @param[in] g The segments.
 * @return The intersection.
 */
template <std::size_t Dim>
[[nodiscard]] SegmentIntersection<Dim> ParallelSegments(
    const SegmentPair<Dim>& g) noexcept {
  SegmentIntersection<Dim> r;
  const double dist = std::max(CrossNorm(Sub(g.p2, g.p1), g.d1),
                               CrossNorm(Sub(g.q2, g.p1), g.d1)) /
                      g.l1;
  if (dist > g.band / 2) {
    return r;
  }
  const double ta = Parameter(g.p2, g.p1, g.d1, g.dd1);
  const double tb = Parameter(g.q2, g.p1, g.d1, g.dd1);
  const bool a_low = ta <= tb;
  const double lo2 = std::min(ta, tb);
  const double hi2 = std::max(ta, tb);
  const double lo = std::max(0.0, lo2);
  const double hi = std::min(1.0, hi2);
  if ((lo - hi) * g.l1 > g.band / 2) {
    return r;
  }
  const GeometryPoint<Dim>& second_low = a_low ? g.p2 : g.q2;
  const GeometryPoint<Dim>& second_high = a_low ? g.q2 : g.p2;
  const GeometryPoint<Dim> lo_point = lo2 > 0.0 ? second_low : g.p1;
  const GeometryPoint<Dim> hi_point = hi2 < 1.0 ? second_high : g.q1;
  const auto second = [&g](const GeometryPoint<Dim>& x) {
    return std::clamp(Parameter(x, g.p2, g.d2, g.dd2), 0.0, 1.0);
  };
  // Decide on the length between the bounding end points themselves, not
  // on rounded parameters; 3/4 of the band separates the two documented
  // ranges (above the band, below half of it) by far more than rounding.
  if (Norm(Sub(hi_point, lo_point)) > 0.75 * g.band) {
    r.kind = IntersectionKind::kSegment;
    r.first = {lo, hi};
    r.points = {lo_point, hi_point};
    r.second = {second(lo_point), second(hi_point)};
  } else {
    const double t = std::min(lo, 1.0);
    r.kind = IntersectionKind::kPoint;
    r.first = {t, t};
    r.points = {lo_point, lo_point};
    r.second = {second(lo_point), second(lo_point)};
  }
  return r;
}

/**
 * @brief The intersection of two crossing (non-parallel) segments in 2D or
 *   3D from the parameters of the closest points of their lines.
 * @param[in] g The segments.
 * @return The intersection.
 */
template <std::size_t Dim>
[[nodiscard]] SegmentIntersection<Dim> CrossingSegments(
    const SegmentPair<Dim>& g) noexcept {
  SegmentIntersection<Dim> r;
  const GeometryPoint<Dim> w = Sub(g.p2, g.p1);
  double t = 0.0;
  double u = 0.0;
  if constexpr (Dim == 2) {
    const double den = (g.d1[0] * g.d2[1]) - (g.d1[1] * g.d2[0]);
    t = ((w[0] * g.d2[1]) - (w[1] * g.d2[0])) / den;
    u = ((w[0] * g.d1[1]) - (w[1] * g.d1[0])) / den;
  } else if constexpr (Dim == 3) {
    const GeometryPoint<3> n = Cross(g.d1, g.d2);
    const double nn = Dot(n, n);
    if (std::fabs(Dot(w, n)) / std::sqrt(nn) > g.band / 2) {
      return r;  // Skew lines farther apart than half the band.
    }
    t = Dot(Cross(w, g.d2), n) / nn;
    u = Dot(Cross(w, g.d1), n) / nn;
  }
  const double e1 = g.band / (4.0 * g.l1);
  const double e2 = g.band / (4.0 * g.l2);
  if (t < -e1 || t > 1.0 + e1 || u < -e2 || u > 1.0 + e2) {
    return r;
  }
  GeometryPoint<Dim> x{};
  if (t <= e1) {
    x = g.p1;
  } else if (t >= 1.0 - e1) {
    x = g.q1;
  } else if (u <= e2) {
    x = g.p2;
  } else if (u >= 1.0 - e2) {
    x = g.q2;
  } else {
    for (std::size_t k = 0; k < Dim; ++k) {
      x[k] = g.p1[k] + (t * g.d1[k]);
    }
  }
  t = std::clamp(t, 0.0, 1.0);
  u = std::clamp(u, 0.0, 1.0);
  r.kind = IntersectionKind::kPoint;
  r.first = {t, t};
  r.second = {u, u};
  r.points = {x, x};
  return r;
}

}  // namespace internal_kernels_geometry

/**
 * @brief The intersection of the segment from @f$p_1@f$ to @f$q_1@f$ with
 *   the segment from @f$p_2@f$ to @f$q_2@f$ (see the file description).
 * @param[in] p1 The first end of the first segment.
 * @param[in] q1 The second end of the first segment.
 * @param[in] p2 The first end of the second segment.
 * @param[in] q2 The second end of the second segment.
 * @return The intersection; kInvalidArgument for a coordinate outside the
 *   domain; kNumerical for a segment of length zero.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<SegmentIntersection<Dim>> IntersectSegments(
    const GeometryPoint<Dim>& p1, const GeometryPoint<Dim>& q1,
    const GeometryPoint<Dim>& p2, const GeometryPoint<Dim>& q2) noexcept {
  namespace g = internal_kernels_geometry;
  if (!g::InDomain(p2) || !g::InDomain(q2)) {
    return g::OutOfDomain("an end point coordinate is outside the domain");
  }
  Status s = g::CheckSegment(p1, q1);
  if (s.ok()) {
    s = g::CheckSegment(p2, q2);
  }
  if (!s.ok()) {
    return s;
  }
  g::SegmentPair<Dim> pair;
  pair.p1 = p1;
  pair.q1 = q1;
  pair.p2 = p2;
  pair.q2 = q2;
  pair.band = kGeometryTolerance * std::max({g::MaxAbs(p1), g::MaxAbs(q1),
                                             g::MaxAbs(p2), g::MaxAbs(q2)});
  pair.d1 = g::Sub(q1, p1);
  pair.d2 = g::Sub(q2, p2);
  pair.dd1 = g::Dot(pair.d1, pair.d1);
  pair.dd2 = g::Dot(pair.d2, pair.d2);
  pair.l1 = std::sqrt(pair.dd1);
  pair.l2 = std::sqrt(pair.dd2);
  const double sine = g::CrossNorm(pair.d1, pair.d2) / pair.l1 / pair.l2;
  if (sine <= g::kParallelSegments) {
    return g::ParallelSegments(pair);
  }
  return g::CrossingSegments(pair);
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_SEGMENT_INTERSECTION_H_
