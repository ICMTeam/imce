// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Red-green refinement of triangle meshes with coarsening and
 *   vertex transfer.
 *
 * Written from the definitions of R. E. Bank, A. H. Sherman, A. Weiser,
 * Refinement algorithms and data structures for regular local mesh
 * refinement, in Scientific Computing (IMACS, 1983) 3-17, and of
 * R. Verfürth, A Review of A Posteriori Error Estimation and Adaptive
 * Mesh-Refinement Techniques (Wiley-Teubner, 1996), section 4.1.
 *
 * A RedGreenMesh is a forest of **red** refinements of the triangles of an
 * UnstructuredMesh<2>: a red refinement splits the triangle
 * @f$(a, b, c)@f$ at its edge midpoints @f$m_{ab}, m_{bc}, m_{ca}@f$ (each
 * coordinate @f$(p + q) \cdot 0.5@f$ of the ends, rounded once; one vertex
 * per edge) into the four children
 * @f$(a, m_{ab}, m_{ca})@f$, @f$(m_{ab}, b, m_{bc})@f$,
 * @f$(m_{ca}, m_{bc}, c)@f$, @f$(m_{bc}, m_{ca}, m_{ab})@f$, in that order.
 * A red refinement, and the green split of a red leaf in the output, is
 * made only when the triangle meets the resolution precondition of
 * adapt_transfer.h (computed @f$|\det| / L \ge 2^{-32} M@f$), checked in
 * Refine() and in Coarsen(); otherwise the whole call is refused. As
 * proved there, each red child's measure is within @f$2^{-16}@f$ relative
 * of a quarter of its parent's and each green cell's within @f$2^{-18}@f$
 * of half its red leaf's, so the union of the children differs from the
 * parent by at most that fraction of its measure (each midpoint is off
 * its edge by at most @f$2^{-52} M@f$). Before commit, both calls run the
 * vertex-in-cell check of adapt_transfer.h on the result.
 * The triangles of the initial mesh must form a
 * conforming triangulation (two triangles meet in a common vertex or edge,
 * or not at all); this precondition is not checked
 * (MakeUnstructuredMesh() does not require it), and the conformity
 * statements below assume it.
 * An edge of a red leaf is **hanging** when its midpoint is a vertex. The
 * forest is kept **1-irregular**: no red leaf has two or three hanging
 * edges, and no red leaf has a hanging edge one of whose halves is
 * hanging too. The output mesh is the **green closure**: a red leaf with no
 * hanging edge is one cell; a red leaf @f$(v_0, v_1, v_2)@f$ whose edge
 * opposite @f$v_i@f$ is hanging, with midpoint @f$m@f$, is the two
 * **green** cells @f$(v_i, v_{i+1}, m)@f$ and @f$(v_i, m, v_{i+2})@f$
 * (indices mod 3). The output is conforming: every edge midpoint that is a
 * vertex is a vertex of the cells on both sides of that edge.
 *
 * Cells are numbered in the depth-first order of the red leaves (trees in
 * the order of the initial triangles, children in the order above), a
 * green pair in the order above. The vertices of the initial mesh keep
 * their numbers; Refine() appends new ones in the order it creates them
 * and Coarsen() removes unused ones, keeping the order of the rest.
 *
 * **Refine()** marks cells; the red leaf of a marked cell (for a green cell
 * the red leaf it splits, which is then refined red instead) is refined
 * red; then, in sweeps over the red leaves in order until a sweep refines
 * none, every red leaf with two or more hanging edges or with a hanging
 * edge half of which is hanging is refined red. **Coarsen()** removes the
 * children of a red family whose four children are red leaves and whose
 * cells are all marked when the call starts: it removes all of them, then
 * puts back, in passes until a pass puts back none, the children of every
 * removed family whose triangle has two or more hanging edges or a hanging
 * edge with a hanging half. Putting children back only adds midpoints, so
 * the families that stay removed are the largest set whose removal keeps
 * the forest 1-irregular, whatever the order of the passes.
 *
 * **Transfer.** Only vertex rows are filled (TransferCellValues() refuses
 * the transfer with ErrorCode::kInvalidState). On refinement an old vertex
 * keeps its value, and a new vertex, which lies in an old red leaf, gets
 * the value there of the old continuous piecewise linear interpolant at
 * the vertex's **recursive position** (the exact mean of its edge ends'
 * recursive positions, the stored coordinates for an initial vertex;
 * within @f$g \cdot u M@f$ per coordinate of the stored coordinates,
 * @f$g \le@f$ one more than the level of any cell that has the vertex,
 * @f$u = 2^{-53}@f$, @f$M@f$ the largest coordinate magnitude of the
 * initial mesh), the interpolant being linear on each cell with its
 * corners at their recursive positions: this, not the value at the stored
 * coordinates, is what the row gives. The vertex's barycentric
 * coordinates in that leaf are dyadic and tracked exactly (a midpoint has
 * the mean of its ends' coordinates), and for a leaf that was a green pair
 * they are converted to the green cell that holds the vertex. On
 * coarsening a kept vertex keeps its value.
 *
 * **Refusals.** MakeRedGreenMesh() takes a two-dimensional mesh
 * (tetrahedra are refined by BisectionMesh) and refuses one of
 * quadrilaterals, and a default mesh (of intervals), with
 * ErrorCode::kUnsupported, and limits outside their ranges with
 * ErrorCode::kInvalidArgument; Refine() refuses with ErrorCode::kOverflow a
 * red refinement beyond AdaptLimits::max_level and more cells or vertices
 * than AdaptLimits::max_entities, and with ErrorCode::kNumerical a triangle
 * to split below the resolution bound, a result that MakeUnstructuredMesh()
 * refuses (a cell whose floating-point determinant vanishes) or one the
 * vertex-in-cell check refuses; Coarsen() refuses with
 * ErrorCode::kNumerical a green split below the resolution bound and a
 * result that MakeUnstructuredMesh() or the vertex-in-cell check refuses;
 * a refused call leaves the mesh and the transfer unchanged. Coarsen()'s
 * resolution and MakeUnstructuredMesh() checks are defensive and not
 * claimed (every triangle it restores and every green split it leaves
 * passed them when made); its vertex-in-cell check can refuse (a restored
 * triangle holding, within the slack, a vertex of another component). So
 * Mesh()
 * succeeds after every successful call. Storage is std::vector, std::map
 * and std::set (a failure to allocate terminates). Everything lives on
 * the host.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_RED_GREEN_MESH_H_
#define IMCE_KERNELS_MESH_RED_GREEN_MESH_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/adapt_transfer.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/unstructured_mesh.h"

namespace imce {

class RedGreenMesh;

/// @cond INTERNAL
namespace internal_kernels_red_green_mesh {

/// A triangle of a red forest.
struct Triangle {
  std::array<index_t, 3> v{};  ///< Vertices.
  int level = 0;               ///< Red refinements from its root.
  index_t parent = -1;         ///< Parent; -1 for a root.
  index_t first_child = -1;    ///< First of four children; -1 for a leaf.
};

/// An edge by its sorted vertices.
using Edge = std::pair<index_t, index_t>;

/// @return The edge (a, b) with its ends sorted.
[[nodiscard]] inline Edge MakeEdge(index_t a, index_t b) noexcept {
  return a < b ? Edge{a, b} : Edge{b, a};
}

/// A midpoint and the number of refined triangles that have its edge.
struct Midpoint {
  index_t vertex = -1;  ///< The midpoint.
  int uses = 0;         ///< Refined triangles with the edge.
};

/// Access to the private state of a RedGreenMesh.
struct RedGreenAccess;

}  // namespace internal_kernels_red_green_mesh
/// @endcond

/**
 * @brief A triangle mesh refined red with green closure.
 * @ingroup imce_kernels
 */
class RedGreenMesh {
  using Triangle = internal_kernels_red_green_mesh::Triangle;
  using Edge = internal_kernels_red_green_mesh::Edge;
  using Midpoint = internal_kernels_red_green_mesh::Midpoint;
  friend struct internal_kernels_red_green_mesh::RedGreenAccess;

 public:
  /// An empty mesh.
  RedGreenMesh() = default;

  /// @return The number of output cells.
  [[nodiscard]] extent_t cell_count() const noexcept {
    return static_cast<extent_t>(cell_leaf_.size());
  }
  /// @return The number of red leaves.
  [[nodiscard]] extent_t red_leaf_count() const noexcept {
    return static_cast<extent_t>(leaves_.size());
  }
  /// @return The number of vertices.
  [[nodiscard]] extent_t vertex_count() const noexcept {
    return static_cast<extent_t>(coordinates_.size());
  }
  /// @return The number of triangles of the initial mesh (the roots).
  [[nodiscard]] extent_t root_count() const noexcept { return roots_; }
  /// @return The limits.
  [[nodiscard]] const AdaptLimits& limits() const noexcept { return limits_; }
  /// @param[in] v A vertex.
  /// @return Its coordinates.
  [[nodiscard]] const GeometryPoint<2>& Vertex(index_t v) const noexcept {
    return coordinates_[static_cast<std::size_t>(v)];
  }
  /// @param[in] c An output cell.
  /// @param[in] j 0, 1 or 2.
  /// @return Its vertex `j`.
  [[nodiscard]] index_t CellVertex(index_t c, int j) const noexcept {
    return cells_[static_cast<std::size_t>((3 * c) + j)];
  }
  /// @param[in] c An output cell.
  /// @return Whether it is one of a green pair.
  [[nodiscard]] bool CellGreen(index_t c) const noexcept {
    return green_[static_cast<std::size_t>(c)] != 0;
  }
  /// @param[in] c An output cell.
  /// @return The level of its red leaf.
  [[nodiscard]] int CellLevel(index_t c) const noexcept {
    return red_[static_cast<std::size_t>(
                    cell_leaf_[static_cast<std::size_t>(c)])]
        .level;
  }

  /// @param[in] c An output cell.
  /// @return The triangle of the initial mesh whose tree holds it.
  [[nodiscard]] index_t CellRoot(index_t c) const noexcept {
    index_t e = cell_leaf_[static_cast<std::size_t>(c)];
    while (red_[static_cast<std::size_t>(e)].parent >= 0) {
      e = red_[static_cast<std::size_t>(e)].parent;
    }
    return e;
  }

  /// @return The output cells as an UnstructuredMesh<2>.
  [[nodiscard]] Result<UnstructuredMesh<2>> Mesh() const noexcept {
    std::vector<double> x;
    for (const GeometryPoint<2>& p : coordinates_) {
      x.insert(x.end(), p.begin(), p.end());
    }
    return MakeUnstructuredMesh<2>(CellType::kTriangle, x, cells_);
  }

  /**
   * @brief Refines the red leaves of the marked cells red, then closes.
   * @param[in] marks One entry per output cell; nonzero marks it.
   * @param[out] transfer When not null, the vertex transfer (filled only
   *   on success).
   * @return ErrorCode::kShape when `marks` does not have cell_count()
   *   entries, ErrorCode::kOverflow ("maximum level") when a red leaf to
   *   refine is at limits().max_level, ErrorCode::kOverflow when the cells
   *   or vertices would exceed limits().max_entities,
   *   ErrorCode::kNumerical when a triangle to split is below the
   *   resolution bound, or MakeUnstructuredMesh() or the vertex-in-cell
   *   check refuses the result; a refused call changes nothing.
   */
  [[nodiscard]] Status Refine(std::span<const std::uint8_t> marks,
                              AdaptTransfer* transfer = nullptr) noexcept;

  /**
   * @brief Removes the children of red families whose cells are all
   *   marked, as far as the forest stays 1-irregular.
   * @param[in] marks One entry per output cell; nonzero marks it.
   * @param[out] transfer When not null, the vertex transfer (filled only
   *   on success).
   * @return ErrorCode::kShape when `marks` does not have cell_count()
   *   entries, ErrorCode::kNumerical when a green split of the result is
   *   below the resolution bound, or MakeUnstructuredMesh() or the
   *   vertex-in-cell check refuses the result; a refused call changes
   *   nothing.
   */
  [[nodiscard]] Status Coarsen(std::span<const std::uint8_t> marks,
                               AdaptTransfer* transfer = nullptr) noexcept;

 private:
  extent_t roots_ = 0;
  AdaptLimits limits_{};
  std::vector<GeometryPoint<2>> coordinates_;
  std::vector<Triangle> red_;  // roots first
  std::vector<index_t> leaves_;
  std::map<Edge, Midpoint> midpoints_;
  std::vector<index_t> cells_;      // three vertices per output cell
  std::vector<index_t> cell_leaf_;  // the red triangle of each output cell
  std::vector<std::uint8_t> green_;
};

/// @cond INTERNAL
namespace internal_kernels_red_green_mesh {

/// Barycentric coordinates in an old red leaf, exact dyadic numbers.
using Bary = std::array<double, 3>;

/// The old red leaf of a triangle and its corners' coordinates there.
struct Track {
  index_t origin = -1;            ///< The old red leaf holding it.
  std::array<Bary, 3> corners{};  ///< Its corners in that leaf.
};

/// The tracks of the triangles of a refinement.
using Tracks = std::map<index_t, Track>;
/// The new vertices: (old red leaf, barycentric coordinates there).
using Created = std::map<index_t, std::pair<index_t, Bary>>;

struct RedGreenAccess {
  using Mesh = RedGreenMesh;

  /// A mesh of the triangles of `mesh`; checked by the caller.
  [[nodiscard]] static Mesh Make(const UnstructuredMesh<2>& mesh,
                                 const AdaptLimits& limits) noexcept {
    Mesh m;
    m.roots_ = mesh.cell_count();
    m.limits_ = limits;
    for (index_t v = 0; v < mesh.vertex_count(); ++v) {
      m.coordinates_.push_back(mesh.Vertex(v));
    }
    for (index_t c = 0; c < mesh.cell_count(); ++c) {
      Triangle t;
      for (std::size_t j = 0; j < 3; ++j) {
        t.v[j] = mesh.CellVertex(c, static_cast<int>(j));
      }
      m.red_.push_back(t);
    }
    Rebuild(m);
    return m;
  }

  /// The red leaves depth first.
  [[nodiscard]] static std::vector<index_t> Leaves(
      const std::vector<Triangle>& red, extent_t roots) noexcept {
    std::vector<index_t> out;
    std::vector<index_t> stack;
    for (index_t r = roots; r-- > 0;) {
      stack.push_back(r);
    }
    while (!stack.empty()) {
      const index_t e = stack.back();
      stack.pop_back();
      const index_t f = red[static_cast<std::size_t>(e)].first_child;
      if (f < 0) {
        out.push_back(e);
      } else {
        for (index_t k = 4; k-- > 0;) {
          stack.push_back(f + k);
        }
      }
    }
    return out;
  }

  /// The midpoint of edge (a, b), or -1.
  [[nodiscard]] static index_t Mid(const Mesh& m, index_t a,
                                   index_t b) noexcept {
    const auto it = m.midpoints_.find(MakeEdge(a, b));
    return it == m.midpoints_.end() ? -1 : it->second.vertex;
  }

  /// Whether triangle t violates 1-irregularity.
  [[nodiscard]] static bool Irregular(const Mesh& m,
                                      const Triangle& t) noexcept {
    int hanging = 0;
    for (std::size_t i = 0; i < 3; ++i) {
      const index_t a = t.v[(i + 1) % 3];
      const index_t b = t.v[(i + 2) % 3];
      const index_t z = Mid(m, a, b);
      if (z >= 0) {
        ++hanging;
        if (Mid(m, a, z) >= 0 || Mid(m, z, b) >= 0) {
          return true;
        }
      }
    }
    return hanging >= 2;
  }

  /// Whether triangle t meets the resolution precondition.
  [[nodiscard]] static bool Resolved(const Mesh& m,
                                     const Triangle& t) noexcept {
    internal_kernels_adapt_transfer::Corners<2> x{};
    for (std::size_t j = 0; j < 3; ++j) {
      x[j] = m.coordinates_[static_cast<std::size_t>(t.v[j])];
    }
    return internal_kernels_adapt_transfer::Resolved<2>(x);
  }

  /// The resolution precondition of every red leaf split green, then the
  /// vertex-in-cell check, of `m` after an adaptation of `old` (`number`
  /// maps old vertices to new ones; empty for the identity).
  [[nodiscard]] static Status CheckResult(
      const Mesh& old, const Mesh& m,
      std::span<const index_t> number) noexcept {
    namespace a = internal_kernels_adapt_transfer;
    for (std::size_t c = 0; c < m.green_.size(); ++c) {
      if (m.green_[c] != 0 &&
          !Resolved(m, m.red_[static_cast<std::size_t>(m.cell_leaf_[c])])) {
        return Status(ErrorCode::kNumerical,
                      "a cell to subdivide is below the resolution bound");
      }
    }
    const index_t first_new =
        number.empty() ? old.vertex_count() : m.vertex_count();
    return a::CheckVerticesOutsideCells<2>(
        m.coordinates_, m.cells_, a::NewCells<2>(old.cells_, number, m.cells_),
        first_new);
  }

  /// Refines red triangle e; the corners' barycentric coordinates in old
  /// leaves are tracked. Refuses as Refine().
  [[nodiscard]] static Status Split(Mesh& m, index_t e, Tracks& tracks,
                                    Created& created) noexcept {
    const Triangle t = m.red_[static_cast<std::size_t>(e)];
    if (t.level >= m.limits_.max_level) {
      return Status(ErrorCode::kOverflow,
                    "a red leaf to refine is at the maximum level");
    }
    if (!Resolved(m, t)) {
      return Status(ErrorCode::kNumerical,
                    "a cell to subdivide is below the resolution bound");
    }
    std::array<index_t, 3> mid{};  // mid[i]: edge opposite corner i
    const Track track = tracks.find(e)->second;
    const std::array<Bary, 3>& cb = track.corners;
    for (std::size_t i = 0; i < 3; ++i) {
      const std::size_t p = (i + 1) % 3;
      const std::size_t q = (i + 2) % 3;
      Midpoint& z = m.midpoints_[MakeEdge(t.v[p], t.v[q])];
      if (z.vertex < 0) {
        const GeometryPoint<2>& xp =
            m.coordinates_[static_cast<std::size_t>(t.v[p])];
        const GeometryPoint<2>& xq =
            m.coordinates_[static_cast<std::size_t>(t.v[q])];
        const GeometryPoint<2> x{(xp[0] + xq[0]) * 0.5, (xp[1] + xq[1]) * 0.5};
        z.vertex = static_cast<index_t>(m.coordinates_.size());
        m.coordinates_.push_back(x);
        Bary b{};
        for (std::size_t a = 0; a < 3; ++a) {
          b[a] = (0.5 * cb[p][a]) + (0.5 * cb[q][a]);
        }
        created.emplace(z.vertex, std::pair<index_t, Bary>{track.origin, b});
      }
      ++z.uses;
      mid[i] = z.vertex;
    }
    // Children: (a, m_ab, m_ca), (m_ab, b, m_bc), (m_ca, m_bc, c),
    // (m_bc, m_ca, m_ab); m_ab is opposite c (mid[2]), m_bc mid[0], m_ca
    // mid[1].
    const std::array<std::array<index_t, 3>, 4> kids{
        {{t.v[0], mid[2], mid[1]},
         {mid[2], t.v[1], mid[0]},
         {mid[1], mid[0], t.v[2]},
         {mid[0], mid[1], mid[2]}}};
    const auto first = static_cast<index_t>(m.red_.size());
    m.red_[static_cast<std::size_t>(e)].first_child = first;
    for (std::size_t k = 0; k < 4; ++k) {
      Triangle c;
      c.v = kids[k];
      c.level = t.level + 1;
      c.parent = e;
      m.red_.push_back(c);
    }
    TrackChildren(tracks, first, track);
    return Status{};
  }

  /// The corners' barycentric coordinates of the children of e.
  static void TrackChildren(Tracks& tracks, index_t first,
                            const Track& parent) noexcept {
    const std::array<Bary, 3>& cb = parent.corners;
    Bary mab{};
    Bary mbc{};
    Bary mca{};
    for (std::size_t a = 0; a < 3; ++a) {
      mab[a] = (0.5 * cb[0][a]) + (0.5 * cb[1][a]);
      mbc[a] = (0.5 * cb[1][a]) + (0.5 * cb[2][a]);
      mca[a] = (0.5 * cb[2][a]) + (0.5 * cb[0][a]);
    }
    tracks[first] = Track{parent.origin, {cb[0], mab, mca}};
    tracks[first + 1] = Track{parent.origin, {mab, cb[1], mbc}};
    tracks[first + 2] = Track{parent.origin, {mca, mbc, cb[2]}};
    tracks[first + 3] = Track{parent.origin, {mbc, mca, mab}};
  }

  /// The output cells of the red leaves.
  static void Rebuild(Mesh& m) noexcept {
    m.leaves_ = Leaves(m.red_, m.roots_);
    m.cells_.clear();
    m.cell_leaf_.clear();
    m.green_.clear();
    for (const index_t e : m.leaves_) {
      const Triangle& t = m.red_[static_cast<std::size_t>(e)];
      int side = -1;
      index_t z = -1;
      for (std::size_t i = 0; i < 3 && side < 0; ++i) {
        z = Mid(m, t.v[(i + 1) % 3], t.v[(i + 2) % 3]);
        if (z >= 0) {
          side = static_cast<int>(i);
        }
      }
      if (side < 0) {
        m.cells_.insert(m.cells_.end(), t.v.begin(), t.v.end());
        m.cell_leaf_.push_back(e);
        m.green_.push_back(0);
        continue;
      }
      const auto i = static_cast<std::size_t>(side);
      const index_t vi = t.v[i];
      const index_t v1 = t.v[(i + 1) % 3];
      const index_t v2 = t.v[(i + 2) % 3];
      m.cells_.insert(m.cells_.end(), {vi, v1, z, vi, z, v2});
      m.cell_leaf_.insert(m.cell_leaf_.end(), {e, e});
      m.green_.insert(m.green_.end(), {1, 1});
    }
  }

  /// Refines the marked cells' red leaves and closes; refuses as Refine().
  /// `tracks` and `created` follow the new triangles and vertices.
  [[nodiscard]] static Status Close(Mesh& m,
                                    std::span<const std::uint8_t> marks,
                                    Tracks& tracks, Created& created) noexcept {
    Status many(ErrorCode::kOverflow,
                "the refined mesh has more cells or vertices than its "
                "limit");
    std::vector<index_t> marked;
    for (std::size_t c = 0; c < marks.size(); ++c) {
      if (marks[c] != 0 &&
          (marked.empty() || marked.back() != m.cell_leaf_[c])) {
        marked.push_back(m.cell_leaf_[c]);
      }
    }
    for (const index_t e : marked) {
      Status s = Split(m, e, tracks, created);
      if (!s.ok()) {
        return s;
      }
    }
    bool changed = true;
    while (changed) {
      changed = false;
      m.leaves_ = Leaves(m.red_, m.roots_);
      // Each red leaf is at least one output cell.
      if (static_cast<extent_t>(m.leaves_.size()) > m.limits_.max_entities ||
          m.vertex_count() > m.limits_.max_entities) {
        return many;
      }
      for (const index_t e : m.leaves_) {
        if (Irregular(m, m.red_[static_cast<std::size_t>(e)])) {
          Status s = Split(m, e, tracks, created);
          if (!s.ok()) {
            return s;
          }
          changed = true;
        }
      }
    }
    Rebuild(m);
    if (m.cell_count() > m.limits_.max_entities) {
      return many;
    }
    return Status{};
  }

  /// The row of the old function at barycentric coordinates b of old red
  /// leaf e of `old` (a single cell or a green pair).
  static void OldRow(const Mesh& old, index_t e, const Bary& b,
                     AdaptTransfer& t) noexcept {
    const Triangle& tri = old.red_[static_cast<std::size_t>(e)];
    std::array<index_t, 3> v = tri.v;
    Bary w = b;
    for (std::size_t i = 0; i < 3; ++i) {
      const std::size_t p = (i + 1) % 3;
      const std::size_t q = (i + 2) % 3;
      const index_t z = Mid(old, tri.v[p], tri.v[q]);
      if (z < 0) {
        continue;
      }
      // Green pair (v_i, v_p, z), (v_i, z, v_q); z = (v_p + v_q) / 2.
      if (b[p] >= b[q]) {
        v = {tri.v[i], tri.v[p], z};
        w = {b[i], b[p] - b[q], 2.0 * b[q]};
      } else {
        v = {tri.v[i], z, tri.v[q]};
        w = {b[i], 2.0 * b[p], b[q] - b[p]};
      }
      break;
    }
    std::map<index_t, double> row;
    for (std::size_t j = 0; j < 3; ++j) {
      if (w[j] != 0.0) {
        row[v[j]] += w[j];
      }
    }
    for (const auto& [s, x] : row) {
      t.vertex_sources.push_back(s);
      t.vertex_weights.push_back(x);
    }
  }

  /// The transfer of a refinement.
  static void RefineTransfer(const Mesh& old, const Mesh& m,
                             const Created& created,
                             AdaptTransfer& t) noexcept {
    t = AdaptTransfer{};
    t.old_vertices = old.vertex_count();
    t.old_cells = old.cell_count();
    t.vertex_offsets.push_back(0);
    for (index_t v = 0; v < m.vertex_count(); ++v) {
      if (v < old.vertex_count()) {
        t.vertex_sources.push_back(v);
        t.vertex_weights.push_back(1.0);
      } else {
        const auto& [leaf, b] = created.find(v)->second;
        OldRow(old, leaf, b, t);
      }
      t.vertex_offsets.push_back(
          static_cast<extent_t>(t.vertex_sources.size()));
    }
  }

  /// Removes the children of red triangle p.
  static void Unsplit(Mesh& m, index_t p) noexcept {
    Triangle& t = m.red_[static_cast<std::size_t>(p)];
    for (std::size_t i = 0; i < 3; ++i) {
      const auto it =
          m.midpoints_.find(MakeEdge(t.v[(i + 1) % 3], t.v[(i + 2) % 3]));
      if (--it->second.uses == 0) {
        m.midpoints_.erase(it);
      }
    }
    t.first_child = -1;
  }

  /// Restores the split of red triangle p (undoes Unsplit()).
  static void Resplit(Mesh& m, index_t p, index_t first,
                      const std::array<index_t, 3>& mid) noexcept {
    Triangle& t = m.red_[static_cast<std::size_t>(p)];
    for (std::size_t i = 0; i < 3; ++i) {
      Midpoint& z = m.midpoints_[MakeEdge(t.v[(i + 1) % 3], t.v[(i + 2) % 3])];
      z.vertex = mid[i];
      ++z.uses;
    }
    t.first_child = first;
  }

  /// The families to coarsen; applies them to m.
  static void Merge(Mesh& m, std::span<const std::uint8_t> marks) noexcept {
    std::vector<std::uint8_t> leaf_marked(m.red_.size(), 1);
    for (std::size_t c = 0; c < marks.size(); ++c) {
      if (marks[c] == 0) {
        leaf_marked[static_cast<std::size_t>(m.cell_leaf_[c])] = 0;
      }
    }
    std::vector<index_t> candidates;
    for (const index_t e : m.leaves_) {
      const Triangle& t = m.red_[static_cast<std::size_t>(e)];
      if (t.parent < 0 ||
          m.red_[static_cast<std::size_t>(t.parent)].first_child != e) {
        continue;
      }
      bool all = true;
      for (index_t k = 0; k < 4; ++k) {
        const auto c = static_cast<std::size_t>(e + k);
        all = all && m.red_[c].first_child < 0 && leaf_marked[c] != 0;
      }
      if (all) {
        candidates.push_back(t.parent);
      }
    }
    // Remove every candidate, then restore those whose triangle is
    // irregular until none is: restoring only adds midpoints, so the
    // removed set shrinks to the largest one that is 1-irregular.
    std::vector<index_t> first(candidates.size());
    std::vector<std::array<index_t, 3>> mid(candidates.size());
    for (std::size_t i = 0; i < candidates.size(); ++i) {
      const Triangle& t = m.red_[static_cast<std::size_t>(candidates[i])];
      first[i] = t.first_child;
      for (std::size_t j = 0; j < 3; ++j) {
        mid[i][j] = Mid(m, t.v[(j + 1) % 3], t.v[(j + 2) % 3]);
      }
    }
    for (const index_t p : candidates) {
      Unsplit(m, p);
    }
    std::vector<std::uint8_t> removed(candidates.size(), 1);
    bool restored = true;
    while (restored) {
      restored = false;
      for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (removed[i] != 0 &&
            Irregular(m, m.red_[static_cast<std::size_t>(candidates[i])])) {
          Resplit(m, candidates[i], first[i], mid[i]);
          removed[i] = 0;
          restored = true;
        }
      }
    }
  }

  /// Drops unused vertices and unreachable triangles; returns the new
  /// number of each old vertex (-1 when removed).
  static std::vector<index_t> Compact(Mesh& m) noexcept {
    const std::vector<index_t> leaves = Leaves(m.red_, m.roots_);
    std::vector<std::uint8_t> used(m.coordinates_.size(), 0);
    for (const index_t e : leaves) {
      for (const index_t v : m.red_[static_cast<std::size_t>(e)].v) {
        used[static_cast<std::size_t>(v)] = 1;
      }
    }
    std::vector<index_t> number(used.size(), -1);
    std::vector<GeometryPoint<2>> x;
    for (std::size_t v = 0; v < used.size(); ++v) {
      if (used[v] != 0) {
        number[v] = static_cast<index_t>(x.size());
        x.push_back(m.coordinates_[v]);
      }
    }
    m.coordinates_ = std::move(x);
    const auto renumber = [&](index_t v) {
      return number[static_cast<std::size_t>(v)];
    };
    std::map<Edge, Midpoint> mids;
    for (const auto& [e, z] : m.midpoints_) {
      mids.emplace(MakeEdge(renumber(e.first), renumber(e.second)),
                   Midpoint{renumber(z.vertex), z.uses});
    }
    m.midpoints_ = std::move(mids);
    std::vector<Triangle> out(m.red_.begin(), m.red_.begin() + m.roots_);
    std::vector<std::pair<index_t, index_t>> stack;
    for (index_t r = m.roots_; r-- > 0;) {
      stack.emplace_back(r, r);
    }
    while (!stack.empty()) {
      const auto [o, n] = stack.back();
      stack.pop_back();
      Triangle& t = out[static_cast<std::size_t>(n)];
      for (index_t& v : t.v) {
        v = renumber(v);
      }
      const index_t f = m.red_[static_cast<std::size_t>(o)].first_child;
      if (f < 0) {
        t.first_child = -1;
        continue;
      }
      const auto nf = static_cast<index_t>(out.size());
      t.first_child = nf;
      for (index_t k = 0; k < 4; ++k) {
        Triangle c = m.red_[static_cast<std::size_t>(f + k)];
        c.parent = n;
        out.push_back(c);
      }
      for (index_t k = 4; k-- > 0;) {
        stack.emplace_back(f + k, nf + k);
      }
    }
    m.red_ = std::move(out);
    Rebuild(m);
    return number;
  }
};

}  // namespace internal_kernels_red_green_mesh
/// @endcond

inline Status RedGreenMesh::Refine(std::span<const std::uint8_t> marks,
                                   AdaptTransfer* transfer) noexcept {
  using Access = internal_kernels_red_green_mesh::RedGreenAccess;
  using Bary = internal_kernels_red_green_mesh::Bary;
  if (static_cast<extent_t>(marks.size()) != cell_count()) {
    return Status(ErrorCode::kShape, "one mark per cell is needed");
  }
  using Tracks = internal_kernels_red_green_mesh::Tracks;
  using Created = internal_kernels_red_green_mesh::Created;
  RedGreenMesh next = *this;
  // Every old red leaf is its own origin, its corners the unit vectors.
  Tracks tracks;
  for (const index_t e : leaves_) {
    tracks[e] = {
        e, {Bary{1.0, 0.0, 0.0}, Bary{0.0, 1.0, 0.0}, Bary{0.0, 0.0, 1.0}}};
  }
  Created created;
  Status s = Access::Close(next, marks, tracks, created);
  if (!s.ok()) {
    return s;
  }
  if (!next.Mesh().ok()) {
    return Status(ErrorCode::kNumerical, "a refined cell is degenerate");
  }
  s = Access::CheckResult(*this, next, {});
  if (!s.ok()) {
    return s;
  }
  if (transfer != nullptr) {
    Access::RefineTransfer(*this, next, created, *transfer);
  }
  *this = std::move(next);
  return Status{};
}

inline Status RedGreenMesh::Coarsen(std::span<const std::uint8_t> marks,
                                    AdaptTransfer* transfer) noexcept {
  using Access = internal_kernels_red_green_mesh::RedGreenAccess;
  if (static_cast<extent_t>(marks.size()) != cell_count()) {
    return Status(ErrorCode::kShape, "one mark per cell is needed");
  }
  RedGreenMesh next = *this;
  Access::Merge(next, marks);
  const std::vector<index_t> number = Access::Compact(next);
  if (!next.Mesh().ok()) {
    return Status(ErrorCode::kNumerical, "a coarsened cell is degenerate");
  }
  Status s = Access::CheckResult(*this, next, number);
  if (!s.ok()) {
    return s;
  }
  if (transfer != nullptr) {
    AdaptTransfer& t = *transfer;
    t = AdaptTransfer{};
    t.old_vertices = vertex_count();
    t.old_cells = cell_count();
    t.vertex_offsets.push_back(0);
    for (std::size_t v = 0; v < number.size(); ++v) {
      if (number[v] >= 0) {
        t.vertex_sources.push_back(static_cast<index_t>(v));
        t.vertex_weights.push_back(1.0);
        t.vertex_offsets.push_back(
            static_cast<extent_t>(t.vertex_sources.size()));
      }
    }
  }
  *this = std::move(next);
  return Status{};
}

/**
 * @brief A red-green mesh whose roots are the triangles of `mesh`.
 * @param[in] mesh A triangle mesh.
 * @param[in] limits The limits.
 * @return The mesh; ErrorCode::kInvalidArgument for limits outside their
 *   ranges, ErrorCode::kUnsupported for a mesh not of triangles (a
 *   default mesh included), ErrorCode::kOverflow for
 *   more cells or vertices than `limits.max_entities`.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<RedGreenMesh> MakeRedGreenMesh(
    const UnstructuredMesh<2>& mesh,
    const AdaptLimits& limits = AdaptLimits{}) noexcept {
  if (!ValidAdaptLimits(limits)) {
    return Status(ErrorCode::kInvalidArgument, "limits outside their ranges");
  }
  if (mesh.cell_type() != CellType::kTriangle) {
    return Status(ErrorCode::kUnsupported, "red-green needs triangles");
  }
  // A triangle mesh has cells: MakeUnstructuredMesh() refuses none, and a
  // default or moved-from mesh is of intervals.
  if (mesh.cell_count() > limits.max_entities ||
      mesh.vertex_count() > limits.max_entities) {
    return Status(ErrorCode::kOverflow,
                  "the mesh has more cells or vertices than the limit");
  }
  return internal_kernels_red_green_mesh::RedGreenAccess::Make(mesh, limits);
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_RED_GREEN_MESH_H_
