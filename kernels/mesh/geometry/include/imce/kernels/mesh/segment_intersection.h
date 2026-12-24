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
 *
 * Distances are compared with the band of the numeric contract (see
 * shapes.h), the caller's tolerance @f$\tau@f$ plus
 * @f$\delta = \epsilon S@f$, @f$\epsilon@f$ = kGeometryTolerance and
 * @f$S@f$ the largest absolute coordinate of the segment ends (and the
 * absolute offset of a hyperplane): @f$\tau' = \tau + \delta@f$. A segment
 * of length at most @f$\delta@f$ is degenerate and refused. The parallel
 * test (a sine of at most @f$\epsilon@f$) and the parallel case use unit
 * directions and length parameters; the general case uses the differences
 * of the ends, each scaled by a power of two, and 2x2 determinants with a
 * fused multiply-add (see Skew()). Every input number is in the domain of
 * the numeric contract, so that no distance, difference or product formed
 * overflows; an unrestricted line parameter far outside @f$[0, 1]@f$ may
 * round to an infinity, which is treated as outside @f$[0, 1]@f$.
 *
 * The result of two segments that are not parallel is backward stable,
 * not exact: a common point @f$x(s)@f$ is a point of the first segment
 * whose computed distance from a point of the second is at most
 * @f$\tau'@f$. Rounding the data moves the crossing of two lines at an
 * angle @f$\theta@f$ by about the rounding divided by @f$\theta@f$, and a
 * segment much shorter than the allowance lies within it as a whole, so
 * @f$s@f$ is the parameter of the exact crossing only for well-conditioned
 * data (and exactly for a shared end, see IntersectSegments()).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_SEGMENT_INTERSECTION_H_
#define IMCE_KERNELS_MESH_SEGMENT_INTERSECTION_H_

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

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
 * @tparam Dim The dimension, from 1 to kGeometryMaxDimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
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
   * @return The distance, positive on the side @f$n@f$ points to, or
   *   kInvalidArgument for a point outside the domain.
   */
  [[nodiscard]] Result<double> SignedDistance(
      const GeometryPoint<Dim>& x) const noexcept {
    if (!internal_kernels_shapes::InDomain(x)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    return internal_kernels_shapes::Dot(normal_, x) - offset_;
  }

 private:
  template <std::size_t D>
    requires(D >= 1 && D <= kGeometryMaxDimension)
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
 *
 * The division scales by the largest component of the normal first.
 * @param[in] normal The normal @f$a@f$.
 * @param[in] offset The offset @f$b@f$.
 * @return The hyperplane, or kInvalidArgument for a value outside the
 *   domain, a zero normal or a normalised offset beyond
 *   kGeometryMaxMagnitude in magnitude.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
[[nodiscard]] Result<Hyperplane<Dim>> MakeHyperplane(
    const GeometryPoint<Dim>& normal, double offset) noexcept {
  if (!internal_kernels_shapes::InDomain(normal) ||
      !internal_kernels_shapes::InDomain(offset)) {
    return internal_kernels_shapes::OutsideDomain();
  }
  GeometryPoint<Dim> unit{};
  double unit_offset = 0.0;
  if (!internal_kernels_shapes::Normalise(normal, offset, unit, unit_offset) ||
      !(std::fabs(unit_offset) <= kGeometryMaxMagnitude)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the normal is zero or the normalised offset is beyond "
                  "kGeometryMaxMagnitude");
  }
  return Hyperplane<Dim>(unit, unit_offset);
}

namespace internal_kernels_segment_intersection {

/// The relative band @f$\epsilon@f$ of the distances.
inline constexpr double kAllowance = kGeometryTolerance;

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
 * @brief Checks the ends of a segment and a tolerance.
 * @param[in] p The start.
 * @param[in] q The end.
 * @param[in] tolerance The tolerance.
 * @return OK, or kInvalidArgument for an end outside the domain or a
 *   tolerance that is negative or outside the domain.
 */
template <std::size_t Dim>
[[nodiscard]] inline Status CheckSegment(const GeometryPoint<Dim>& p,
                                         const GeometryPoint<Dim>& q,
                                         double tolerance) noexcept {
  if (!internal_kernels_shapes::InDomain(p) ||
      !internal_kernels_shapes::InDomain(q)) {
    return internal_kernels_shapes::OutsideDomain();
  }
  if (!internal_kernels_shapes::InDomain(tolerance) || tolerance < 0.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the tolerance is negative or outside the domain");
  }
  return Status::Ok();
}

/**
 * @brief Checks that a segment is longer than the band
 *   @f$\delta = \epsilon S@f$.
 * @param[in] p The start.
 * @param[in] q The end.
 * @param[in] scale @f$S@f$.
 * @return OK, or kInvalidArgument for a degenerate segment.
 */
template <std::size_t Dim>
[[nodiscard]] inline Status CheckLength(const GeometryPoint<Dim>& p,
                                        const GeometryPoint<Dim>& q,
                                        double scale) noexcept {
  const double length =
      internal_kernels_shapes::Norm(internal_kernels_shapes::Subtract(q, p));
  if (!(length > kAllowance * scale)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the segment is degenerate (not longer than the band)");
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
  r.kind =
      (begin == end) ? IntersectionKind::kPoint : IntersectionKind::kSegment;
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
 * within @f$\tau'@f$ gives the whole segment; both above @f$\tau'@f$ or
 * both below @f$-\tau'@f$ gives none; one end within @f$\tau'@f$ gives that
 * end; otherwise the ends are on opposite sides and the point is at
 * @f$s = d_p / (d_p - d_q)@f$.
 * @param[in] p The start.
 * @param[in] q The end, @f$|q - p| > \delta@f$.
 * @param[in] plane The hyperplane.
 * @param[in] tolerance The distance tolerance @f$\tau \ge 0@f$.
 * @return The intersection, or kInvalidArgument for an end or a tolerance
 *   outside the domain, a negative tolerance, or a degenerate segment.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
[[nodiscard]] Result<SegmentIntersection<Dim>> IntersectSegmentPlane(
    const GeometryPoint<Dim>& p, const GeometryPoint<Dim>& q,
    const Hyperplane<Dim>& plane, double tolerance) noexcept {
  namespace in = internal_kernels_segment_intersection;
  namespace sh = internal_kernels_shapes;
  if (Status s = in::CheckSegment(p, q, tolerance); !s.ok()) {
    return s;
  }
  const double scale = std::fmax(std::fmax(sh::MaxAbs(p), sh::MaxAbs(q)),
                                 std::fabs(plane.offset()));
  if (Status s = in::CheckLength(p, q, scale); !s.ok()) {
    return s;
  }
  const double allowed = tolerance + (in::kAllowance * scale);
  const double dp = *plane.SignedDistance(p);
  const double dq = *plane.SignedDistance(q);
  const bool p_on = std::fabs(dp) <= allowed;
  const bool q_on = std::fabs(dq) <= allowed;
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

namespace internal_kernels_segment_intersection {

/// Two segments in unit-direction form.
template <std::size_t Dim>
struct SegmentPair {
  GeometryPoint<Dim> p0{};  ///< Start of the first segment.
  GeometryPoint<Dim> p1{};  ///< End of the first segment.
  GeometryPoint<Dim> q0{};  ///< Start of the second segment.
  GeometryPoint<Dim> q1{};  ///< End of the second segment.
  GeometryPoint<Dim> u1{};  ///< Unit direction of the first.
  GeometryPoint<Dim> u2{};  ///< Unit direction of the second.
  GeometryPoint<Dim> r{};   ///< @f$p_0 - q_0@f$.
  double length1 = 0.0;     ///< Length of the first.
  double allowed = 0.0;     ///< @f$\tau'@f$.
};

/**
 * @brief The determinant @f$a d - c b@f$ of the columns @f$(a, b)@f$ and
 *   @f$(c, d)@f$ with a fused multiply-add for the rounding error of one
 *   product (Kahan's algorithm): within a few units in the last place of
 *   the exact value.
 * @param[in] a Top left.
 * @param[in] b Bottom left.
 * @param[in] c Top right.
 * @param[in] d Bottom right.
 * @return The determinant.
 */
[[nodiscard]] inline double Determinant(double a, double b, double c,
                                        double d) noexcept {
  const double cb = c * b;
  const double error = std::fma(-c, b, cb);  // cb - c b exactly
  return std::fma(a, d, -cb) + error;
}

/**
 * @brief A vector times a power of two that brings its largest component
 *   into @f$[1/2, 1)@f$ (exact).
 * @param[in] v The vector.
 * @param[out] e The exponent: the result is @f$2^{-e} v@f$ (0 for a zero
 *   vector).
 * @return The scaled vector.
 */
template <std::size_t Dim>
[[nodiscard]] inline GeometryPoint<Dim> ScaledByPowerOfTwo(
    const GeometryPoint<Dim>& v, int& e) noexcept {
  e = 0;
  static_cast<void>(std::frexp(internal_kernels_shapes::MaxAbs(v), &e));
  GeometryPoint<Dim> w{};
  for (std::size_t k = 0; k < Dim; ++k) {
    w[k] = std::ldexp(v[k], -e);
  }
  return w;
}

/**
 * @brief The inner product @f$\langle a \wedge b, c \wedge d \rangle =
 *   \sum_{i<j} (a_i b_j - a_j b_i)(c_i d_j - c_j d_i)@f$ of two wedge
 *   products, from their components, each by Determinant() (no
 *   cancellation of dot products or of the products in a component).
 * @param[in] a The first factor of the first product.
 * @param[in] b The second factor of the first product.
 * @param[in] c The first factor of the second product.
 * @param[in] d The second factor of the second product.
 * @return The inner product.
 */
template <std::size_t Dim>
[[nodiscard]] inline double WedgeDot(const GeometryPoint<Dim>& a,
                                     const GeometryPoint<Dim>& b,
                                     const GeometryPoint<Dim>& c,
                                     const GeometryPoint<Dim>& d) noexcept {
  double sum = 0.0;
  for (std::size_t i = 0; i < Dim; ++i) {
    for (std::size_t j = i + 1; j < Dim; ++j) {
      sum += Determinant(a[i], b[i], a[j], b[j]) *
             Determinant(c[i], d[i], c[j], d[j]);
    }
  }
  return sum;
}

/**
 * @brief The squared sine of the angle of two unit vectors, by Lagrange's
 *   identity @f$\sum_{i<j} (a_i b_j - a_j b_i)^2@f$ (no cancellation of
 *   @f$1 - \cos^2@f$).
 * @param[in] a The first unit vector.
 * @param[in] b The second unit vector.
 * @return The squared sine.
 */
template <std::size_t Dim>
[[nodiscard]] inline double SineSquared(const GeometryPoint<Dim>& a,
                                        const GeometryPoint<Dim>& b) noexcept {
  return WedgeDot(a, b, a, b);
}

/**
 * @brief The distance from the point at parameter @f$\sigma@f$ of the first
 *   segment to the second segment (the projection clamped to it), a convex
 *   function of @f$\sigma@f$.
 * @param[in] g The segments.
 * @param[in] sigma The parameter.
 * @return The distance.
 */
template <std::size_t Dim>
[[nodiscard]] double DistanceToSecond(const SegmentPair<Dim>& g,
                                      double sigma) noexcept {
  namespace sh = internal_kernels_shapes;
  const GeometryPoint<Dim> x = At(g.p0, g.p1, sigma);
  const GeometryPoint<Dim> d = sh::Subtract(g.q1, g.q0);
  const double t = std::fmin(
      std::fmax(sh::Dot(sh::Subtract(x, g.q0), d) / sh::Dot(d, d), 0.0), 1.0);
  return sh::Norm(sh::Subtract(x, At(g.q0, g.q1, t)));
}

/**
 * @brief The parallel case. The parameters of the first segment whose
 *   points are within @f$\tau'@f$ of the second form an interval (the
 *   distance is convex): its least point is found by ternary search and
 *   its ends by bisection, an end of the segment being taken exactly when
 *   it is within @f$\tau'@f$. The common part is that interval cut to the
 *   overlap of the projections of the second segment onto the first's
 *   line, so that collinear overlaps keep their exact ends; when they do
 *   not meet, the point of least distance (an end of the first segment
 *   when it is as near).
 * @param[in] g The segments.
 * @return The intersection.
 */
template <std::size_t Dim>
[[nodiscard]] SegmentIntersection<Dim> Parallel(
    const SegmentPair<Dim>& g) noexcept {
  namespace sh = internal_kernels_shapes;
  const auto f = [&g](double sigma) { return DistanceToSecond(g, sigma); };
  double low = 0.0;
  double high = 1.0;
  for (int i = 0; i < 200 && high - low > 0.0; ++i) {
    const double a = low + ((high - low) / 3.0);
    const double b = high - ((high - low) / 3.0);
    if (!(a < b)) {
      break;
    }
    if (f(a) <= f(b)) {
      high = b;
    } else {
      low = a;
    }
  }
  double best = 0.5 * (low + high);
  double best_distance = f(best);
  for (const double end : {0.0, 1.0}) {
    const double d = f(end);
    if (d <= best_distance) {
      best = end;
      best_distance = d;
    }
  }
  if (best_distance > g.allowed) {
    return SegmentIntersection<Dim>{};
  }
  // The ends of {sigma : f(sigma) <= allowed}, by bisection towards best.
  const auto edge = [&](double outer) {
    if (f(outer) <= g.allowed) {
      return outer;
    }
    double in = best;
    double out = outer;
    for (int i = 0; i < 200; ++i) {
      const double mid = 0.5 * (in + out);
      if (mid == in || mid == out) {
        break;
      }
      (f(mid) <= g.allowed ? in : out) = mid;
    }
    return in;
  };
  const double first = edge(0.0);
  const double last = edge(1.0);
  // The overlap of the projections, in unit parameters.
  const double c0 = -sh::Dot(g.u1, g.r) / g.length1;  // (q0 - p0) . u1 / L
  const double c1 = sh::Dot(sh::Subtract(g.q1, g.p0), g.u1) / g.length1;
  const double begin = std::fmax(first, std::fmin(c0, c1));
  const double end = std::fmin(last, std::fmax(c0, c1));
  if (begin <= end) {
    return Common(g.p0, g.p1, begin, end);
  }
  return Common(g.p0, g.p1, best, best);
}

/**
 * @brief The general case: the nearest pair of points. With
 *   @f$d_1 = p_1 - p_0@f$, @f$d_2 = q_1 - q_0@f$ and @f$w = q_0 - p_0@f$,
 *   each scaled by its own power of two, the lines' nearest pair has unit
 *   parameters @f$\sigma = \langle w \wedge d_2, d_1 \wedge d_2 \rangle /
 *   |d_1 \wedge d_2|^2@f$ and @f$\tau = \langle w \wedge d_1, d_1 \wedge
 *   d_2 \rangle / |d_1 \wedge d_2|^2@f$, from wedge components computed by
 *   Determinant(), so that neither nearly opposite nor nearly equal
 *   directions cancel. When it lies outside @f$[0, 1]^2@f$, the nearest
 *   pair is the nearest of the four edge minimisers (one parameter at an
 *   end, the other the clamped projection), the distance being convex. The
 *   segments meet in its point of the first segment when the pair is
 *   within @f$\tau'@f$.
 * @param[in] g The segments.
 * @return The intersection.
 */
template <std::size_t Dim>
[[nodiscard]] SegmentIntersection<Dim> Skew(
    const SegmentPair<Dim>& g) noexcept {
  namespace sh = internal_kernels_shapes;
  int ew = 0;
  int e1 = 0;
  int e2 = 0;
  const GeometryPoint<Dim> w = ScaledByPowerOfTwo(sh::Subtract(g.q0, g.p0), ew);
  const GeometryPoint<Dim> d1 =
      ScaledByPowerOfTwo(sh::Subtract(g.p1, g.p0), e1);
  const GeometryPoint<Dim> d2 =
      ScaledByPowerOfTwo(sh::Subtract(g.q1, g.q0), e2);
  const double area2 = WedgeDot(d1, d2, d1, d2);
  double s = std::ldexp(WedgeDot(w, d2, d1, d2) / area2, ew - e1);
  double t = std::ldexp(WedgeDot(w, d1, d1, d2) / area2, ew - e2);
  const auto distance = [&g](double sigma, double tau) {
    return sh::Norm(sh::Subtract(At(g.p0, g.p1, sigma), At(g.q0, g.q1, tau)));
  };
  const bool inside = s >= 0.0 && s <= 1.0 && t >= 0.0 && t <= 1.0;
  if (!inside) {
    // The clamped unit parameter of the projection of x onto a direction
    // d = 2^e d_scaled: (x . d) / |d|^2.
    const auto project = [](const GeometryPoint<Dim>& x,
                            const GeometryPoint<Dim>& d, int e) {
      const double p = std::ldexp(sh::Dot(x, d) / sh::Dot(d, d), -e);
      return std::fmin(std::fmax(p, 0.0), 1.0);
    };
    const std::array<std::array<double, 2>, 4> candidates{{
        {0.0, project(sh::Subtract(g.p0, g.q0), d2, e2)},
        {1.0, project(sh::Subtract(g.p1, g.q0), d2, e2)},
        {project(sh::Subtract(g.q0, g.p0), d1, e1), 0.0},
        {project(sh::Subtract(g.q1, g.p0), d1, e1), 1.0},
    }};
    double best = std::numeric_limits<double>::infinity();
    for (const auto& candidate : candidates) {
      const double d = distance(candidate[0], candidate[1]);
      if (d < best) {
        best = d;
        s = candidate[0];
        t = candidate[1];
      }
    }
  }
  if (distance(s, t) > g.allowed) {
    return SegmentIntersection<Dim>{};
  }
  return Common(g.p0, g.p1, s, s);
}

}  // namespace internal_kernels_segment_intersection

/**
 * @brief The intersection of the segments @f$[p_0, p_1]@f$ and
 *   @f$[q_0, q_1]@f$.
 *
 * With unit directions @f$u_1, u_2@f$, the segments are parallel when the
 * squared sine of their angle (Lagrange's identity) is at most
 * @f$\epsilon^2 = 2^{-80}@f$. Parallel segments whose projections onto the
 * first's line overlap meet when @f$q_0@f$ is within @f$\tau'@f$ of that line:
 * the common part is the overlap (a point when it has length zero). When the
 * projections are disjoint, they meet in the end of the first segment
 * when the nearest ends are within @f$\tau'@f$. Otherwise the nearest pair
 * of points (see Skew()) is found, and the segments meet in its point of
 * the first segment when it is within @f$\tau'@f$; an end of the first
 * segment equal to an end of the second is returned as that end
 * (parameter 0 or 1) without computation.
 * @param[in] p0 The start of the first segment.
 * @param[in] p1 Its end, @f$|p_1 - p_0| > \delta@f$.
 * @param[in] q0 The start of the second segment.
 * @param[in] q1 Its end, @f$|q_1 - q_0| > \delta@f$.
 * @param[in] tolerance The distance tolerance @f$\tau \ge 0@f$.
 * @return The intersection, with parameters on the first segment, or
 *   kInvalidArgument for an end or a tolerance outside the domain, a
 *   negative tolerance, or a degenerate segment.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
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
  const double scale = std::fmax(std::fmax(sh::MaxAbs(p0), sh::MaxAbs(p1)),
                                 std::fmax(sh::MaxAbs(q0), sh::MaxAbs(q1)));
  if (Status s = in::CheckLength(p0, p1, scale); !s.ok()) {
    return s;
  }
  if (Status s = in::CheckLength(q0, q1, scale); !s.ok()) {
    return s;
  }
  in::SegmentPair<Dim> g{p0, p1, q0, q1};
  g.r = sh::Subtract(p0, q0);
  double unused = 0.0;
  const GeometryPoint<Dim> d1 = sh::Subtract(p1, p0);
  const GeometryPoint<Dim> d2 = sh::Subtract(q1, q0);
  static_cast<void>(sh::Normalise(d1, 0.0, g.u1, unused));
  static_cast<void>(sh::Normalise(d2, 0.0, g.u2, unused));
  g.length1 = sh::Norm(d1);
  g.allowed = tolerance + (in::kAllowance * scale);
  const double sine2 = in::SineSquared(g.u1, g.u2);
  if (sine2 <= in::kAllowance * in::kAllowance) {
    return in::Parallel(g);
  }
  for (const double s : {0.0, 1.0}) {
    const GeometryPoint<Dim>& end = (s == 0.0) ? p0 : p1;
    if (end == q0 || end == q1) {
      return in::Common(p0, p1, s, s);
    }
  }
  return in::Skew(g);
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_SEGMENT_INTERSECTION_H_
