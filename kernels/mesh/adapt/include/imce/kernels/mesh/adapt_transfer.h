// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Solution transfer between the meshes before and after an
 *   adaptation, and the limits that every adaptive mesh obeys.
 *
 * Written from the definitions. Each adaptive mesh of kernels.mesh.adapt
 * (TreeMesh, BisectionMesh, RedGreenMesh) fills an AdaptTransfer when it
 * is refined or coarsened. The transfer holds two sparse matrices in
 * compressed row form:
 *
 * - **vertex rows**: one row per vertex of the new mesh, a combination of
 *   vertices of the old mesh; TransferVertexValues() applies it to nodal
 *   values (continuous piecewise linear or multilinear functions);
 * - **cell rows**: one row per cell of the new mesh, a combination of
 *   cells of the old mesh; TransferCellValues() applies it to cell values
 *   (piecewise constant functions).
 *
 * The meshes document what their rows are: interpolation of the old
 * function at the new vertices on refinement, injection on coarsening, a
 * copy of the parent's value for a refined cell and the measure-weighted
 * mean of the children for a coarsened one, which conserves the integral.
 * A mesh that does not provide cell rows leaves them empty and
 * TransferCellValues() refuses it with ErrorCode::kInvalidState.
 *
 * **Resolution (BisectionMesh, RedGreenMesh).** An edge is split at the
 * correctly rounded midpoint @f$z = \mathrm{fl}(a + b) \cdot 0.5@f$ of its
 * ends, per coordinate (exact when representable): each coordinate of
 * @f$z@f$ is within half an ulp of the larger of @f$|a_k|, |b_k|@f$ of the
 * exact midpoint @f$m@f$, so @f$|z_k - m_k| \le u M@f$ and
 * @f$\|z - m\|_2 \le \sqrt{D}\, u M \le 2^{-52} M@f$, with
 * @f$u = 2^{-53}@f$ and @f$M@f$ the largest coordinate magnitude of the
 * cell (rounding is monotone, so @f$|z_k| \le M@f$: @f$M@f$ never grows).
 * Underflow and overflow are outside the numeric domain and not counted.
 *
 * Before a call commits, every simplex it subdivides (a bisection, a red
 * refinement, and every red leaf that the result splits green, in
 * Refine() and in Coarsen()) must meet the **resolution precondition**:
 * the computed @f$\hat\rho = |\det(x_j - x_0)| / L^{D-1}@f$, @f$L@f$ its
 * longest edge, is at least @f$2^{-32} M@f$. Otherwise the whole call is
 * refused with ErrorCode::kNumerical ("a cell to subdivide is below the
 * resolution bound") and the mesh is unchanged. The bounds follow:
 *
 * 1. @f$\rho \le@f$ every altitude: an altitude is
 *    @f$h_j = D |S| / |F_j|@f$ with @f$|S| = |\det| / D!@f$ and the facet
 *    measure @f$|F_j| \le L^{D-1} / (D-1)!@f$.
 * 2. @f$|\hat\rho - \rho| \le 2^{-45} M@f$: each row entry is a difference
 *    rounded once, of magnitude at most @f$L@f$; the determinant is
 *    @f$D!@f$ terms of @f$D@f$ such entries with at most 8 roundings each,
 *    so its error is at most @f$1.02 \cdot 8 u \cdot D!\, L^D \le 49 u
 *    L^D@f$; @f$L^{D-1}@f$ (from squared lengths, a square root in 2D)
 *    and the division add at most @f$9u@f$ relative, and @f$\rho \le L@f$;
 *    so the error is at most @f$58 u L@f$ with @f$L \le 2\sqrt{3} M@f$,
 *    below @f$202 u M < 2^8 u M@f$.
 * 3. Hence every altitude of a subdivided cell exceeds
 *    @f$2^{-32} M - 2^{-45} M > 2^{-33} M@f$.
 * 4. **Children.** A bisection or green child is the parent with one
 *    corner replaced by @f$z@f$ instead of @f$m@f$; with @f$m@f$ it would
 *    have half the parent's measure and altitude at @f$m@f$ half the
 *    parent's, above @f$2^{-34} M@f$; moving that corner by at most
 *    @f$2^{-52} M@f$ changes the measure by at most
 *    @f$2^{-52} / 2^{-34} = 2^{-18}@f$ relative. A red child (2D) has
 *    the parent's shape at half its size and up to three moved corners:
 *    within @f$3 \cdot 2^{-18} (1 + 2^{-17}) < 2^{-16}@f$ relative of a
 *    quarter. So the **union of the children differs from the parent**:
 *    the sum of the children's measures is within @f$2^{-18}@f$ (a
 *    bisection or green split) or @f$2^{-16}@f$ (a red refinement)
 *    relative of the parent's measure, and the children are the parent
 *    with its new vertices displaced by at most @f$2^{-52} M@f$ each. The
 *    children are again non-degenerate with @f$\rho > 2^{-34} (1 -
 *    2^{-15}) M@f$.
 * 5. **Computed measures.** For a cell with @f$\rho > 2^{-35} M@f$ the
 *    computed measure @f$|\det| / D!@f$ is within
 *    @f$1.02 \cdot 8 u \cdot D!\, L / \rho + u < 2^{-10.5}@f$ relative of
 *    the exact one (by 2, with @f$L \le 2\sqrt{3} M@f$); so are the
 *    parents and children of a coarsening.
 * 6. **Bounds that depend on the mesh.** The fixed numbers of 3 to 5
 *    are worst-case estimates for the cells a call subdivides or merges;
 *    the bounds below are separate, evaluated on the mesh at hand (and
 *    used by the tests). With the shape factor
 *    @f$\sigma_c = L_c / \rho_c \ge 1@f$ of a cell (exact @f$\rho_c@f$
 *    and longest edge @f$L_c@f$ of its stored corners):
 *    - its computed measure is within @f$2^{-47} \sigma_c + 2^{-53}@f$
 *      relative of the exact one (by 2: the error is at most
 *      @f$49 u L^D = 49 u \sigma_c |\det|@f$, plus the division);
 *    - a BisectionMesh coarsening changes the integral of cell values by
 *      at most @f$(2^{-46} \sigma + 2^{-50}) \sum_i |q_i| |c_i|@f$ (exact
 *      measures of the old cells), @f$\sigma@f$ the largest
 *      @f$\sigma_c@f$ among the merged children and restored parents (two
 *      measures per weight, the division and the two-term sum); any
 *      larger value, such as the largest over all cells of both meshes
 *      (which may include untouched slivers), gives a weaker bound that
 *      also holds;
 *    - a refinement or a coarsening changes the total measure, and a
 *      refinement the integral of cell values, by at most
 *      @f$(l + 1)\, 2^{-48}\, \tau \sum_i |q_i| |c_i|@f$ (exact measures of
 *      the old cells; @f$q = 1@f$ for the measure), with
 *      @f$\tau = M / \rho_{\min}@f$, @f$M@f$ the largest coordinate
 *      magnitude of the initial mesh, @f$\rho_{\min}@f$ the smallest
 *      @f$\rho_c@f$ among the cells of the old and the new mesh and
 *      @f$l@f$ the largest level of the new mesh: every vertex is within
 *      @f$(l + 1)\, 2^{-52} M@f$ of its recursive position
 *      (BisectionMesh, RedGreenMesh); at recursive positions the old
 *      cells and the new cells that replace them tile the same region
 *      exactly (each refined old cell, each restored parent, or for
 *      RedGreenMesh the common red region of the old and the new green
 *      cells); and moving the @f$D + 1@f$ corners of a cell by that much
 *      changes its measure by at most
 *      @f$(D + 1)(l + 1)\, 2^{-52} M / \rho_c@f$ relative (by 1), once for
 *      the new cells and once for the old ones, doubled for the
 *      second-order terms.
 *    Weights of @f$1/2@f$ instead of the computed measures would err by
 *    the displacement, up to @f$2^{-51} M / \rho@f$ relative, which for a
 *    small shape-regular cell far from the origin is far above the
 *    coarsening bound (a test shows it).
 *
 * What a user might not expect: a sliver (@f$\hat\rho < 2^{-32} M@f$,
 * also a cell far from the origin relative to its size, since @f$M@f$ is
 * the coordinate magnitude) is not subdivided, and a call that needs to
 * subdivide one is refused whole; the children's union is the parent only
 * to the relative bound in 4, not exactly.
 *
 * **Vertex-in-cell check.** Before commit every vertex is tested against
 * every new cell, and every new vertex against every cell, that it is not
 * a vertex of, among those whose (exact) bounding box holds it: with
 * @f$s_i@f$ the computed determinant of the cell with corner @f$i@f$
 * replaced by the vertex, @f$\eta_i = 2^{-44}@f$ times the product of the
 * computed 1-norms of its rows, the call is refused with
 * ErrorCode::kNumerical ("a vertex lies in a cell it is not a vertex of")
 * when every @f$s_i \ge -\eta_i@f$ or every @f$s_i \le \eta_i@f$. A vertex
 * in the closed cell is always caught: the exact @f$s_i@f$ are its
 * barycentric coordinates times the cell's determinant, all of one sign,
 * and the error of a computed @f$s_i@f$ is at most
 * @f$1.02 \cdot 8 u@f$ times the product of the row 1-norms (which bounds
 * the sum of the absolute terms), below @f$2^{-49} < 2^{-44}@f$ times it.
 * The test is conservative: a vertex just outside a cell, within the
 * slack, is refused too. That happens near slivers, and also when a cell
 * of another component lies within about @f$2^{-44}@f$ relative of a
 * cell, so a Coarsen() can be refused this way too (the tests show one);
 * an ordinary shape-regular mesh is not refused, which the tests show over
 * several levels. The check does not detect every intersection: in 3D an
 * edge of one tetrahedron can pass through another, with no vertex inside
 * either, after a rounded midpoint moves a face of one past the edge of
 * an initially disjoint other; conformity as stated is the combinatorial
 * one of the meshes plus this vertex test, not a geometric simplicial
 * complex.
 *
 * The old and the new values may share storage (overlapping spans): the
 * new values are computed into a temporary vector and copied at the end.
 * Every function here lives on the host. The storage is std::vector;
 * a failure to allocate it terminates the program.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_ADAPT_TRANSFER_H_
#define IMCE_KERNELS_MESH_ADAPT_TRANSFER_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <set>
#include <span>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/shapes.h"

namespace imce {

/**
 * @brief The largest refinement level an adaptive mesh accepts as its
 *   limit, 20: a cell of level @f$l@f$ has been split @f$l@f$ times from
 *   its root cell.
 * @ingroup imce_kernels
 */
inline constexpr int kMaxAdaptLevel = 20;

/**
 * @brief The largest number of cells (and of vertices) an adaptive mesh
 *   accepts as its limit, @f$2^{31}@f$.
 * @ingroup imce_kernels
 */
inline constexpr extent_t kMaxAdaptEntities = extent_t{1} << 31;

/**
 * @brief The limits of an adaptive mesh.
 *
 * A refinement that would make a cell's level exceed `max_level`, or the
 * number of cells or vertices exceed `max_entities`, is refused with
 * ErrorCode::kOverflow and leaves the mesh unchanged.
 * @ingroup imce_kernels
 */
struct AdaptLimits {
  /// The largest level of a cell, 0 to kMaxAdaptLevel.
  int max_level = kMaxAdaptLevel;
  /// The largest number of cells and of vertices, 1 to kMaxAdaptEntities.
  extent_t max_entities = kMaxAdaptEntities;
};

/**
 * @brief Whether limits are in their ranges.
 * @param[in] limits The limits.
 * @return True when `max_level` is in [0, kMaxAdaptLevel] and
 *   `max_entities` in [1, kMaxAdaptEntities].
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr bool ValidAdaptLimits(
    const AdaptLimits& limits) noexcept {
  return limits.max_level >= 0 && limits.max_level <= kMaxAdaptLevel &&
         limits.max_entities >= 1 && limits.max_entities <= kMaxAdaptEntities;
}

/**
 * @brief The transfer from the mesh before an adaptation to the mesh after
 *   it: vertex rows and cell rows in compressed row form.
 *
 * Row @f$i@f$ of the vertex rows is the entries @f$k@f$ with
 * `vertex_offsets[i] <= k < vertex_offsets[i + 1]`: the new value of
 * vertex @f$i@f$ is @f$\sum_k w_k u_{s_k}@f$ with @f$s_k@f$ =
 * `vertex_sources[k]` and @f$w_k@f$ = `vertex_weights[k]`. The cell rows
 * are alike. Sources are numbered in the old mesh, rows in the new one.
 * @ingroup imce_kernels
 */
struct AdaptTransfer {
  /// The number of vertices of the old mesh.
  extent_t old_vertices = 0;
  /// The number of cells of the old mesh.
  extent_t old_cells = 0;
  /// Row starts of the vertex rows, one more than the new vertices.
  std::vector<extent_t> vertex_offsets;
  /// The old vertex of each entry.
  std::vector<index_t> vertex_sources;
  /// The weight of each entry.
  std::vector<double> vertex_weights;
  /// Row starts of the cell rows, one more than the new cells; empty when
  /// the mesh provides no cell transfer.
  std::vector<extent_t> cell_offsets;
  /// The old cell of each entry.
  std::vector<index_t> cell_sources;
  /// The weight of each entry.
  std::vector<double> cell_weights;
};

/// @cond INTERNAL
namespace internal_kernels_adapt_transfer {

/**
 * @brief Applies rows in compressed form to `in`, writing `out`.
 * @param[in] offsets Row starts.
 * @param[in] sources Source index of each entry.
 * @param[in] weights Weight of each entry.
 * @param[in] in Old values.
 * @param[out] out New values.
 * @return kShape when the sizes do not agree, kIndex for a source outside
 *   `in`; `out` is written only when the call succeeds, after every row
 *   is computed (so `in` and `out` may overlap).
 */
[[nodiscard]] inline Status ApplyRows(std::span<const extent_t> offsets,
                                      std::span<const index_t> sources,
                                      std::span<const double> weights,
                                      std::span<const double> in,
                                      std::span<double> out) noexcept {
  if (offsets.size() != out.size() + 1 || sources.size() != weights.size() ||
      offsets.front() != 0 ||
      offsets.back() != static_cast<extent_t>(sources.size())) {
    return Status(ErrorCode::kShape, "the transfer does not fit the values");
  }
  for (std::size_t i = 0; i + 1 < offsets.size(); ++i) {
    if (offsets[i] > offsets[i + 1]) {
      return Status(ErrorCode::kShape, "the transfer rows are not ordered");
    }
  }
  for (const index_t s : sources) {
    if (s < 0 || static_cast<std::size_t>(s) >= in.size()) {
      return Status(ErrorCode::kIndex,
                    "a transfer source is outside the "
                    "old values");
    }
  }
  std::vector<double> values(out.size());
  for (std::size_t i = 0; i < out.size(); ++i) {
    double v = 0.0;
    for (auto k = static_cast<std::size_t>(offsets[i]);
         k < static_cast<std::size_t>(offsets[i + 1]); ++k) {
      v += weights[k] * in[static_cast<std::size_t>(sources[k])];
    }
    values[i] = v;
  }
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = values[i];
  }
  return Status{};
}

/// The resolution bound @f$2^{-32}@f$ (see the file documentation).
inline constexpr double kResolution = 0x1p-32;
/// The slack factor @f$2^{-44}@f$ of the vertex-in-cell test.
inline constexpr double kInsideSlack = 0x1p-44;

/// The corners of a simplex.
template <std::size_t D>
using Corners = std::array<GeometryPoint<D>, D + 1>;
/// The rows @f$x_j - x_0@f$, @f$j = 1, \dots, D@f$, of a simplex.
template <std::size_t D>
using EdgeRows = std::array<GeometryPoint<D>, D>;

/// @return The rows @f$x_j - x_0@f$ of `x`, each difference rounded once.
template <std::size_t D>
[[nodiscard]] inline EdgeRows<D> Rows(const Corners<D>& x) noexcept {
  EdgeRows<D> v{};
  for (std::size_t j = 1; j <= D; ++j) {
    for (std::size_t k = 0; k < D; ++k) {
      v[j - 1][k] = x[j][k] - x[0][k];
    }
  }
  return v;
}

/// @return The determinant of the rows `v` (cofactor expansion along the
///   first row: at most eight roundings per term in 3D, counting the
///   differences that made the rows).
template <std::size_t D>
[[nodiscard]] inline double Det(const EdgeRows<D>& v) noexcept {
  if constexpr (D == 1) {
    return v[0][0];
  } else if constexpr (D == 2) {
    return (v[0][0] * v[1][1]) - (v[0][1] * v[1][0]);
  } else {
    return (v[0][0] * ((v[1][1] * v[2][2]) - (v[1][2] * v[2][1]))) -
           (v[0][1] * ((v[1][0] * v[2][2]) - (v[1][2] * v[2][0]))) +
           (v[0][2] * ((v[1][0] * v[2][1]) - (v[1][1] * v[2][0])));
  }
}

/// @return The computed measure @f$|\det(x_j - x_0)| / D!@f$ of `x`.
template <std::size_t D>
[[nodiscard]] inline double SimplexMeasure(const Corners<D>& x) noexcept {
  const double factorial = D == 3 ? 6.0 : static_cast<double>(D);
  return std::abs(Det<D>(Rows<D>(x))) / factorial;
}

/// @return Whether `x` meets the resolution precondition: the computed
///   @f$\rho = |\det(x_j - x_0)| / L^{D-1}@f$ (@f$L@f$ the longest edge)
///   is at least kResolution times the largest coordinate magnitude of
///   `x` (false for a non-finite @f$\rho@f$).
template <std::size_t D>
[[nodiscard]] inline bool Resolved(const Corners<D>& x) noexcept {
  double big = 0.0;
  for (const GeometryPoint<D>& p : x) {
    for (const double c : p) {
      big = std::max(big, std::abs(c));
    }
  }
  double longest = 0.0;  // the largest squared edge length
  for (std::size_t i = 0; i <= D; ++i) {
    for (std::size_t j = i + 1; j <= D; ++j) {
      double s = 0.0;
      for (std::size_t k = 0; k < D; ++k) {
        const double d = x[j][k] - x[i][k];
        s += d * d;
      }
      longest = std::max(longest, s);
    }
  }
  double scale = 1.0;  // L^(D-1)
  if constexpr (D == 2) {
    scale = std::sqrt(longest);
  } else if constexpr (D == 3) {
    scale = longest;
  }
  const double rho = std::abs(Det<D>(Rows<D>(x))) / scale;
  return rho >= kResolution * big;
}

/// @return Whether `w` passes the vertex-in-cell test of `x`: with
///   @f$s_i@f$ the computed determinant of `x` with corner i replaced by
///   `w` and @f$\eta_i@f$ = kInsideSlack times the product of the
///   computed 1-norms of its rows, every @f$s_i \ge -\eta_i@f$ or every
///   @f$s_i \le \eta_i@f$.
template <std::size_t D>
[[nodiscard]] inline bool NearlyInside(const Corners<D>& x,
                                       const GeometryPoint<D>& w) noexcept {
  bool up = true;
  bool down = true;
  for (std::size_t i = 0; i <= D; ++i) {
    Corners<D> y = x;
    y[i] = w;
    const EdgeRows<D> v = Rows<D>(y);
    double scale = kInsideSlack;
    for (const GeometryPoint<D>& r : v) {
      double n = 0.0;
      for (const double c : r) {
        n += std::abs(c);
      }
      scale *= n;
    }
    const double s = Det<D>(v);
    up = up && s >= -scale;
    down = down && s <= scale;
  }
  return up || down;
}

/**
 * @brief Marks the cells of `cells` that are not cells of `old_cells`
 *   (compared as vertex sets, old vertices renumbered by `number`).
 * @param[in] old_cells D + 1 vertices per old cell.
 * @param[in] number The new number of each old vertex (-1 when removed);
 *   empty for the identity.
 * @param[in] cells D + 1 vertices per new cell.
 * @return One flag per new cell.
 */
template <std::size_t D>
[[nodiscard]] inline std::vector<std::uint8_t> NewCells(
    std::span<const index_t> old_cells, std::span<const index_t> number,
    std::span<const index_t> cells) noexcept {
  using Key = std::array<index_t, D + 1>;
  std::set<Key> old;
  for (std::size_t c = 0; c + D < old_cells.size(); c += D + 1) {
    Key k{};
    bool kept = true;
    for (std::size_t j = 0; j <= D; ++j) {
      const index_t v = old_cells[c + j];
      k[j] = number.empty() ? v : number[static_cast<std::size_t>(v)];
      kept = kept && k[j] >= 0;
    }
    if (kept) {
      std::sort(k.begin(), k.end());
      old.insert(k);
    }
  }
  std::vector<std::uint8_t> out(cells.size() / (D + 1), 0);
  for (std::size_t c = 0; c < out.size(); ++c) {
    Key k{};
    for (std::size_t j = 0; j <= D; ++j) {
      k[j] = cells[(c * (D + 1)) + j];
    }
    std::sort(k.begin(), k.end());
    out[c] = old.contains(k) ? 0 : 1;
  }
  return out;
}

/**
 * @brief The vertex-in-cell check: refuses when a vertex that is not a
 *   vertex of a cell passes NearlyInside() for it, testing every vertex
 *   against every new cell and every new vertex against every cell.
 * @param[in] x The vertices.
 * @param[in] cells D + 1 vertices per cell.
 * @param[in] fresh One flag per cell: whether it is new.
 * @param[in] first_new The first new vertex (the vertices from it on are
 *   new).
 * @return ErrorCode::kNumerical when a vertex passes the test.
 */
template <std::size_t D>
[[nodiscard]] inline Status CheckVerticesOutsideCells(
    std::span<const GeometryPoint<D>> x, std::span<const index_t> cells,
    std::span<const std::uint8_t> fresh, index_t first_new) noexcept {
  const auto by_x = [&](index_t a, index_t b) {
    return x[static_cast<std::size_t>(a)][0] <
           x[static_cast<std::size_t>(b)][0];
  };
  std::vector<index_t> all(x.size());
  std::vector<index_t> added;
  for (std::size_t v = 0; v < x.size(); ++v) {
    all[v] = static_cast<index_t>(v);
    if (all[v] >= first_new) {
      added.push_back(all[v]);
    }
  }
  std::sort(all.begin(), all.end(), by_x);
  std::sort(added.begin(), added.end(), by_x);
  for (std::size_t c = 0; c < fresh.size(); ++c) {
    const std::vector<index_t>& pool = fresh[c] != 0 ? all : added;
    Corners<D> p{};
    GeometryPoint<D> lo{};
    GeometryPoint<D> hi{};
    for (std::size_t j = 0; j <= D; ++j) {
      p[j] = x[static_cast<std::size_t>(cells[(c * (D + 1)) + j])];
      for (std::size_t k = 0; k < D; ++k) {
        lo[k] = j == 0 ? p[j][k] : std::min(lo[k], p[j][k]);
        hi[k] = j == 0 ? p[j][k] : std::max(hi[k], p[j][k]);
      }
    }
    auto it = std::lower_bound(pool.begin(), pool.end(), lo[0],
                               [&](index_t v, double t) {
                                 return x[static_cast<std::size_t>(v)][0] < t;
                               });
    for (; it != pool.end() && x[static_cast<std::size_t>(*it)][0] <= hi[0];
         ++it) {
      const GeometryPoint<D>& w = x[static_cast<std::size_t>(*it)];
      bool skip = false;
      for (std::size_t j = 0; j <= D; ++j) {
        skip = skip || cells[(c * (D + 1)) + j] == *it;
      }
      for (std::size_t k = 1; k < D; ++k) {
        skip = skip || w[k] < lo[k] || w[k] > hi[k];
      }
      if (!skip && NearlyInside<D>(p, w)) {
        return Status(ErrorCode::kNumerical,
                      "a vertex lies in a cell it is not a vertex of");
      }
    }
  }
  return Status{};
}

}  // namespace internal_kernels_adapt_transfer
/// @endcond

/**
 * @brief Transfers nodal values from the old mesh to the new one.
 * @param[in] transfer The transfer filled by the adaptation.
 * @param[in] old_values One value per vertex of the old mesh.
 * @param[out] new_values One value per vertex of the new mesh; written only
 *   when the call succeeds.
 * @return ErrorCode::kShape when `old_values` does not have
 *   `transfer.old_vertices` entries or `new_values` does not have one per
 *   vertex row (or the rows are malformed), ErrorCode::kIndex for a source
 *   outside the old values.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status TransferVertexValues(
    const AdaptTransfer& transfer, std::span<const double> old_values,
    std::span<double> new_values) noexcept {
  if (static_cast<extent_t>(old_values.size()) != transfer.old_vertices ||
      transfer.vertex_offsets.empty()) {
    return Status(ErrorCode::kShape, "the values do not fit the transfer");
  }
  return internal_kernels_adapt_transfer::ApplyRows(
      transfer.vertex_offsets, transfer.vertex_sources, transfer.vertex_weights,
      old_values, new_values);
}

/**
 * @brief Transfers cell values from the old mesh to the new one.
 * @param[in] transfer The transfer filled by the adaptation.
 * @param[in] old_values One value per cell of the old mesh.
 * @param[out] new_values One value per cell of the new mesh; written only
 *   when the call succeeds.
 * @return ErrorCode::kInvalidState when the transfer has no cell rows,
 *   otherwise as TransferVertexValues().
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status TransferCellValues(
    const AdaptTransfer& transfer, std::span<const double> old_values,
    std::span<double> new_values) noexcept {
  if (transfer.cell_offsets.empty()) {
    return Status(ErrorCode::kInvalidState,
                  "this adaptation provides no cell transfer");
  }
  if (static_cast<extent_t>(old_values.size()) != transfer.old_cells) {
    return Status(ErrorCode::kShape, "the values do not fit the transfer");
  }
  return internal_kernels_adapt_transfer::ApplyRows(
      transfer.cell_offsets, transfer.cell_sources, transfer.cell_weights,
      old_values, new_values);
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_ADAPT_TRANSFER_H_
