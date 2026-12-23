// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Intersections of a segment with a hyperplane and of two segments,
 *   in any dimension, with a distance tolerance.
 *
 * Written from the definitions. A segment @f$[p, q]@f$, @f$p \ne q@f$, is
 * parametrised as @f$x(s) = (1 - s) p + s q@f$, @f$s \in [0, 1]@f$ (exact
 * at both ends). A result gives the parameters @f$s@f$ on the first segment
 * of the common part and its end points; a common point has equal begin
 * and end.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_SEGMENT_INTERSECTION_H_
#define IMCE_KERNELS_MESH_SEGMENT_INTERSECTION_H_

#include <cmath>
#include <cstddef>
#include <cstdint>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/mesh/shapes.h"

namespace imce {

/**
 * @brief What two sets have in common.
 * @ingroup imce_kernels
 */
enum class IntersectionKind : std::uint8_t {
  kNone,     ///< Nothing within the tolerance.
  kPoint,    ///< One point.
  kSegment,  ///< A segment of positive length.
};

/**
 * @brief The common part of a segment with a hyperplane or another segment.
 * @tparam Dim The dimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
struct SegmentIntersection {
  IntersectionKind kind = IntersectionKind::kNone;  ///< What is common.
  double begin = 0.0;  ///< Parameter on the first segment where it starts.
  double end = 0.0;    ///< Parameter where it ends (`begin` for a point).
  GeometryPoint<Dim> begin_point{};  ///< The point at `begin`.
  GeometryPoint<Dim> end_point{};    ///< The point at `end`.
};

/**
 * @brief A hyperplane @f$\{x : n \cdot x = c\}@f$ with a unit normal; made
 *   by MakeHyperplane().
 * @tparam Dim The dimension, at least 1.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1)
class Hyperplane {
 public:
  /// @return the unit normal @f$n@f$.
  [[nodiscard]] const GeometryPoint<Dim>& normal() const noexcept {
    return normal_;
  }
  /// @return the offset @f$c@f$.
  [[nodiscard]] double offset() const noexcept { return offset_; }

  /**
   * @brief The signed distance @f$n \cdot x - c@f$.
   * @param[in] x A point.
   * @return The distance, positive on the side @f$n@f$ points to.
   */
  [[nodiscard]] double SignedDistance(
      const GeometryPoint<Dim>& x) const noexcept {
    return internal_kernels_shapes::Dot(normal_, x) - offset_;
  }

 private:
  template <std::size_t D>
    requires(D >= 1)
  friend Result<Hyperplane<D>> MakeHyperplane(const GeometryPoint<D>& normal,
                                              double offset) noexcept;

  Hyperplane(const GeometryPoint<Dim>& normal, double offset) noexcept
      : normal_(normal), offset_(offset) {}

  GeometryPoint<Dim> normal_;
  double offset_;
};

/**
 * @brief The hyperplane @f$\{x : a \cdot x = b\}@f$, stored with
 *   @f$n = a / |a|@f$ and @f$c = b / |a|@f$.
 * @param[in] normal The normal @f$a@f$.
 * @param[in] offset The offset @f$b@f$.
 * @return The hyperplane, or kInvalidArgument for values that are not
 *   finite or a zero normal.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1)
[[nodiscard]] Result<Hyperplane<Dim>> MakeHyperplane(
    const GeometryPoint<Dim>& normal, double offset) noexcept {
  if (!internal_kernels_shapes::Finite(normal) || !std::isfinite(offset)) {
    return Status(ErrorCode::kInvalidArgument, "the plane is not finite");
  }
  const double norm = internal_kernels_shapes::Norm(normal);
  if (norm == 0.0) {
    return Status(ErrorCode::kInvalidArgument, "the normal is zero");
  }
  GeometryPoint<Dim> unit{};
  for (std::size_t k = 0; k < Dim; ++k) {
    unit[k] = normal[k] / norm;
  }
  return Hyperplane<Dim>(unit, offset / norm);
}

namespace internal_kernels_segment_intersection {

/**
 * @brief The point @f$(1 - s) p + s q@f$.
 * @param[in] p The start.
 * @param[in] q The end.
 * @param[in] s The parameter.
 * @return The point, exactly @f$p@f$ at 0 and @f$q@f$ at 1.
 */
template <std::size_t Dim>
[[nodiscard]] inline GeometryPoint<Dim> At(const GeometryPoint<Dim>& p,
                                           const GeometryPoint<Dim>& q,
                                           double s) noexcept {
  GeometryPoint<Dim> x{};
  for (std::size_t k = 0; k < Dim; ++k) {
    x[k] = ((1.0 - s) * p[k]) + (s * q[k]);
  }
  return x;
}

/**
 * @brief Checks a segment and a tolerance.
 * @param[in] p The start.
 * @param[in] q The end.
 * @param[in] tolerance The tolerance.
 * @return OK, or kInvalidArgument for an end that is not finite, equal
 *   ends, a direction that overflows, or a tolerance that is negative or
 *   not finite.
 */
template <std::size_t Dim>
[[nodiscard]] inline Status CheckSegment(const GeometryPoint<Dim>& p,
                                         const GeometryPoint<Dim>& q,
                                         double tolerance) noexcept {
  if (!internal_kernels_shapes::Finite(p) ||
      !internal_kernels_shapes::Finite(q)) {
    return Status(ErrorCode::kInvalidArgument, "an end is not finite");
  }
  const double length =
      internal_kernels_shapes::Norm(internal_kernels_shapes::Subtract(q, p));
  if (length == 0.0 || !std::isfinite(length)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the segment has length zero or overflows");
  }
  if (!std::isfinite(tolerance) || tolerance < 0.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the tolerance is negative or not finite");
  }
  return Status::Ok();
}

/**
 * @brief An intersection of one point or one segment.
 * @param[in] p The start of the first segment.
 * @param[in] q Its end.
 * @param[in] begin The first parameter.
 * @param[in] end The last parameter (equal for a point).
 * @return The result.
 */
template <std::size_t Dim>
[[nodiscard]] inline SegmentIntersection<Dim> Common(
    const GeometryPoint<Dim>& p, const GeometryPoint<Dim>& q, double begin,
    double end) noexcept {
  SegmentIntersection<Dim> r;
  r.kind = (begin == end) ? IntersectionKind::kPoint
                          : IntersectionKind::kSegment;
  r.begin = begin;
  r.end = end;
  r.begin_point = At(p, q, begin);
  r.end_point = At(p, q, end);
  return r;
}

}  // namespace internal_kernels_segment_intersection

/**
 * @brief The intersection of the segment @f$[p, q]@f$ with a hyperplane.
 *
 * With the signed distances @f$d_p@f$ and @f$d_q@f$ of the ends: both
 * within @f$\tau@f$ gives the whole segment; both above @f$\tau@f$ or both
 * below @f$-\tau@f$ gives none; one end within @f$\tau@f$ gives that end
 * (@f$p@f$ when both could); otherwise the ends are strictly on opposite
 * sides and the point is at @f$s = d_p / (d_p - d_q)@f$.
 * @param[in] p The start.
 * @param[in] q The end, @f$q \ne p@f$.
 * @param[in] plane The hyperplane.
 * @param[in] tolerance The distance tolerance @f$\tau \ge 0@f$.
 * @return The intersection, or kInvalidArgument (see the checks of the
 *   segment: an end that is not finite, @f$p = q@f$, a direction that
 *   overflows, or a tolerance that is negative or not finite).
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1)
[[nodiscard]] Result<SegmentIntersection<Dim>> IntersectSegmentPlane(
    const GeometryPoint<Dim>& p, const GeometryPoint<Dim>& q,
    const Hyperplane<Dim>& plane, double tolerance) noexcept {
  namespace in = internal_kernels_segment_intersection;
  if (Status s = in::CheckSegment(p, q, tolerance); !s.ok()) {
    return s;
  }
  const double dp = plane.SignedDistance(p);
  const double dq = plane.SignedDistance(q);
  const bool p_on = std::fabs(dp) <= tolerance;
  const bool q_on = std::fabs(dq) <= tolerance;
  if (p_on && q_on) {
    return in::Common(p, q, 0.0, 1.0);
  }
  if (p_on) {
    return in::Common(p, q, 0.0, 0.0);
  }
  if (q_on) {
    return in::Common(p, q, 1.0, 1.0);
  }
  if ((dp > 0.0) == (dq > 0.0)) {
    return SegmentIntersection<Dim>{};
  }
  const double s = std::fmin(std::fmax(dp / (dp - dq), 0.0), 1.0);
  return in::Common(p, q, s, s);
}

/**
 * @brief The intersection of the segments @f$[p_0, p_1]@f$ and
 *   @f$[q_0, q_1]@f$.
 *
 * With @f$d_1 = p_1 - p_0@f$, @f$d_2 = q_1 - q_0@f$: the segments are
 * parallel when @f$|d_1|^2 |d_2|^2 - (d_1 \cdot d_2)^2 \le
 * 2^{-80} |d_1|^2 |d_2|^2@f$ (the sine of their angle at most about
 * @f$10^{-12}@f$). Parallel segments meet when the distance of @f$q_0@f$
 * to the line of the first is at most @f$\tau@f$: their common part is the
 * overlap @f$[\max(0, s_-), \min(1, s_+)]@f$ of the parameters
 * @f$s_\pm@f$ of the projections of @f$q_0@f$ and @f$q_1@f$, none when the
 * gap exceeds @f$\tau / |d_1|@f$, and one point (the middle of the
 * overlap or gap) when the overlap is at most @f$\tau / |d_1|@f$ long.
 * Otherwise the closest points are found by minimising the distance over
 * both parameters with clamping to @f$[0, 1]@f$ (the unique minimiser for
 * non-parallel segments), and the segments meet in the point of the first
 * segment when their distance is at most @f$\tau@f$.
 * @param[in] p0 The start of the first segment.
 * @param[in] p1 Its end, @f$p_1 \ne p_0@f$.
 * @param[in] q0 The start of the second segment.
 * @param[in] q1 Its end, @f$q_1 \ne q_0@f$.
 * @param[in] tolerance The distance tolerance @f$\tau \ge 0@f$.
 * @return The intersection, with parameters on the first segment, or
 *   kInvalidArgument (as IntersectSegmentPlane(), for either segment).
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1)
[[nodiscard]] Result<SegmentIntersection<Dim>> IntersectSegments(
    const GeometryPoint<Dim>& p0, const GeometryPoint<Dim>& p1,
    const GeometryPoint<Dim>& q0, const GeometryPoint<Dim>& q1,
    double tolerance) noexcept {
  namespace in = internal_kernels_segment_intersection;
  namespace sh = internal_kernels_shapes;
  if (Status s = in::CheckSegment(p0, p1, tolerance); !s.ok()) {
    return s;
  }
  if (Status s = in::CheckSegment(q0, q1, tolerance); !s.ok()) {
    return s;
  }
  const GeometryPoint<Dim> d1 = sh::Subtract(p1, p0);
  const GeometryPoint<Dim> d2 = sh::Subtract(q1, q0);
  const GeometryPoint<Dim> r = sh::Subtract(p0, q0);
  const double a = sh::Dot(d1, d1);
  const double e = sh::Dot(d2, d2);
  const double b = sh::Dot(d1, d2);
  const double c = sh::Dot(d1, r);
  const double f = sh::Dot(d2, r);
  const double denominator = (a * e) - (b * b);
  if (denominator <= 0x1p-80 * a * e) {
    const GeometryPoint<Dim> w0 = sh::Subtract(q0, p0);
    const double s0 = sh::Dot(w0, d1) / a;
    GeometryPoint<Dim> off{};
    for (std::size_t k = 0; k < Dim; ++k) {
      off[k] = w0[k] - (s0 * d1[k]);
    }
    if (sh::Norm(off) > tolerance) {
      return SegmentIntersection<Dim>{};
    }
    const double s1 = sh::Dot(sh::Subtract(q1, p0), d1) / a;
    const double lower = std::fmax(0.0, std::fmin(s0, s1));
    const double upper = std::fmin(1.0, std::fmax(s0, s1));
    const double slack = tolerance / std::sqrt(a);
    if (lower > upper + slack) {
      return SegmentIntersection<Dim>{};
    }
    if (upper - lower <= slack) {
      const double s = std::fmin(std::fmax(0.5 * (lower + upper), 0.0), 1.0);
      return in::Common(p0, p1, s, s);
    }
    return in::Common(p0, p1, lower, upper);
  }
  double s = std::fmin(std::fmax(((b * f) - (c * e)) / denominator, 0.0), 1.0);
  double t = ((b * s) + f) / e;
  if (t < 0.0) {
    t = 0.0;
    s = std::fmin(std::fmax(-c / a, 0.0), 1.0);
  } else if (t > 1.0) {
    t = 1.0;
    s = std::fmin(std::fmax((b - c) / a, 0.0), 1.0);
  }
  const GeometryPoint<Dim> on_first = in::At(p0, p1, s);
  const GeometryPoint<Dim> on_second = in::At(q0, q1, t);
  if (sh::Norm(sh::Subtract(on_first, on_second)) > tolerance) {
    return SegmentIntersection<Dim>{};
  }
  return in::Common(p0, p1, s, s);
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_SEGMENT_INTERSECTION_H_
