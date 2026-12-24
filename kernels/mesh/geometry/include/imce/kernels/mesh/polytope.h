// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Convex polytopes in any dimension, given by their facet
 *   half-spaces: measure, normals, a radial coordinate map, point
 *   classification and the intersection of convex cells.
 *
 * Written from the definitions. A Polytope is the intersection of at most
 * kPolytopeMaxFacets half-spaces @f$n_i \cdot x \le c_i@f$ with unit
 * normals @f$n_i@f$ (MakePolytope() normalises them). Its level function is
 * @f$s(x) = \max_i (n_i \cdot x - c_i)@f$, the largest signed distance to a
 * facet hyperplane, and @f$S@f$, the scale of its predicates, is the
 * largest magnitude of the normalised offsets @f$c_i@f$ and of the point
 * (see shapes.h for the numeric contract and the classification).
 *
 * PolytopeMeasure() computes the volume from the vertices, by the pyramid
 * decomposition of Lasserre's recursion (J. B. Lasserre, J. Optim. Theory
 * Appl. 39 (1983) 363--377): @f$\mathrm{vol}_k(F) = \frac{1}{k} \sum_G
 * h_G\, \mathrm{vol}_{k-1}(G)@f$ over the facets @f$G@f$ of a face @f$F@f$,
 * @f$h_G@f$ the distance from the mean of the vertices of @f$F@f$ to the
 * affine hull of @f$G@f$, down to edges (the distance of their ends). The
 * polytope is first translated to the mean @f$z@f$ of its vertices and
 * scaled by the power of two that brings its largest translated offset
 * @f$S_z = \max_i |c_i - n_i \cdot z|@f$ over the constraints kept by
 * merging parallel ones (below) into @f$[1/2, 1)@f$; the
 * tolerances of the measure below are @f$\epsilon S_z@f$, which is at most
 * the band @f$\epsilon S@f$ of the call (up to rounding) and does not
 * depend on where the polytope lies. Two normals are parallel when they agree,
 * or are opposite, to kGeometryTolerance @f$\epsilon = 2^{-40}@f$ in every
 * component (the predicate band of unit vectors): parallel half-spaces of
 * the same direction are replaced by the tightest (grouped by the
 * connected components of that relation), and an opposite pair whose
 * offsets sum to at most @f$\epsilon S_z@f$ makes the polytope flat or empty
 * (measure 0). Each vertex is solved once from Dim facet equations whose
 * normals are independent beyond the band, by Householder QR, and kept
 * when it violates no half-space by more than @f$\epsilon S_z@f$; the
 * half-spaces within @f$\epsilon S_z@f$ of it are tight there, and vertices
 * with the same tight set are one. A face is the set of vertices at which
 * its constraints are tight, so every face uses the same vertices and
 * adjacent facets agree on their common vertices: the result is the volume
 * of the hull of the computed vertices to rounding. A polytope whose
 * normals do not bound every direction (the polar set
 * @f$\{v : n_i \cdot v \le 1\}@f$ is unbounded, judged by Lasserre's
 * recursion on the restricted constraints, NormalsBound()) is refused as
 * unbounded unless an opposite pair makes it flat or empty.
 *
 * Every input number is in the domain of the numeric contract (see
 * shapes.h).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_POLYTOPE_H_
#define IMCE_KERNELS_MESH_POLYTOPE_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/mesh/shapes.h"

namespace imce {

/**
 * @brief The largest number of facets a Polytope holds.
 * @ingroup imce_kernels
 */
inline constexpr std::size_t kPolytopeMaxFacets = 64;

/**
 * @brief The half-space @f$\{x : n \cdot x \le c\}@f$.
 * @tparam Dim The dimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
struct Halfspace {
  GeometryPoint<Dim> normal{};  ///< The outward normal @f$n@f$.
  double offset = 0.0;          ///< The offset @f$c@f$.
};

namespace internal_kernels_polytope {
struct PolytopeAccess;
}  // namespace internal_kernels_polytope

/**
 * @brief A convex polytope, the intersection of its facet half-spaces with
 *   unit normals; made by MakePolytope(), ToPolytope() or
 *   IntersectPolytopes().
 *
 * The facets are stored as given, redundant ones included; the set may be
 * empty or unbounded (PolytopeMeasure() refuses an unbounded one).
 * @tparam Dim The dimension, from 1 to kGeometryMaxDimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
class Polytope {
 public:
  /// @return the number of facet half-spaces.
  [[nodiscard]] std::size_t facet_count() const noexcept { return count_; }

  /**
   * @brief A facet half-space, with its unit outward normal.
   * @param[in] facet The facet, @f$0 \le i <@f$ facet_count() (checked).
   * @return The half-space, or kIndex.
   */
  [[nodiscard]] Result<Halfspace<Dim>> Facet(std::size_t facet) const noexcept {
    if (facet >= count_) {
      return Status(ErrorCode::kIndex,
                    "the facet index is outside the polytope");
    }
    return facets_[facet];
  }

  /**
   * @brief The level function @f$\max_i (n_i \cdot x - c_i)@f$ (minus
   *   infinity without facets).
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
            tolerance,
            std::fmax(OffsetScale(), internal_kernels_shapes::MaxAbs(x))));
  }

  /// @return the largest magnitude of the normalised offsets (0 without
  /// facets).
  [[nodiscard]] double OffsetScale() const noexcept {
    double scale = 0.0;
    for (std::size_t i = 0; i < count_; ++i) {
      scale = std::fmax(scale, std::fabs(facets_[i].offset));
    }
    return scale;
  }

 private:
  template <std::size_t D>
    requires(D >= 1 && D <= kGeometryMaxDimension)
  friend Result<Polytope<D>> MakePolytope(
      std::span<const Halfspace<D>> halfspaces) noexcept;

  friend struct internal_kernels_polytope::PolytopeAccess;

  Polytope() noexcept = default;

  // The level function of a point in the domain.
  [[nodiscard]] double LevelOf(const GeometryPoint<Dim>& x) const noexcept {
    double level = -std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < count_; ++i) {
      level =
          std::fmax(level, internal_kernels_shapes::Dot(facets_[i].normal, x) -
                               facets_[i].offset);
    }
    return level;
  }

  std::array<Halfspace<Dim>, kPolytopeMaxFacets> facets_{};
  std::size_t count_ = 0;
};

/**
 * @brief The polytope of the given half-spaces, with each normal and offset
 *   divided by the norm of the normal.
 *
 * The division scales by the largest component of the normal first, so
 * that no intermediate overflows.
 * @param[in] halfspaces At most kPolytopeMaxFacets half-spaces (none gives
 *   the whole space).
 * @return The polytope, kShape for more than kPolytopeMaxFacets half-spaces
 *   or kInvalidArgument for a normal component or offset outside the
 *   domain, a zero normal or a normalised offset beyond
 *   kGeometryMaxMagnitude in magnitude.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
[[nodiscard]] Result<Polytope<Dim>> MakePolytope(
    std::span<const Halfspace<Dim>> halfspaces) noexcept {
  if (halfspaces.size() > kPolytopeMaxFacets) {
    return Status(ErrorCode::kShape, "too many half-spaces");
  }
  Polytope<Dim> polytope;
  for (const Halfspace<Dim>& h : halfspaces) {
    if (!internal_kernels_shapes::InDomain(h.normal) ||
        !internal_kernels_shapes::InDomain(h.offset)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    Halfspace<Dim>& stored = polytope.facets_[polytope.count_];
    if (!internal_kernels_shapes::Normalise(h.normal, h.offset, stored.normal,
                                            stored.offset) ||
        !(std::fabs(stored.offset) <= kGeometryMaxMagnitude)) {
      return Status(ErrorCode::kInvalidArgument,
                    "a normal is zero or its normalised offset is beyond "
                    "kGeometryMaxMagnitude");
    }
    ++polytope.count_;
  }
  return polytope;
}

namespace internal_kernels_polytope {

/// Builds polytopes from half-spaces whose normals are already unit
/// vectors (facets of shapes and of other polytopes), without normalising
/// them again.
struct PolytopeAccess {
  /**
   * @brief The polytope of unit half-spaces.
   * @param[in] halfspaces At most kPolytopeMaxFacets half-spaces with unit
   *   normals and finite offsets (the caller's guarantee).
   * @return The polytope.
   */
  template <std::size_t Dim>
  [[nodiscard]] static Polytope<Dim> Adopt(
      std::span<const Halfspace<Dim>> halfspaces) noexcept {
    Polytope<Dim> polytope;
    for (const Halfspace<Dim>& h : halfspaces) {
      polytope.facets_[polytope.count_++] = h;
    }
    return polytope;
  }
};

}  // namespace internal_kernels_polytope

/**
 * @brief The orthotope as a polytope, with its facets in the orthotope's
 *   order: @f$-x_k \le -\ell_k@f$ and @f$x_k \le u_k@f$.
 * @param[in] box The orthotope.
 * @return The polytope.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
[[nodiscard]] Polytope<Dim> ToPolytope(const Orthotope<Dim>& box) noexcept {
  std::array<Halfspace<Dim>, 2 * Dim> facets{};
  for (std::size_t k = 0; k < Dim; ++k) {
    facets[2 * k].normal[k] = -1.0;
    facets[2 * k].offset = -box.lower()[k];
    facets[(2 * k) + 1].normal[k] = 1.0;
    facets[(2 * k) + 1].offset = box.upper()[k];
  }
  static_assert(2 * Dim <= kPolytopeMaxFacets, "the box has too many facets");
  return internal_kernels_polytope::PolytopeAccess::Adopt<Dim>(facets);
}

/**
 * @brief The simplex as a polytope, facet @f$i@f$ opposite vertex
 *   @f$v_i@f$ with the simplex's FacetNormal() and FacetOffset() (unit
 *   normals and finite offsets, taken as they are).
 * @param[in] simplex The simplex.
 * @return The polytope.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
[[nodiscard]] Polytope<Dim> ToPolytope(const Simplex<Dim>& simplex) noexcept {
  static_assert(Dim + 1 <= kPolytopeMaxFacets,
                "the simplex has too many facets");
  std::array<Halfspace<Dim>, Dim + 1> facets{};
  for (std::size_t i = 0; i <= Dim; ++i) {
    facets[i].normal = *simplex.FacetNormal(i);
    facets[i].offset = *simplex.FacetOffset(i);
  }
  return internal_kernels_polytope::PolytopeAccess::Adopt<Dim>(facets);
}

/**
 * @brief The intersection of two convex cells: the polytope of the facets
 *   of `a` followed by those of `b`, taken as they are.
 * @param[in] a The first polytope.
 * @param[in] b The second polytope.
 * @return The intersection (possibly empty), or kShape when it would have
 *   more than kPolytopeMaxFacets facets.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
[[nodiscard]] Result<Polytope<Dim>> IntersectPolytopes(
    const Polytope<Dim>& a, const Polytope<Dim>& b) noexcept {
  if (a.facet_count() + b.facet_count() > kPolytopeMaxFacets) {
    return Status(ErrorCode::kShape, "the intersection has too many facets");
  }
  std::array<Halfspace<Dim>, kPolytopeMaxFacets> facets{};
  std::size_t count = 0;
  for (std::size_t i = 0; i < a.facet_count(); ++i) {
    facets[count++] = *a.Facet(i);
  }
  for (std::size_t i = 0; i < b.facet_count(); ++i) {
    facets[count++] = *b.Facet(i);
  }
  return internal_kernels_polytope::PolytopeAccess::Adopt<Dim>(
      std::span<const Halfspace<Dim>>(facets.data(), count));
}

namespace internal_kernels_polytope {

/// The tolerance of parallel unit normals (see the file description).
inline constexpr double kRelative = kGeometryTolerance;

/// The relative uncertainty of an offset (see the file description).
inline constexpr double kOffsetRelative = kGeometryTolerance / 2.0;

/// A half-space with unit normal and the uncertainty of its offset.
template <std::size_t Dim>
struct Constraint {
  GeometryPoint<Dim> normal{};  ///< The unit normal.
  double offset = 0.0;          ///< The offset.
  double slack = 0.0;           ///< The uncertainty of the offset.
};

/// The constraints of one level of Lasserre's recursion.
template <std::size_t Dim>
struct ConstraintList {
  std::array<Constraint<Dim>, kPolytopeMaxFacets> items{};  ///< Constraints.
  std::size_t count = 0;  ///< The number of constraints used.
};

/**
 * @brief Whether two unit vectors agree, or are opposite, to the relative
 *   tolerance in every component.
 * @param[in] a The first vector.
 * @param[in] b The second vector.
 * @param[in] sign +1 to compare @f$a@f$ with @f$b@f$, -1 with @f$-b@f$.
 * @return @f$\max_k |a_k - \mathrm{sign}\, b_k| \le \epsilon@f$.
 */
template <std::size_t Dim>
[[nodiscard]] inline bool Aligned(const GeometryPoint<Dim>& a,
                                  const GeometryPoint<Dim>& b,
                                  double sign) noexcept {
  for (std::size_t k = 0; k < Dim; ++k) {
    if (!(std::fabs(a[k] - (sign * b[k])) <= kRelative)) {
      return false;
    }
  }
  return true;
}

/**
 * @brief The length of the interval cut by one-dimensional constraints.
 * @param[in] list The constraints, with normals @f$\pm 1@f$.
 * @return The length, 0 for an empty or one-point interval and infinity for
 *   an unbounded one.
 */
[[nodiscard]] inline double IntervalLength(
    const ConstraintList<1>& list) noexcept {
  double lower = -std::numeric_limits<double>::infinity();
  double upper = std::numeric_limits<double>::infinity();
  for (std::size_t i = 0; i < list.count; ++i) {
    const Constraint<1>& h = list.items[i];
    if (h.normal[0] > 0.0) {
      upper = std::fmin(upper, h.offset / h.normal[0]);
    } else {
      lower = std::fmax(lower, h.offset / h.normal[0]);
    }
  }
  if (!(upper > lower)) {
    return 0.0;
  }
  return upper - lower;
}

/**
 * @brief Whether two constraints have opposite normals (Aligned) and
 *   @f$c_i + c_j@f$ at most the sum of their uncertainties, so that their
 *   set is flat or empty.
 * @param[in] list The constraints.
 * @return True for such a pair.
 */
template <std::size_t Dim>
[[nodiscard]] inline bool FlatOrEmpty(
    const ConstraintList<Dim>& list) noexcept {
  for (std::size_t i = 0; i < list.count; ++i) {
    for (std::size_t j = i + 1; j < list.count; ++j) {
      const Constraint<Dim>& a = list.items[i];
      const Constraint<Dim>& b = list.items[j];
      if (Aligned(a.normal, b.normal, -1.0) &&
          a.offset + b.offset <= a.slack + b.slack) {
        return true;
      }
    }
  }
  return false;
}

/**
 * @brief Merges parallel constraints: the constraints are grouped by the
 *   connected components of the relation Aligned (same direction), which
 *   is not transitive, and each group is replaced by its member with the
 *   smallest offset (the first of equal ones), at the place of the
 *   group's first member. The kept constraints are pairwise not Aligned;
 *   the normals within a group differ by at most @f$(m - 1)\, 2^{-40}@f$
 *   in each component for @f$m@f$ members.
 * @param[in] list The constraints.
 * @return The merged constraints.
 */
template <std::size_t Dim>
[[nodiscard]] ConstraintList<Dim> Merge(
    const ConstraintList<Dim>& list) noexcept {
  // group[i]: the first member of i's component (labels propagated until
  // stable: at most count passes).
  std::array<std::size_t, kPolytopeMaxFacets> group{};
  for (std::size_t i = 0; i < list.count; ++i) {
    group[i] = i;
  }
  for (bool changed = true; changed;) {
    changed = false;
    for (std::size_t i = 0; i < list.count; ++i) {
      for (std::size_t j = i + 1; j < list.count; ++j) {
        if (group[i] != group[j] &&
            Aligned(list.items[i].normal, list.items[j].normal, 1.0)) {
          const std::size_t low = std::min(group[i], group[j]);
          group[i] = low;
          group[j] = low;
          changed = true;
        }
      }
    }
  }
  ConstraintList<Dim> kept;
  for (std::size_t i = 0; i < list.count; ++i) {
    if (group[i] != i) {
      continue;
    }
    std::size_t best = i;
    for (std::size_t j = i + 1; j < list.count; ++j) {
      if (group[j] == i && list.items[j].offset < list.items[best].offset) {
        best = j;
      }
    }
    kept.items[kept.count++] = list.items[best];
  }
  return kept;
}

/**
 * @brief The constraints on the hyperplane of constraint `i`, written in
 *   the coordinates other than `pivot`.
 *
 * A constraint whose normal is Aligned with that of `i` (either sign) is
 * parallel to the facet: it is dropped, or it empties the facet when
 * @f$c_j - c_i@f$ (same direction) or @f$c_j + c_i@f$ (opposite) is below
 * minus the sum of their uncertainties. Every other
 * constraint is restricted, normalised, and carries its uncertainty
 * @f$(s_j + |r| s_i) / |\text{reduced normal}|@f$.
 * @param[in] list The constraints.
 * @param[in] i The facet.
 * @param[in] pivot The eliminated coordinate, where @f$|n_{ik}|@f$ is
 *   largest.
 * @param[out] facet The constraints of the facet.
 * @return False when a parallel constraint empties the facet.
 */
template <std::size_t Dim>
[[nodiscard]] inline bool Restrict(const ConstraintList<Dim>& list,
                                   std::size_t i, std::size_t pivot,
                                   ConstraintList<Dim - 1>& facet) noexcept {
  const Constraint<Dim>& on = list.items[i];
  facet.count = 0;
  for (std::size_t j = 0; j < list.count; ++j) {
    if (j == i) {
      continue;
    }
    const Constraint<Dim>& h = list.items[j];
    const double ratio = h.normal[pivot] / on.normal[pivot];
    const double offset = h.offset - (ratio * on.offset);
    const double slack = h.slack + (std::fabs(ratio) * on.slack);
    GeometryPoint<Dim - 1> reduced{};
    for (std::size_t k = 0, l = 0; k < Dim; ++k) {
      if (k != pivot) {
        reduced[l++] = h.normal[k] - (ratio * on.normal[k]);
      }
    }
    // Parallel to the facet: judged on the offsets as in Merge() and
    // FlatOrEmpty(), c_j - c_i (same direction) or c_j + c_i (opposite)
    // below minus the sum of the uncertainties empties the facet.
    const bool same = Aligned(on.normal, h.normal, 1.0);
    if (same || Aligned(on.normal, h.normal, -1.0)) {
      const double gap = same ? h.offset - on.offset : h.offset + on.offset;
      if (gap < -(h.slack + on.slack)) {
        return false;
      }
      continue;
    }
    const double norm = internal_kernels_shapes::Norm(reduced);
    if (norm == 0.0) {
      if (offset < -slack) {
        return false;
      }
      continue;
    }
    Constraint<Dim - 1>& stored = facet.items[facet.count++];
    for (std::size_t l = 0; l + 1 < Dim; ++l) {
      stored.normal[l] = reduced[l] / norm;
    }
    stored.offset = offset / norm;
    stored.slack = slack / norm;
  }
  return true;
}

/**
 * @brief Lasserre's recursion (see the file description).
 * @param[in] input The constraints.
 * @return The volume, or a value that is not finite for an unbounded set.
 */
template <std::size_t Dim>
[[nodiscard]] double Volume(const ConstraintList<Dim>& input) noexcept {
  if constexpr (Dim == 1) {
    return IntervalLength(input);
  } else {
    const ConstraintList<Dim> list = Merge(input);
    if (FlatOrEmpty(list)) {
      return 0.0;
    }
    if (list.count == 0) {
      return std::numeric_limits<double>::infinity();
    }
    double total = 0.0;
    for (std::size_t i = 0; i < list.count; ++i) {
      const GeometryPoint<Dim>& n = list.items[i].normal;
      std::size_t pivot = 0;
      for (std::size_t k = 1; k < Dim; ++k) {
        if (std::fabs(n[k]) > std::fabs(n[pivot])) {
          pivot = k;
        }
      }
      ConstraintList<Dim - 1> facet;
      if (!Restrict(list, i, pivot, facet)) {
        continue;
      }
      const double area = Volume<Dim - 1>(facet);
      if (area == 0.0) {
        continue;
      }
      total += list.items[i].offset * area / std::fabs(n[pivot]);
    }
    return total / static_cast<double>(Dim);
  }
}

/**
 * @brief Solves the facet equations of Dim constraints whose unit normals
 *   are independent: the Householder factorisation of the matrix of the
 *   normals (as rows) has every diagonal entry above kGeometryTolerance in
 *   magnitude (the parallelism band of unit vectors).
 * @param[in] list The constraints.
 * @param[in] pick The indices of the Dim constraints.
 * @param[out] v The solution of @f$n_i \cdot v = c_i@f$, when solved.
 * @return False for normals within the band of dependence, or a solution
 *   that is not finite.
 */
template <std::size_t Dim>
[[nodiscard]] bool SolveRows(const ConstraintList<Dim>& list,
                             const std::array<std::size_t, Dim>& pick,
                             GeometryPoint<Dim>& v) noexcept {
  namespace sh = internal_kernels_shapes;
  std::array<GeometryPoint<Dim>, Dim> columns{};
  GeometryPoint<Dim> offsets{};
  for (std::size_t r = 0; r < Dim; ++r) {
    for (std::size_t k = 0; k < Dim; ++k) {
      columns[k][r] = list.items[pick[r]].normal[k];
    }
    offsets[r] = list.items[pick[r]].offset;
  }
  const sh::Qr<Dim> qr = sh::Factorise<Dim>(columns, Dim, false);
  if (!(sh::LeastPivot(qr, Dim) > kRelative)) {
    return false;
  }
  v = sh::Solve(qr, offsets);
  return sh::Finite(v);
}

/**
 * @brief A point inside or near the polytope: the mean of its vertices.
 *   Every set of Dim facet half-spaces whose
 *   normals are independent (SolveRows()) is solved, and a solution @f$v@f$ is
 * kept when it violates no half-space by more than @f$2^{-40} (|c_i| + \sum_k
 * |n_{ik} v_k|)@f$, the size of the terms of that half-space's evaluation. The
 * cost grows as the number of such sets, @f$\binom{m}{D}@f$.
 * @param[in] polytope The polytope.
 * @param[out] vertices The number of vertices found.
 * @return The mean (a running mean, without overflow), or the origin when
 *   no vertex is found.
 */
template <std::size_t Dim>
[[nodiscard]] GeometryPoint<Dim> NearPoint(const Polytope<Dim>& polytope,
                                           std::size_t& vertices) noexcept {
  namespace sh = internal_kernels_shapes;
  ConstraintList<Dim> list;
  for (std::size_t i = 0; i < polytope.facet_count(); ++i) {
    const Halfspace<Dim> h = *polytope.Facet(i);
    list.items[i].normal = h.normal;
    list.items[i].offset = h.offset;
  }
  list.count = polytope.facet_count();
  const std::size_t m = list.count;
  vertices = 0;
  GeometryPoint<Dim> mean{};
  if (m < Dim) {
    return mean;
  }
  std::array<std::size_t, Dim> pick{};
  for (std::size_t k = 0; k < Dim; ++k) {
    pick[k] = k;
  }
  while (true) {
    GeometryPoint<Dim> v{};
    if (SolveRows(list, pick, v)) {
      bool feasible = true;
      for (std::size_t i = 0; i < m && feasible; ++i) {
        const Constraint<Dim>& h = list.items[i];
        double terms = std::fabs(h.offset);
        for (std::size_t k = 0; k < Dim; ++k) {
          terms += std::fabs(h.normal[k] * v[k]);
        }
        feasible = sh::Dot(h.normal, v) - h.offset <= kRelative * terms;
      }
      if (feasible) {
        ++vertices;
        for (std::size_t k = 0; k < Dim; ++k) {
          mean[k] += (v[k] - mean[k]) / static_cast<double>(vertices);
        }
      }
    }
    // The next set in lexicographic order.
    std::size_t k = Dim;
    while (k > 0 && pick[k - 1] == m - Dim + (k - 1)) {
      --k;
    }
    if (k == 0) {
      break;
    }
    ++pick[k - 1];
    for (std::size_t j = k; j < Dim; ++j) {
      pick[j] = pick[j - 1] + 1;
    }
  }
  return mean;
}

/**
 * @brief The measure about a point near the polytope, without the
 *   boundedness test of PolytopeMeasure().
 * @param[in] polytope The polytope.
 * @param[out] vertices The number of vertices NearPoint() found.
 * @return The volume, or a value that is not finite for an unbounded set.
 */
template <std::size_t Dim>
[[nodiscard]] double TranslatedVolume(const Polytope<Dim>& polytope,
                                      std::size_t& vertices) noexcept {
  const GeometryPoint<Dim> z = NearPoint(polytope, vertices);
  ConstraintList<Dim> list;
  for (std::size_t i = 0; i < polytope.facet_count(); ++i) {
    const Halfspace<Dim> h = *polytope.Facet(i);
    Constraint<Dim>& c = list.items[i];
    const double shift = internal_kernels_shapes::Dot(h.normal, z);
    c.normal = h.normal;
    c.offset = h.offset - shift;
    c.slack = (kOffsetRelative * std::fabs(h.offset)) +
              (kOffsetRelative * std::fabs(shift));
  }
  list.count = polytope.facet_count();
  return Volume<Dim>(list);
}

/**
 * @brief Whether the polar set @f$\{v : n_i \cdot v \le 1\}@f$ of the
 *   normals is bounded (its measure by TranslatedVolume() is finite): then the
 *   normals positively span the space and no direction recedes in the
 *   polytope.
 * @param[in] polytope The polytope.
 * @return True when the normals bound every direction.
 */
template <std::size_t Dim>
[[nodiscard]] bool NormalsBound(const Polytope<Dim>& polytope) noexcept {
  std::array<Halfspace<Dim>, kPolytopeMaxFacets> polar{};
  for (std::size_t i = 0; i < polytope.facet_count(); ++i) {
    polar[i].normal = polytope.Facet(i)->normal;
    polar[i].offset = 1.0;
  }
  const Polytope<Dim> q = PolytopeAccess::Adopt<Dim>(
      std::span<const Halfspace<Dim>>(polar.data(), polytope.facet_count()));
  std::size_t unused = 0;
  return std::isfinite(TranslatedVolume(q, unused));
}

/// The largest number of vertices the measure enumerates.
inline constexpr std::size_t kMaxVertices = 1024;

/// The vertices of a polytope with the constraints tight at each.
template <std::size_t Dim>
struct VertexSet {
  std::array<GeometryPoint<Dim>, kMaxVertices> points{};  ///< Vertices.
  std::array<std::uint64_t, kMaxVertices> tight{};  ///< Bit j: constraint j
                                                    ///< within the band.
  std::size_t count = 0;                            ///< The number of vertices.
  bool full = false;  ///< More than kMaxVertices were found.
};

/**
 * @brief The vertices of a polytope, each solved once from a set of Dim
 *   constraints (SolveRows()) and kept when no constraint is violated by
 *   more than the band; a vertex whose set of constraints within the band
 *   equals that of a kept one is the same vertex and is not kept again.
 *   Every face uses these same points, so adjacent facets agree on their
 *   common vertices.
 * @param[in] list The constraints (unit normals).
 * @param[in] band The band @f$\epsilon S@f$.
 * @param[out] set The vertices.
 */
template <std::size_t Dim>
void Enumerate(const ConstraintList<Dim>& list, double band,
               VertexSet<Dim>& set) noexcept {
  namespace sh = internal_kernels_shapes;
  set.count = 0;
  set.full = false;
  const std::size_t m = list.count;
  if (m < Dim) {
    return;
  }
  std::array<std::size_t, Dim> pick{};
  for (std::size_t k = 0; k < Dim; ++k) {
    pick[k] = k;
  }
  while (true) {
    GeometryPoint<Dim> v{};
    if (SolveRows(list, pick, v)) {
      std::uint64_t tight = 0;
      bool feasible = true;
      for (std::size_t i = 0; i < m && feasible; ++i) {
        const double r =
            sh::Dot(list.items[i].normal, v) - list.items[i].offset;
        feasible = r <= band;
        if (std::fabs(r) <= band) {
          tight |= std::uint64_t{1} << i;
        }
      }
      bool known = false;
      for (std::size_t q = 0; q < set.count && !known; ++q) {
        known = set.tight[q] == tight;
      }
      if (feasible && !known) {
        if (set.count == kMaxVertices) {
          set.full = true;
          return;
        }
        set.points[set.count] = v;
        set.tight[set.count] = tight;
        ++set.count;
      }
    }
    std::size_t k = Dim;
    while (k > 0 && pick[k - 1] == m - Dim + (k - 1)) {
      --k;
    }
    if (k == 0) {
      break;
    }
    ++pick[k - 1];
    for (std::size_t j = k; j < Dim; ++j) {
      pick[j] = pick[j - 1] + 1;
    }
  }
}

/**
 * @brief The distance from a point to the affine hull of a set of
 *   vertices, assumed of dimension `rank`: an orthonormal basis of
 *   `rank` differences is chosen greedily (the largest remaining
 *   difference first, Gram-Schmidt applied twice) and the remainder of
 *   @f$z - w_0@f$ measured.
 * @param[in] set The vertices.
 * @param[in] members Indices of the vertices.
 * @param[in] count Their number.
 * @param[in] z The point.
 * @param[in] rank The dimension of the hull.
 * @param[in] band A remainder at most this is a lower dimension.
 * @return The distance, or -1 when the hull has a lower dimension.
 */
template <std::size_t Dim>
[[nodiscard]] double DistanceToHull(
    const VertexSet<Dim>& set,
    const std::array<std::uint16_t, kMaxVertices>& members, std::size_t count,
    const GeometryPoint<Dim>& z, std::size_t rank, double band) noexcept {
  namespace sh = internal_kernels_shapes;
  const GeometryPoint<Dim>& w0 = set.points[members[0]];
  std::array<GeometryPoint<Dim>, Dim> basis{};
  const auto remainder = [&basis](GeometryPoint<Dim> x, std::size_t used) {
    for (int pass = 0; pass < 2; ++pass) {
      for (std::size_t b = 0; b < used; ++b) {
        const double c = sh::Dot(basis[b], x);
        for (std::size_t k = 0; k < Dim; ++k) {
          x[k] -= c * basis[b][k];
        }
      }
    }
    return x;
  };
  for (std::size_t r = 0; r < rank; ++r) {
    double best = 0.0;
    GeometryPoint<Dim> pick{};
    for (std::size_t q = 1; q < count; ++q) {
      const GeometryPoint<Dim> d =
          remainder(sh::Subtract(set.points[members[q]], w0), r);
      const double n = sh::Norm(d);
      if (n > best) {
        best = n;
        pick = d;
      }
    }
    if (!(best > band)) {
      return -1.0;
    }
    for (std::size_t k = 0; k < Dim; ++k) {
      basis[r][k] = pick[k] / best;
    }
  }
  return sh::Norm(remainder(sh::Subtract(z, w0), rank));
}

/**
 * @brief The k-dimensional measure of the face of the vertices at which
 *   every constraint of `face` is tight: about the mean @f$z@f$ of its
 *   vertices, @f$\frac{1}{k} \sum_G h_G\, \mathrm{vol}_{k-1}(G)@f$ over its
 *   facets @f$G@f$ (the vertices at which one more constraint is tight,
 *   spanning dimension @f$k - 1@f$, each set counted once), @f$h_G@f$ the
 *   distance from @f$z@f$ to the hull of @f$G@f$; in one dimension the
 *   largest distance between two vertices.
 * @param[in] set The vertices.
 * @param[in] face The tight constraints of the face.
 * @param[in] k Its dimension.
 * @param[in] m The number of constraints.
 * @param[in] band The band.
 * @return The measure.
 */
template <std::size_t Dim>
[[nodiscard]] double FaceVolume(const VertexSet<Dim>& set, std::uint64_t face,
                                std::size_t k, std::size_t m,
                                double band) noexcept {
  namespace sh = internal_kernels_shapes;
  std::array<std::uint16_t, kMaxVertices> on{};
  std::size_t count = 0;
  for (std::size_t q = 0; q < set.count; ++q) {
    if ((set.tight[q] & face) == face) {
      on[count++] = static_cast<std::uint16_t>(q);
    }
  }
  if (count < k + 1) {
    return 0.0;
  }
  if (k == 1) {
    double length = 0.0;
    for (std::size_t a = 0; a < count; ++a) {
      for (std::size_t b = a + 1; b < count; ++b) {
        length = std::fmax(length, sh::Norm(sh::Subtract(set.points[on[a]],
                                                         set.points[on[b]])));
      }
    }
    return length;
  }
  GeometryPoint<Dim> z{};
  for (std::size_t q = 0; q < count; ++q) {
    for (std::size_t c = 0; c < Dim; ++c) {
      z[c] += (set.points[on[q]][c] - z[c]) / static_cast<double>(q + 1);
    }
  }
  std::array<std::size_t, kPolytopeMaxFacets> taken{};
  std::size_t taken_count = 0;
  double total = 0.0;
  for (std::size_t j = 0; j < m; ++j) {
    const std::uint64_t bit = std::uint64_t{1} << j;
    if ((face & bit) != 0) {
      continue;
    }
    std::array<std::uint16_t, kMaxVertices> sub{};
    std::size_t n = 0;
    for (std::size_t q = 0; q < count; ++q) {
      if ((set.tight[on[q]] & bit) != 0) {
        sub[n++] = on[q];
      }
    }
    if (n < k || n == count) {
      continue;
    }
    // The same vertex set as an earlier facet: counted once.
    bool repeated = false;
    for (std::size_t t = 0; t < taken_count && !repeated; ++t) {
      const std::uint64_t other = std::uint64_t{1} << taken[t];
      repeated = true;
      for (std::size_t q = 0; q < count && repeated; ++q) {
        repeated = ((set.tight[on[q]] & bit) != 0) ==
                   ((set.tight[on[q]] & other) != 0);
      }
    }
    if (repeated) {
      continue;
    }
    const double h = DistanceToHull(set, sub, n, z, k - 1, band);
    if (h < 0.0) {
      continue;  // not a facet of the face
    }
    taken[taken_count++] = j;
    total += h * FaceVolume(set, face | bit, k - 1, m, band);
  }
  return total / static_cast<double>(k);
}

/// A measure as a value and a power of two: @f$v 2^{e}@f$.
struct ScaledVolume {
  double value = 0.0;  ///< The measure of the scaled polytope.
  int exponent = 0;    ///< The power of two.
};

/**
 * @brief The measure of a polytope translated to the mean @f$z@f$ of its
 *   vertices and scaled by a power of two @f$2^{-e}@f$ that brings its
 *   largest translated offset @f$|c_i - n_i \cdot z|@f$ (of the constraints
 *   kept by Merge()) into @f$[1/2, 1)@f$
 *   (the tolerances below are relative to that size, @f$S_z@f$, at most
 *   the scale of the call),
 *   so that neither the sum nor the result of the recursion overflows or
 *   underflows: the measure is @f$v\, 2^{eD}@f$.
 * @param[in] polytope The polytope.
 * @param[out] volume The scaled measure.
 * @return OK, kInvalidArgument for a polytope whose normals do not bound
 *   every direction (NormalsBound()) and that no opposite pair makes flat
 *   or empty, or kShape for more than kMaxVertices vertices.
 */
template <std::size_t Dim>
[[nodiscard]] Status ScaledMeasure(const Polytope<Dim>& polytope,
                                   ScaledVolume& volume) noexcept {
  namespace sh = internal_kernels_shapes;
  // About the mean z of the vertices (NearPoint()), so that the result and
  // the tolerances below do not depend on where the polytope lies.
  std::size_t found = 0;
  const GeometryPoint<Dim> z = NearPoint(polytope, found);
  ConstraintList<Dim> list;
  for (std::size_t i = 0; i < polytope.facet_count(); ++i) {
    const Halfspace<Dim> h = *polytope.Facet(i);
    list.items[i].normal = h.normal;
    list.items[i].offset = h.offset - sh::Dot(h.normal, z);
  }
  list.count = polytope.facet_count();
  // The size S_z is taken after merging, so that a parallel bound beyond
  // another (redundant) does not widen the band.
  ConstraintList<Dim> merged = Merge(list);
  double scale = 0.0;
  for (std::size_t i = 0; i < merged.count; ++i) {
    scale = std::fmax(scale, std::fabs(merged.items[i].offset));
  }
  const int e = scale > 0.0 ? sh::ExponentOf(scale) : 0;
  const double band = kGeometryTolerance * std::ldexp(scale, -e);
  for (std::size_t i = 0; i < merged.count; ++i) {
    merged.items[i].offset = std::ldexp(merged.items[i].offset, -e);
    merged.items[i].slack = band / 2.0;
  }
  volume = ScaledVolume{0.0, e};
  if (FlatOrEmpty(merged)) {
    return Status::Ok();
  }
  if (!NormalsBound(polytope)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the polytope is unbounded (its normals do not bound "
                  "every direction)");
  }
  VertexSet<Dim> set;
  Enumerate(merged, band, set);
  if (set.full) {
    return Status(ErrorCode::kShape, "the polytope has too many vertices");
  }
  volume.value = FaceVolume(set, 0, Dim, merged.count, band);
  return Status::Ok();
}

}  // namespace internal_kernels_polytope

/**
 * @brief The volume of a polytope (see the file description), at least 0.
 *
 * The cost grows as @f$\binom{m}{D}@f$ for @f$m@f$ facets.
 * @param[in] polytope The polytope.
 * @return The volume, rounded (0 for an empty or flat polytope; infinite
 *   or 0 only when the volume is beyond the range of doubles), or
 *   kInvalidArgument for a polytope whose normals do not bound every
 *   direction (unbounded, or empty without an opposite pair of facets
 *   showing it), or kShape for more than 1024 vertices.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
[[nodiscard]] Result<double> PolytopeMeasure(
    const Polytope<Dim>& polytope) noexcept {
  internal_kernels_polytope::ScaledVolume volume;
  if (Status s = internal_kernels_polytope::ScaledMeasure(polytope, volume);
      !s.ok()) {
    return s;
  }
  return std::ldexp(volume.value, volume.exponent * static_cast<int>(Dim));
}

/**
 * @brief The radial coordinate map of a bounded polytope from the unit
 *   ball, about an interior point @f$p@f$; made by MakePolytopeMap().
 *
 * With the gauge
 * @f$g(v) = \max_i n_i \cdot v / (c_i - n_i \cdot p)@f$ (positive for
 * @f$v \ne 0@f$ when the polytope is bounded), the map is
 * @f$x = p + u\, |y| / g(u) = p + y / g(u)@f$ with the unit direction
 * @f$u = y / |y|@f$ (and @f$p@f$ for @f$y = 0@f$), and its inverse
 * @f$y = u\, |x - p|\, g(u) = (x - p)\, g(u)@f$ with
 * @f$u = (x - p) / |x - p|@f$, both evaluated in the second form: a
 * homeomorphism of the unit ball onto the polytope that takes the unit
 * sphere onto the boundary and is linear on each ray from @f$p@f$. The
 * gauge is evaluated only on unit directions (normalised as in
 * MakePolytope()), and the centre is farther than the band @f$\epsilon S@f$
 * from every facet hyperplane, @f$S@f$ the largest magnitude of the
 * normalised offsets and the centre, so each of its ratios is at most
 * @f$1 / (\epsilon S)@f$ in magnitude.
 * @tparam Dim The dimension, from 1 to kGeometryMaxDimension.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
class PolytopeMap {
 public:
  /// @return the centre @f$p@f$.
  [[nodiscard]] const GeometryPoint<Dim>& centre() const noexcept {
    return centre_;
  }

  /**
   * @brief The map from the unit ball.
   * @param[in] y Reference coordinates, @f$|y| \le 1@f$ for the polytope.
   * @return The point, or kInvalidArgument for coordinates outside the
   *   domain.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Map(
      const GeometryPoint<Dim>& y) const noexcept {
    if (!internal_kernels_shapes::InDomain(y)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    GeometryPoint<Dim> unit{};
    double unused = 0.0;
    if (!internal_kernels_shapes::Normalise(y, 0.0, unit, unused)) {
      return centre_;  // y = 0
    }
    // p + u |y| / g(u) = p + y / g(u): no norm of y is formed.
    const double gauge = Gauge(unit);
    GeometryPoint<Dim> x{};
    for (std::size_t k = 0; k < Dim; ++k) {
      x[k] = centre_[k] + (y[k] / gauge);
    }
    return x;
  }

  /**
   * @brief The inverse map.
   * @param[in] x A point.
   * @return Its reference coordinates (norm at most 1 inside the polytope),
   *   or kInvalidArgument for a point outside the domain.
   */
  [[nodiscard]] Result<GeometryPoint<Dim>> Inverse(
      const GeometryPoint<Dim>& x) const noexcept {
    if (!internal_kernels_shapes::InDomain(x)) {
      return internal_kernels_shapes::OutsideDomain();
    }
    const GeometryPoint<Dim> v = internal_kernels_shapes::Subtract(x, centre_);
    GeometryPoint<Dim> unit{};
    double unused = 0.0;
    GeometryPoint<Dim> y{};
    if (!internal_kernels_shapes::Normalise(v, 0.0, unit, unused)) {
      return y;  // x = p
    }
    // u |v| g(u) = v g(u): no radius |v| g(u) is formed, so a component
    // is infinite only when it is beyond the range itself.
    const double gauge = Gauge(unit);
    for (std::size_t k = 0; k < Dim; ++k) {
      y[k] = v[k] * gauge;
    }
    return y;
  }

 private:
  template <std::size_t D>
    requires(D >= 1 && D <= kGeometryMaxDimension)
  friend Result<PolytopeMap<D>> MakePolytopeMap(
      const Polytope<D>& polytope, const GeometryPoint<D>& centre) noexcept;

  PolytopeMap(const Polytope<Dim>& polytope,
              const GeometryPoint<Dim>& centre) noexcept
      : polytope_(polytope), centre_(centre) {
    for (std::size_t i = 0; i < polytope_.facet_count(); ++i) {
      const Halfspace<Dim> h = *polytope_.Facet(i);
      distances_[i] =
          h.offset - internal_kernels_shapes::Dot(h.normal, centre_);
    }
  }

  // The gauge g(v) of the class description.
  [[nodiscard]] double Gauge(const GeometryPoint<Dim>& v) const noexcept {
    double gauge = -std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < polytope_.facet_count(); ++i) {
      gauge = std::fmax(
          gauge, internal_kernels_shapes::Dot(polytope_.Facet(i)->normal, v) /
                     distances_[i]);
    }
    return gauge;
  }

  Polytope<Dim> polytope_;
  GeometryPoint<Dim> centre_;
  std::array<double, kPolytopeMaxFacets> distances_{};
};

/**
 * @brief The radial map of a bounded polytope about a point strictly
 *   inside it.
 * @param[in] polytope The polytope.
 * @param[in] centre The centre @f$p@f$, farther than the band
 *   @f$\epsilon S@f$ inside every facet hyperplane: @f$c_i - n_i \cdot p >
 *   \epsilon S@f$ as computed, @f$S@f$ the largest magnitude of the
 *   normalised offsets and of @f$p@f$ (a centre on a facet, or within the
 *   band of one, is refused).
 * @return The map, or kInvalidArgument for a centre outside the domain, not
 *   inside beyond the band, a polytope that PolytopeMeasure() refuses
 *   (unbounded) or measures as 0 (flat), or one whose normals do not bound
 *   every direction (the polar set of the normals is unbounded).
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim >= 1 && Dim <= kGeometryMaxDimension)
[[nodiscard]] Result<PolytopeMap<Dim>> MakePolytopeMap(
    const Polytope<Dim>& polytope, const GeometryPoint<Dim>& centre) noexcept {
  if (!internal_kernels_shapes::InDomain(centre)) {
    return internal_kernels_shapes::OutsideDomain();
  }
  const double band =
      kGeometryTolerance * std::fmax(polytope.OffsetScale(),
                                     internal_kernels_shapes::MaxAbs(centre));
  for (std::size_t i = 0; i < polytope.facet_count(); ++i) {
    const Halfspace<Dim> h = *polytope.Facet(i);
    if (!(h.offset - internal_kernels_shapes::Dot(h.normal, centre) > band)) {
      return Status(ErrorCode::kInvalidArgument,
                    "the centre is not inside the polytope beyond the band");
    }
  }
  internal_kernels_polytope::ScaledVolume volume;
  if (Status s = internal_kernels_polytope::ScaledMeasure(polytope, volume);
      !s.ok()) {
    return s;
  }
  if (!(volume.value > 0.0)) {
    return Status(ErrorCode::kInvalidArgument, "the polytope is flat");
  }
  return PolytopeMap<Dim>(polytope, centre);
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_POLYTOPE_H_
