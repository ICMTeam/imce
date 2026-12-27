// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Convex polytopes in one to three dimensions given by half-spaces:
 *   point classification, measure, the radial map from the unit ball and
 *   the intersection of two convex cells.
 *
 * Written from the definitions; the measure is Lasserre's recursion
 * (J. B. Lasserre, "An analytical expression and an algorithm for the
 * volume of a convex polyhedron in R^n", J. Optim. Theory Appl. 39 (1983)
 * 363-377): @f$|P| = \frac{1}{D} \sum_i h_i |F_i|@f$, where @f$F_i@f$ is the
 * facet of half-space @f$i@f$ and @f$h_i@f$ the signed distance of its
 * hyperplane from a reference point, each @f$|F_i|@f$ computed the same way
 * in the hyperplane, down to intervals.
 *
 * The numeric contract of shapes.h applies. A Polytope stores each
 * half-space @f$n \cdot x \le b@f$ normalised, @f$\hat n = n / |n|@f$ and
 * @f$\hat b = b / |n|@f$; its scale is @f$S_P = \max_i |\hat b_i|@f$.
 *
 * Shape measures (threshold kGeometryShapeThreshold @f$\theta@f$):
 *
 * - MakePolytope, ToPolytope of an orthotope, IntersectPolytopes,
 *   Polytope::Facet and Polytope::scale: 1 (every input is well-shaped).
 *   They only normalise or copy half-spaces: a stored normal agrees with
 *   @f$n / |n|@f$ absolutely and a stored offset with @f$b / |n|@f$
 *   relative to its magnitude, within @f$\tau@f$; IntersectPolytopes copies
 *   the stored half-spaces exactly. Their refusals (a count outside 1 to
 *   kPolytopeMaxFacets, a zero normal, an offset beyond kPolytopeMaxOffset,
 *   a number outside the domain) are structural checks of validity, not
 *   numerical degeneracy.
 * - ToPolytope of a simplex: @f$q_s \min(1, L / V)@f$, the simplex's
 *   measure @f$q_s@f$ (shapes.h) times the decision margin of the offsets,
 *   the size @f$L@f$ (longest edge) over the vertex magnitude
 *   @f$V = \max_j |v_j|_\infty@f$. It stores the simplex's own unit normals
 *   exactly, and offsets @f$\hat n_i \cdot v@f$ (@f$v@f$ a vertex of facet
 *   @f$i@f$) within @f$\tau V@f$ of the exact value: on the vertex scale,
 *   not relative to the offset, which cancels when a facet passes near the
 *   origin.
 * - Polytope::Level and Polytope::Classify: 1 (every polytope).
 * - PolytopeMeasure: @f$q = \sigma \delta \gamma \min(1, d / S_P)@f$,
 *   where @f$d@f$ is the diameter of @f$P@f$ (@f$q = 0@f$ for an empty
 *   @f$P@f$), @f$\sigma@f$ the smallest nonzero sine of the angle between
 *   two facet normals (1 when there is none or @f$D = 1@f$), @f$\delta@f$
 *   the smallest nonzero @f$|\det(\hat n_i, \hat n_j, \hat n_k)|@f$ of
 *   three facet normals (@f$D = 3@f$; 1 otherwise), and @f$\gamma@f$ the
 *   decision margin of parallel facets: the smaller of 1 and the smallest
 *   nonzero gap @f$|\hat b_i - \hat b_j| / S_P@f$ of two facets with the
 *   same unit normal or @f$|\hat b_i + \hat b_j| / S_P@f$ of two with
 *   opposite ones (1 when there is none). Each factor is at most 1 (an
 *   opposite gap can reach 2, so the cap matters), and @f$q \ge \theta@f$
 *   therefore requires @f$\sigma, \delta, \gamma \ge \theta@f$.
 *   Exactly parallel or opposite normals (sine 0), exactly coplanar
 *   triples (determinant 0) and coincident facets (gap 0) are allowed:
 *   boxes, slabs, prisms and repeated facets are well-shaped. Of a
 *   group of parallel facets of the same direction only the tightest is
 *   counted: selection and feasibility decide on the same offset
 *   difference, so a strictly looser copy never adds a face. The accuracy
 *   scale of the measure is @f$d^D@f$.
 * - MakePolytopeMap and PolytopeMap:
 *   @f$q = \sigma \delta\, g / \max(|c|_\infty, S_P, d)@f$ with
 *   @f$g = \min_i (\hat b_i - \hat n_i \cdot c)@f$ the distance of the
 *   centre @f$c@f$ from the nearest facet hyperplane. The forward map's
 *   accuracy scale is @f$S_m \max(1, |u|_\infty)@f$ with
 *   @f$S_m = \max(|c|_\infty, d)@f$; the inverse's is
 *   @f$\max(1, |u|_\infty)@f$.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_POLYTOPE_H_
#define IMCE_KERNELS_MESH_POLYTOPE_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/mesh/shapes.h"

namespace imce {

/**
 * @brief The largest number of half-spaces of a polytope, 32.
 * @ingroup imce_kernels
 */
inline constexpr std::size_t kPolytopeMaxFacets = 32;

/**
 * @brief The largest normalised offset @f$|b| / |n|@f$ of a half-space,
 *   @f$2^{152}@f$ (above @f$\sqrt{3}\, 2^{150}@f$, so the facets of every
 *   orthotope and simplex fit).
 * @ingroup imce_kernels
 */
inline constexpr double kPolytopeMaxOffset = 0x1p152;

/**
 * @brief The half-space @f$\{x : n \cdot x \le b\}@f$.
 * @tparam Dim The dimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
struct Halfspace {
  GeometryPoint<Dim> normal{};  ///< The outward normal @f$n@f$, nonzero.
  double offset = 0.0;          ///< The offset @f$b@f$.
};

template <std::size_t Dim>
  requires GeometryDimension<Dim>
class Polytope;

namespace internal_kernels_geometry {

/**
 * @brief Builds a polytope from normalised half-spaces without checks.
 */
struct PolytopeAccess {
  /**
   * @brief Adopts normalised half-spaces.
   * @param[in] facets The half-spaces, unit normals, at most
   *   kPolytopeMaxFacets.
   * @return The polytope.
   */
  template <std::size_t Dim>
  [[nodiscard]] static Polytope<Dim> Adopt(
      std::span<const Halfspace<Dim>> facets) noexcept;
};

}  // namespace internal_kernels_geometry

/**
 * @brief The convex polytope @f$\bigcap_i \{x : \hat n_i \cdot x \le \hat
 *   b_i\}@f$ of one to kPolytopeMaxFacets half-spaces (possibly empty or
 *   unbounded; the measure and the radial map refuse an unbounded one).
 * @tparam Dim The dimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
class Polytope {
 public:
  /** @return The number of half-spaces. */
  [[nodiscard]] std::size_t facet_count() const noexcept { return count_; }

  /** @return The scale @f$S_P = \max_i |\hat b_i|@f$. */
  [[nodiscard]] double scale() const noexcept { return scale_; }

  /**
   * @brief A stored (normalised) half-space.
   * @param[in] facet The index, below facet_count().
   * @return The half-space with unit normal, or kIndex.
   */
  [[nodiscard]] Result<Halfspace<Dim>> Facet(std::size_t facet) const noexcept {
    if (facet >= count_) {
      return Status(ErrorCode::kIndex,
                    "the facet index is outside the polytope");
    }
    return facets_[facet];
  }

  /**
   * @brief The level function @f$s(x) = \max_i (\hat n_i \cdot x - \hat
   *   b_i)@f$, the largest signed distance to a facet hyperplane.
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
   * @brief Classifies a point (see shapes.h); the scale is the larger of
   *   @f$S_P@f$ and @f$|x|_\infty@f$.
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
  friend struct internal_kernels_geometry::PolytopeAccess;

  [[nodiscard]] double LevelOf(const GeometryPoint<Dim>& x) const noexcept {
    double s = -std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < count_; ++i) {
      s = std::max(s, internal_kernels_geometry::Dot(facets_[i].normal, x) -
                          facets_[i].offset);
    }
    return s;
  }

  std::array<Halfspace<Dim>, kPolytopeMaxFacets> facets_{};
  std::size_t count_ = 0;
  double scale_ = 0.0;
};

namespace internal_kernels_geometry {

template <std::size_t Dim>
Polytope<Dim> PolytopeAccess::Adopt(
    std::span<const Halfspace<Dim>> facets) noexcept {
  Polytope<Dim> p;
  p.count_ = facets.size();
  for (std::size_t i = 0; i < facets.size(); ++i) {
    p.facets_[i] = facets[i];
    p.scale_ = std::max(p.scale_, std::fabs(facets[i].offset));
  }
  return p;
}

}  // namespace internal_kernels_geometry

/**
 * @brief Makes the polytope of the given half-spaces.
 * @param[in] facets The half-spaces @f$n_i \cdot x \le b_i@f$.
 * @return The polytope; kShape for no half-space or more than
 *   kPolytopeMaxFacets; kInvalidArgument for a number outside the domain, a
 *   zero normal or a normalised offset beyond kPolytopeMaxOffset.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<Polytope<Dim>> MakePolytope(
    std::span<const Halfspace<Dim>> facets) noexcept {
  namespace g = internal_kernels_geometry;
  if (facets.empty() || facets.size() > kPolytopeMaxFacets) {
    return Status(ErrorCode::kShape,
                  "a polytope has 1 to kPolytopeMaxFacets half-spaces");
  }
  std::array<Halfspace<Dim>, kPolytopeMaxFacets> unit{};
  for (std::size_t i = 0; i < facets.size(); ++i) {
    const Halfspace<Dim>& h = facets[i];
    if (!g::InDomain(h.normal) || !InGeometryDomain(h.offset)) {
      return g::OutOfDomain("a half-space number is outside the domain");
    }
    const double n = g::Norm(h.normal);
    if (n == 0.0) {
      return Status(ErrorCode::kInvalidArgument, "a normal is zero");
    }
    unit[i].normal = g::Scale(h.normal, 1.0 / n);
    unit[i].offset = h.offset / n;
    if (std::fabs(unit[i].offset) > kPolytopeMaxOffset) {
      return Status(ErrorCode::kInvalidArgument,
                    "a normalised offset is beyond kPolytopeMaxOffset");
    }
  }
  return g::PolytopeAccess::Adopt<Dim>(
      std::span<const Halfspace<Dim>>(unit.data(), facets.size()));
}

/**
 * @brief The polytope of an orthotope's facets, in its facet order.
 * @param[in] box The orthotope.
 * @return The polytope.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Polytope<Dim> ToPolytope(const Orthotope<Dim>& box) noexcept {
  std::array<Halfspace<Dim>, 2 * Dim> f{};
  for (std::size_t k = 0; k < Dim; ++k) {
    f[2 * k].normal[k] = -1.0;
    f[2 * k].offset = -box.lower()[k];
    f[(2 * k) + 1].normal[k] = 1.0;
    f[(2 * k) + 1].offset = box.upper()[k];
  }
  return internal_kernels_geometry::PolytopeAccess::Adopt<Dim>(f);
}

/**
 * @brief The polytope of a simplex's facets, facet @f$i@f$ opposite vertex
 *   @f$i@f$.
 * @param[in] simplex The simplex.
 * @return The polytope.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Polytope<Dim> ToPolytope(const Simplex<Dim>& simplex) noexcept {
  std::array<Halfspace<Dim>, Dim + 1> f{};
  for (std::size_t i = 0; i <= Dim; ++i) {
    f[i].normal = *simplex.Normal(i);
    f[i].offset = internal_kernels_geometry::Dot(
        f[i].normal, simplex.vertices()[i == 0 ? 1 : 0]);
  }
  return internal_kernels_geometry::PolytopeAccess::Adopt<Dim>(f);
}

/**
 * @brief The intersection of two convex cells: the polytope of both lists
 *   of half-spaces (first's, then second's).
 * @param[in] first The first polytope.
 * @param[in] second The second polytope.
 * @return The polytope, or kShape when together they have more than
 *   kPolytopeMaxFacets half-spaces.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<Polytope<Dim>> IntersectPolytopes(
    const Polytope<Dim>& first, const Polytope<Dim>& second) noexcept {
  const std::size_t m = first.facet_count() + second.facet_count();
  if (m > kPolytopeMaxFacets) {
    return Status(ErrorCode::kShape,
                  "the intersection has more than kPolytopeMaxFacets "
                  "half-spaces");
  }
  std::array<Halfspace<Dim>, kPolytopeMaxFacets> f{};
  for (std::size_t i = 0; i < first.facet_count(); ++i) {
    f[i] = *first.Facet(i);
  }
  for (std::size_t i = 0; i < second.facet_count(); ++i) {
    f[first.facet_count() + i] = *second.Facet(i);
  }
  return internal_kernels_geometry::PolytopeAccess::Adopt<Dim>(
      std::span<const Halfspace<Dim>>(f.data(), m));
}

namespace internal_kernels_geometry {

/**
 * @brief A constraint @f$a \cdot y \le c@f$ of Lasserre's recursion in
 *   @f$\mathbb{R}^K@f$, with @f$|a| = 1@f$, or a pure feasibility condition
 *   @f$0 \le c@f$ when the constraint is parallel to the current subspace.
 */
template <std::size_t K>
struct LasserreConstraint {
  GeometryPoint<K> a{};   ///< The unit normal (unused when parallel).
  double c = 0.0;         ///< The offset.
  bool parallel = false;  ///< Whether only @f$0 \le c@f$ is required.
};

/**
 * @brief The length below which a restricted constraint is taken as
 *   parallel to the subspace, @f$2^{-30}@f$. Restricted to a facet, a
 *   normal has length the sine @f$\ge \sigma@f$ of its angle with the
 *   facet's; restricted further to an edge (3D), length
 *   @f$|\det(\hat n_i, \hat n_j, \hat n_k)| / \sin \ge \delta@f$. A
 *   well-shaped polytope has @f$\sigma, \delta \ge \theta@f$, so every
 *   length is either at least @f$\theta@f$ or exactly 0 up to rounding.
 */
inline constexpr double kParallelSine = 0x1p-30;

/**
 * @brief The relative band, @f$2^{-40}@f$ of the scale, within which a
 *   parallel constraint counts as satisfied or two facets as coincident
 *   (far above the rounding of the offsets, far below @f$\tau@f$).
 */
inline constexpr double kCoincidenceBand = 0x1p-40;

/**
 * @brief The affine frame @f$x = o + B z@f$ of a subspace of dimension
 *   @f$K@f$ in @f$\mathbb{R}^D@f$, used to report the vertices met.
 */
template <std::size_t D, std::size_t K>
struct LasserreFrame {
  GeometryPoint<D> origin{};                ///< @f$o@f$.
  std::array<GeometryPoint<D>, K> basis{};  ///< The columns of @f$B@f$.
};

/**
 * @brief The running state of one pass: the bounding box of the vertices
 *   met and whether an unbounded interval was met.
 */
template <std::size_t D>
struct LasserreState {
  GeometryPoint<D> low{};   ///< The lower corner of the vertices met.
  GeometryPoint<D> high{};  ///< The upper corner of the vertices met.
  bool any = false;         ///< Whether a vertex was met.
  bool unbounded = false;   ///< Whether an unbounded interval was met.
  double band = 0.0;        ///< The absolute coincidence band.
};

/**
 * @brief An orthonormal basis of the complement of a unit vector of
 *   @f$\mathbb{R}^K@f$, @f$K = 2, 3@f$.
 * @param[in] a The unit vector.
 * @return @f$K - 1@f$ orthonormal vectors orthogonal to @f$a@f$.
 */
template <std::size_t K>
[[nodiscard]] inline std::array<GeometryPoint<K>, K - 1> Complement(
    const GeometryPoint<K>& a) noexcept {
  std::array<GeometryPoint<K>, K - 1> e{};
  if constexpr (K == 2) {
    e[0] = {-a[1], a[0]};
  } else {
    // Cross a with the axis of its smallest component (well conditioned).
    std::size_t m = 0;
    for (std::size_t k = 1; k < 3; ++k) {
      if (std::fabs(a[k]) < std::fabs(a[m])) {
        m = k;
      }
    }
    GeometryPoint<3> axis{};
    axis[m] = 1.0;
    const GeometryPoint<3> u = Cross(a, axis);
    e[0] = Scale(u, 1.0 / Norm(u));
    e[1] = Cross(a, e[0]);
  }
  return e;
}

/**
 * @brief Records a vertex in the pass state.
 * @param[in] x The vertex.
 * @param[in,out] state The pass state.
 */
template <std::size_t D>
inline void RecordVertex(const GeometryPoint<D>& x,
                         LasserreState<D>& state) noexcept {
  for (std::size_t k = 0; k < D; ++k) {
    state.low[k] = state.any ? std::min(state.low[k], x[k]) : x[k];
    state.high[k] = state.any ? std::max(state.high[k], x[k]) : x[k];
  }
  state.any = true;
}

/**
 * @brief The length of the interval @f$\{z : a_j z \le c_j\}@f$ (the base
 *   of the recursion), recording its ends as vertices.
 * @param[in] cons The constraints, @f$a_j = \pm 1@f$, none infeasible and
 *   parallel.
 * @param[in] m Their number.
 * @param[in] frame The frame of the line.
 * @param[in,out] state The pass state.
 * @return The length (0 for an empty interval; meaningless when
 *   `state.unbounded` was set).
 */
template <std::size_t D>
[[nodiscard]] double LasserreInterval(const LasserreConstraint<1>* cons,
                                      std::size_t m,
                                      const LasserreFrame<D, 1>& frame,
                                      LasserreState<D>& state) noexcept {
  double lo = -std::numeric_limits<double>::infinity();
  double hi = std::numeric_limits<double>::infinity();
  for (std::size_t j = 0; j < m; ++j) {
    if (cons[j].parallel) {
      continue;
    }
    if (cons[j].a[0] > 0.0) {
      hi = std::min(hi, cons[j].c);
    } else {
      lo = std::max(lo, -cons[j].c);
    }
  }
  if (std::isinf(lo) || std::isinf(hi)) {
    state.unbounded = true;
    return 0.0;
  }
  if (!(hi > lo)) {
    return 0.0;
  }
  for (const double z : {lo, hi}) {
    GeometryPoint<D> x = frame.origin;
    for (std::size_t k = 0; k < D; ++k) {
      x[k] += z * frame.basis[0][k];
    }
    RecordVertex(x, state);
  }
  return hi - lo;
}

/**
 * @brief Restricts the constraints to the hyperplane of constraint @f$i@f$,
 *   parametrised as @f$y = c_i a_i + E z@f$ with an orthonormal basis
 *   @f$E@f$ of @f$a_i^\perp@f$: @f$(E^T a_j) \cdot z \le c_j - c_i (a_j
 *   \cdot a_i)@f$, normalised, or parallel when @f$|E^T a_j|@f$ is at most
 *   kParallelSine.
 * @param[in] cons The constraints.
 * @param[in] m Their number.
 * @param[in] i The face's constraint, not parallel.
 * @param[in] e The basis @f$E@f$.
 * @param[in] band The coincidence band.
 * @param[out] face The @f$m - 1@f$ restricted constraints.
 * @return False when a constraint @f$j@f$ of the same direction and
 *   offset within the band is tighter (@f$c_j < c_i@f$), or equal and
 *   earlier: of each such group of coincident constraints exactly the
 *   tightest (the first among equals) is counted, whatever the order;
 *   true otherwise.
 */
template <std::size_t K>
[[nodiscard]] bool RestrictToFace(const LasserreConstraint<K>* cons,
                                  std::size_t m, std::size_t i,
                                  const std::array<GeometryPoint<K>, K - 1>& e,
                                  double band,
                                  LasserreConstraint<K - 1>* face) noexcept {
  const GeometryPoint<K>& ai = cons[i].a;
  bool counted = true;
  std::size_t n = 0;
  for (std::size_t j = 0; j < m; ++j) {
    if (j == i) {
      continue;
    }
    LasserreConstraint<K - 1>& f = face[n++];
    if (cons[j].parallel) {
      f = {{}, cons[j].c, true};
      continue;
    }
    const double cosine = Dot(cons[j].a, ai);
    f.c = cons[j].c - (cons[i].c * cosine);
    for (std::size_t k = 0; k + 1 < K; ++k) {
      f.a[k] = Dot(e[k], cons[j].a);
    }
    const double len = Norm(f.a);
    f.parallel = len <= kParallelSine;
    if (f.parallel) {
      // Selection and feasibility decide on the same number: the offset
      // difference c_j - c_i for the same direction (c_j + c_i for the
      // opposite one), not on c_j - c_i (a_j . a_i), whose rounded cosine
      // could let a looser constraint pass both tests. The difference is
      // antisymmetric in (i, j) even after rounding, so of a coincident
      // group exactly one member survives, and a strictly looser one is
      // either within the band (not counted) or beyond it (face empty).
      const double d =
          cosine > 0.0 ? cons[j].c - cons[i].c : cons[j].c + cons[i].c;
      f.c = d;
      if (cosine > 0.0 && std::fabs(d) <= band &&
          (d < 0.0 || (d == 0.0 && j < i))) {
        counted = false;
      }
    } else {
      f.a = Scale(f.a, 1.0 / len);
      f.c /= len;
    }
  }
  return counted;
}

/**
 * @brief The @f$K@f$-dimensional measure of @f$\{y : a_j \cdot y \le c_j\}@f$
 *   by Lasserre's recursion, @f$\frac{1}{K} \sum_i c_i |F_i|@f$, recording
 *   the vertices met in a pass state.
 * @param[in] cons The constraints.
 * @param[in] m Their number.
 * @param[in] frame The frame of the subspace.
 * @param[in,out] state The pass state.
 * @return The measure (0 for an empty set; meaningless when
 *   `state.unbounded` was set).
 */
template <std::size_t D, std::size_t K>
[[nodiscard]] double LasserreMeasure(const LasserreConstraint<K>* cons,
                                     std::size_t m,
                                     const LasserreFrame<D, K>& frame,
                                     LasserreState<D>& state) noexcept {
  for (std::size_t j = 0; j < m; ++j) {
    if (cons[j].parallel && cons[j].c < -state.band) {
      return 0.0;  // An infeasible parallel constraint: the set is empty.
    }
  }
  if constexpr (K == 1) {
    return LasserreInterval<D>(cons, m, frame, state);
  } else {
    // Every parallel constraint is satisfied here: with no other one the
    // set is all of R^K, a nonempty face of the polytope, so it is
    // unbounded.
    bool bounding = false;
    for (std::size_t j = 0; j < m; ++j) {
      bounding = bounding || !cons[j].parallel;
    }
    if (!bounding) {
      state.unbounded = true;
      return 0.0;
    }
    double total = 0.0;
    std::array<LasserreConstraint<K - 1>, kPolytopeMaxFacets> face{};
    for (std::size_t i = 0; i < m; ++i) {
      if (cons[i].parallel) {
        continue;
      }
      const std::array<GeometryPoint<K>, K - 1> e = Complement<K>(cons[i].a);
      if (!RestrictToFace<K>(cons, m, i, e, state.band, face.data())) {
        continue;
      }
      LasserreFrame<D, K - 1> sub;
      sub.origin = frame.origin;
      for (std::size_t l = 0; l < K; ++l) {
        for (std::size_t k = 0; k < D; ++k) {
          sub.origin[k] += cons[i].c * cons[i].a[l] * frame.basis[l][k];
        }
      }
      for (std::size_t b = 0; b + 1 < K; ++b) {
        for (std::size_t k = 0; k < D; ++k) {
          double sum = 0.0;
          for (std::size_t l = 0; l < K; ++l) {
            sum += e[b][l] * frame.basis[l][k];
          }
          sub.basis[b][k] = sum;
        }
      }
      total +=
          cons[i].c * LasserreMeasure<D, K - 1>(face.data(), m - 1, sub, state);
    }
    return total / static_cast<double>(K);
  }
}

/**
 * @brief One pass of Lasserre's recursion about a reference point.
 * @param[in] polytope The polytope.
 * @param[in] origin The reference point @f$o@f$.
 * @param[in,out] state The pass state (its band set by the caller).
 * @return The measure.
 */
template <std::size_t Dim>
[[nodiscard]] double LasserrePass(const Polytope<Dim>& polytope,
                                  const GeometryPoint<Dim>& origin,
                                  LasserreState<Dim>& state) noexcept {
  std::array<LasserreConstraint<Dim>, kPolytopeMaxFacets> cons{};
  const std::size_t m = polytope.facet_count();
  for (std::size_t i = 0; i < m; ++i) {
    const Halfspace<Dim> h = *polytope.Facet(i);
    cons[i] = {h.normal, h.offset - Dot(h.normal, origin), false};
  }
  LasserreFrame<Dim, Dim> frame;
  frame.origin = origin;
  for (std::size_t k = 0; k < Dim; ++k) {
    frame.basis[k][k] = 1.0;
  }
  return LasserreMeasure<Dim, Dim>(cons.data(), m, frame, state);
}

/**
 * @brief The bounding box of a polytope's vertices (first pass of
 *   PolytopeMeasure).
 * @param[in] polytope The polytope.
 * @param[out] state The pass state: `any` is false for an empty polytope.
 * @return OK, or kNumerical for an unbounded polytope.
 */
template <std::size_t Dim>
[[nodiscard]] Status VertexBox(const Polytope<Dim>& polytope,
                               LasserreState<Dim>& state) noexcept {
  state = {};
  state.band = kCoincidenceBand * polytope.scale();
  static_cast<void>(LasserrePass(polytope, GeometryPoint<Dim>{}, state));
  if (state.unbounded) {
    return Status(ErrorCode::kNumerical, "the polytope is unbounded");
  }
  return Status::Ok();
}

}  // namespace internal_kernels_geometry

/**
 * @brief The measure (length, area or volume) of a bounded polytope, by
 *   Lasserre's recursion about the centre of the bounding box of its
 *   vertices (found by a first pass about the origin). Accurate to
 *   @f$\tau d^D@f$ for @f$q \ge \theta@f$ (see the file description); an
 *   empty polytope measures 0.
 * @param[in] polytope The polytope.
 * @return The measure, or kNumerical when the polytope is unbounded (or,
 *   below the shape threshold, may be taken as such).
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<double> PolytopeMeasure(
    const Polytope<Dim>& polytope) noexcept {
  namespace g = internal_kernels_geometry;
  g::LasserreState<Dim> box;
  const Status s = g::VertexBox(polytope, box);
  if (!s.ok()) {
    return s;
  }
  if (!box.any) {
    return 0.0;
  }
  GeometryPoint<Dim> centre{};
  for (std::size_t k = 0; k < Dim; ++k) {
    centre[k] = box.low[k] + (0.5 * (box.high[k] - box.low[k]));
  }
  g::LasserreState<Dim> state;
  state.band = box.band;
  const double v = g::LasserrePass(polytope, centre, state);
  if (state.unbounded) {
    return Status(ErrorCode::kNumerical, "the polytope is unbounded");
  }
  return std::max(0.0, v);
}

/**
 * @brief The radial map from the closed unit ball onto a bounded polytope
 *   about an interior centre @f$c@f$: @f$x = c + u / \gamma(u / |u|)@f$,
 *   linear on each ray, taking the unit sphere onto the boundary, with the
 *   gauge @f$\gamma(v) = \max_i \hat n_i \cdot v / g_i@f$ and
 *   @f$g_i = \hat b_i - \hat n_i \cdot c > 0@f$. Shape measure: see the
 *   file description.
 * @tparam Dim The dimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
class PolytopeMap {
 public:
  /** @return The centre @f$c@f$. */
  [[nodiscard]] const GeometryPoint<Dim>& centre() const noexcept {
    return centre_;
  }

  /**
   * @brief The image of a reference point (any point in the domain; the
   *   unit ball maps onto the polytope).
   * @param[in] u The reference point.
   * @return @f$x@f$, or kInvalidArgument.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Map(
      const GeometryPoint<Dim>& u) const noexcept {
    namespace g = internal_kernels_geometry;
    const Status s = g::CheckPoint(u);
    if (!s.ok()) {
      return s;
    }
    const double n = g::Norm(u);
    if (n == 0.0) {
      return centre_;
    }
    const double gauge = Gauge(g::Scale(u, 1.0 / n));
    GeometryPoint<Dim> x{};
    for (std::size_t k = 0; k < Dim; ++k) {
      x[k] = centre_[k] + (u[k] / gauge);
    }
    return x;
  }

  /**
   * @brief The inverse of Map: @f$u = v\, \gamma(v / |v|)@f$ with
   *   @f$v = x - c@f$.
   * @param[in] x The point.
   * @return @f$u@f$, or kInvalidArgument.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Inverse(
      const GeometryPoint<Dim>& x) const noexcept {
    namespace g = internal_kernels_geometry;
    const Status s = g::CheckPoint(x);
    if (!s.ok()) {
      return s;
    }
    const GeometryPoint<Dim> v = g::Sub(x, centre_);
    const double n = g::Norm(v);
    if (n == 0.0) {
      return GeometryPoint<Dim>{};
    }
    return g::Scale(v, Gauge(g::Scale(v, 1.0 / n)));
  }

 private:
  template <std::size_t D>
    requires GeometryDimension<D>
  friend Result<PolytopeMap<D>> MakePolytopeMap(
      const Polytope<D>& polytope, const GeometryPoint<D>& centre) noexcept;

  [[nodiscard]] double Gauge(const GeometryPoint<Dim>& d) const noexcept {
    double gauge = 0.0;
    for (std::size_t i = 0; i < count_; ++i) {
      gauge = std::max(
          gauge, internal_kernels_geometry::Dot(normals_[i], d) / gaps_[i]);
    }
    return gauge;
  }

  std::array<GeometryPoint<Dim>, kPolytopeMaxFacets> normals_{};
  std::array<double, kPolytopeMaxFacets> gaps_{};
  std::size_t count_ = 0;
  GeometryPoint<Dim> centre_{};
};

/**
 * @brief Makes the radial map of a bounded polytope about a centre.
 * @param[in] polytope The polytope.
 * @param[in] centre The centre, strictly inside.
 * @return The map; kInvalidArgument for a centre coordinate outside the
 *   domain (checked first) or a centre within @f$\tau S@f$ of a facet
 *   hyperplane or outside (@f$S = \max(|c|_\infty, S_P)@f$); kNumerical
 *   for an unbounded polytope (or, below the shape threshold, one that may
 *   be taken as such).
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<PolytopeMap<Dim>> MakePolytopeMap(
    const Polytope<Dim>& polytope, const GeometryPoint<Dim>& centre) noexcept {
  namespace g = internal_kernels_geometry;
  const Status s = g::CheckPoint(centre);
  if (!s.ok()) {
    return s;
  }
  g::LasserreState<Dim> box;
  const Status b = g::VertexBox(polytope, box);
  if (!b.ok()) {
    return b;
  }
  const double scale = std::max(g::MaxAbs(centre), polytope.scale());
  PolytopeMap<Dim> map;
  map.centre_ = centre;
  map.count_ = polytope.facet_count();
  for (std::size_t i = 0; i < map.count_; ++i) {
    const Halfspace<Dim> h = *polytope.Facet(i);
    map.normals_[i] = h.normal;
    map.gaps_[i] = h.offset - g::Dot(h.normal, centre);
    if (!(map.gaps_[i] > kGeometryTolerance * scale)) {
      return Status(ErrorCode::kInvalidArgument,
                    "the centre is not strictly inside the polytope");
    }
  }
  return map;
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_POLYTOPE_H_
