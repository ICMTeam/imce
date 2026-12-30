// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Quadtree (2D) and octree (3D) meshes of a box: local refinement
 *   and coarsening with 2:1 balance, hanging-vertex constraints and
 *   solution transfer.
 *
 * Written from the definitions (for the balance rule see C. Burstedde,
 * L. C. Wilcox, O. Ghattas, p4est, SIAM J. Sci. Comput. 33 (2011),
 * section 2). A TreeMesh covers the box @f$[\ell, u] \subset
 * \mathbb{R}^D@f$, @f$D \in \{2, 3\}@f$, split into
 * @f$n_0 \times \dots \times n_{D-1}@f$ equal **root cells**; each root
 * is the root of a tree whose cells are split into @f$2^D@f$ equal
 * children. A cell of **level** @f$l@f$ has the extent
 * @f$(u_a - \ell_a) / (n_a 2^l)@f$ along axis @f$a@f$ and the integer
 * **anchor** @f$i \in \prod_a [0, n_a 2^l)@f$: it is the box
 * @f$\prod_a [i_a, i_a + 1]@f$ in units of its extent. Child @f$k@f$ of a
 * cell has the anchor @f$2 i_a + k_a@f$, where @f$k_a@f$ is bit @f$a@f$ of
 * @f$k@f$ (Morton order). The **leaves** are the cells that are not split;
 * they are numbered depth first, the roots in the order of their anchors
 * with axis 0 fastest and the children of a cell in Morton order.
 *
 * **Vertices** are the corners of the leaves. A vertex is given by its
 * **lattice point** @f$g@f$, its coordinates in units of the extent of a
 * cell of level kMaxAdaptLevel (@f$g_a \le n_a 2^{20}@f$); its coordinates
 * are @f$x_a = \ell_a + (u_a - \ell_a) \cdot (g_a / (n_a 2^{20}))@f$, the
 * quotient rounded once, then the product and the sum (so distinct lattice
 * points of a box narrower than the floating-point resolution can have
 * equal coordinates; the topology, the constraints and the transfer use
 * the lattice). Vertices are numbered in the lexicographic order
 * of @f$(g_{D-1}, \dots, g_0)@f$ (axis 0 fastest), so the numbering
 * depends only on the set of leaves. Corner @f$k@f$ of a leaf is at the
 * offset @f$k_a@f$ along axis @f$a@f$, as for children.
 *
 * **2:1 balance.** Two leaves **touch** when their closed boxes intersect
 * (across a face, an edge or a corner). The mesh is kept balanced: the
 * levels of touching leaves differ by at most one. Refine() splits the
 * marked leaves and then, until no leaf needs it, every leaf touched by a
 * leaf at least two levels finer; Coarsen() merges a family only when the
 * merged cell stays balanced.
 *
 * **Hanging vertices.** A vertex is **hanging** when it lies inside an
 * edge or a face of a leaf (not at a corner of it). In a balanced mesh it
 * is then the midpoint of that edge or the centre of that face (in 2D the
 * edges are the faces), and its **constraint** gives it as the mean of
 * that edge's two or that face's four corners, which are not hanging
 * themselves: a corner @f$c@f$ of the coarse leaf that is hanging would lie
 * inside an edge or face of a leaf two levels coarser than the leaves at
 * the hanging vertex, which touch @f$c@f$. A continuous multilinear
 * function on the mesh is given by its values at the vertices that satisfy
 * every constraint (ApplyConstraints()); on each leaf it is the
 * multilinear interpolant of the values at the leaf's corners.
 *
 * **Transfer.** Refine() and Coarsen() fill an AdaptTransfer
 * (adapt_transfer.h). On refinement a vertex that existed keeps its value
 * (row: itself with weight 1) and a new vertex receives the multilinear
 * interpolant, in the refined leaf whose child has it as a corner, of the
 * old leaf's corner values (weights @f$1/2@f$, @f$1/4@f$ or @f$1/8@f$);
 * a new leaf receives the value of the old leaf that contains it (weight 1).
 * For old values that satisfy the constraints, the new function is
 * therefore the old one. On coarsening a vertex that is not hanging keeps
 * its value and a hanging vertex receives its constraint (from the old
 * values of its masters); a merged leaf receives the mean of its
 * @f$2^D@f$ children's values (weights @f$2^{-D}@f$, the children's
 * measures over the parent's), a kept leaf its own value.
 *
 * **Limits and refusals.** The box's bounds must be in the numeric domain
 * (docs/OS.md: finite and zero or of magnitude in
 * @f$[2^{-500}, 2^{500}]@f$) with @f$\ell_a < u_a@f$
 * (ErrorCode::kInvalidArgument), and @f$1 \le n_a \le 2^{20}@f$
 * (ErrorCode::kShape). The AdaptLimits bound the level and the numbers of
 * leaves and vertices (ErrorCode::kOverflow); a refused call changes
 * nothing. The storage is std::vector and std::map; a failure to allocate
 * terminates the program. Everything lives on the host.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_TREE_MESH_H_
#define IMCE_KERNELS_MESH_TREE_MESH_H_

#include <algorithm>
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

namespace imce {

/**
 * @brief The constraint of a hanging vertex: the mean of two or four
 *   masters.
 * @ingroup imce_kernels
 */
struct HangingConstraint {
  index_t vertex = -1;               ///< The hanging vertex.
  int count = 0;                     ///< The number of masters, 2 or 4.
  std::array<index_t, 4> masters{};  ///< The masters, in increasing order.
  std::array<double, 4> weights{};   ///< Their weights, @f$1/\mathrm{count}@f$.
};

/**
 * @brief A face of a leaf on the boundary of the box.
 * @ingroup imce_kernels
 */
struct TreeBoundaryFace {
  index_t leaf = -1;  ///< The leaf.
  int face = 0;  ///< @f$2a + s@f$: axis @f$a@f$, side @f$s@f$ (0 low, 1 high).
};

template <std::size_t Dim>
  requires(Dim == 2 || Dim == 3)
class TreeMesh;

/// @cond INTERNAL
namespace internal_kernels_tree_mesh {

/// The level of the lattice of vertex coordinates.
inline constexpr int kLattice = kMaxAdaptLevel;
/// The largest number of root cells along an axis.
inline constexpr extent_t kMaxRoots = extent_t{1} << 20;

/// A cell of a tree.
template <std::size_t Dim>
struct Node {
  std::array<std::int64_t, Dim> anchor{};  ///< Anchor at its level.
  int level = 0;                           ///< Level.
  index_t first_child = -1;                ///< First of the children; -1 leaf.
};

/// The key of a cell: level, then anchor.
template <std::size_t Dim>
using CellKey = std::pair<int, std::array<std::int64_t, Dim>>;

/// The key of a vertex: its lattice point, axis D-1 first.
template <std::size_t Dim>
using VertexKey = std::array<std::int64_t, Dim>;

/**
 * @brief Whether a bound is finite and zero or of magnitude in
 *   @f$[2^{-500}, 2^{500}]@f$.
 * @param[in] x The bound.
 * @return True inside the domain.
 */
[[nodiscard]] inline bool InDomain(double x) noexcept {
  const double m = x < 0 ? -x : x;
  return x == 0.0 || (m >= 0x1p-500 && m <= 0x1p500);
}

/// Access to the private state of a TreeMesh for the free functions.
template <std::size_t Dim>
struct TreeAccess;

}  // namespace internal_kernels_tree_mesh
/// @endcond

/**
 * @brief A quadtree (2D) or octree (3D) mesh of a box with 2:1 balance.
 * @tparam Dim 2 or 3.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim == 2 || Dim == 3)
class TreeMesh {
  using Node = internal_kernels_tree_mesh::Node<Dim>;
  using CellKey = internal_kernels_tree_mesh::CellKey<Dim>;
  using VertexKey = internal_kernels_tree_mesh::VertexKey<Dim>;
  friend struct internal_kernels_tree_mesh::TreeAccess<Dim>;

 public:
  /// The number of children of a cell and of corners of a leaf.
  /// The number of children of a split node, 2^Dim.
  static constexpr int kChildren = 1 << Dim;

  /// An empty mesh (no leaves).
  TreeMesh() = default;

  /// @return The dimension.
  [[nodiscard]] static constexpr std::size_t dimension() noexcept {
    return Dim;
  }
  /// @return The number of leaves.
  [[nodiscard]] extent_t leaf_count() const noexcept {
    return static_cast<extent_t>(leaves_.size());
  }
  /// @return The number of vertices.
  [[nodiscard]] extent_t vertex_count() const noexcept {
    return static_cast<extent_t>(lattice_.size());
  }
  /// @return The number of hanging vertices.
  [[nodiscard]] extent_t hanging_count() const noexcept {
    return static_cast<extent_t>(constraints_.size());
  }
  /// @return The limits of the mesh.
  [[nodiscard]] const AdaptLimits& limits() const noexcept { return limits_; }
  /// @return The number of root cells along each axis.
  [[nodiscard]] const std::array<extent_t, Dim>& roots() const noexcept {
    return roots_;
  }

  /// @param[in] c A leaf, 0 to leaf_count() - 1.
  /// @return Its level.
  [[nodiscard]] int LeafLevel(index_t c) const noexcept {
    return nodes_[Leaf(c)].level;
  }
  /// @param[in] c A leaf.
  /// @return Its anchor at its level.
  [[nodiscard]] std::array<std::int64_t, Dim> LeafAnchor(
      index_t c) const noexcept {
    return nodes_[Leaf(c)].anchor;
  }
  /// @param[in] c A leaf.
  /// @param[in] k A corner, 0 to kChildren - 1.
  /// @return The vertex at that corner.
  [[nodiscard]] index_t LeafVertex(index_t c, int k) const noexcept {
    return leaf_vertices_[static_cast<std::size_t>((c * kChildren) + k)];
  }
  /// @param[in] c A leaf.
  /// @return Its measure, the product of its extents.
  [[nodiscard]] double LeafMeasure(index_t c) const noexcept {
    double m = 1.0;
    const int l = LeafLevel(c);
    for (std::size_t a = 0; a < Dim; ++a) {
      m *= (upper_[a] - lower_[a]) /
           (static_cast<double>(roots_[a]) * static_cast<double>(1 << l));
    }
    return m;
  }
  /// @param[in] v A vertex, 0 to vertex_count() - 1.
  /// @return Its lattice point.
  [[nodiscard]] std::array<std::int64_t, Dim> VertexLattice(
      index_t v) const noexcept {
    return lattice_[static_cast<std::size_t>(v)];
  }
  /// @param[in] v A vertex.
  /// @return Its coordinates.
  [[nodiscard]] GeometryPoint<Dim> Vertex(index_t v) const noexcept {
    GeometryPoint<Dim> x{};
    const std::array<std::int64_t, Dim>& g = VertexLattice(v);
    for (std::size_t a = 0; a < Dim; ++a) {
      const double t = static_cast<double>(g[a]) /
                       static_cast<double>(
                           roots_[a] << internal_kernels_tree_mesh::kLattice);
      x[a] = lower_[a] + ((upper_[a] - lower_[a]) * t);
    }
    return x;
  }
  /// @param[in] v A vertex.
  /// @return Whether it is hanging.
  [[nodiscard]] bool VertexHanging(index_t v) const noexcept {
    return hanging_[static_cast<std::size_t>(v)] != 0;
  }
  /// @return The constraints of the hanging vertices, in increasing vertex
  ///   order.
  [[nodiscard]] std::span<const HangingConstraint> Constraints()
      const noexcept {
    return constraints_;
  }
  /// @return The faces of leaves on the boundary of the box, by leaf, then
  ///   face.
  [[nodiscard]] std::span<const TreeBoundaryFace> BoundaryFaces()
      const noexcept {
    return boundary_;
  }

  /**
   * @brief Sets the value of every hanging vertex to its constraint.
   * @param[in,out] values One value per vertex.
   * @return ErrorCode::kShape when `values` does not have vertex_count()
   *   entries (nothing is written).
   */
  [[nodiscard]] Status ApplyConstraints(
      std::span<double> values) const noexcept {
    if (static_cast<extent_t>(values.size()) != vertex_count()) {
      return Status(ErrorCode::kShape, "one value per vertex is needed");
    }
    for (const HangingConstraint& h : constraints_) {
      double s = 0.0;
      for (int j = 0; j < h.count; ++j) {
        const auto k = static_cast<std::size_t>(j);
        s += h.weights[k] * values[static_cast<std::size_t>(h.masters[k])];
      }
      values[static_cast<std::size_t>(h.vertex)] = s;
    }
    return Status{};
  }

  /**
   * @brief Splits every marked leaf, then balances the mesh.
   * @param[in] marks One entry per leaf; a nonzero entry marks it.
   * @param[out] transfer When not null, the transfer from the mesh before
   *   to the mesh after (filled only when the call succeeds).
   * @return ErrorCode::kShape when `marks` does not have leaf_count()
   *   entries, ErrorCode::kOverflow ("maximum level") when a marked leaf is
   *   at limits().max_level, ErrorCode::kOverflow when the leaves or
   *   vertices would exceed limits().max_entities; a refused call changes
   *   nothing.
   */
  [[nodiscard]] Status Refine(std::span<const std::uint8_t> marks,
                              AdaptTransfer* transfer = nullptr) noexcept;

  /**
   * @brief Merges each family of leaves whose children are all marked,
   *   when the merged cell stays balanced.
   *
   * The families are those whose @f$2^D@f$ children are leaves when the
   * call starts. They are visited in passes, in the order of their first
   * leaf, and merged when the merged cell touches no leaf two levels finer
   * than it; passes repeat until one merges nothing.
   * @param[in] marks One entry per leaf; a nonzero entry marks it.
   * @param[out] transfer When not null, the transfer (filled only when the
   *   call succeeds).
   * @return ErrorCode::kShape when `marks` does not have leaf_count()
   *   entries (nothing changes).
   */
  [[nodiscard]] Status Coarsen(std::span<const std::uint8_t> marks,
                               AdaptTransfer* transfer = nullptr) noexcept;

 private:
  [[nodiscard]] std::size_t Leaf(index_t c) const noexcept {
    return static_cast<std::size_t>(leaves_[static_cast<std::size_t>(c)]);
  }

  GeometryPoint<Dim> lower_{};
  GeometryPoint<Dim> upper_{};
  std::array<extent_t, Dim> roots_{};
  AdaptLimits limits_{};
  std::vector<Node> nodes_;  // roots first, then depth first
  std::vector<index_t> leaves_;
  std::vector<index_t> leaf_vertices_;
  std::vector<VertexKey> lattice_;
  std::map<VertexKey, index_t> vertex_index_;
  std::vector<std::uint8_t> hanging_;
  std::vector<HangingConstraint> constraints_;
  std::vector<TreeBoundaryFace> boundary_;
};

/// @cond INTERNAL
namespace internal_kernels_tree_mesh {

template <std::size_t Dim>
struct TreeAccess {
  using Mesh = TreeMesh<Dim>;
  using N = Node<Dim>;
  static constexpr int kChildren = 1 << Dim;

  /// The value of `key` in `map`, which holds it.
  template <typename K>
  [[nodiscard]] static index_t Get(const std::map<K, index_t>& map,
                                   const K& key) noexcept {
    return map.find(key)->second;
  }

  /// The key of vertex v of m.
  [[nodiscard]] static VertexKey<Dim> KeyOf(const Mesh& m, index_t v) noexcept {
    VertexKey<Dim> k{};
    const std::array<std::int64_t, Dim>& g =
        m.lattice_[static_cast<std::size_t>(v)];
    for (std::size_t a = 0; a < Dim; ++a) {
      k[Dim - 1 - a] = g[a];
    }
    return k;
  }

  /// A mesh of root leaves; the arguments are checked by the caller.
  [[nodiscard]] static Mesh Make(const GeometryPoint<Dim>& lower,
                                 const GeometryPoint<Dim>& upper,
                                 const std::array<extent_t, Dim>& roots,
                                 const AdaptLimits& limits,
                                 extent_t cells) noexcept {
    Mesh m;
    m.lower_ = lower;
    m.upper_ = upper;
    m.roots_ = roots;
    m.limits_ = limits;
    m.nodes_.resize(static_cast<std::size_t>(cells));
    for (index_t r = 0; r < cells; ++r) {
      index_t q = r;
      N& n = m.nodes_[static_cast<std::size_t>(r)];
      for (std::size_t a = 0; a < Dim; ++a) {
        n.anchor[a] = q % roots[a];
        q /= roots[a];
      }
    }
    Rebuild(m);
    return m;
  }

  /// The number of root cells.
  [[nodiscard]] static extent_t RootCount(const Mesh& m) noexcept {
    extent_t n = 1;
    for (std::size_t a = 0; a < Dim; ++a) {
      n *= m.roots_[a];
    }
    return n;
  }

  /// The node holding the cell (level, anchor), or the leaf above it.
  [[nodiscard]] static index_t Find(
      const std::vector<N>& nodes, const Mesh& m, int level,
      const std::array<std::int64_t, Dim>& a) noexcept {
    index_t root = 0;
    for (std::size_t k = Dim; k-- > 0;) {
      root = (root * m.roots_[k]) + (a[k] >> level);
    }
    index_t n = root;
    while (nodes[static_cast<std::size_t>(n)].first_child >= 0 &&
           nodes[static_cast<std::size_t>(n)].level < level) {
      const int shift = level - nodes[static_cast<std::size_t>(n)].level - 1;
      int child = 0;
      for (std::size_t k = 0; k < Dim; ++k) {
        child |= static_cast<int>((a[k] >> shift) & 1) << k;
      }
      n = nodes[static_cast<std::size_t>(n)].first_child + child;
    }
    return n;
  }

  /// Whether the cell (level, anchor + d) lies in the box.
  [[nodiscard]] static bool Inside(
      const Mesh& m, int level,
      const std::array<std::int64_t, Dim>& a) noexcept {
    for (std::size_t k = 0; k < Dim; ++k) {
      if (a[k] < 0 || a[k] >= (m.roots_[k] << level)) {
        return false;
      }
    }
    return true;
  }

  /// The offset of neighbour j (0 to 3^D - 1, the centre excluded by the
  /// caller) along axis k: -1, 0 or 1.
  /// @param j The neighbour direction.
  /// @param k The axis.
  /// @return The offset.
  [[nodiscard]] static std::int64_t Offset(int j, std::size_t k) noexcept {
    for (std::size_t i = 0; i < k; ++i) {
      j /= 3;
    }
    return static_cast<std::int64_t>(j % 3) - 1;
  }

  /// The number of neighbours, 3^D.
  static constexpr int kNeighbours = Dim == 2 ? 9 : 27;

  /// Splits leaf n of `nodes`.
  static void Split(std::vector<N>& nodes, index_t n) noexcept {
    const auto first = static_cast<index_t>(nodes.size());
    const N parent = nodes[static_cast<std::size_t>(n)];
    for (int k = 0; k < kChildren; ++k) {
      N c;
      c.level = parent.level + 1;
      for (std::size_t a = 0; a < Dim; ++a) {
        c.anchor[a] = (2 * parent.anchor[a]) + ((k >> a) & 1);
      }
      nodes.push_back(c);
    }
    nodes[static_cast<std::size_t>(n)].first_child = first;
  }

  /// The leaves touching leaf n that are at least two levels coarser.
  static void Coarser(const std::vector<N>& nodes, const Mesh& m, index_t n,
                      std::vector<index_t>& out) noexcept {
    const N& c = nodes[static_cast<std::size_t>(n)];
    for (int j = 0; j < kNeighbours; ++j) {
      if (j == kNeighbours / 2) {
        continue;
      }
      std::array<std::int64_t, Dim> a = c.anchor;
      for (std::size_t k = 0; k < Dim; ++k) {
        a[k] += Offset(j, k);
      }
      if (!Inside(m, c.level, a)) {
        continue;
      }
      const index_t f = Find(nodes, m, c.level, a);
      const N& q = nodes[static_cast<std::size_t>(f)];
      if (q.first_child < 0 && q.level < c.level - 1) {
        out.push_back(f);
      }
    }
  }

  /// Whether a leaf at least two levels finer than the cell n touches it.
  [[nodiscard]] static bool TouchesFiner(const std::vector<N>& nodes,
                                         const Mesh& m, index_t n) noexcept {
    const N& c = nodes[static_cast<std::size_t>(n)];
    for (int j = 0; j < kNeighbours; ++j) {
      if (j == kNeighbours / 2) {
        continue;
      }
      std::array<std::int64_t, Dim> a = c.anchor;
      for (std::size_t k = 0; k < Dim; ++k) {
        a[k] += Offset(j, k);
      }
      if (!Inside(m, c.level, a)) {
        continue;
      }
      const index_t f = Find(nodes, m, c.level, a);
      // The neighbour cell of the same level is split; a grandchild leaf
      // touching n exists when one of its children touching n is split.
      if (nodes[static_cast<std::size_t>(f)].level == c.level &&
          SplitTowards(nodes, f, j)) {
        return true;
      }
    }
    return false;
  }

  /// Whether the cell f, the neighbour of a cell in direction j, has a
  /// split child on the side facing that cell.
  /// @param nodes The tree.
  /// @param f The neighbour cell.
  /// @param j The direction from the cell to f.
  /// @return Whether f has such a child.
  [[nodiscard]] static bool SplitTowards(const std::vector<N>& nodes, index_t f,
                                         int j) noexcept {
    const index_t first = nodes[static_cast<std::size_t>(f)].first_child;
    if (first < 0) {
      return false;
    }
    for (int k = 0; k < kChildren; ++k) {
      bool facing = true;
      for (std::size_t a = 0; a < Dim; ++a) {
        const std::int64_t o = Offset(j, a);
        const int bit = (k >> a) & 1;
        // Offset +1: the neighbour lies above, its low children face us.
        if ((o == 1 && bit != 0) || (o == -1 && bit != 1)) {
          facing = false;
        }
      }
      if (facing &&
          nodes[static_cast<std::size_t>(first + k)].first_child >= 0) {
        return true;
      }
    }
    return false;
  }

  /// Rebuilds `nodes` depth first from the roots, dropping unreachable
  /// nodes.
  /// @param nodes The tree.
  /// @param roots The number of roots.
  /// @return The compacted tree.
  static std::vector<N> Compact(const std::vector<N>& nodes,
                                extent_t roots) noexcept {
    std::vector<N> out(nodes.begin(), nodes.begin() + roots);
    std::vector<std::pair<index_t, index_t>> stack;  // (old, new)
    for (index_t r = roots; r-- > 0;) {
      stack.emplace_back(r, r);
    }
    while (!stack.empty()) {
      const auto [o, n] = stack.back();
      stack.pop_back();
      const index_t first = nodes[static_cast<std::size_t>(o)].first_child;
      if (first < 0) {
        out[static_cast<std::size_t>(n)].first_child = -1;
        continue;
      }
      const auto nf = static_cast<index_t>(out.size());
      out[static_cast<std::size_t>(n)].first_child = nf;
      for (int k = 0; k < kChildren; ++k) {
        out.push_back(nodes[static_cast<std::size_t>(first + k)]);
      }
      for (int k = kChildren; k-- > 0;) {
        stack.emplace_back(first + k, nf + k);
      }
    }
    return out;
  }

  /// The leaves of `nodes` depth first.
  static std::vector<index_t> Leaves(const std::vector<N>& nodes,
                                     extent_t roots) noexcept {
    std::vector<index_t> out;
    std::vector<index_t> stack;
    for (index_t r = roots; r-- > 0;) {
      stack.push_back(r);
    }
    while (!stack.empty()) {
      const index_t n = stack.back();
      stack.pop_back();
      const index_t first = nodes[static_cast<std::size_t>(n)].first_child;
      if (first < 0) {
        out.push_back(n);
        continue;
      }
      for (int k = kChildren; k-- > 0;) {
        stack.push_back(first + k);
      }
    }
    return out;
  }

  /// The lattice point of corner k of node c, axis D-1 first.
  [[nodiscard]] static VertexKey<Dim> CornerKey(const N& c, int k) noexcept {
    VertexKey<Dim> g{};
    for (std::size_t a = 0; a < Dim; ++a) {
      g[Dim - 1 - a] = (c.anchor[a] + ((k >> a) & 1)) << (kLattice - c.level);
    }
    return g;
  }

  /// The vertices, constraints and boundary faces of m's leaves.
  static void Rebuild(Mesh& m) noexcept {
    m.leaves_ = Leaves(m.nodes_, RootCount(m));
    m.vertex_index_.clear();
    for (const index_t n : m.leaves_) {
      for (int k = 0; k < kChildren; ++k) {
        m.vertex_index_.emplace(
            CornerKey(m.nodes_[static_cast<std::size_t>(n)], k), 0);
      }
    }
    m.lattice_.clear();
    index_t v = 0;
    for (auto& [key, index] : m.vertex_index_) {
      index = v++;
      std::array<std::int64_t, Dim> g{};
      for (std::size_t a = 0; a < Dim; ++a) {
        g[a] = key[Dim - 1 - a];
      }
      m.lattice_.push_back(g);
    }
    m.leaf_vertices_.clear();
    for (const index_t n : m.leaves_) {
      for (int k = 0; k < kChildren; ++k) {
        m.leaf_vertices_.push_back(
            Get(m.vertex_index_,
                CornerKey(m.nodes_[static_cast<std::size_t>(n)], k)));
      }
    }
    Hanging(m);
    Boundary(m);
  }

  /// Adds the constraint of the point `mid` (a key) to m when it is a
  /// vertex; the masters are corners `corners` of leaf c.
  /// @param m The mesh.
  /// @param mid The point.
  /// @param c The leaf.
  /// @param corners The master corners.
  static void Constrain(Mesh& m, const VertexKey<Dim>& mid, index_t c,
                        std::span<const int> corners) noexcept {
    const auto it = m.vertex_index_.find(mid);
    if (it == m.vertex_index_.end() ||
        m.hanging_[static_cast<std::size_t>(it->second)] != 0) {
      return;
    }
    m.hanging_[static_cast<std::size_t>(it->second)] = 1;
    HangingConstraint h;
    h.vertex = it->second;
    h.count = static_cast<int>(corners.size());
    for (std::size_t j = 0; j < corners.size(); ++j) {
      h.masters[j] = m.LeafVertex(c, corners[j]);
      h.weights[j] = 1.0 / static_cast<double>(corners.size());
    }
    std::sort(h.masters.begin(), h.masters.begin() + h.count);
    m.constraints_.push_back(h);
  }

  /// The constraints: the midpoints of leaf edges and the centres of leaf
  /// faces (3D) that are vertices.
  /// @param m The mesh, whose constraints are rebuilt.
  static void Hanging(Mesh& m) noexcept {
    m.hanging_.assign(m.lattice_.size(), 0);
    m.constraints_.clear();
    for (index_t c = 0; c < m.leaf_count(); ++c) {
      const N& n = m.nodes_[m.Leaf(c)];
      if (n.level >= kLattice) {
        continue;  // no lattice point lies inside its edges or faces
      }
      // Edges: corners k and k + 2^a with bit a of k clear.
      for (int k = 0; k < kChildren; ++k) {
        for (std::size_t a = 0; a < Dim; ++a) {
          if (((k >> a) & 1) != 0) {
            continue;
          }
          const std::array<int, 2> e{k, k | (1 << a)};
          Constrain(m, Mid(n, e), c, e);
        }
      }
      if constexpr (Dim == 3) {
        for (std::size_t a = 0; a < Dim; ++a) {
          for (int s = 0; s < 2; ++s) {
            std::array<int, 4> f{};
            int i = 0;
            for (int k = 0; k < kChildren; ++k) {
              if (((k >> a) & 1) == s) {
                f[static_cast<std::size_t>(i++)] = k;
              }
            }
            Constrain(m, Mid(n, f), c, f);
          }
        }
      }
    }
    std::sort(m.constraints_.begin(), m.constraints_.end(),
              [](const HangingConstraint& x, const HangingConstraint& y) {
                return x.vertex < y.vertex;
              });
  }

  /// The mean lattice point of corners `corners` of node n.
  template <std::size_t K>
  /// @tparam K The number of corners.
  /// @param n The node.
  /// @param corners The corners.
  /// @return The mean point.
  [[nodiscard]] static VertexKey<Dim> Mid(
      const N& n, const std::array<int, K>& corners) noexcept {
    VertexKey<Dim> s{};
    for (const int k : corners) {
      const VertexKey<Dim> g = CornerKey(n, k);
      for (std::size_t a = 0; a < Dim; ++a) {
        s[a] += g[a];
      }
    }
    for (std::size_t a = 0; a < Dim; ++a) {
      s[a] /= static_cast<std::int64_t>(K);
    }
    return s;
  }

  /// The boundary faces.
  /// @param m The mesh, whose boundary faces are rebuilt.
  static void Boundary(Mesh& m) noexcept {
    m.boundary_.clear();
    for (index_t c = 0; c < m.leaf_count(); ++c) {
      const N& n = m.nodes_[m.Leaf(c)];
      for (std::size_t a = 0; a < Dim; ++a) {
        if (n.anchor[a] == 0) {
          m.boundary_.push_back({c, static_cast<int>(2 * a)});
        }
        if (n.anchor[a] + 1 == (m.roots_[a] << n.level)) {
          m.boundary_.push_back({c, static_cast<int>((2 * a) + 1)});
        }
      }
    }
  }

  /// The number of distinct corners of the leaves of `nodes`.
  /// @param nodes The tree.
  /// @param m The mesh that gives the roots.
  /// @return The number of corners.
  [[nodiscard]] static extent_t CountVertices(const std::vector<N>& nodes,
                                              const Mesh& m) noexcept {
    std::map<VertexKey<Dim>, int> seen;
    for (const index_t n : Leaves(nodes, RootCount(m))) {
      for (int k = 0; k < kChildren; ++k) {
        seen.emplace(CornerKey(nodes[static_cast<std::size_t>(n)], k), 0);
      }
    }
    return static_cast<extent_t>(seen.size());
  }

  /// Splits the marked leaves and balances; refuses as Refine().
  /// @param m The mesh.
  /// @param marks One flag per leaf.
  /// @param nodes The tree, split and balanced in place.
  /// @return The status.
  static Status SplitAndBalance(const Mesh& m,
                                std::span<const std::uint8_t> marks,
                                std::vector<N>& nodes) noexcept {
    extent_t leaves = m.leaf_count();
    const extent_t cap = m.limits_.max_entities;
    std::vector<index_t> work;
    for (index_t c = 0; c < m.leaf_count(); ++c) {
      if (marks[static_cast<std::size_t>(c)] != 0) {
        const auto n = static_cast<index_t>(m.Leaf(c));
        Split(nodes, n);
        leaves += kChildren - 1;
        for (int k = 0; k < kChildren; ++k) {
          work.push_back(nodes[static_cast<std::size_t>(n)].first_child + k);
        }
      }
    }
    std::vector<index_t> coarse;
    while (!work.empty() && leaves <= cap) {
      const index_t n = work.back();
      work.pop_back();
      if (nodes[static_cast<std::size_t>(n)].first_child >= 0) {
        continue;
      }
      coarse.clear();
      Coarser(nodes, m, n, coarse);
      for (const index_t q : coarse) {
        if (nodes[static_cast<std::size_t>(q)].first_child >= 0) {
          continue;  // split already through another neighbour
        }
        Split(nodes, q);
        leaves += kChildren - 1;
        for (int k = 0; k < kChildren; ++k) {
          work.push_back(nodes[static_cast<std::size_t>(q)].first_child + k);
        }
      }
    }
    if (leaves > cap || CountVertices(nodes, m) > cap) {
      return Status(ErrorCode::kOverflow,
                    "the refined mesh has more leaves or vertices than its "
                    "limit");
    }
    return Status{};
  }

  /// The multilinear weights of the corners of node p at the lattice point
  /// g (a corner of one of its children); appends the row.
  /// @param old The old mesh.
  /// @param leaf The old leaf p.
  /// @param g The point.
  /// @param t The transfer to append to.
  static void InterpolationRow(const Mesh& old, index_t leaf,
                               const VertexKey<Dim>& g,
                               AdaptTransfer& t) noexcept {
    const N& p = old.nodes_[old.Leaf(leaf)];
    const std::int64_t half = std::int64_t{1} << (kLattice - p.level - 1);
    std::array<int, Dim> pos{};  // 0, 1 or 2 halves from the low corner
    for (std::size_t a = 0; a < Dim; ++a) {
      const std::int64_t low = p.anchor[a] << (kLattice - p.level);
      pos[a] = static_cast<int>((g[Dim - 1 - a] - low) / half);
    }
    for (int k = 0; k < kChildren; ++k) {
      double w = 1.0;
      for (std::size_t a = 0; a < Dim; ++a) {
        const int bit = (k >> a) & 1;
        if (pos[a] == 1) {
          w *= 0.5;
        } else if (pos[a] != 2 * bit) {
          w = 0.0;
        }
      }
      if (w != 0.0) {
        t.vertex_sources.push_back(old.LeafVertex(leaf, k));
        t.vertex_weights.push_back(w);
      }
    }
  }

  /// The old leaf, by key, of each old leaf.
  /// @param m The mesh.
  /// @return The map from key to leaf.
  [[nodiscard]] static std::map<CellKey<Dim>, index_t> LeafKeys(
      const Mesh& m) noexcept {
    std::map<CellKey<Dim>, index_t> keys;
    for (index_t c = 0; c < m.leaf_count(); ++c) {
      const N& n = m.nodes_[m.Leaf(c)];
      keys.emplace(CellKey<Dim>{n.level, n.anchor}, c);
    }
    return keys;
  }

  /// The transfer of a refinement from `old` to `m`.
  /// @param old The old mesh.
  /// @param m The refined mesh.
  /// @param t The transfer, overwritten.
  static void RefineTransfer(const Mesh& old, const Mesh& m,
                             AdaptTransfer& t) noexcept {
    t = AdaptTransfer{};
    t.old_vertices = old.vertex_count();
    t.old_cells = old.leaf_count();
    // The old leaf of each new vertex that is not old: the refined old leaf
    // whose child has it as a corner.
    const std::map<CellKey<Dim>, index_t> keys = LeafKeys(old);
    std::map<VertexKey<Dim>, index_t> source;
    t.cell_offsets.push_back(0);
    for (index_t c = 0; c < m.leaf_count(); ++c) {
      N n = m.nodes_[m.Leaf(c)];
      while (!keys.contains(CellKey<Dim>{n.level, n.anchor})) {
        n.level -= 1;
        for (std::size_t a = 0; a < Dim; ++a) {
          n.anchor[a] >>= 1;
        }
      }
      const index_t o = Get(keys, CellKey<Dim>{n.level, n.anchor});
      if (n.level != m.LeafLevel(c)) {
        for (int k = 0; k < kChildren; ++k) {
          source.emplace(CornerKey(m.nodes_[m.Leaf(c)], k), o);
        }
      }
      t.cell_sources.push_back(o);
      t.cell_weights.push_back(1.0);
      t.cell_offsets.push_back(static_cast<extent_t>(t.cell_sources.size()));
    }
    t.vertex_offsets.push_back(0);
    for (const auto& [key, v] : m.vertex_index_) {
      const auto it = old.vertex_index_.find(key);
      if (it != old.vertex_index_.end()) {
        t.vertex_sources.push_back(it->second);
        t.vertex_weights.push_back(1.0);
      } else {
        InterpolationRow(old, Get(source, key), key, t);
      }
      t.vertex_offsets.push_back(
          static_cast<extent_t>(t.vertex_sources.size()));
    }
  }

  /// The transfer of a coarsening from `old` to `m`.
  /// @param old The old mesh.
  /// @param m The coarsened mesh.
  /// @param t The transfer, overwritten.
  static void CoarsenTransfer(const Mesh& old, const Mesh& m,
                              AdaptTransfer& t) noexcept {
    t = AdaptTransfer{};
    t.old_vertices = old.vertex_count();
    t.old_cells = old.leaf_count();
    const std::map<CellKey<Dim>, index_t> keys = LeafKeys(old);
    t.cell_offsets.push_back(0);
    for (index_t c = 0; c < m.leaf_count(); ++c) {
      const N& n = m.nodes_[m.Leaf(c)];
      const auto it = keys.find(CellKey<Dim>{n.level, n.anchor});
      if (it != keys.end()) {
        t.cell_sources.push_back(it->second);
        t.cell_weights.push_back(1.0);
      } else {
        for (int k = 0; k < kChildren; ++k) {
          std::array<std::int64_t, Dim> a{};
          for (std::size_t i = 0; i < Dim; ++i) {
            a[i] = (2 * n.anchor[i]) + ((k >> i) & 1);
          }
          t.cell_sources.push_back(Get(keys, CellKey<Dim>{n.level + 1, a}));
          t.cell_weights.push_back(1.0 / kChildren);
        }
      }
      t.cell_offsets.push_back(static_cast<extent_t>(t.cell_sources.size()));
    }
    t.vertex_offsets.push_back(0);
    std::size_t h = 0;
    for (const auto& [key, v] : m.vertex_index_) {
      if (h < m.constraints_.size() && m.constraints_[h].vertex == v) {
        const HangingConstraint& c = m.constraints_[h++];
        for (int j = 0; j < c.count; ++j) {
          const auto k = static_cast<std::size_t>(j);
          t.vertex_sources.push_back(
              Get(old.vertex_index_, KeyOf(m, c.masters[k])));
          t.vertex_weights.push_back(c.weights[k]);
        }
      } else {
        t.vertex_sources.push_back(Get(old.vertex_index_, key));
        t.vertex_weights.push_back(1.0);
      }
      t.vertex_offsets.push_back(
          static_cast<extent_t>(t.vertex_sources.size()));
    }
  }
};

}  // namespace internal_kernels_tree_mesh
/// @endcond

template <std::size_t Dim>
  requires(Dim == 2 || Dim == 3)
Status TreeMesh<Dim>::Refine(std::span<const std::uint8_t> marks,
                             AdaptTransfer* transfer) noexcept {
  using Access = internal_kernels_tree_mesh::TreeAccess<Dim>;
  if (static_cast<extent_t>(marks.size()) != leaf_count()) {
    return Status(ErrorCode::kShape, "one mark per leaf is needed");
  }
  for (index_t c = 0; c < leaf_count(); ++c) {
    if (marks[static_cast<std::size_t>(c)] != 0 &&
        LeafLevel(c) >= limits_.max_level) {
      return Status(ErrorCode::kOverflow,
                    "a marked leaf is at the maximum level");
    }
  }
  std::vector<Node> nodes = nodes_;
  Status s = Access::SplitAndBalance(*this, marks, nodes);
  if (!s.ok()) {
    return s;
  }
  TreeMesh next = *this;
  next.nodes_ = Access::Compact(nodes, Access::RootCount(*this));
  Access::Rebuild(next);
  if (transfer != nullptr) {
    Access::RefineTransfer(*this, next, *transfer);
  }
  *this = std::move(next);
  return Status{};
}

template <std::size_t Dim>
  requires(Dim == 2 || Dim == 3)
Status TreeMesh<Dim>::Coarsen(std::span<const std::uint8_t> marks,
                              AdaptTransfer* transfer) noexcept {
  using Access = internal_kernels_tree_mesh::TreeAccess<Dim>;
  if (static_cast<extent_t>(marks.size()) != leaf_count()) {
    return Status(ErrorCode::kShape, "one mark per leaf is needed");
  }
  // Families whose children are marked leaves, in the order of their first
  // leaf (children are consecutive leaves, the first is child 0).
  std::vector<index_t> candidates;
  for (index_t c = 0; c < leaf_count(); ++c) {
    const Node& n = nodes_[Leaf(c)];
    bool first = n.level > 0;
    for (std::size_t a = 0; a < Dim && first; ++a) {
      first = (n.anchor[a] & 1) == 0;
    }
    if (!first || c + kChildren > leaf_count()) {
      continue;
    }
    bool family = true;
    for (int k = 0; k < kChildren && family; ++k) {
      const Node& q = nodes_[Leaf(c + k)];
      family = marks[static_cast<std::size_t>(c + k)] != 0 &&
               q.level == n.level &&
               leaves_[static_cast<std::size_t>(c + k)] ==
                   leaves_[static_cast<std::size_t>(c)] + k;
    }
    if (family) {
      candidates.push_back(c);
    }
  }
  std::vector<Node> nodes = nodes_;
  bool merged = true;
  std::vector<std::uint8_t> done(candidates.size(), 0);
  while (merged) {
    merged = false;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
      if (done[i] != 0) {
        continue;
      }
      const index_t first = leaves_[static_cast<std::size_t>(candidates[i])];
      const index_t parent = Access::Find(
          nodes, *this, nodes[static_cast<std::size_t>(first)].level - 1, [&] {
            std::array<std::int64_t, Dim> a =
                nodes[static_cast<std::size_t>(first)].anchor;
            for (std::size_t k = 0; k < Dim; ++k) {
              a[k] >>= 1;
            }
            return a;
          }());
      nodes[static_cast<std::size_t>(parent)].first_child = -1;
      if (Access::TouchesFiner(nodes, *this, parent)) {
        nodes[static_cast<std::size_t>(parent)].first_child = first;
        continue;
      }
      done[i] = 1;
      merged = true;
    }
  }
  TreeMesh next = *this;
  next.nodes_ = Access::Compact(nodes, Access::RootCount(*this));
  Access::Rebuild(next);
  if (transfer != nullptr) {
    Access::CoarsenTransfer(*this, next, *transfer);
  }
  *this = std::move(next);
  return Status{};
}

/**
 * @brief A tree mesh of the box `[lower, upper]` with `roots` root cells
 *   along each axis, every root a leaf.
 * @tparam Dim 2 or 3.
 * @param[in] lower The lower corner.
 * @param[in] upper The upper corner.
 * @param[in] roots The number of root cells along each axis.
 * @param[in] limits The limits of the mesh.
 * @return The mesh; ErrorCode::kInvalidArgument for limits outside their
 *   ranges, a bound outside the numeric domain or `lower[a] >= upper[a]`,
 *   ErrorCode::kShape for a count outside @f$[1, 2^{20}]@f$,
 *   ErrorCode::kOverflow when the roots or their corners exceed
 *   `limits.max_entities`.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires(Dim == 2 || Dim == 3)
[[nodiscard]] Result<TreeMesh<Dim>> MakeTreeMesh(
    const GeometryPoint<Dim>& lower, const GeometryPoint<Dim>& upper,
    const std::array<extent_t, Dim>& roots,
    const AdaptLimits& limits = AdaptLimits{}) noexcept {
  using Access = internal_kernels_tree_mesh::TreeAccess<Dim>;
  if (!ValidAdaptLimits(limits)) {
    return Status(ErrorCode::kInvalidArgument, "limits outside their ranges");
  }
  extent_t cells = 1;
  extent_t corners = 1;
  for (std::size_t a = 0; a < Dim; ++a) {
    if (!internal_kernels_tree_mesh::InDomain(lower[a]) ||
        !internal_kernels_tree_mesh::InDomain(upper[a]) ||
        !(lower[a] < upper[a])) {
      return Status(ErrorCode::kInvalidArgument,
                    "the box needs bounds in the numeric domain with "
                    "lower < upper");
    }
    if (roots[a] < 1 || roots[a] > internal_kernels_tree_mesh::kMaxRoots) {
      return Status(ErrorCode::kShape, "the root counts must be in [1, 2^20]");
    }
  }
  for (std::size_t a = 0; a < Dim; ++a) {
    // Each factor is at most 2^20 + 1, so the products fit in 64 bits.
    cells *= roots[a];
    corners *= roots[a] + 1;
  }
  if (cells > limits.max_entities || corners > limits.max_entities) {
    return Status(ErrorCode::kOverflow,
                  "the root cells or their corners exceed the limit");
  }
  return Access::Make(lower, upper, roots, limits, cells);
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_TREE_MESH_H_
