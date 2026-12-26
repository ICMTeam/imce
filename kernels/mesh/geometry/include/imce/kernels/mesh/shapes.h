// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Geometric shapes in any dimension: orthotopes, simplices, balls and
 *   spheres with their measure, normals, coordinate maps and point
 *   classification.
 *
 * Written from the definitions. A shape of dimension @f$D \ge 1@f$ lives in
 * @f$\mathbb{R}^D@f$; points are GeometryPoint values (host scalars). Each
 * shape is a value type made by a factory that checks its data and returns
 * kInvalidArgument for data that does not define the shape.
 *
 * Numeric contract (acceptance A2 of CTX-K-GEOMETRY), for every function
 * of shapes.h, polytope.h and segment_intersection.h:
 *
 * - **Domain.** Every input number (coordinate, offset, radius, angle,
 *   tolerance, normal component) is finite and either zero or of magnitude
 *   in [kGeometryMinMagnitude, kGeometryMaxMagnitude] =
 *   @f$[2^{-500}, 2^{500}]@f$. A function given any other number refuses
 *   it with kInvalidArgument.
 * - **Dimension.** @f$1 \le D \le@f$ kGeometryMaxDimension = 16 (a
 *   compile-time constraint), so that the rounding of a sum of @f$D@f$
 *   terms, at most @f$D\, 2^{-53}@f$ times the sum of their magnitudes
 *   (@f$2^{-49} S@f$), stays well inside the band below.
 * - **Predicates.** Point classification, intersection, parallelism, the
 *   centre of a radial map on a facet, degenerate simplices and segments,
 *   and flat polytopes and the vertices of a polytope in its measure
 *   are decided with one relative tolerance, kGeometryTolerance
 *   @f$\epsilon = 2^{-40}@f$, scaled by the largest input magnitude
 *   @f$S@f$ of the call (the stored data of the shape and the points
 *   passed; unit normals are directions and do not count). A configuration
 *   within the band is reported as on the boundary, intersecting, parallel
 *   or degenerate instead of being resolved.
 * - **Accuracy.** Every other result is backward stable, not exact: it is
 *   the exact result for inputs each perturbed by at most
 *   GeometryBackwardError() @f$= (D + 1)^2\, 2^{-49}@f$ times @f$S@f$
 *   (@f$16 (D + 1)^2@f$ units in the last place of @f$S@f$). No
 *   extended-precision arithmetic is used; orthogonal (Householder)
 *   factorisations replace elimination, and a fused multiply-add recovers
 *   a product's rounding where a function documents it.
 *
 * Point classification compares a level function @f$s(x)@f$ of the shape,
 * negative inside, zero on the boundary and positive outside, with the
 * band @f$\tau + \epsilon S@f$ for a caller's tolerance @f$\tau \ge 0@f$:
 * kInside for @f$s < -(\tau + \epsilon S)@f$, kOutside for
 * @f$s > \tau + \epsilon S@f$ and kBoundary otherwise. Each shape
 * documents its @f$s@f$ and its @f$S@f$; for the polytopal shapes @f$s@f$ is
 * the largest signed distance to a facet hyperplane, for balls and spheres
 * the distance to the centre minus the radius.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_SHAPES_H_
#define IMCE_KERNELS_MESH_SHAPES_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <utility>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief A point (or vector) of @f$\mathbb{R}^{Dim}@f$.
 * @tparam Dim The dimension, from 1 to kGeometryMaxDimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
using GeometryPoint = std::array<double, Dim>;

/**
 * @brief Where a point lies relative to a shape, as decided by the shape's
 *   level function and a tolerance (see the file description).
 * @ingroup imce_kernels
 */
enum class PointLocation : std::uint8_t {
  kInside,    ///< The level function is below @f$-(\tau + \epsilon S)@f$.
  kBoundary,  ///< The level function is within @f$\tau + \epsilon S@f$ of zero.
  kOutside,   ///< The level function is above @f$\tau + \epsilon S@f$.
};

/**
 * @brief The largest magnitude of an input number the geometry accepts,
 *   @f$2^{500}@f$ (see the numeric contract in the file description).
 * @ingroup imce_kernels
 */
inline constexpr double kGeometryMaxMagnitude = 0x1p500;

/**
 * @brief The smallest magnitude of a nonzero input number the geometry
 *   accepts, @f$2^{-500}@f$.
 * @ingroup imce_kernels
 */
inline constexpr double kGeometryMinMagnitude = 0x1p-500;

/**
 * @brief The relative tolerance @f$\epsilon = 2^{-40}@f$ of every predicate,
 *   scaled by the largest input magnitude of the call.
 * @ingroup imce_kernels
 */
inline constexpr double kGeometryTolerance = 0x1p-40;

/**
 * @brief The largest dimension of the geometry, 16: within it the rounding
 *   of a dot product or norm of input numbers, at most about
 *   @f$D^{3/2} u S \le 2^{-47} S@f$, stays far inside the predicate band
 *   @f$\epsilon S@f$.
 * @ingroup imce_kernels
 */
inline constexpr std::size_t kGeometryMaxDimension = 16;

/**
 * @brief The documented relative backward error of the results that are not
 *   predicates: @f$(D + 1)^2\, 2^{-49}@f$.
 * @param[in] dim The dimension @f$D@f$.
 * @return The bound, relative to the largest input magnitude of the call.
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr double GeometryBackwardError(std::size_t dim) noexcept {
  const auto n = static_cast<double>(dim + 1);
  return n * n * 0x1p-49;
}

namespace internal_kernels_shapes {

/**
 * @brief The dot product of two vectors, summed in index order.
 * @param[in] a The first vector.
 * @param[in] b The second vector.
 * @return @f$\sum_k a_k b_k@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline double Dot(const GeometryPoint<Dim>& a,
                                const GeometryPoint<Dim>& b) noexcept {
  double sum = 0.0;
  for (std::size_t k = 0; k < Dim; ++k) {
    sum += a[k] * b[k];
  }
  return sum;
}

/**
 * @brief The Euclidean norm of a vector, scaled by its largest component so
 *   that it neither overflows nor underflows to zero for a nonzero vector.
 * @param[in] v The vector.
 * @return @f$\|v\|_2@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline double Norm(const GeometryPoint<Dim>& v) noexcept {
  double scale = 0.0;
  for (const double c : v) {
    scale = std::fmax(scale, std::fabs(c));
  }
  if (scale == 0.0 || !std::isfinite(scale)) {
    return scale;
  }
  double sum = 0.0;
  for (const double c : v) {
    const double r = c / scale;
    sum += r * r;
  }
  return scale * std::sqrt(sum);
}

/**
 * @brief The largest absolute component of a vector.
 * @param[in] v The vector.
 * @return @f$\max_k |v_k|@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline double MaxAbs(const GeometryPoint<Dim>& v) noexcept {
  double m = 0.0;
  for (const double c : v) {
    m = std::fmax(m, std::fabs(c));
  }
  return m;
}

/**
 * @brief Divides a value by @f$N 2^e@f$ with @f$N \in [1/2, \sqrt{D})@f$.
 *   For @f$e \le 0@f$ by @f$2^e@f$ first (exact unless the quotient
 *   overflows). For @f$e > 0@f$ and a value below @f$2^{1022}@f$ in
 *   magnitude by @f$N@f$ first (finite) and then by @f$2^e@f$, so that a
 *   small value does not underflow before the division (the quotient is
 *   then smaller still); otherwise by @f$2^e@f$ first (exact, as the value
 *   is at least @f$2^{1022}@f$ and @f$e \le 1024@f$).
 * @param[in] x The value.
 * @param[in] norm @f$N@f$.
 * @param[in] e The exponent.
 * @return The quotient (correctly rounded up to a second rounding of a
 *   subnormal result, which no data in the domain produces; infinite only
 *   when the quotient is beyond the range).
 */
[[nodiscard]] inline double DivideScaled(double x, double norm,
                                         int e) noexcept {
  const bool divide_first = e > 0 && std::fabs(x) < 0x1p1022;
  return divide_first ? std::ldexp(x / norm, -e) : std::ldexp(x, -e) / norm;
}

/**
 * @brief Divides a vector and an offset by the norm of the vector. The
 *   norm is @f$N 2^e@f$ with @f$N@f$ the norm of the vector scaled exactly
 *   by @f$2^{-e}@f$, the power of two that brings its largest component
 *   into @f$[1/2, 1)@f$; each quotient is then formed by DivideScaled().
 * @param[in] v The vector, finite.
 * @param[in] offset The offset, finite.
 * @param[out] unit @f$v / |v|@f$; unchanged on failure.
 * @param[out] unit_offset The offset divided by @f$|v|@f$; unchanged on
 *   failure.
 * @return False for a zero vector or a quotient that is not finite.
 */
template <std::size_t Dim>
[[nodiscard]] inline bool Normalise(const GeometryPoint<Dim>& v, double offset,
                                    GeometryPoint<Dim>& unit,
                                    double& unit_offset) noexcept {
  const double scale = MaxAbs(v);
  if (scale == 0.0) {
    return false;
  }
  int e = 0;
  static_cast<void>(std::frexp(scale, &e));
  GeometryPoint<Dim> w{};
  for (std::size_t k = 0; k < Dim; ++k) {
    w[k] = std::ldexp(v[k], -e);  // only for the norm
  }
  const double norm = Norm(w);  // in [1/2, sqrt(Dim))
  const double quotient = DivideScaled(offset, norm, e);
  if (!std::isfinite(quotient)) {
    return false;
  }
  for (std::size_t k = 0; k < Dim; ++k) {
    unit[k] = DivideScaled(v[k], norm, e);
  }
  unit_offset = quotient;
  return true;
}

/**
 * @brief A product kept as a mantissa and a power of two, so that factors
 *   of very different magnitudes do not overflow or underflow in between.
 */
struct ScaledProduct {
  double mantissa = 1.0;      ///< In @f$[1/2, 1)@f$ in magnitude, or 0.
  std::int64_t exponent = 0;  ///< The power of two.

  /**
   * @brief Multiplies by a finite factor.
   * @param[in] factor The factor.
   */
  void Multiply(double factor) noexcept {
    int factor_exponent = 0;
    int product_exponent = 0;
    const double m = std::frexp(factor, &factor_exponent);
    mantissa = std::frexp(mantissa * m, &product_exponent);
    exponent += factor_exponent + product_exponent;
  }

  /// @return the product as a double (infinity or 0 when out of range; 0
  /// whenever a factor was 0).
  [[nodiscard]] double Value() const noexcept {
    if (mantissa == 0.0) {
      return mantissa;
    }
    if (exponent > 4096) {
      return std::copysign(std::numeric_limits<double>::infinity(), mantissa);
    }
    if (exponent < -4096) {
      return std::copysign(0.0, mantissa);
    }
    return std::ldexp(mantissa, static_cast<int>(exponent));
  }

  /// @return @f$\log_2@f$ of the magnitude (minus infinity for 0).
  [[nodiscard]] double Log2() const noexcept {
    return std::log2(std::fabs(mantissa)) + static_cast<double>(exponent);
  }
};

/**
 * @brief The difference of two points.
 * @param[in] a The first point.
 * @param[in] b The second point.
 * @return @f$a - b@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline GeometryPoint<Dim> Subtract(
    const GeometryPoint<Dim>& a, const GeometryPoint<Dim>& b) noexcept {
  GeometryPoint<Dim> d{};
  for (std::size_t k = 0; k < Dim; ++k) {
    d[k] = a[k] - b[k];
  }
  return d;
}

/**
 * @brief Whether every component of a point is finite.
 * @param[in] p The point.
 * @return True when no component is infinite or NaN.
 */
template <std::size_t Dim>
[[nodiscard]] inline bool Finite(const GeometryPoint<Dim>& p) noexcept {
  return std::ranges::all_of(p, [](double c) { return std::isfinite(c); });
}

/**
 * @brief Whether a number is in the domain: finite and zero or of magnitude
 *   in [kGeometryMinMagnitude, kGeometryMaxMagnitude].
 * @param[in] c The number.
 * @return True when the number is in the domain.
 */
[[nodiscard]] inline bool InDomain(double c) noexcept {
  const double a = std::fabs(c);
  return c == 0.0 || (a >= kGeometryMinMagnitude && a <= kGeometryMaxMagnitude);
}

/**
 * @brief Whether every component of a point is in the domain.
 * @param[in] p The point.
 * @return True when every component is in the domain.
 */
template <std::size_t Dim>
[[nodiscard]] inline bool InDomain(const GeometryPoint<Dim>& p) noexcept {
  return std::ranges::all_of(p, [](double c) { return InDomain(c); });
}

/**
 * @brief The status of a point outside the domain.
 * @return kInvalidArgument.
 */
[[nodiscard]] inline Status OutsideDomain() noexcept {
  return Status(ErrorCode::kInvalidArgument,
                "a coordinate is not finite, or not zero and outside "
                "[kGeometryMinMagnitude, kGeometryMaxMagnitude]");
}

/**
 * @brief The predicate band @f$\tau + \epsilon S@f$.
 * @param[in] tolerance The caller's tolerance @f$\tau@f$.
 * @param[in] scale The largest input magnitude @f$S@f$ of the call.
 * @return The band.
 */
[[nodiscard]] inline double Band(double tolerance, double scale) noexcept {
  return tolerance + (kGeometryTolerance * scale);
}

/**
 * @brief Classifies a level-function value with a band.
 * @param[in] level The level function at the point.
 * @param[in] band The band @f$\tau + \epsilon S@f$.
 * @return The location.
 */
[[nodiscard]] inline PointLocation FromLevel(double level,
                                             double band) noexcept {
  if (level < -band) {
    return PointLocation::kInside;
  }
  if (level > band) {
    return PointLocation::kOutside;
  }
  return PointLocation::kBoundary;
}

/**
 * @brief Checks the arguments of a classification.
 * @param[in] x The point.
 * @param[in] tolerance The tolerance.
 * @return OK, or kInvalidArgument for a point outside the domain or a
 *   tolerance that is negative or outside the domain.
 */
template <std::size_t Dim>
[[nodiscard]] inline Status CheckClassify(const GeometryPoint<Dim>& x,
                                          double tolerance) noexcept {
  if (!InDomain(x)) {
    return OutsideDomain();
  }
  if (!InDomain(tolerance) || tolerance < 0.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the tolerance is negative or outside the domain");
  }
  return Status::Ok();
}

/**
 * @brief The Householder QR factorisation @f$A P = Q R@f$ of a matrix of
 *   `Rows` rows and at most `Rows` columns, stored by columns, with optional
 *   column pivoting (the column of largest remaining norm first). Each
 *   reflection is @f$H = I - \beta v v^T@f$; @f$Q = H_0 H_1 \cdots@f$. Its
 *   backward error has no growth factor: the computed @f$R@f$ is exact for
 *   a matrix within a small multiple of @f$\mathrm{Rows}^{3/2} u \|A\|@f$.
 *   The caller scales the matrix by a power of two to entries of order 1,
 *   so that no square underflows or overflows.
 */
template <std::size_t Rows>
struct Qr {
  std::array<GeometryPoint<Rows>, Rows> r{};  ///< Columns: @f$R@f$ on and
                                              ///< above the diagonal.
  std::array<GeometryPoint<Rows>, Rows> v{};  ///< Reflection vectors.
  std::array<double, Rows> beta{};            ///< Their @f$\beta@f$ (0: none).
  std::array<std::size_t, Rows> column{};     ///< Column @f$k@f$ of
                                              ///< @f$A P@f$ is `column[k]`.
  std::size_t cols = 0;                       ///< The number of columns.
  int reflections = 0;  ///< Reflections applied: @f$\det Q = (-1)^n@f$.
};

/**
 * @brief Factorises a matrix by Householder reflections.
 * @param[in] a The columns.
 * @param[in] cols The number of columns, at most Rows.
 * @param[in] pivot Whether to pivot columns by their remaining norms.
 * @return The factorisation.
 */
template <std::size_t Rows>
[[nodiscard]] inline Qr<Rows> Factorise(
    const std::array<GeometryPoint<Rows>, Rows>& a, std::size_t cols,
    bool pivot) noexcept {
  Qr<Rows> qr;
  qr.r = a;
  qr.cols = cols;
  for (std::size_t k = 0; k < cols; ++k) {
    qr.column[k] = k;
  }
  // The norm of rows k.. of a column.
  const auto tail_norm = [](const GeometryPoint<Rows>& c, std::size_t k) {
    GeometryPoint<Rows> t{};
    for (std::size_t i = k; i < Rows; ++i) {
      t[i] = c[i];
    }
    return Norm(t);
  };
  for (std::size_t k = 0; k < cols && k < Rows; ++k) {
    if (pivot) {
      std::size_t best = k;
      double best_norm = tail_norm(qr.r[k], k);
      for (std::size_t j = k + 1; j < cols; ++j) {
        const double n = tail_norm(qr.r[j], k);
        if (n > best_norm) {
          best = j;
          best_norm = n;
        }
      }
      std::swap(qr.r[k], qr.r[best]);
      std::swap(qr.column[k], qr.column[best]);
    }
    GeometryPoint<Rows>& x = qr.r[k];
    const double norm = tail_norm(x, k);
    if (norm == 0.0) {
      continue;  // beta = 0: no reflection, a zero diagonal
    }
    const double alpha = -std::copysign(norm, x[k]);
    GeometryPoint<Rows> v{};
    for (std::size_t i = k; i < Rows; ++i) {
      v[i] = x[i];
    }
    v[k] = x[k] - alpha;  // x_k + sign(x_k) |x|: no cancellation
    const double beta = 1.0 / (norm * (norm + std::fabs(x[k])));
    qr.v[k] = v;
    qr.beta[k] = beta;
    ++qr.reflections;
    for (std::size_t i = k; i < Rows; ++i) {
      x[i] = 0.0;
    }
    x[k] = alpha;
    for (std::size_t j = k + 1; j < cols; ++j) {
      GeometryPoint<Rows>& c = qr.r[j];
      double dot = 0.0;
      for (std::size_t i = k; i < Rows; ++i) {
        dot += v[i] * c[i];
      }
      const double f = beta * dot;
      for (std::size_t i = k; i < Rows; ++i) {
        c[i] -= f * v[i];
      }
    }
  }
  return qr;
}

/**
 * @brief Applies @f$Q^T@f$ to a vector.
 * @param[in] qr The factorisation.
 * @param[in] b The vector.
 * @return @f$Q^T b@f$.
 */
template <std::size_t Rows>
[[nodiscard]] inline GeometryPoint<Rows> ApplyQt(
    const Qr<Rows>& qr, GeometryPoint<Rows> b) noexcept {
  for (std::size_t k = 0; k < qr.cols && k < Rows; ++k) {
    if (qr.beta[k] == 0.0) {
      continue;
    }
    double dot = 0.0;
    for (std::size_t i = k; i < Rows; ++i) {
      dot += qr.v[k][i] * b[i];
    }
    const double f = qr.beta[k] * dot;
    for (std::size_t i = k; i < Rows; ++i) {
      b[i] -= f * qr.v[k][i];
    }
  }
  return b;
}

/**
 * @brief Applies @f$Q@f$ to a vector.
 * @param[in] qr The factorisation.
 * @param[in] b The vector.
 * @return @f$Q b@f$.
 */
template <std::size_t Rows>
[[nodiscard]] inline GeometryPoint<Rows> ApplyQ(
    const Qr<Rows>& qr, GeometryPoint<Rows> b) noexcept {
  for (std::size_t k = std::min(qr.cols, Rows); k-- > 0;) {
    if (qr.beta[k] == 0.0) {
      continue;
    }
    double dot = 0.0;
    for (std::size_t i = k; i < Rows; ++i) {
      dot += qr.v[k][i] * b[i];
    }
    const double f = qr.beta[k] * dot;
    for (std::size_t i = k; i < Rows; ++i) {
      b[i] -= f * qr.v[k][i];
    }
  }
  return b;
}

/**
 * @brief Solves @f$A x = b@f$ for a square, unpivoted factorisation with a
 *   nonzero diagonal.
 * @param[in] qr The factorisation of @f$A@f$ (Rows columns, no pivoting).
 * @param[in] b The right-hand side.
 * @return @f$x = R^{-1} Q^T b@f$.
 */
template <std::size_t Rows>
[[nodiscard]] inline GeometryPoint<Rows> Solve(
    const Qr<Rows>& qr, const GeometryPoint<Rows>& b) noexcept {
  GeometryPoint<Rows> y = ApplyQt(qr, b);
  GeometryPoint<Rows> x{};
  for (std::size_t i = Rows; i-- > 0;) {
    double sum = y[i];
    for (std::size_t k = i + 1; k < Rows; ++k) {
      sum -= qr.r[k][i] * x[k];
    }
    x[i] = sum / qr.r[i][i];
  }
  return x;
}

/**
 * @brief The least magnitude of the first `count` diagonal entries of
 *   @f$R@f$.
 * @param[in] qr The factorisation.
 * @param[in] count The number of entries, at most the number of columns.
 * @return @f$\min_{k < \mathrm{count}} |R_{kk}|@f$ (infinity for none).
 */
template <std::size_t Rows>
[[nodiscard]] inline double LeastPivot(const Qr<Rows>& qr,
                                       std::size_t count) noexcept {
  double least = std::numeric_limits<double>::infinity();
  for (std::size_t k = 0; k < count; ++k) {
    least = std::fmin(least, std::fabs(qr.r[k][k]));
  }
  return least;
}

/**
 * @brief The power of two @f$2^e@f$ that brings a positive magnitude into
 *   @f$[1/2, 1)@f$, as its exponent: @f$m = f 2^e@f$, @f$f \in [1/2, 1)@f$.
 * @param[in] m The magnitude (0 gives 0).
 * @return @f$e@f$.
 */
[[nodiscard]] inline int ExponentOf(double m) noexcept {
  int e = 0;
  static_cast<void>(std::frexp(m, &e));
  return e;
}

/**
 * @brief The unit vector @f$(x - c) / |x - c|@f$, normalised with scaling.
 * @param[in] x The point.
 * @param[in] centre The centre @f$c@f$.
 * @return The vector, or kInvalidArgument for a point outside the domain
 *   or @f$x = c@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline Result<GeometryPoint<Dim>> RadialNormal(
    const GeometryPoint<Dim>& x, const GeometryPoint<Dim>& centre) noexcept {
  if (!InDomain(x)) {
    return OutsideDomain();
  }
  const GeometryPoint<Dim> d = Subtract(x, centre);
  GeometryPoint<Dim> unit{};
  double unused = 0.0;
  if (!Normalise(d, 0.0, unit, unused)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the normal at the centre is not defined");
  }
  return unit;
}

/**
 * @brief The volume of the unit ball in @f$n@f$ dimensions,
 *   @f$\pi^{n/2} / \Gamma(n/2 + 1)@f$, as a scaled product: @f$n@f$ factors
 *   @f$\sqrt\pi@f$ divided by the factors of @f$\Gamma(n/2 + 1)@f$
 *   (@f$k@f$ for @f$k \le n/2@f$ when @f$n@f$ is even; @f$k + 1/2@f$ for
 *   @f$k < n/2@f$ and @f$\sqrt\pi / 2@f$ when @f$n@f$ is odd).
 * @param[in] n The dimension.
 * @return The coefficient.
 */
[[nodiscard]] inline ScaledProduct UnitBallVolume(std::size_t n) noexcept {
  ScaledProduct c;
  const double root_pi = std::sqrt(std::numbers::pi);
  for (std::size_t k = 0; k < n; ++k) {
    c.Multiply(root_pi);
  }
  if (n % 2 == 0) {
    for (std::size_t k = 2; k <= n / 2; ++k) {
      c.Multiply(1.0 / static_cast<double>(k));
    }
  } else {
    c.Multiply(2.0 / root_pi);
    for (std::size_t k = 1; k <= (n - 1) / 2; ++k) {
      c.Multiply(1.0 / (static_cast<double>(k) + 0.5));
    }
  }
  return c;
}

/**
 * @brief @f$K r^p@f$ with every factor accumulated as a mantissa and a
 *   power of two, so that only a result beyond the range of doubles
 *   overflows or underflows.
 * @param[in] constant @f$K@f$ as a scaled product.
 * @param[in] radius @f$r > 0@f$.
 * @param[in] power @f$p@f$.
 * @return The product, rounded.
 */
[[nodiscard]] inline double ScaledPower(ScaledProduct constant, double radius,
                                        std::size_t power) noexcept {
  for (std::size_t k = 0; k < power; ++k) {
    constant.Multiply(radius);
  }
  return constant.Value();
}

}  // namespace internal_kernels_shapes

/**
 * @brief An orthotope (axis-aligned box)
 *   @f$\prod_k [\ell_k, u_k]@f$ with @f$\ell_k < u_k@f$; made by
 *   MakeOrthotope().
 *
 * Facet @f$2k@f$ is @f$x_k = \ell_k@f$ with outward normal @f$-e_k@f$ and
 * facet @f$2k + 1@f$ is @f$x_k = u_k@f$ with normal @f$+e_k@f$. The
 * coordinate map takes the reference cube @f$[0, 1]^D@f$ affinely onto the
 * box. The level function is
 * @f$s(x) = \max_k \max(\ell_k - x_k, x_k - u_k)@f$, the signed distance
 * inside and the largest axis distance outside; @f$S@f$ is the largest
 * magnitude of the corners and the point.
 * @tparam Dim The dimension, from 1 to kGeometryMaxDimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
class Orthotope {
 public:
  /// @return the lower corner @f$\ell@f$.
  [[nodiscard]] const GeometryPoint<Dim>& lower() const noexcept {
    return lower_;
  }
  /// @return the upper corner @f$u@f$.
  [[nodiscard]] const GeometryPoint<Dim>& upper() const noexcept {
    return upper_;
  }
  /// @return the number of facets, @f$2D@f$.
  [[nodiscard]] static constexpr std::size_t facet_count() noexcept {
    return 2 * Dim;
  }

  /// @return the volume @f$\prod_k (u_k - \ell_k)@f$, accumulated as a
  /// mantissa and a power of two (so only a volume beyond the range of
  /// doubles overflows or underflows) and rounded.
  [[nodiscard]] double Measure() const noexcept {
    internal_kernels_shapes::ScaledProduct volume;
    for (std::size_t k = 0; k < Dim; ++k) {
      volume.Multiply(upper_[k] - lower_[k]);
    }
    return volume.Value();
  }

  /**
   * @brief The outward unit normal of a facet.
   * @param[in] facet The facet, @f$0 \le f < 2D@f$ (checked: another value
   *   is refused).
   * @return @f$-e_k@f$ for @f$f = 2k@f$ and @f$+e_k@f$ for @f$f = 2k + 1@f$,
   *   or kIndex.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> FacetNormal(
      std::size_t facet) const noexcept {
    if (facet >= facet_count()) {
      return Status(ErrorCode::kIndex, "the facet index is outside the box");
    }
    GeometryPoint<Dim> n{};
    n[facet / 2] = (facet % 2 == 0) ? -1.0 : 1.0;
    return n;
  }

  /**
   * @brief The coordinate map @f$x_k = (1 - \xi_k) \ell_k + \xi_k u_k@f$
   *   from the reference cube; exact at the corners of the cube.
   * @param[in] xi Reference coordinates (any values in the domain; the
   *   cube is @f$[0, 1]^D@f$).
   * @return The point @f$x@f$, or kInvalidArgument for coordinates outside
   *   the domain.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Map(
      const GeometryPoint<Dim>& xi) const noexcept {
    if (!internal_kernels_shapes::InDomain(xi)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    GeometryPoint<Dim> x{};
    for (std::size_t k = 0; k < Dim; ++k) {
      x[k] = ((1.0 - xi[k]) * lower_[k]) + (xi[k] * upper_[k]);
    }
    return x;
  }

  /**
   * @brief The inverse map @f$\xi_k = (x_k - \ell_k) / (u_k - \ell_k)@f$.
   * @param[in] x A point.
   * @return Its reference coordinates, or kInvalidArgument for a point
   *   outside the domain.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Inverse(
      const GeometryPoint<Dim>& x) const noexcept {
    if (!internal_kernels_shapes::InDomain(x)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    GeometryPoint<Dim> xi{};
    for (std::size_t k = 0; k < Dim; ++k) {
      xi[k] = (x[k] - lower_[k]) / (upper_[k] - lower_[k]);
    }
    return xi;
  }

  /**
   * @brief The level function @f$s(x)@f$ (see the class description).
   * @param[in] x A point.
   * @return @f$s(x)@f$, or kInvalidArgument for a point outside the domain.
   */
  [[nodiscard]] Result<double> Level(
      const GeometryPoint<Dim>& x) const noexcept {
    if (!internal_kernels_shapes::InDomain(x)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    return LevelOf(x);
  }

  /**
   * @brief Classifies a point by Level() and the band
   *   @f$\tau + \epsilon S@f$ (see the file description).
   * @param[in] x The point.
   * @param[in] tolerance The tolerance @f$\tau \ge 0@f$.
   * @return The location, or kInvalidArgument for a point outside the
   *   domain or a tolerance that is negative or outside the domain.
   */
  [[nodiscard]] Result<PointLocation> Classify(
      const GeometryPoint<Dim>& x, double tolerance) const noexcept {
    if (Status s = internal_kernels_shapes::CheckClassify(x, tolerance);
        !s.ok()) {
      return s;
    }
    return internal_kernels_shapes::FromLevel(
        LevelOf(x),
        internal_kernels_shapes::Band(
            tolerance, std::fmax(scale_, internal_kernels_shapes::MaxAbs(x))));
  }

 private:
  template <std::size_t D>
    requires(D >= 1 && D <= kGeometryMaxDimension)
  friend Result<Orthotope<D>> MakeOrthotope(
      const GeometryPoint<D>& lower, const GeometryPoint<D>& upper) noexcept;

  Orthotope(const GeometryPoint<Dim>& lower,
            const GeometryPoint<Dim>& upper) noexcept
      : lower_(lower),
        upper_(upper),
        scale_(std::fmax(internal_kernels_shapes::MaxAbs(lower),
                         internal_kernels_shapes::MaxAbs(upper))) {}

  // The level function of a point in the domain.
  [[nodiscard]] double LevelOf(const GeometryPoint<Dim>& x) const noexcept {
    double level = -std::numeric_limits<double>::infinity();
    for (std::size_t k = 0; k < Dim; ++k) {
      level = std::fmax(level, std::fmax(lower_[k] - x[k], x[k] - upper_[k]));
    }
    return level;
  }

  GeometryPoint<Dim> lower_;
  GeometryPoint<Dim> upper_;
  double scale_;  // The largest magnitude of the corners.
};

/**
 * @brief The orthotope @f$\prod_k [\ell_k, u_k]@f$.
 * @param[in] lower The lower corner @f$\ell@f$.
 * @param[in] upper The upper corner @f$u@f$.
 * @return The orthotope, or kInvalidArgument for a corner coordinate
 *   outside the domain or @f$u_k \le \ell_k@f$ for some @f$k@f$.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
[[nodiscard]] Result<Orthotope<Dim>> MakeOrthotope(
    const GeometryPoint<Dim>& lower, const GeometryPoint<Dim>& upper) noexcept {
  if (!internal_kernels_shapes::InDomain(lower) ||
      !internal_kernels_shapes::InDomain(upper)) {
    return internal_kernels_shapes::OutsideDomain();
  }
  for (std::size_t k = 0; k < Dim; ++k) {
    if (!(lower[k] < upper[k])) {
      return Status(ErrorCode::kInvalidArgument,
                    "an upper bound is not above its lower bound");
    }
  }
  return Orthotope<Dim>(lower, upper);
}

/**
 * @brief A nondegenerate simplex with vertices @f$v_0, \dots, v_D@f$; made
 *   by MakeSimplex().
 *
 * The coordinate map takes the reference simplex
 * @f$\{\xi \ge 0, \sum_k \xi_k \le 1\}@f$ affinely onto it,
 * @f$x = v_0 + J \xi@f$ with column @f$k@f$ of @f$J@f$ equal to
 * @f$v_{k+1} - v_0@f$; the barycentric coordinates are
 * @f$\lambda_0 = 1 - \sum_k \xi_k@f$ and @f$\lambda_{k+1} = \xi_k@f$.
 * Facet @f$i@f$ is the facet opposite @f$v_i@f$. Its outward unit normal
 * @f$n_i@f$ is computed from the facet's own vertices: the last column of
 * the Householder factor @f$Q@f$ of its edges @f$v_j - v_{j_0}@f$
 * (@f$j \ne i@f$), orthogonal to them up to rounding whatever the shape of
 * the rest of the simplex, oriented away from @f$v_i@f$. Its offset
 * @f$c_i@f$ is the mean of @f$n_i \cdot v_j@f$ over its vertices. The level
 * function is @f$s(x) = \max_i (n_i \cdot x - c_i)@f$, the largest signed
 * distance to a facet hyperplane; @f$S@f$ is the largest magnitude of the
 * vertices and the point. The inverse map, the determinant and the measure
 * use the Householder factorisation of @f$J@f$ (scaled by a power of two).
 * @tparam Dim The dimension, at least 1 and at most kGeometryMaxDimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
class Simplex {
 public:
  /// The vertices of a simplex.
  using Vertices = std::array<GeometryPoint<Dim>, Dim + 1>;

  /// @return the vertices @f$v_0, \dots, v_D@f$.
  [[nodiscard]] const Vertices& vertices() const noexcept { return vertices_; }
  /// @return the number of facets, @f$D + 1@f$.
  [[nodiscard]] static constexpr std::size_t facet_count() noexcept {
    return Dim + 1;
  }
  /// @return @f$\det J@f$, positive for a positively oriented simplex
  /// (the signed product of the diagonal of @f$R@f$, accumulated as a
  /// mantissa and a power of two; infinite only beyond the range of
  /// doubles).
  [[nodiscard]] double Determinant() const noexcept {
    return determinant_.Value();
  }

  /// @return the volume @f$|\det J| / D!@f$, accumulated as Determinant()
  /// and rounded.
  [[nodiscard]] double Measure() const noexcept {
    internal_kernels_shapes::ScaledProduct volume = determinant_;
    volume.mantissa = std::fabs(volume.mantissa);
    for (std::size_t k = 2; k <= Dim; ++k) {
      volume.Multiply(1.0 / static_cast<double>(k));
    }
    return volume.Value();
  }

  /**
   * @brief The outward unit normal of a facet.
   * @param[in] facet The facet @f$i@f$, opposite @f$v_i@f$,
   *   @f$0 \le i \le D@f$ (checked).
   * @return @f$n_i@f$, or kIndex.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> FacetNormal(
      std::size_t facet) const noexcept {
    if (facet >= facet_count()) {
      return Status(ErrorCode::kIndex,
                    "the facet index is outside the simplex");
    }
    return normals_[facet];
  }

  /**
   * @brief The offset of a facet hyperplane @f$n_i \cdot x = c_i@f$.
   * @param[in] facet The facet @f$0 \le i \le D@f$ (checked).
   * @return @f$c_i@f$, or kIndex.
   */
  [[nodiscard]] Result<double> FacetOffset(std::size_t facet) const noexcept {
    if (facet >= facet_count()) {
      return Status(ErrorCode::kIndex,
                    "the facet index is outside the simplex");
    }
    return offsets_[facet];
  }

  /**
   * @brief The coordinate map @f$x = v_0 + J \xi@f$, evaluated as
   *   @f$\lambda_0 v_0 + \sum_k \xi_k v_{k+1}@f$ with
   *   @f$\lambda_0 = 1 - \sum_k \xi_k@f$, so that it returns each vertex
   *   exactly at its reference vertex (0 and the unit vectors).
   * @param[in] xi Reference coordinates.
   * @return The point, or kInvalidArgument for coordinates outside the
   *   domain.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Map(
      const GeometryPoint<Dim>& xi) const noexcept {
    if (!internal_kernels_shapes::InDomain(xi)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    double lambda0 = 1.0;
    for (const double c : xi) {
      lambda0 -= c;
    }
    GeometryPoint<Dim> x{};
    for (std::size_t k = 0; k < Dim; ++k) {
      x[k] = lambda0 * vertices_[0][k];
      for (std::size_t j = 0; j < Dim; ++j) {
        x[k] += xi[j] * vertices_[j + 1][k];
      }
    }
    return x;
  }

  /**
   * @brief The inverse map @f$\xi = J^{-1} (x - v_0)@f$, by the Householder
   *   factorisation of @f$J@f$.
   * @param[in] x A point.
   * @return Its reference coordinates, or kInvalidArgument for a point
   *   outside the domain.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Inverse(
      const GeometryPoint<Dim>& x) const noexcept {
    if (!internal_kernels_shapes::InDomain(x)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    GeometryPoint<Dim> b = internal_kernels_shapes::Subtract(x, vertices_[0]);
    for (double& c : b) {
      c = std::ldexp(c, -exponent_);  // J = 2^e J'
    }
    return internal_kernels_shapes::Solve(qr_, b);
  }

  /**
   * @brief The barycentric coordinates of a point.
   * @param[in] x A point.
   * @return @f$(\lambda_0, \dots, \lambda_D)@f$ from Inverse(), or
   *   kInvalidArgument for a point outside the domain.
   */
  [[nodiscard]] Result<std::array<double, Dim + 1>> Barycentric(
      const GeometryPoint<Dim>& x) const noexcept {
    Result<GeometryPoint<Dim>> inverse = Inverse(x);
    if (!inverse.ok()) {
      return inverse.status();
    }
    const GeometryPoint<Dim>& xi = *inverse;
    std::array<double, Dim + 1> lambda{};
    double sum = 0.0;
    for (std::size_t k = 0; k < Dim; ++k) {
      lambda[k + 1] = xi[k];
      sum += xi[k];
    }
    lambda[0] = 1.0 - sum;
    return lambda;
  }

  /**
   * @brief The level function @f$s(x)@f$ (see the class description).
   * @param[in] x A point.
   * @return @f$s(x)@f$, or kInvalidArgument for a point outside the domain.
   */
  [[nodiscard]] Result<double> Level(
      const GeometryPoint<Dim>& x) const noexcept {
    if (!internal_kernels_shapes::InDomain(x)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    return LevelOf(x);
  }

  /**
   * @brief Classifies a point by Level() and the band
   *   @f$\tau + \epsilon S@f$ (see the file description).
   * @param[in] x The point.
   * @param[in] tolerance The tolerance @f$\tau \ge 0@f$.
   * @return The location, or kInvalidArgument for a point outside the
   *   domain or a tolerance that is negative or outside the domain.
   */
  [[nodiscard]] Result<PointLocation> Classify(
      const GeometryPoint<Dim>& x, double tolerance) const noexcept {
    if (Status s = internal_kernels_shapes::CheckClassify(x, tolerance);
        !s.ok()) {
      return s;
    }
    return internal_kernels_shapes::FromLevel(
        LevelOf(x),
        internal_kernels_shapes::Band(
            tolerance, std::fmax(scale_, internal_kernels_shapes::MaxAbs(x))));
  }

 private:
  template <std::size_t D>
    requires(D >= 1 && D <= kGeometryMaxDimension)
  friend Result<Simplex<D>> MakeSimplex(
      const std::array<GeometryPoint<D>, D + 1>& vertices) noexcept;

  explicit Simplex(const Vertices& vertices) noexcept : vertices_(vertices) {
    namespace sh = internal_kernels_shapes;
    for (const GeometryPoint<Dim>& v : vertices_) {
      scale_ = std::fmax(scale_, sh::MaxAbs(v));
    }
    std::array<GeometryPoint<Dim>, Dim> edges{};
    double largest = 0.0;
    for (std::size_t j = 0; j < Dim; ++j) {
      edges[j] = sh::Subtract(vertices_[j + 1], vertices_[0]);
      largest = std::fmax(largest, sh::MaxAbs(edges[j]));
    }
    exponent_ = sh::ExponentOf(largest);
    for (GeometryPoint<Dim>& e : edges) {
      for (double& c : e) {
        c = std::ldexp(c, -exponent_);
      }
    }
    qr_ = sh::Factorise<Dim>(edges, Dim, false);
    sh::ScaledProduct determinant;
    if (qr_.reflections % 2 != 0) {
      determinant.mantissa = -determinant.mantissa;
    }
    for (std::size_t k = 0; k < Dim; ++k) {
      determinant.Multiply(qr_.r[k][k]);
      determinant.exponent += exponent_;
    }
    determinant_ = determinant;
    for (std::size_t i = 0; i <= Dim; ++i) {
      SetFacet(i);
    }
  }

  // The level function of a point in the domain.
  [[nodiscard]] double LevelOf(const GeometryPoint<Dim>& x) const noexcept {
    double level = -std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i <= Dim; ++i) {
      level = std::fmax(
          level, internal_kernels_shapes::Dot(normals_[i], x) - offsets_[i]);
    }
    return level;
  }

  // Sets facet i from its own vertices: the unit normal as the last column
  // of Q for the facet's edges from its first vertex (scaled by a power of
  // two), oriented away from v_i; the offset as the mean of n . v_j; and the
  // height c_i - n . v_i of v_i. In one dimension the facet is a point and
  // its normal the unit vector away from the other vertex.
  void SetFacet(std::size_t i) noexcept {
    namespace sh = internal_kernels_shapes;
    std::array<std::size_t, Dim> on{};
    for (std::size_t j = 0, l = 0; j <= Dim; ++j) {
      if (j != i) {
        on[l++] = j;
      }
    }
    GeometryPoint<Dim> n{};
    if constexpr (Dim == 1) {
      n[0] = 1.0;
    } else {
      std::array<GeometryPoint<Dim>, Dim> edges{};
      double largest = 0.0;
      for (std::size_t l = 0; l + 1 < Dim; ++l) {
        edges[l] = sh::Subtract(vertices_[on[l + 1]], vertices_[on[0]]);
        largest = std::fmax(largest, sh::MaxAbs(edges[l]));
      }
      const int e = sh::ExponentOf(largest);
      for (std::size_t l = 0; l + 1 < Dim; ++l) {
        for (double& c : edges[l]) {
          c = std::ldexp(c, -e);
        }
      }
      const sh::Qr<Dim> qr = sh::Factorise<Dim>(edges, Dim - 1, false);
      GeometryPoint<Dim> last{};
      last[Dim - 1] = 1.0;
      n = sh::ApplyQ(qr, last);
    }
    // Away from v_i: n . (v_j - v_i) > 0 on the facet, judged on the mean.
    double side = 0.0;
    for (std::size_t l = 0; l < Dim; ++l) {
      side += sh::Dot(n, sh::Subtract(vertices_[on[l]], vertices_[i]));
    }
    if (side < 0.0) {
      for (double& c : n) {
        c = -c;
      }
    }
    double offset = 0.0;
    for (std::size_t l = 0; l < Dim; ++l) {
      offset += sh::Dot(n, vertices_[on[l]]) / static_cast<double>(Dim);
    }
    normals_[i] = n;
    offsets_[i] = offset;
    heights_[i] = offset - sh::Dot(n, vertices_[i]);
  }

  // Whether every height c_i - n_i . v_i exceeds the band epsilon S.
  [[nodiscard]] bool Thick() const noexcept {
    for (std::size_t i = 0; i <= Dim; ++i) {
      if (!(heights_[i] > kGeometryTolerance * scale_)) {
        return false;
      }
    }
    return true;
  }

  Vertices vertices_;
  internal_kernels_shapes::Qr<Dim> qr_;
  int exponent_ = 0;  // J = 2^exponent_ J', J' factorised in qr_
  internal_kernels_shapes::ScaledProduct determinant_;
  std::array<GeometryPoint<Dim>, Dim + 1> normals_{};
  std::array<double, Dim + 1> offsets_{};
  std::array<double, Dim + 1> heights_{};
  double scale_ = 0.0;  // The largest magnitude of the vertices.
};

/**
 * @brief The simplex with the given vertices.
 *
 * The simplex is refused as degenerate when a vertex is within the band
 * @f$\epsilon S@f$ of the hyperplane of its opposite facet, @f$S@f$ the
 * largest magnitude of the vertices: when a computed height
 * @f$c_i - n_i \cdot v_i@f$ is at most @f$\epsilon S@f$, or the
 * factorisation of @f$J@f$ has a zero diagonal entry. Each height is
 * computed from backward-stable facet normals with an error of a few
 * units in the last place of @f$S@f$, far below the band, so only a
 * simplex whose least height is that close to @f$\epsilon S@f$ may be
 * decided either way.
 * @param[in] vertices The vertices @f$v_0, \dots, v_D@f$.
 * @return The simplex, or kInvalidArgument for a vertex coordinate outside
 *   the domain or a degenerate simplex.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
[[nodiscard]] Result<Simplex<Dim>> MakeSimplex(
    const std::array<GeometryPoint<Dim>, Dim + 1>& vertices) noexcept {
  for (const GeometryPoint<Dim>& v : vertices) {
    if (!internal_kernels_shapes::InDomain(v)) {
      return internal_kernels_shapes::OutsideDomain();
    }
  }
  Simplex<Dim> simplex(vertices);
  if (simplex.determinant_.mantissa == 0.0 || !simplex.Thick()) {
    return Status(ErrorCode::kInvalidArgument, "the simplex is degenerate");
  }
  return simplex;
}

/**
 * @brief A closed ball @f$\{x : |x - c| \le r\}@f$ with @f$r > 0@f$; made by
 *   MakeBall().
 *
 * The coordinate map takes the unit ball onto it, @f$x = c + r y@f$. The
 * level function is @f$s(x) = |x - c| - r@f$; @f$S@f$ is the largest
 * magnitude of the centre, the radius and the point.
 * @tparam Dim The dimension, from 1 to kGeometryMaxDimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
class Ball {
 public:
  /// @return the centre @f$c@f$.
  [[nodiscard]] const GeometryPoint<Dim>& centre() const noexcept {
    return centre_;
  }
  /// @return the radius @f$r@f$.
  [[nodiscard]] double radius() const noexcept { return radius_; }

  /// @return the volume @f$\pi^{D/2} r^D / \Gamma(D/2 + 1)@f$, with
  /// @f$r^D@f$ accumulated as a mantissa and a power of two, rounded.
  [[nodiscard]] double Measure() const noexcept {
    return internal_kernels_shapes::ScaledPower(
        internal_kernels_shapes::UnitBallVolume(Dim), radius_, Dim);
  }

  /**
   * @brief The outward unit normal of the sphere through a point,
   *   @f$(x - c) / |x - c|@f$.
   * @param[in] x A point other than the centre.
   * @return The normal, or kInvalidArgument for the centre or a point
   *   outside the domain.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Normal(
      const GeometryPoint<Dim>& x) const noexcept {
    return internal_kernels_shapes::RadialNormal(x, centre_);
  }

  /**
   * @brief The coordinate map @f$x = c + r y@f$ from the unit ball.
   * @param[in] y Reference coordinates.
   * @return The point, or kInvalidArgument for coordinates outside the
   *   domain.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Map(
      const GeometryPoint<Dim>& y) const noexcept {
    if (!internal_kernels_shapes::InDomain(y)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    GeometryPoint<Dim> x{};
    for (std::size_t k = 0; k < Dim; ++k) {
      x[k] = centre_[k] + (radius_ * y[k]);
    }
    return x;
  }

  /**
   * @brief The inverse map @f$y = (x - c) / r@f$.
   * @param[in] x A point.
   * @return Its reference coordinates, or kInvalidArgument for a point
   *   outside the domain.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Inverse(
      const GeometryPoint<Dim>& x) const noexcept {
    if (!internal_kernels_shapes::InDomain(x)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    GeometryPoint<Dim> y{};
    for (std::size_t k = 0; k < Dim; ++k) {
      y[k] = (x[k] - centre_[k]) / radius_;
    }
    return y;
  }

  /**
   * @brief The level function @f$|x - c| - r@f$.
   * @param[in] x A point.
   * @return @f$s(x)@f$, or kInvalidArgument for a point outside the domain.
   */
  [[nodiscard]] Result<double> Level(
      const GeometryPoint<Dim>& x) const noexcept {
    if (!internal_kernels_shapes::InDomain(x)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    return LevelOf(x);
  }

  /**
   * @brief Classifies a point by Level() and the band
   *   @f$\tau + \epsilon S@f$ (see the file description).
   * @param[in] x The point.
   * @param[in] tolerance The tolerance @f$\tau \ge 0@f$.
   * @return The location, or kInvalidArgument for a point outside the
   *   domain or a tolerance that is negative or outside the domain.
   */
  [[nodiscard]] Result<PointLocation> Classify(
      const GeometryPoint<Dim>& x, double tolerance) const noexcept {
    if (Status s = internal_kernels_shapes::CheckClassify(x, tolerance);
        !s.ok()) {
      return s;
    }
    return internal_kernels_shapes::FromLevel(
        LevelOf(x),
        internal_kernels_shapes::Band(
            tolerance, std::fmax(scale_, internal_kernels_shapes::MaxAbs(x))));
  }

 private:
  template <std::size_t D>
    requires(D >= 1 && D <= kGeometryMaxDimension)
  friend Result<Ball<D>> MakeBall(const GeometryPoint<D>& centre,
                                  double radius) noexcept;

  Ball(const GeometryPoint<Dim>& centre, double radius) noexcept
      : centre_(centre),
        radius_(radius),
        scale_(std::fmax(internal_kernels_shapes::MaxAbs(centre), radius)) {}

  // The level function of a point in the domain.
  [[nodiscard]] double LevelOf(const GeometryPoint<Dim>& x) const noexcept {
    return internal_kernels_shapes::Norm(
               internal_kernels_shapes::Subtract(x, centre_)) -
           radius_;
  }

  GeometryPoint<Dim> centre_;
  double radius_;
  double scale_;  // The largest magnitude of the centre and the radius.
};

/**
 * @brief The ball of centre `centre` and radius `radius`.
 * @param[in] centre The centre @f$c@f$.
 * @param[in] radius The radius @f$r@f$.
 * @return The ball, or kInvalidArgument for a centre coordinate or radius
 *   outside the domain, or a radius that is not positive.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
[[nodiscard]] Result<Ball<Dim>> MakeBall(const GeometryPoint<Dim>& centre,
                                         double radius) noexcept {
  if (!internal_kernels_shapes::InDomain(centre) ||
      !internal_kernels_shapes::InDomain(radius)) {
    return internal_kernels_shapes::OutsideDomain();
  }
  if (!(radius > 0.0)) {
    return Status(ErrorCode::kInvalidArgument, "the radius is not positive");
  }
  return Ball<Dim>(centre, radius);
}

/**
 * @brief The sphere @f$\{x : |x - c| = r\}@f$, @f$r > 0@f$, of dimension
 *   @f$D - 1@f$ in @f$\mathbb{R}^D@f$, @f$D \ge 2@f$; made by MakeSphere().
 *
 * Its coordinate map is given by the hyperspherical angles
 * @f$\varphi_1, \dots, \varphi_{D-1}@f$, with
 * @f$\varphi_1, \dots, \varphi_{D-2} \in [0, \pi]@f$ and
 * @f$\varphi_{D-1} \in [0, 2\pi)@f$:
 * @f$x_k = c_k + r \cos\varphi_k \prod_{j<k} \sin\varphi_j@f$ for
 * @f$k < D@f$ and @f$x_D = c_D + r \prod_{j<D} \sin\varphi_j@f$
 * (1-based). Its area element is
 * @f$r^{D-1} \prod_{j=1}^{D-2} \sin^{D-1-j}\varphi_j@f$. The level function
 * is @f$s(x) = |x - c| - r@f$, so kInside means inside the enclosed ball
 * and kBoundary means on the sphere within the band; @f$S@f$ is the largest
 * magnitude of the centre, the radius and the point.
 * @tparam Dim The dimension of the space, from 2 to kGeometryMaxDimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 2 && Dim <= kGeometryMaxDimension)
class Sphere {
 public:
  /// Hyperspherical angles @f$\varphi_1, \dots, \varphi_{D-1}@f$.
  using Angles = std::array<double, Dim - 1>;

  /// @return the centre @f$c@f$.
  [[nodiscard]] const GeometryPoint<Dim>& centre() const noexcept {
    return centre_;
  }
  /// @return the radius @f$r@f$.
  [[nodiscard]] double radius() const noexcept { return radius_; }

  /// @return the area @f$2 \pi^{D/2} r^{D-1} / \Gamma(D/2)@f$, with
  /// @f$r^{D-1}@f$ accumulated as a mantissa and a power of two, rounded.
  [[nodiscard]] double Measure() const noexcept {
    // Gamma(D/2) = Gamma((D - 2)/2 + 1).
    // 2 pi^{D/2} / Gamma(D/2) = D pi^{D/2} / Gamma(D/2 + 1).
    internal_kernels_shapes::ScaledProduct coefficient =
        internal_kernels_shapes::UnitBallVolume(Dim);
    coefficient.Multiply(static_cast<double>(Dim));
    return internal_kernels_shapes::ScaledPower(coefficient, radius_, Dim - 1);
  }

  /**
   * @brief The outward unit normal @f$(x - c) / |x - c|@f$.
   * @param[in] x A point other than the centre.
   * @return The normal, or kInvalidArgument for the centre or a point
   *   outside the domain.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Normal(
      const GeometryPoint<Dim>& x) const noexcept {
    return internal_kernels_shapes::RadialNormal(x, centre_);
  }

  /**
   * @brief The coordinate map from hyperspherical angles (see the class
   *   description).
   * @param[in] phi The angles.
   * @return The point of the sphere, or kInvalidArgument for an angle
   *   outside the domain.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Map(
      const Angles& phi) const noexcept {
    if (!internal_kernels_shapes::InDomain(phi)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    GeometryPoint<Dim> x{};
    double product = radius_;
    for (std::size_t k = 0; k + 1 < Dim; ++k) {
      x[k] = centre_[k] + (product * std::cos(phi[k]));
      product *= std::sin(phi[k]);
    }
    x[Dim - 1] = centre_[Dim - 1] + product;
    return x;
  }

  /**
   * @brief The angles of the radial projection of a point onto the sphere:
   *   @f$\varphi_k = \operatorname{atan2}(\rho_{k+1}, x_k - c_k)@f$ with
   *   @f$\rho_{k+1}@f$ the norm of the components after @f$k@f$, for
   *   @f$k \le D - 2@f$, and
   *   @f$\varphi_{D-1} = \operatorname{atan2}(x_D - c_D, x_{D-1} -
   *   c_{D-1})@f$ taken in @f$[0, 2\pi)@f$.
   * @param[in] x A point other than the centre.
   * @return The angles, or kInvalidArgument for the centre or a point
   *   outside the domain.
   */
  [[nodiscard]] Result<Angles> Inverse(
      const GeometryPoint<Dim>& x) const noexcept {
    if (!internal_kernels_shapes::InDomain(x)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    const GeometryPoint<Dim> d = internal_kernels_shapes::Subtract(x, centre_);
    if (internal_kernels_shapes::MaxAbs(d) == 0.0) {
      return Status(ErrorCode::kInvalidArgument, "the centre has no angles");
    }
    Angles phi{};
    for (std::size_t k = 0; k + 2 < Dim; ++k) {
      GeometryPoint<Dim> tail{};
      for (std::size_t j = k + 1; j < Dim; ++j) {
        tail[j] = d[j];
      }
      phi[k] = std::atan2(internal_kernels_shapes::Norm(tail), d[k]);
    }
    double last = std::atan2(d[Dim - 1], d[Dim - 2]);
    if (last < 0.0) {
      last += 2.0 * std::numbers::pi;
    }
    phi[Dim - 2] = last;
    return phi;
  }

  /**
   * @brief The area element of the coordinate map, every factor
   *   accumulated as a mantissa and a power of two.
   * @param[in] phi The angles.
   * @return @f$r^{D-1} \prod_{j=1}^{D-2} \sin^{D-1-j}\varphi_j@f$, or
   *   kInvalidArgument for an angle outside the domain.
   */
  [[nodiscard]] Result<double> AreaElement(const Angles& phi) const noexcept {
    if (!internal_kernels_shapes::InDomain(phi)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    internal_kernels_shapes::ScaledProduct sines;
    for (std::size_t j = 0; j + 2 < Dim; ++j) {
      const double sine = std::sin(phi[j]);
      for (std::size_t k = 0; k + 2 + j < Dim; ++k) {
        sines.Multiply(sine);
      }
    }
    return internal_kernels_shapes::ScaledPower(sines, radius_, Dim - 1);
  }

  /**
   * @brief The level function @f$|x - c| - r@f$.
   * @param[in] x A point.
   * @return @f$s(x)@f$, or kInvalidArgument for a point outside the domain.
   */
  [[nodiscard]] Result<double> Level(
      const GeometryPoint<Dim>& x) const noexcept {
    if (!internal_kernels_shapes::InDomain(x)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    return LevelOf(x);
  }

  /**
   * @brief Classifies a point by Level() and the band
   *   @f$\tau + \epsilon S@f$ (see the file description).
   * @param[in] x The point.
   * @param[in] tolerance The tolerance @f$\tau \ge 0@f$.
   * @return The location, or kInvalidArgument for a point outside the
   *   domain or a tolerance that is negative or outside the domain.
   */
  [[nodiscard]] Result<PointLocation> Classify(
      const GeometryPoint<Dim>& x, double tolerance) const noexcept {
    if (Status s = internal_kernels_shapes::CheckClassify(x, tolerance);
        !s.ok()) {
      return s;
    }
    return internal_kernels_shapes::FromLevel(
        LevelOf(x),
        internal_kernels_shapes::Band(
            tolerance, std::fmax(scale_, internal_kernels_shapes::MaxAbs(x))));
  }

 private:
  template <std::size_t D>
    requires(D >= 2 && D <= kGeometryMaxDimension)
  friend Result<Sphere<D>> MakeSphere(const GeometryPoint<D>& centre,
                                      double radius) noexcept;

  Sphere(const GeometryPoint<Dim>& centre, double radius) noexcept
      : centre_(centre),
        radius_(radius),
        scale_(std::fmax(internal_kernels_shapes::MaxAbs(centre), radius)) {}

  // The level function of a point in the domain.
  [[nodiscard]] double LevelOf(const GeometryPoint<Dim>& x) const noexcept {
    return internal_kernels_shapes::Norm(
               internal_kernels_shapes::Subtract(x, centre_)) -
           radius_;
  }

  GeometryPoint<Dim> centre_;
  double radius_;
  double scale_;  // The largest magnitude of the centre and the radius.
};

/**
 * @brief The sphere of centre `centre` and radius `radius`.
 * @param[in] centre The centre @f$c@f$.
 * @param[in] radius The radius @f$r@f$.
 * @return The sphere, or kInvalidArgument for a centre coordinate or
 *   radius outside the domain, or a radius that is not positive.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 2 && Dim <= kGeometryMaxDimension)
[[nodiscard]] Result<Sphere<Dim>> MakeSphere(const GeometryPoint<Dim>& centre,
                                             double radius) noexcept {
  if (!internal_kernels_shapes::InDomain(centre) ||
      !internal_kernels_shapes::InDomain(radius)) {
    return internal_kernels_shapes::OutsideDomain();
  }
  if (!(radius > 0.0)) {
    return Status(ErrorCode::kInvalidArgument, "the radius is not positive");
  }
  return Sphere<Dim>(centre, radius);
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_SHAPES_H_
