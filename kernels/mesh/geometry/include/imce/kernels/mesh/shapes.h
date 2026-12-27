// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Geometric shapes in one to three dimensions: orthotopes, simplices,
 *   balls and spheres with their measure, normals, coordinate maps and point
 *   classification, and the numeric contract of kernels.mesh.geometry.
 *
 * Written from the definitions. A shape of dimension @f$D \in \{1, 2, 3\}@f$
 * lives in @f$\mathbb{R}^D@f$; points are GeometryPoint values (host
 * scalars). Each shape is a value type made by a factory that checks its
 * data.
 *
 * Numeric contract (acceptance A2 of CTX-K-GEOMETRY), for every function of
 * shapes.h, polytope.h and segment_intersection.h:
 *
 * - **Dimension.** @f$1 \le D \le 3@f$ (GeometryDimension). Another
 *   dimension is refused at compile time: the templates are constrained and
 *   do not instantiate.
 * - **Domain.** Every input number (coordinate, offset, radius, angle,
 *   normal component, caller tolerance) is finite and either zero or of
 *   magnitude in [kGeometryMinMagnitude, kGeometryMaxMagnitude] =
 *   @f$[2^{-150}, 2^{150}]@f$. A function given any other number returns
 *   ErrorCode::kInvalidArgument. Within the domain a product of three
 *   numbers, or of three differences of numbers, is a normal double, so no
 *   intermediate value overflows or underflows.
 * - **Well-shaped inputs.** Each function documents one shape measure
 *   @f$q@f$ of its data (dimensionless, at most about 1) and the one
 *   threshold kGeometryShapeThreshold @f$\theta = 2^{-16}@f$. For
 *   @f$q < \theta@f$ the function may return ErrorCode::kNumerical (a
 *   degenerate status) or either neighbouring classification, and no
 *   accuracy is claimed. Where a function decides on a computed @f$q@f$ it
 *   refuses only below @f$(1 - \tau)\theta@f$, so no input with
 *   @f$q \ge \theta@f$ is refused.
 * - **Accuracy.** For well-shaped inputs inside the domain, measures,
 *   normals, levels, coordinate maps and intersection points agree with
 *   exact values within the one relative tolerance kGeometryTolerance
 *   @f$\tau = 2^{-24}@f$ of a documented scale: a measure relative to its
 *   own value (a polytope's relative to the @f$D@f$-th power of its
 *   diameter), a unit normal absolutely, a stored normalised offset
 *   relative to its own magnitude, a level value or a point found from
 *   given points (an intersection) relative to the scale @f$S@f$ of the
 *   call, a point given by a forward map relative to
 *   @f$S_m \max(1, |\xi|_\infty)@f$ (@f$S_m@f$ the largest magnitude of
 *   the shape's data, @f$\xi@f$ the reference point, so extrapolation is
 *   covered; the radial map of a polytope has its own @f$S_m@f$), a
 *   reference coordinate given by an inverse map relative to
 *   @f$\max(1, |\xi|_\infty)@f$, an angle absolutely, a sphere's area
 *   element relative to @f$r^{D-1}@f$. This is shown on a
 *   fixed, committed set of reference cases whose expected values are
 *   computed independently (tests/reference), with every comparison scale
 *   taken from the case's data; no backward-error bound is claimed, and no
 *   exact, compensated or extended-precision arithmetic is used.
 * - **Predicates.** A point is classified with a level function @f$s(x)@f$
 *   of the shape, negative inside, zero on the boundary and positive
 *   outside, and the band @f$\beta = \tau_c + \tau S@f$ for a caller
 *   tolerance @f$\tau_c \ge 0@f$: kInside for exact @f$s < -\beta@f$,
 *   kOutside for exact @f$s > \beta@f$, and kBoundary or either neighbour
 *   in between. @f$S@f$ is the largest magnitude of the numbers of the
 *   call: the shape's data as stored and the point. The computed level of
 *   a well-shaped shape is within @f$\rho S@f$ of the exact one,
 *   @f$\rho = 2^{-30}@f$ (a few roundings, each amplified at most
 *   @f$1/\theta@f$), and is compared with the inner band
 *   @f$\beta - \rho S@f$, so the classification outside the band is
 *   correct even when the rounding of the level crosses @f$\beta@f$.
 *
 * The orthotope's shape measure is 1 (every orthotope is well-shaped: its
 * results come from correctly rounded differences of its data). A
 * simplex's is @f$q = |\det(v_1 - v_0, \ldots, v_D - v_0)| / L^D@f$
 * (@f$D!@f$ times its volume over the @f$D@f$-th power of its longest edge
 * @f$L@f$; 1/2 for the unit right triangle, @f$\sqrt{3}/2@f$ for the
 * regular triangle); MakeSimplex refuses a simplex below the threshold, so
 * every Simplex is well-shaped. Balls and spheres are always well-shaped; their
 * normal and inverse map refuse the centre itself.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_SHAPES_H_
#define IMCE_KERNELS_MESH_SHAPES_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief The dimensions the geometry supports: 1, 2 and 3.
 * @tparam Dim A dimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
concept GeometryDimension = (Dim >= 1 && Dim <= 3);

/**
 * @brief A point (or vector) of @f$\mathbb{R}^{Dim}@f$.
 * @tparam Dim The dimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
using GeometryPoint = std::array<double, Dim>;

/**
 * @brief Where a point lies relative to a shape, as decided by the shape's
 *   level function and the band (see the file description).
 * @ingroup imce_kernels
 */
enum class PointLocation : std::uint8_t {
  kInside,    ///< The level function is below @f$-\beta@f$.
  kBoundary,  ///< The level function is within @f$\beta@f$ of zero.
  kOutside,   ///< The level function is above @f$\beta@f$.
};

/**
 * @brief The largest magnitude of an input number, @f$2^{150}@f$.
 * @ingroup imce_kernels
 */
inline constexpr double kGeometryMaxMagnitude = 0x1p150;

/**
 * @brief The smallest magnitude of a nonzero input number, @f$2^{-150}@f$.
 * @ingroup imce_kernels
 */
inline constexpr double kGeometryMinMagnitude = 0x1p-150;

/**
 * @brief The one relative tolerance @f$\tau = 2^{-24}@f$ of the accuracy
 *   statements and of the predicate band.
 * @ingroup imce_kernels
 */
inline constexpr double kGeometryTolerance = 0x1p-24;

/**
 * @brief The one shape threshold @f$\theta = 2^{-16}@f$: inputs whose shape
 *   measure is below it are not well-shaped.
 * @ingroup imce_kernels
 */
inline constexpr double kGeometryShapeThreshold = 0x1p-16;

/**
 * @brief The largest magnitude of an angle accepted by Sphere::Map and
 *   Sphere::AreaElement, 8 (more than @f$2\pi@f$).
 * @ingroup imce_kernels
 */
inline constexpr double kGeometryMaxAngle = 8.0;

/**
 * @brief Whether a number is in the domain of the numeric contract.
 * @param[in] x The number.
 * @return True when @f$x@f$ is zero or finite with
 *   @f$2^{-150} \le |x| \le 2^{150}@f$.
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr bool InGeometryDomain(double x) noexcept {
  const double a = x < 0.0 ? -x : x;
  return x == 0.0 || (a >= kGeometryMinMagnitude && a <= kGeometryMaxMagnitude);
}

namespace internal_kernels_geometry {

/**
 * @brief Refuses an input number outside the domain.
 * @param[in] what What the number is, for the message.
 * @return A kInvalidArgument status.
 */
[[nodiscard]] inline Status OutOfDomain(const char* what) noexcept {
  return Status(ErrorCode::kInvalidArgument, what);
}

/**
 * @brief The degenerate status of an input below the shape threshold.
 * @param[in] what What is degenerate, for the message.
 * @return A kNumerical status.
 */
[[nodiscard]] inline Status Degenerate(const char* what) noexcept {
  return Status(ErrorCode::kNumerical, what);
}

/**
 * @brief Whether every component of a point is in the domain.
 * @param[in] p The point.
 * @return True when each component is.
 */
template <std::size_t Dim>
[[nodiscard]] constexpr bool InDomain(const GeometryPoint<Dim>& p) noexcept {
  return std::all_of(p.begin(), p.end(),
                     [](double c) { return InGeometryDomain(c); });
}

/**
 * @brief The largest absolute component of a point.
 * @param[in] p The point.
 * @return @f$|p|_\infty@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline double MaxAbs(const GeometryPoint<Dim>& p) noexcept {
  double m = 0.0;
  for (const double c : p) {
    m = std::max(m, std::fabs(c));
  }
  return m;
}

/**
 * @brief The dot product, summed in index order.
 * @param[in] a The first vector.
 * @param[in] b The second vector.
 * @return @f$a \cdot b@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline double Dot(const GeometryPoint<Dim>& a,
                                const GeometryPoint<Dim>& b) noexcept {
  double s = 0.0;
  for (std::size_t k = 0; k < Dim; ++k) {
    s += a[k] * b[k];
  }
  return s;
}

/**
 * @brief The Euclidean norm, without scaling (within the domain, and for
 *   differences of domain numbers, a square neither overflows nor
 *   underflows).
 * @param[in] a The vector.
 * @return @f$|a|_2@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline double Norm(const GeometryPoint<Dim>& a) noexcept {
  return std::sqrt(Dot(a, a));
}

/**
 * @brief The difference of two points, each component correctly rounded.
 * @param[in] a The first point.
 * @param[in] b The second point.
 * @return @f$a - b@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline GeometryPoint<Dim> Sub(
    const GeometryPoint<Dim>& a, const GeometryPoint<Dim>& b) noexcept {
  GeometryPoint<Dim> d{};
  for (std::size_t k = 0; k < Dim; ++k) {
    d[k] = a[k] - b[k];
  }
  return d;
}

/**
 * @brief A vector scaled by a number.
 * @param[in] a The vector.
 * @param[in] s The number.
 * @return @f$s a@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline GeometryPoint<Dim> Scale(const GeometryPoint<Dim>& a,
                                              double s) noexcept {
  GeometryPoint<Dim> r{};
  for (std::size_t k = 0; k < Dim; ++k) {
    r[k] = s * a[k];
  }
  return r;
}

/**
 * @brief The cross product of two vectors of @f$\mathbb{R}^3@f$.
 * @param[in] a The first vector.
 * @param[in] b The second vector.
 * @return @f$a \times b@f$.
 */
[[nodiscard]] inline GeometryPoint<3> Cross(
    const GeometryPoint<3>& a, const GeometryPoint<3>& b) noexcept {
  return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]),
          (a[0] * b[1]) - (a[1] * b[0])};
}

/**
 * @brief The determinant of the matrix whose columns are the given vectors.
 * @param[in] e The columns.
 * @return @f$\det(e_1, \ldots, e_D)@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline double Determinant(
    const std::array<GeometryPoint<Dim>, Dim>& e) noexcept {
  if constexpr (Dim == 1) {
    return e[0][0];
  } else if constexpr (Dim == 2) {
    return (e[0][0] * e[1][1]) - (e[0][1] * e[1][0]);
  } else {
    return Dot(e[0], Cross(e[1], e[2]));
  }
}

/**
 * @brief Solves @f$\sum_k \xi_k e_k = w@f$ by Cramer's rule.
 * @param[in] e The columns @f$e_k@f$.
 * @param[in] det Their determinant, nonzero.
 * @param[in] w The right-hand side.
 * @return @f$\xi@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline GeometryPoint<Dim> SolveColumns(
    const std::array<GeometryPoint<Dim>, Dim>& e, double det,
    const GeometryPoint<Dim>& w) noexcept {
  GeometryPoint<Dim> xi{};
  for (std::size_t k = 0; k < Dim; ++k) {
    std::array<GeometryPoint<Dim>, Dim> m = e;
    m[k] = w;
    xi[k] = Determinant<Dim>(m) / det;
  }
  return xi;
}

/**
 * @brief The bound @f$\rho = 2^{-30}@f$ of the rounding of a well-shaped
 *   shape's level function, relative to the scale of the call.
 */
inline constexpr double kLevelRounding = 0x1p-30;

/**
 * @brief Classifies a level value with the inner band
 *   @f$\tau_c + (\tau - \rho) S@f$ of the file description.
 * @param[in] level The level function's value.
 * @param[in] tolerance The caller tolerance @f$\tau_c@f$.
 * @param[in] scale The scale @f$S@f$ of the call.
 * @return The location.
 */
[[nodiscard]] inline PointLocation Locate(double level, double tolerance,
                                          double scale) noexcept {
  const double band =
      tolerance + ((kGeometryTolerance - kLevelRounding) * scale);
  if (level < -band) {
    return PointLocation::kInside;
  }
  if (level > band) {
    return PointLocation::kOutside;
  }
  return PointLocation::kBoundary;
}

/**
 * @brief Checks a point against the domain.
 * @param[in] x The point.
 * @return OK, or kInvalidArgument.
 */
template <std::size_t Dim>
[[nodiscard]] inline Status CheckPoint(const GeometryPoint<Dim>& x) noexcept {
  if (!InDomain(x)) {
    return OutOfDomain("a coordinate of the point is outside the domain");
  }
  return Status::Ok();
}

/**
 * @brief Checks a point and a caller tolerance against the domain.
 * @param[in] x The point.
 * @param[in] tolerance The caller tolerance, at least zero.
 * @return OK, or kInvalidArgument.
 */
template <std::size_t Dim>
[[nodiscard]] inline Status CheckQuery(const GeometryPoint<Dim>& x,
                                       double tolerance) noexcept {
  if (!InGeometryDomain(tolerance) || tolerance < 0.0) {
    return OutOfDomain("the tolerance is negative or outside the domain");
  }
  return CheckPoint(x);
}

}  // namespace internal_kernels_geometry

/**
 * @brief An orthotope (axis-aligned box) @f$\prod_k [\ell_k, u_k]@f$ with
 *   @f$\ell_k < u_k@f$. Well-shaped always (shape measure 1). Facet
 *   @f$2k@f$ is @f$x_k = \ell_k@f$ (normal @f$-e_k@f$), facet @f$2k + 1@f$
 *   is @f$x_k = u_k@f$ (normal @f$e_k@f$).
 * @tparam Dim The dimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
class Orthotope {
 public:
  /** @return The lower corner @f$\ell@f$. */
  [[nodiscard]] const GeometryPoint<Dim>& lower() const noexcept {
    return lower_;
  }
  /** @return The upper corner @f$u@f$. */
  [[nodiscard]] const GeometryPoint<Dim>& upper() const noexcept {
    return upper_;
  }

  /**
   * @brief The measure @f$\prod_k (u_k - \ell_k)@f$.
   * @return The measure (length, area or volume).
   */
  [[nodiscard]] double Measure() const noexcept {
    double m = 1.0;
    for (std::size_t k = 0; k < Dim; ++k) {
      m *= upper_[k] - lower_[k];
    }
    return m;
  }

  /**
   * @brief The outward unit normal of a facet.
   * @param[in] facet The facet, from 0 to @f$2D - 1@f$.
   * @return The normal, or kIndex for another facet.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Normal(
      std::size_t facet) const noexcept {
    if (facet >= 2 * Dim) {
      return Status(ErrorCode::kIndex, "the facet index is outside the box");
    }
    GeometryPoint<Dim> n{};
    n[facet / 2] = facet % 2 == 0 ? -1.0 : 1.0;
    return n;
  }

  /**
   * @brief The affine map from @f$[0, 1]^D@f$:
   *   @f$x_k = \ell_k + t_k (u_k - \ell_k)@f$.
   * @param[in] t The reference coordinates (any point in the domain).
   * @return The point, or kInvalidArgument.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Map(
      const GeometryPoint<Dim>& t) const noexcept {
    const Status s = internal_kernels_geometry::CheckPoint(t);
    if (!s.ok()) {
      return s;
    }
    GeometryPoint<Dim> x{};
    for (std::size_t k = 0; k < Dim; ++k) {
      x[k] = lower_[k] + (t[k] * (upper_[k] - lower_[k]));
    }
    return x;
  }

  /**
   * @brief The inverse of Map: @f$t_k = (x_k - \ell_k) / (u_k - \ell_k)@f$.
   * @param[in] x The point.
   * @return The reference coordinates, or kInvalidArgument.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Inverse(
      const GeometryPoint<Dim>& x) const noexcept {
    const Status s = internal_kernels_geometry::CheckPoint(x);
    if (!s.ok()) {
      return s;
    }
    GeometryPoint<Dim> t{};
    for (std::size_t k = 0; k < Dim; ++k) {
      t[k] = (x[k] - lower_[k]) / (upper_[k] - lower_[k]);
    }
    return t;
  }

  /**
   * @brief The level function
   *   @f$s(x) = \max_k \max(\ell_k - x_k, x_k - u_k)@f$, the largest signed
   *   distance to a facet hyperplane.
   * @param[in] x The point.
   * @return @f$s(x)@f$, or kInvalidArgument.
   */
  [[nodiscard]] Result<double> Level(
      const GeometryPoint<Dim>& x) const noexcept {
    const Status s = internal_kernels_geometry::CheckPoint(x);
    if (!s.ok()) {
      return s;
    }
    return LevelOf(x);
  }

  /**
   * @brief Classifies a point (see the file description).
   * @param[in] x The point.
   * @param[in] tolerance The caller tolerance @f$\tau_c \ge 0@f$.
   * @return The location, or kInvalidArgument.
   */
  [[nodiscard]] Result<PointLocation> Classify(
      const GeometryPoint<Dim>& x, double tolerance = 0.0) const noexcept {
    const Status s = internal_kernels_geometry::CheckQuery(x, tolerance);
    if (!s.ok()) {
      return s;
    }
    const double scale = std::max(scale_, internal_kernels_geometry::MaxAbs(x));
    return internal_kernels_geometry::Locate(LevelOf(x), tolerance, scale);
  }

 private:
  template <std::size_t D>
    requires GeometryDimension<D>
  friend Result<Orthotope<D>> MakeOrthotope(
      const GeometryPoint<D>& lower, const GeometryPoint<D>& upper) noexcept;

  [[nodiscard]] double LevelOf(const GeometryPoint<Dim>& x) const noexcept {
    double s = lower_[0] - x[0];
    for (std::size_t k = 0; k < Dim; ++k) {
      s = std::max({s, lower_[k] - x[k], x[k] - upper_[k]});
    }
    return s;
  }

  GeometryPoint<Dim> lower_{};
  GeometryPoint<Dim> upper_{};
  double scale_ = 0.0;
};

/**
 * @brief Makes the orthotope @f$\prod_k [\ell_k, u_k]@f$.
 * @param[in] lower The lower corner.
 * @param[in] upper The upper corner.
 * @return The orthotope, or kInvalidArgument for a number outside the
 *   domain or a side with @f$\ell_k \ge u_k@f$.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<Orthotope<Dim>> MakeOrthotope(
    const GeometryPoint<Dim>& lower, const GeometryPoint<Dim>& upper) noexcept {
  namespace g = internal_kernels_geometry;
  if (!g::InDomain(lower) || !g::InDomain(upper)) {
    return g::OutOfDomain("a corner coordinate is outside the domain");
  }
  for (std::size_t k = 0; k < Dim; ++k) {
    if (!(lower[k] < upper[k])) {
      return Status(ErrorCode::kInvalidArgument,
                    "a side of the box is empty or reversed");
    }
  }
  Orthotope<Dim> box;
  box.lower_ = lower;
  box.upper_ = upper;
  box.scale_ = std::max(g::MaxAbs(lower), g::MaxAbs(upper));
  return box;
}

/**
 * @brief A simplex with vertices @f$v_0, \ldots, v_D@f$ (any orientation).
 *   Facet @f$i@f$ is the facet opposite vertex @f$i@f$. Shape measure
 *   @f$q = |\det(v_1 - v_0, \ldots, v_D - v_0)| / L^D@f$ with @f$L@f$ the
 *   longest edge; MakeSimplex refuses a computed @f$q@f$ below
 *   @f$(1 - \tau)\theta@f$, so every Simplex is well-shaped (up to that
 *   rounding of @f$q@f$).
 * @tparam Dim The dimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
class Simplex {
 public:
  /** @return The vertices. */
  [[nodiscard]] const std::array<GeometryPoint<Dim>, Dim + 1>& vertices()
      const noexcept {
    return vertices_;
  }

  /** @return The shape measure @f$q@f$ as computed. */
  [[nodiscard]] double shape_measure() const noexcept { return shape_; }

  /**
   * @brief The measure @f$|\det(v_1 - v_0, \ldots, v_D - v_0)| / D!@f$.
   * @return The measure.
   */
  [[nodiscard]] double Measure() const noexcept { return measure_; }

  /**
   * @brief The outward unit normal of a facet.
   * @param[in] facet The facet, from 0 to @f$D@f$ (opposite that vertex).
   * @return The normal, or kIndex.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Normal(
      std::size_t facet) const noexcept {
    if (facet > Dim) {
      return Status(ErrorCode::kIndex,
                    "the facet index is outside the simplex");
    }
    return normals_[facet];
  }

  /**
   * @brief The affine map from the reference simplex
   *   @f$\{\xi \ge 0, \sum_k \xi_k \le 1\}@f$:
   *   @f$x = v_0 + \sum_k \xi_k (v_k - v_0)@f$.
   * @param[in] xi The reference coordinates (any point in the domain).
   * @return The point, or kInvalidArgument.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Map(
      const GeometryPoint<Dim>& xi) const noexcept {
    const Status s = internal_kernels_geometry::CheckPoint(xi);
    if (!s.ok()) {
      return s;
    }
    GeometryPoint<Dim> x = vertices_[0];
    for (std::size_t j = 0; j < Dim; ++j) {
      for (std::size_t k = 0; k < Dim; ++k) {
        x[k] += xi[j] * edges_[j][k];
      }
    }
    return x;
  }

  /**
   * @brief The inverse of Map, by Cramer's rule.
   * @param[in] x The point.
   * @return @f$\xi@f$, or kInvalidArgument.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Inverse(
      const GeometryPoint<Dim>& x) const noexcept {
    const Status s = internal_kernels_geometry::CheckPoint(x);
    if (!s.ok()) {
      return s;
    }
    return InverseOf(x);
  }

  /**
   * @brief The barycentric coordinates
   *   @f$(1 - \sum_k \xi_k, \xi_1, \ldots, \xi_D)@f$ of a point.
   * @param[in] x The point.
   * @return @f$\lambda@f$, or kInvalidArgument.
   */
  [[nodiscard]] Result<std::array<double, Dim + 1>> Barycentric(
      const GeometryPoint<Dim>& x) const noexcept {
    const Status s = internal_kernels_geometry::CheckPoint(x);
    if (!s.ok()) {
      return s;
    }
    const GeometryPoint<Dim> xi = InverseOf(x);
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
   * @brief The level function @f$s(x) = \max_i n_i \cdot (x - w_i)@f$, the
   *   largest signed distance to a facet hyperplane (@f$n_i@f$ the unit
   *   normal and @f$w_i@f$ a vertex of facet @f$i@f$).
   * @param[in] x The point.
   * @return @f$s(x)@f$, or kInvalidArgument.
   */
  [[nodiscard]] Result<double> Level(
      const GeometryPoint<Dim>& x) const noexcept {
    const Status s = internal_kernels_geometry::CheckPoint(x);
    if (!s.ok()) {
      return s;
    }
    return LevelOf(x);
  }

  /**
   * @brief Classifies a point (see the file description).
   * @param[in] x The point.
   * @param[in] tolerance The caller tolerance @f$\tau_c \ge 0@f$.
   * @return The location, or kInvalidArgument.
   */
  [[nodiscard]] Result<PointLocation> Classify(
      const GeometryPoint<Dim>& x, double tolerance = 0.0) const noexcept {
    const Status s = internal_kernels_geometry::CheckQuery(x, tolerance);
    if (!s.ok()) {
      return s;
    }
    const double scale = std::max(scale_, internal_kernels_geometry::MaxAbs(x));
    return internal_kernels_geometry::Locate(LevelOf(x), tolerance, scale);
  }

 private:
  template <std::size_t D>
    requires GeometryDimension<D>
  friend Result<Simplex<D>> MakeSimplex(
      const std::array<GeometryPoint<D>, D + 1>& vertices) noexcept;

  [[nodiscard]] GeometryPoint<Dim> InverseOf(
      const GeometryPoint<Dim>& x) const noexcept {
    return internal_kernels_geometry::SolveColumns<Dim>(
        edges_, determinant_, internal_kernels_geometry::Sub(x, vertices_[0]));
  }

  [[nodiscard]] double LevelOf(const GeometryPoint<Dim>& x) const noexcept {
    namespace g = internal_kernels_geometry;
    // Vertex 1 lies on facet 0, vertex 0 on every other facet.
    double s = g::Dot(normals_[0], g::Sub(x, vertices_[1]));
    for (std::size_t i = 1; i <= Dim; ++i) {
      s = std::max(s, g::Dot(normals_[i], g::Sub(x, vertices_[0])));
    }
    return s;
  }

  std::array<GeometryPoint<Dim>, Dim + 1> vertices_{};
  std::array<GeometryPoint<Dim>, Dim> edges_{};
  std::array<GeometryPoint<Dim>, Dim + 1> normals_{};
  double determinant_ = 1.0;
  double measure_ = 0.0;
  double shape_ = 0.0;
  double scale_ = 0.0;
};

/**
 * @brief Makes a simplex from its @f$D + 1@f$ vertices.
 * @param[in] vertices The vertices, in any order.
 * @return The simplex; kInvalidArgument for a coordinate outside the
 *   domain; kNumerical when the computed shape measure is below
 *   @f$(1 - \tau)\theta@f$ (degenerate or badly shaped).
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<Simplex<Dim>> MakeSimplex(
    const std::array<GeometryPoint<Dim>, Dim + 1>& vertices) noexcept {
  namespace g = internal_kernels_geometry;
  double scale = 0.0;
  for (const auto& v : vertices) {
    if (!g::InDomain(v)) {
      return g::OutOfDomain("a vertex coordinate is outside the domain");
    }
    scale = std::max(scale, g::MaxAbs(v));
  }
  Simplex<Dim> s;
  s.vertices_ = vertices;
  s.scale_ = scale;
  for (std::size_t k = 0; k < Dim; ++k) {
    s.edges_[k] = g::Sub(vertices[k + 1], vertices[0]);
  }
  double longest = 0.0;
  for (std::size_t i = 0; i <= Dim; ++i) {
    for (std::size_t j = i + 1; j <= Dim; ++j) {
      longest = std::max(longest, g::Norm(g::Sub(vertices[j], vertices[i])));
    }
  }
  const double det = g::Determinant<Dim>(s.edges_);
  double power = 1.0;
  for (std::size_t k = 0; k < Dim; ++k) {
    power *= longest;
  }
  const double q = power > 0.0 ? std::fabs(det) / power : 0.0;
  if (!(q >= (1.0 - kGeometryTolerance) * kGeometryShapeThreshold)) {
    return g::Degenerate("the simplex is below the shape threshold");
  }
  s.determinant_ = det;
  s.shape_ = q;
  constexpr std::array<double, 4> kFactorials = {1.0, 1.0, 2.0, 6.0};
  constexpr double kFactorial = kFactorials[Dim];
  s.measure_ = std::fabs(det) / kFactorial;
  for (std::size_t i = 0; i <= Dim; ++i) {
    // The other vertices span facet i; a is the first of them.
    std::array<std::size_t, Dim> f{};
    std::size_t n = 0;
    for (std::size_t j = 0; j <= Dim; ++j) {
      if (j != i) {
        f[n++] = j;
      }
    }
    const GeometryPoint<Dim>& a = vertices[f[0]];
    GeometryPoint<Dim> normal{};
    if constexpr (Dim == 1) {
      normal[0] = 1.0;
    } else if constexpr (Dim == 2) {
      const GeometryPoint<2> t = g::Sub(vertices[f[1]], a);
      normal = {t[1], -t[0]};
    } else {
      normal = g::Cross(g::Sub(vertices[f[1]], a), g::Sub(vertices[f[2]], a));
    }
    if (g::Dot(normal, g::Sub(vertices[i], a)) > 0.0) {
      normal = g::Scale(normal, -1.0);
    }
    s.normals_[i] = g::Scale(normal, 1.0 / g::Norm(normal));
  }
  return s;
}

/**
 * @brief The closed ball @f$\{x : |x - c| \le r\}@f$, @f$r > 0@f$.
 *   Well-shaped always.
 * @tparam Dim The dimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
class Ball {
 public:
  /** @return The centre @f$c@f$. */
  [[nodiscard]] const GeometryPoint<Dim>& centre() const noexcept {
    return centre_;
  }
  /** @return The radius @f$r@f$. */
  [[nodiscard]] double radius() const noexcept { return radius_; }

  /**
   * @brief The measure: @f$2r@f$, @f$\pi r^2@f$ or @f$4\pi r^3/3@f$.
   * @return The measure.
   */
  [[nodiscard]] double Measure() const noexcept {
    if constexpr (Dim == 1) {
      return 2.0 * radius_;
    } else if constexpr (Dim == 2) {
      return std::numbers::pi * radius_ * radius_;
    } else {
      return 4.0 / 3.0 * std::numbers::pi * radius_ * radius_ * radius_;
    }
  }

  /**
   * @brief The radial outward unit normal @f$(x - c) / |x - c|@f$.
   * @param[in] x The point.
   * @return The normal; kInvalidArgument outside the domain; kNumerical at
   *   the centre.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Normal(
      const GeometryPoint<Dim>& x) const noexcept {
    namespace g = internal_kernels_geometry;
    const Status s = g::CheckPoint(x);
    if (!s.ok()) {
      return s;
    }
    const GeometryPoint<Dim> d = g::Sub(x, centre_);
    const double n = g::Norm(d);
    if (n == 0.0) {
      return g::Degenerate("the point is the centre");
    }
    return g::Scale(d, 1.0 / n);
  }

  /**
   * @brief The map from the unit ball: @f$x = c + r u@f$.
   * @param[in] u The reference point.
   * @return The point, or kInvalidArgument.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Map(
      const GeometryPoint<Dim>& u) const noexcept {
    const Status s = internal_kernels_geometry::CheckPoint(u);
    if (!s.ok()) {
      return s;
    }
    GeometryPoint<Dim> x{};
    for (std::size_t k = 0; k < Dim; ++k) {
      x[k] = centre_[k] + (radius_ * u[k]);
    }
    return x;
  }

  /**
   * @brief The inverse of Map: @f$u = (x - c) / r@f$.
   * @param[in] x The point.
   * @return @f$u@f$, or kInvalidArgument.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Inverse(
      const GeometryPoint<Dim>& x) const noexcept {
    const Status s = internal_kernels_geometry::CheckPoint(x);
    if (!s.ok()) {
      return s;
    }
    GeometryPoint<Dim> u{};
    for (std::size_t k = 0; k < Dim; ++k) {
      u[k] = (x[k] - centre_[k]) / radius_;
    }
    return u;
  }

  /**
   * @brief The level function @f$s(x) = |x - c| - r@f$.
   * @param[in] x The point.
   * @return @f$s(x)@f$, or kInvalidArgument.
   */
  [[nodiscard]] Result<double> Level(
      const GeometryPoint<Dim>& x) const noexcept {
    namespace g = internal_kernels_geometry;
    const Status s = g::CheckPoint(x);
    if (!s.ok()) {
      return s;
    }
    return g::Norm(g::Sub(x, centre_)) - radius_;
  }

  /**
   * @brief Classifies a point (see the file description).
   * @param[in] x The point.
   * @param[in] tolerance The caller tolerance @f$\tau_c \ge 0@f$.
   * @return The location, or kInvalidArgument.
   */
  [[nodiscard]] Result<PointLocation> Classify(
      const GeometryPoint<Dim>& x, double tolerance = 0.0) const noexcept {
    namespace g = internal_kernels_geometry;
    const Status s = g::CheckQuery(x, tolerance);
    if (!s.ok()) {
      return s;
    }
    const double scale = std::max(scale_, g::MaxAbs(x));
    return g::Locate(g::Norm(g::Sub(x, centre_)) - radius_, tolerance, scale);
  }

 private:
  template <std::size_t D>
    requires GeometryDimension<D>
  friend Result<Ball<D>> MakeBall(const GeometryPoint<D>& centre,
                                  double radius) noexcept;

  GeometryPoint<Dim> centre_{};
  double radius_ = 1.0;
  double scale_ = 1.0;
};

/**
 * @brief Makes the ball of centre @f$c@f$ and radius @f$r@f$.
 * @param[in] centre The centre.
 * @param[in] radius The radius, positive.
 * @return The ball, or kInvalidArgument for a number outside the domain or
 *   @f$r \le 0@f$.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<Ball<Dim>> MakeBall(const GeometryPoint<Dim>& centre,
                                         double radius) noexcept {
  namespace g = internal_kernels_geometry;
  if (!g::InDomain(centre) || !InGeometryDomain(radius)) {
    return g::OutOfDomain("the centre or the radius is outside the domain");
  }
  if (!(radius > 0.0)) {
    return Status(ErrorCode::kInvalidArgument, "the radius is not positive");
  }
  Ball<Dim> b;
  b.centre_ = centre;
  b.radius_ = radius;
  b.scale_ = std::max(g::MaxAbs(centre), radius);
  return b;
}

/**
 * @brief The sphere @f$\{x : |x - c| = r\}@f$ in @f$\mathbb{R}^2@f$ (a
 *   circle) or @f$\mathbb{R}^3@f$, @f$r > 0@f$, with angular coordinates:
 *   in 2D @f$x = c + r(\cos\theta, \sin\theta)@f$; in 3D
 *   @f$x = c + r(\sin\theta\cos\varphi, \sin\theta\sin\varphi,
 *   \cos\theta)@f$ (polar angle @f$\theta@f$, azimuth @f$\varphi@f$).
 *   Well-shaped always.
 * @tparam Dim The dimension, 2 or 3.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim == 2 || Dim == 3)
class Sphere {
 public:
  /** @brief The angular coordinates: @f$\theta@f$ (2D) or
   *  @f$(\theta, \varphi)@f$ (3D). */
  using Angles = std::array<double, Dim - 1>;

  /** @return The centre @f$c@f$. */
  [[nodiscard]] const GeometryPoint<Dim>& centre() const noexcept {
    return centre_;
  }
  /** @return The radius @f$r@f$. */
  [[nodiscard]] double radius() const noexcept { return radius_; }

  /**
   * @brief The measure: @f$2\pi r@f$ (2D) or @f$4\pi r^2@f$ (3D).
   * @return The measure.
   */
  [[nodiscard]] double Measure() const noexcept {
    if constexpr (Dim == 2) {
      return 2.0 * std::numbers::pi * radius_;
    } else {
      return 4.0 * std::numbers::pi * radius_ * radius_;
    }
  }

  /**
   * @brief The radial outward unit normal @f$(x - c) / |x - c|@f$.
   * @param[in] x The point.
   * @return The normal; kInvalidArgument outside the domain; kNumerical at
   *   the centre.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Normal(
      const GeometryPoint<Dim>& x) const noexcept {
    namespace g = internal_kernels_geometry;
    const Status s = g::CheckPoint(x);
    if (!s.ok()) {
      return s;
    }
    const GeometryPoint<Dim> d = g::Sub(x, centre_);
    const double n = g::Norm(d);
    if (n == 0.0) {
      return g::Degenerate("the point is the centre");
    }
    return g::Scale(d, 1.0 / n);
  }

  /**
   * @brief The point of the given angles.
   * @param[in] angles The angles, in the domain and of magnitude at most
   *   kGeometryMaxAngle.
   * @return The point, or kInvalidArgument.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Map(
      const Angles& angles) const noexcept {
    const Status s = CheckAngles(angles);
    if (!s.ok()) {
      return s;
    }
    GeometryPoint<Dim> x{};
    if constexpr (Dim == 2) {
      x = {centre_[0] + (radius_ * std::cos(angles[0])),
           centre_[1] + (radius_ * std::sin(angles[0]))};
    } else {
      const double st = std::sin(angles[0]);
      x = {centre_[0] + (radius_ * st * std::cos(angles[1])),
           centre_[1] + (radius_ * st * std::sin(angles[1])),
           centre_[2] + (radius_ * std::cos(angles[0]))};
    }
    return x;
  }

  /**
   * @brief The area element of Map: @f$r@f$ (2D) or
   *   @f$r^2 |\sin\theta|@f$ (3D).
   * @param[in] angles The angles, as for Map.
   * @return The area element, or kInvalidArgument.
   */
  [[nodiscard]] Result<double> AreaElement(
      const Angles& angles) const noexcept {
    const Status s = CheckAngles(angles);
    if (!s.ok()) {
      return s;
    }
    if constexpr (Dim == 2) {
      return radius_;
    } else {
      return radius_ * radius_ * std::fabs(std::sin(angles[0]));
    }
  }

  /**
   * @brief The angles of the radial projection of a point onto the sphere:
   *   in 2D @f$\theta \in (-\pi, \pi]@f$; in 3D @f$\theta \in [0, \pi]@f$
   *   and @f$\varphi \in (-\pi, \pi]@f$ (@f$\varphi = 0@f$ on the axis),
   *   for either sign of a zero component.
   * @param[in] x The point.
   * @return The angles; kInvalidArgument outside the domain; kNumerical at
   *   the centre.
   */
  [[nodiscard]] Result<Angles> Inverse(
      const GeometryPoint<Dim>& x) const noexcept {
    namespace g = internal_kernels_geometry;
    const Status s = g::CheckPoint(x);
    if (!s.ok()) {
      return s;
    }
    const GeometryPoint<Dim> d = g::Sub(x, centre_);
    if (g::MaxAbs(d) == 0.0) {
      return g::Degenerate("the point is the centre");
    }
    // Adding +0 turns a negative zero into +0 (round to nearest), so the
    // azimuth on the axis is 0 and the angle on the cut is +pi, whatever the
    // signs of zero components.
    const double y = d[1] + 0.0;
    const double x0 = d[0] + 0.0;
    Angles a{};
    if constexpr (Dim == 2) {
      a[0] = std::atan2(y, x0);
    } else {
      a[0] = std::atan2(std::sqrt((x0 * x0) + (y * y)), d[2]);
      a[1] = std::atan2(y, x0);
    }
    return a;
  }

  /**
   * @brief The level function @f$s(x) = |x - c| - r@f$.
   * @param[in] x The point.
   * @return @f$s(x)@f$, or kInvalidArgument.
   */
  [[nodiscard]] Result<double> Level(
      const GeometryPoint<Dim>& x) const noexcept {
    namespace g = internal_kernels_geometry;
    const Status s = g::CheckPoint(x);
    if (!s.ok()) {
      return s;
    }
    return g::Norm(g::Sub(x, centre_)) - radius_;
  }

  /**
   * @brief Classifies a point relative to the sphere: kBoundary on it
   *   (within the band), kInside within the open ball, kOutside beyond.
   * @param[in] x The point.
   * @param[in] tolerance The caller tolerance @f$\tau_c \ge 0@f$.
   * @return The location, or kInvalidArgument.
   */
  [[nodiscard]] Result<PointLocation> Classify(
      const GeometryPoint<Dim>& x, double tolerance = 0.0) const noexcept {
    namespace g = internal_kernels_geometry;
    const Status s = g::CheckQuery(x, tolerance);
    if (!s.ok()) {
      return s;
    }
    const double scale = std::max(scale_, g::MaxAbs(x));
    return g::Locate(g::Norm(g::Sub(x, centre_)) - radius_, tolerance, scale);
  }

 private:
  template <std::size_t D>
    requires(D == 2 || D == 3)
  friend Result<Sphere<D>> MakeSphere(const GeometryPoint<D>& centre,
                                      double radius) noexcept;

  [[nodiscard]] static Status CheckAngles(const Angles& angles) noexcept {
    for (const double a : angles) {
      if (!InGeometryDomain(a) || std::fabs(a) > kGeometryMaxAngle) {
        return internal_kernels_geometry::OutOfDomain(
            "an angle is outside the domain or beyond kGeometryMaxAngle");
      }
    }
    return Status::Ok();
  }

  GeometryPoint<Dim> centre_{};
  double radius_ = 1.0;
  double scale_ = 1.0;
};

/**
 * @brief Makes the sphere of centre @f$c@f$ and radius @f$r@f$.
 * @param[in] centre The centre.
 * @param[in] radius The radius, positive.
 * @return The sphere, or kInvalidArgument for a number outside the domain
 *   or @f$r \le 0@f$.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim == 2 || Dim == 3)
[[nodiscard]] Result<Sphere<Dim>> MakeSphere(const GeometryPoint<Dim>& centre,
                                             double radius) noexcept {
  namespace g = internal_kernels_geometry;
  if (!g::InDomain(centre) || !InGeometryDomain(radius)) {
    return g::OutOfDomain("the centre or the radius is outside the domain");
  }
  if (!(radius > 0.0)) {
    return Status(ErrorCode::kInvalidArgument, "the radius is not positive");
  }
  Sphere<Dim> s;
  s.centre_ = centre;
  s.radius_ = radius;
  s.scale_ = std::max(g::MaxAbs(centre), radius);
  return s;
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_SHAPES_H_
