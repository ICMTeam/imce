// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Periodic matching of boundary facets of an unstructured mesh
 *   under a translation.
 *
 * Written from the definition. A boundary facet @f$g@f$ is the image of a
 * boundary facet @f$f \ne g@f$ under the translation @f$t@f$ within a
 * tolerance @f$\tau@f$ when their vertices correspond one to one with
 * @f$|x_w - (x_u + t)|_\infty \le \tau@f$ for each vertex @f$u@f$ of
 * @f$f@f$ and its vertex @f$w@f$ of @f$g@f$, each difference evaluated in
 * double precision as written. MatchPeriodicFacets() lists every such pair
 * (source @f$f@f$, target @f$g@f$) and the vertex pairs @f$(u, w)@f$ they
 * induce. Candidates are found by sorting the boundary facets by the first
 * coordinate @f$k@f$ of their vertex average: a matching pair has
 * @f$|k_g - (k_f + t_0)| \le \tau + 5 \epsilon (M + |t_0|)@f$ up to terms
 * of order @f$\epsilon^2@f$ (@f$\epsilon = 2^{-52}@f$, @f$M@f$ the largest
 * @f$|x_0|@f$ of a boundary vertex; the rounding of the averages, of
 * @f$k_f + t_0@f$ and of @f$x_u + t@f$), and every facet whose key is within
 * @f$2\tau + 16 \epsilon (M + |t_0|)@f$ of @f$k_f + t_0@f$ is checked, so
 * no pair is missed. A call costs
 * @f$O(B \log B)@f$ for @f$B@f$ boundary facets plus the candidates
 * checked. The mesh is not changed: identifying the matched vertices is
 * the caller's.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_PERIODIC_MATCHING_H_
#define IMCE_KERNELS_MESH_PERIODIC_MATCHING_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/unstructured_mesh.h"

namespace imce {

/**
 * @brief A matched pair: a source entity and its image under the
 *   translation.
 * @ingroup imce_kernels
 */
struct PeriodicPair {
  index_t source;  ///< The facet or vertex @f$f@f$ (or @f$u@f$).
  index_t target;  ///< Its image @f$g@f$ (or @f$w@f$).
};

class PeriodicMatching;

namespace internal_kernels_periodic_matching {
struct MatchingAccess;
}  // namespace internal_kernels_periodic_matching

/**
 * @brief The result of MatchPeriodicFacets(): facet pairs in increasing
 *   source order and vertex pairs in increasing source order, each source
 *   vertex once.
 * @ingroup imce_kernels
 */
class PeriodicMatching {
 public:
  /// An empty matching.
  PeriodicMatching() noexcept = default;
  /// Not copyable: it owns its arrays.
  PeriodicMatching(const PeriodicMatching&) = delete;
  /// Not copyable: it owns its arrays.
  /// @return Never returns.
  PeriodicMatching& operator=(const PeriodicMatching&) = delete;
  /// Takes over `other`, which is left empty.
  /// @param[in,out] other The matching to move from.
  PeriodicMatching(PeriodicMatching&& other) noexcept
      : facets_(std::move(other.facets_)),
        vertices_(std::move(other.vertices_)),
        facet_count_(std::exchange(other.facet_count_, 0)),
        vertex_count_(std::exchange(other.vertex_count_, 0)) {}
  /// Takes over `other`, which is left empty; moving onto itself changes
  /// nothing.
  /// @param[in,out] other The matching to move from.
  /// @return `*this`.
  PeriodicMatching& operator=(PeriodicMatching&& other) noexcept {
    if (this != &other) {
      facets_ = std::move(other.facets_);
      vertices_ = std::move(other.vertices_);
      facet_count_ = std::exchange(other.facet_count_, 0);
      vertex_count_ = std::exchange(other.vertex_count_, 0);
    }
    return *this;
  }
  /// Frees the arrays.
  ~PeriodicMatching() = default;

  /// @return The facet pairs.
  [[nodiscard]] std::span<const PeriodicPair> facets() const noexcept {
    return facets_.span().first(static_cast<std::size_t>(facet_count_));
  }
  /// @return The vertex pairs.
  [[nodiscard]] std::span<const PeriodicPair> vertices() const noexcept {
    return vertices_.span().first(static_cast<std::size_t>(vertex_count_));
  }

 private:
  friend struct internal_kernels_periodic_matching::MatchingAccess;

  internal_kernels_unstructured_mesh::HostVector<PeriodicPair> facets_;
  internal_kernels_unstructured_mesh::HostVector<PeriodicPair> vertices_;
  extent_t facet_count_ = 0;
  extent_t vertex_count_ = 0;
};

namespace internal_kernels_periodic_matching {

/**
 * @brief Matches the vertices of facet `f` to those of `g`.
 * @param[in] mesh The mesh.
 * @param[in] f The source facet.
 * @param[in] g The candidate target.
 * @param[in] t The translation.
 * @param[in] tol The tolerance.
 * @param[out] map For each vertex of `f`, its vertex of `g`.
 * @return 0 when no one-to-one correspondence of the vertices of `f` and
 *   `g` within the tolerance exists; otherwise 1 when each vertex of `f`
 *   is within the tolerance of exactly one vertex of `g` (the
 *   correspondence is unique and `map` holds it), else -1 (ambiguous).
 */
template <std::size_t Dim>
[[nodiscard]] int MatchFacet(const UnstructuredMesh<Dim>& mesh, index_t f,
                             index_t g, const GeometryPoint<Dim>& t, double tol,
                             std::array<index_t, 4>& map) noexcept {
  const int n = FacetVertexCount(mesh.cell_type());
  // near[i][j]: vertex i of f, translated, is within tol of vertex j of g.
  std::array<std::array<bool, 4>, 4> near{};
  std::array<int, 4> hits{};
  for (int i = 0; i < n; ++i) {
    const GeometryPoint<Dim> x = mesh.Vertex(mesh.FacetVertex(f, i));
    for (int j = 0; j < n; ++j) {
      const GeometryPoint<Dim> y = mesh.Vertex(mesh.FacetVertex(g, j));
      bool close = true;
      for (std::size_t k = 0; k < Dim; ++k) {
        close = close && std::fabs(y[k] - (x[k] + t[k])) <= tol;
      }
      near.at(static_cast<std::size_t>(i)).at(static_cast<std::size_t>(j)) =
          close;
      if (close) {
        ++hits.at(static_cast<std::size_t>(i));
        map.at(static_cast<std::size_t>(i)) = mesh.FacetVertex(g, j);
      }
    }
  }
  // Whether some one-to-one correspondence exists (n <= 4: try them all).
  std::array<int, 4> perm{0, 1, 2, 3};
  bool any = false;
  do {
    bool all = true;
    for (int i = 0; i < n && all; ++i) {
      all = near.at(static_cast<std::size_t>(i))
                .at(static_cast<std::size_t>(
                    perm.at(static_cast<std::size_t>(i))));
    }
    any = any || all;
  } while (!any && std::next_permutation(perm.begin(), perm.begin() + n));
  if (!any) {
    return 0;
  }
  for (int i = 0; i < n; ++i) {
    if (hits.at(static_cast<std::size_t>(i)) != 1) {
      return -1;
    }
  }
  return 1;
}

/// Fills a PeriodicMatching.
struct MatchingAccess {
  /**
   * @brief Stores the pairs.
   * @param[out] m The matching.
   * @param[in,out] facets The facet pairs, moved from.
   * @param[in] facet_count How many count.
   * @param[in,out] vertices The vertex pairs, moved from.
   * @param[in] vertex_count How many count.
   */
  static void Set(
      PeriodicMatching& m,
      internal_kernels_unstructured_mesh::HostVector<PeriodicPair>& facets,
      extent_t facet_count,
      internal_kernels_unstructured_mesh::HostVector<PeriodicPair>& vertices,
      extent_t vertex_count) noexcept {
    m.facets_ = std::move(facets);
    m.vertices_ = std::move(vertices);
    m.facet_count_ = facet_count;
    m.vertex_count_ = vertex_count;
  }
};

/// A boundary facet with the first coordinate of its vertex average.
struct Keyed {
  double key;     ///< The first coordinate of the vertex average.
  index_t facet;  ///< The facet.
};

/**
 * @brief Orders by key, then facet.
 * @param[in] a A facet.
 * @param[in] b Another.
 * @return Whether `a` comes first.
 */
[[nodiscard]] inline bool KeyedLess(const Keyed& a, const Keyed& b) noexcept {
  return a.key < b.key || (a.key == b.key && a.facet < b.facet);
}

/**
 * @brief The first coordinate of a facet's vertex average.
 * @param[in] mesh The mesh.
 * @param[in] f The facet.
 * @return The average.
 */
template <std::size_t Dim>
[[nodiscard]] double FacetKey(const UnstructuredMesh<Dim>& mesh,
                              index_t f) noexcept {
  const int n = FacetVertexCount(mesh.cell_type());
  double s = 0.0;
  for (int i = 0; i < n; ++i) {
    s += mesh.Vertex(mesh.FacetVertex(f, i))[0];
  }
  return s / n;
}

/**
 * @brief Orders vertex pairs by source, then target.
 * @param[in] a A pair.
 * @param[in] b Another.
 * @return Whether `a` comes first.
 */
[[nodiscard]] inline bool PairLess(const PeriodicPair& a,
                                   const PeriodicPair& b) noexcept {
  return a.source < b.source || (a.source == b.source && a.target < b.target);
}

/**
 * @brief Checks the translation and the tolerance.
 * @param[in] t The translation.
 * @param[in] tol The tolerance.
 * @return OK or kInvalidArgument.
 */
template <std::size_t Dim>
[[nodiscard]] Status CheckArguments(const GeometryPoint<Dim>& t,
                                    double tol) noexcept {
  bool zero = true;
  for (std::size_t k = 0; k < Dim; ++k) {
    if (!std::isfinite(t[k]) ||
        !internal_kernels_unstructured_mesh::InDomain(t[k])) {
      return Status(ErrorCode::kInvalidArgument,
                    "a translation component is outside the numeric domain");
    }
    zero = zero && t[k] == 0.0;
  }
  if (zero) {
    return Status(ErrorCode::kInvalidArgument, "the translation is zero");
  }
  if (!std::isfinite(tol) || tol < 0.0 ||
      !internal_kernels_unstructured_mesh::InDomain(tol)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the tolerance is negative or outside the numeric domain");
  }
  return Status::Ok();
}

/**
 * @brief The image of one source facet among the sorted candidates.
 * @param[in] mesh The mesh.
 * @param[in] f The source facet.
 * @param[in] keyed The boundary facets sorted by key.
 * @param[in] t The translation.
 * @param[in] tol The tolerance.
 * @param[in] largest The largest @f$|x_0|@f$ of a boundary vertex.
 * @param[out] map The image of each facet vertex.
 * @return The target facet, -1 for none, or kInvalidArgument for an
 *   ambiguous image.
 */
template <std::size_t Dim>
[[nodiscard]] Result<index_t> FindImage(const UnstructuredMesh<Dim>& mesh,
                                        index_t f, std::span<const Keyed> keyed,
                                        const GeometryPoint<Dim>& t, double tol,
                                        double largest,
                                        std::array<index_t, 4>& map) noexcept {
  const double c = FacetKey(mesh, f) + t[0];
  // The window only selects candidates; MatchFacet() decides. Its width
  // covers the tolerance and the rounding of the averages.
  const double w = (2.0 * tol) + (16 * 0x1p-52 * (largest + std::fabs(t[0])));
  const auto* lo = std::lower_bound(keyed.data(), keyed.data() + keyed.size(),
                                    Keyed{c - w, -1}, KeyedLess);
  index_t found = -1;
  for (const Keyed* g = lo; g != keyed.data() + keyed.size() && g->key <= c + w;
       ++g) {
    if (g->facet == f) {
      continue;
    }
    std::array<index_t, 4> m{};
    const int r = MatchFacet(mesh, f, g->facet, t, tol, m);
    if (r < 0 || (r == 1 && found >= 0)) {
      return Status(ErrorCode::kInvalidArgument,
                    "a facet has an ambiguous periodic image");
    }
    if (r == 1) {
      found = g->facet;
      map = m;
    }
  }
  return found;
}

/**
 * @brief Sorts vertex pairs and removes repeated ones.
 * @param[in,out] vp The pairs; the first `count` are used.
 * @param[in] count How many pairs.
 * @return The number of distinct pairs, or kInvalidArgument when a source
 *   has two different targets.
 */
[[nodiscard]] inline Result<extent_t> UniquePairs(
    internal_kernels_unstructured_mesh::HostVector<PeriodicPair>& vp,
    extent_t count) noexcept {
  std::sort(vp.begin(), vp.begin() + count, PairLess);
  extent_t unique = 0;
  for (index_t i = 0; i < count; ++i) {
    if (unique > 0 && vp[unique - 1].source == vp[i].source) {
      if (vp[unique - 1].target != vp[i].target) {
        return Status(ErrorCode::kInvalidArgument,
                      "a vertex has two different periodic images");
      }
      continue;
    }
    vp[unique++] = vp[i];
  }
  return unique;
}

}  // namespace internal_kernels_periodic_matching

/**
 * @brief The boundary facets of `mesh` that are images of others under
 *   `translation` within `tolerance` (see the file comment).
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] mesh The mesh.
 * @param[in] translation The translation @f$t@f$, not zero.
 * @param[in] tolerance The tolerance @f$\tau \ge 0@f$.
 * @return The matching. kInvalidArgument: a component of @f$t@f$ or
 *   @f$\tau@f$ outside the numeric domain, @f$t = 0@f$, @f$\tau < 0@f$, a
 *   source facet with two targets, a pair of facets with a one-to-one
 *   correspondence within the tolerance in which a source vertex is within
 *   the tolerance of two vertices of the target (ambiguous), or a source
 *   vertex with two different images. kShape: an empty mesh. Or the failure of
 * an allocation.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<PeriodicMatching> MatchPeriodicFacets(
    const UnstructuredMesh<Dim>& mesh, const GeometryPoint<Dim>& translation,
    double tolerance) noexcept {
  namespace detail = internal_kernels_periodic_matching;
  namespace um = internal_kernels_unstructured_mesh;
  Status s = detail::CheckArguments(translation, tolerance);
  if (!s.ok()) {
    return s;
  }
  if (mesh.cell_count() < 1) {
    return Status(ErrorCode::kShape, "the mesh is empty");
  }
  const std::span<const index_t> boundary = mesh.BoundaryFacets();
  const auto nb = static_cast<extent_t>(boundary.size());
  const int n = FacetVertexCount(mesh.cell_type());
  Result<um::HostVector<detail::Keyed>> keyed =
      um::MakeHostVector<detail::Keyed>(nb, detail::Keyed{});
  if (!keyed.ok()) {
    return keyed.status();
  }
  Result<um::HostVector<PeriodicPair>> fp =
      um::MakeHostVector<PeriodicPair>(nb, PeriodicPair{});
  if (!fp.ok()) {
    return fp.status();
  }
  Result<um::HostVector<PeriodicPair>> vp =
      um::MakeHostVector<PeriodicPair>(nb * n, PeriodicPair{});
  if (!vp.ok()) {
    return vp.status();
  }
  double largest = 0.0;
  for (index_t i = 0; i < nb; ++i) {
    const index_t f = boundary[static_cast<std::size_t>(i)];
    (*keyed)[i] = {detail::FacetKey(mesh, f), f};
    for (int j = 0; j < n; ++j) {
      largest =
          std::fmax(largest, std::fabs(mesh.Vertex(mesh.FacetVertex(f, j))[0]));
    }
  }
  std::sort(keyed->begin(), keyed->end(), detail::KeyedLess);
  const std::span<const detail::Keyed> sorted(keyed->begin(),
                                              static_cast<std::size_t>(nb));
  extent_t facets = 0;
  extent_t vertices = 0;
  for (index_t i = 0; i < nb; ++i) {
    const index_t f = boundary[static_cast<std::size_t>(i)];
    std::array<index_t, 4> map{};
    Result<index_t> found = detail::FindImage(mesh, f, sorted, translation,
                                              tolerance, largest, map);
    if (!found.ok()) {
      return found.status();
    }
    if (*found < 0) {
      continue;
    }
    (*fp)[facets++] = {f, *found};
    for (int j = 0; j < n; ++j) {
      (*vp)[vertices++] = {mesh.FacetVertex(f, j),
                           map.at(static_cast<std::size_t>(j))};
    }
  }
  Result<extent_t> unique = detail::UniquePairs(*vp, vertices);
  if (!unique.ok()) {
    return unique.status();
  }
  PeriodicMatching out;
  detail::MatchingAccess::Set(out, *fp, facets, *vp, *unique);
  return out;
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_PERIODIC_MATCHING_H_
