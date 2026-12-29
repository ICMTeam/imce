// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Mesh generators: box meshes from a tensor grid and simplicial
 *   meshes of a domain given by a distance function.
 *
 * Written from the definitions.
 *
 * **Box meshes.** MakeBoxMesh() turns a bounded TensorGrid<Dim> into an
 * unstructured mesh: its vertices are the grid's nodes with the same
 * numbering (axis 0 fastest) and the coordinates GridAxis::Node() gives,
 * and grid cell @f$g@f$ (axis 0 fastest) becomes cells
 * @f$g k, \dots, g k + k - 1@f$. With @f$n_{abc}@f$ the node at offset
 * @f$(a, b, c)@f$ from the cell's lowest node:
 *
 * - intervals, quadrilaterals, hexahedra (@f$k = 1@f$): the cell itself in
 *   the reference order;
 * - triangles (@f$k = 2@f$): @f$(n_{00}, n_{10}, n_{11})@f$ and
 *   @f$(n_{00}, n_{11}, n_{01})@f$;
 * - tetrahedra (@f$k = 6@f$, Kuhn's subdivision): for each permutation
 *   @f$\pi@f$ of the axes in lexicographic order, the path
 *   @f$n_{000} \to n_{000} + e_{\pi_0} \to \dots \to n_{111}@f$, its last
 *   two vertices swapped when @f$\pi@f$ is odd.
 *
 * Both subdivisions are conforming across cells and every cell is
 * positive.
 *
 * **Distance-function generator.** MakeDistanceMesh() meshes
 * @f$\Omega = \{x : d(x) \le 0\}@f$ for a function @f$d@f$ negative inside
 * (a signed distance or another level-set function) and a box that holds
 * @f$\Omega@f$ in its interior:
 *
 * 1. the simplicial box mesh of the box (intervals, triangles,
 *    tetrahedra) is the background; @f$d@f$ is evaluated at its vertices;
 * 2. the cells whose every vertex has @f$d \le 0@f$ are kept and their
 *    vertices renumbered in increasing background order;
 * 3. each vertex of a boundary facet, in increasing order, is moved
 *    towards @f$d = 0@f$: Newton's method on @f$d@f$ along its gradient
 *    (central differences of step @f$10^{-6} h@f$, @f$h@f$ the smallest
 *    background cell width; at most 20 steps, stopping when
 *    @f$|d| \le 10^{-12} h@f$) gives a target @f$y@f$, and the vertex moves
 *    to @f$x + s (y - x)@f$ for the largest @f$s \in \{1, 2^{-1}, \dots,
 *    2^{-8}\}@f$ that keeps every cell around it positive with at least a
 *    quarter of its background measure; otherwise it stays. Four sweeps
 *    over the vertices not yet projected are made, each target computed
 *    from the vertex's current position.
 *
 * A vertex moved with @f$s = 1@f$ onto @f$|d(y)| \le 10^{-12} h@f$ counts as
 * projected. The result is a valid mesh by construction; how closely it
 * approximates @f$\Omega@f$ depends on @f$d@f$ and the background, and is
 * reported by the counts of DistanceMesh.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_MESH_GENERATION_H_
#define IMCE_KERNELS_MESH_MESH_GENERATION_H_

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <type_traits>
#include <utility>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/tensor_grid.h"
#include "imce/kernels/mesh/unstructured_mesh.h"

namespace imce {

namespace internal_kernels_mesh_generation {

using internal_kernels_unstructured_mesh::HostVector;
using internal_kernels_unstructured_mesh::MakeHostVector;

/**
 * @brief The simplex cell type of a dimension.
 * @param[in] dim The dimension, 1 to 3.
 * @return kInterval, kTriangle or kTetrahedron.
 */
[[nodiscard]] constexpr CellType Simplex(std::size_t dim) noexcept {
  if (dim == 1) {
    return CellType::kInterval;
  }
  if (dim == 2) {
    return CellType::kTriangle;
  }
  return CellType::kTetrahedron;
}

/**
 * @brief The number of cells of `type` per grid cell.
 * @param[in] type The cell type.
 * @return 1, 2 or 6.
 */
[[nodiscard]] constexpr extent_t PerGridCell(CellType type) noexcept {
  if (type == CellType::kTriangle) {
    return 2;
  }
  return type == CellType::kTetrahedron ? 6 : 1;
}

/**
 * @brief The node at offset `o` from grid cell `c`.
 * @param[in] c The cell index.
 * @param[in] o The offset, 0 or 1 per axis.
 * @param[in] nodes The node extents.
 * @return The node identifier, axis 0 fastest.
 */
template <std::size_t Dim>
[[nodiscard]] index_t NodeAt(const GridIndex<Dim>& c,
                             const std::array<int, 3>& o,
                             const GridIndex<Dim>& nodes) noexcept {
  index_t id = 0;
  index_t stride = 1;
  for (std::size_t a = 0; a < Dim; ++a) {
    id += (c[a] + o.at(a)) * stride;
    stride *= nodes[a];
  }
  return id;
}

/**
 * @brief Writes the cells of one grid cell.
 * @param[in] type The cell type.
 * @param[in] c The grid cell.
 * @param[in] nodes The node extents.
 * @param[out] out Where the vertices go, advanced past them.
 */
template <std::size_t Dim>
void GridCellCells(CellType type, const GridIndex<Dim>& c,
                   const GridIndex<Dim>& nodes, index_t*& out) noexcept {
  constexpr std::array<std::array<int, 3>, 8> kCorner{{{0, 0, 0},
                                                       {1, 0, 0},
                                                       {1, 1, 0},
                                                       {0, 1, 0},
                                                       {0, 0, 1},
                                                       {1, 0, 1},
                                                       {1, 1, 1},
                                                       {0, 1, 1}}};
  const auto put = [&](const std::array<int, 3>& o) {
    *out++ = NodeAt(c, o, nodes);
  };
  if (type == CellType::kTriangle) {
    for (const std::array<int, 3>& o :
         std::array<std::array<int, 3>, 6>{{{0, 0, 0},
                                            {1, 0, 0},
                                            {1, 1, 0},
                                            {0, 0, 0},
                                            {1, 1, 0},
                                            {0, 1, 0}}}) {
      put(o);
    }
    return;
  }
  if (type == CellType::kTetrahedron) {
    constexpr std::array<std::array<int, 3>, 6> kPerm{
        {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}}};
    constexpr std::array<bool, 6> kOdd{false, true, true, false, false, true};
    for (std::size_t p = 0; p < 6; ++p) {
      std::array<std::array<int, 3>, 4> path{};
      for (std::size_t s = 1; s < 4; ++s) {
        path.at(s) = path.at(s - 1);
        path.at(s).at(static_cast<std::size_t>(kPerm.at(p).at(s - 1))) = 1;
      }
      if (kOdd.at(p)) {
        std::swap(path[2], path[3]);
      }
      for (const std::array<int, 3>& o : path) {
        put(o);
      }
    }
    return;
  }
  const int n = CellVertexCount(type);
  for (int j = 0; j < n; ++j) {
    put(kCorner.at(static_cast<std::size_t>(j)));
  }
}

}  // namespace internal_kernels_mesh_generation

/**
 * @brief The unstructured mesh of a bounded tensor grid (see the file
 *   comment).
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] grid The grid; every axis bounded.
 * @param[in] type The cell type, of dimension `Dim`.
 * @return The mesh; kInvalidArgument for a periodic axis or a cell type of
 *   another dimension; kShape for an empty grid or more than
 *   kMaxMeshEntities nodes or cells (checked before any allocation); or the
 *   failure of an allocation.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<UnstructuredMesh<Dim>> MakeBoxMesh(
    const TensorGrid<Dim>& grid, CellType type) noexcept {
  namespace detail = internal_kernels_mesh_generation;
  if (CellTypeDimension(type) != Dim) {
    return Status(ErrorCode::kInvalidArgument,
                  "the cell type is not of the grid's dimension");
  }
  for (std::size_t a = 0; a < Dim; ++a) {
    if (grid.axis(a).cells() < 1) {
      return Status(ErrorCode::kShape, "the grid is empty");
    }
    if (grid.axis(a).periodic()) {
      return Status(ErrorCode::kInvalidArgument, "an axis is periodic");
    }
  }
  const extent_t per = detail::PerGridCell(type);
  const extent_t nv = grid.node_count();
  const extent_t ng = grid.cell_count();
  if (nv > kMaxMeshEntities || ng > kMaxMeshEntities / per) {
    return Status(ErrorCode::kShape,
                  "the mesh would have more than 2^31 vertices or cells");
  }
  const auto d = static_cast<extent_t>(Dim);
  Result<detail::HostVector<double>> x =
      detail::MakeHostVector<double>(nv * d, 0.0);
  Result<detail::HostVector<index_t>> conn = detail::MakeHostVector<index_t>(
      ng * per * CellVertexCount(type), index_t{});
  if (!x.ok() || !conn.ok()) {
    return x.ok() ? conn.status() : x.status();
  }
  for (index_t v = 0; v < nv; ++v) {
    const GridIndex<Dim> n = *grid.NodeIndex(v);
    for (std::size_t a = 0; a < Dim; ++a) {
      (*x)[(v * d) + static_cast<index_t>(a)] = grid.axis(a).Node(n[a]);
    }
  }
  index_t* out = conn->begin();
  for (index_t g = 0; g < ng; ++g) {
    detail::GridCellCells<Dim>(type, *grid.CellIndex(g), grid.node_extents(),
                               out);
  }
  return MakeUnstructuredMesh<Dim>(type, x->span(), conn->span(),
                                   MeshOrientation::kRequirePositive);
}

/**
 * @brief The unstructured mesh of the box @f$\prod_a [l_a, u_a]@f$ with
 *   uniform axes (MakeUniformAxis()) of `cells[a]` cells.
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] lower The lower corner @f$l@f$.
 * @param[in] upper The upper corner @f$u@f$.
 * @param[in] cells The cells per axis.
 * @param[in] type The cell type, of dimension `Dim`.
 * @return The mesh, or the failure of MakeUniformAxis(), MakeTensorGrid()
 *   or MakeBoxMesh(const TensorGrid<Dim>&, CellType).
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<UnstructuredMesh<Dim>> MakeBoxMesh(
    const GeometryPoint<Dim>& lower, const GeometryPoint<Dim>& upper,
    const std::array<extent_t, Dim>& cells, CellType type) noexcept {
  std::array<GridAxis, Dim> axes;
  for (std::size_t a = 0; a < Dim; ++a) {
    Result<GridAxis> axis = MakeUniformAxis(lower[a], upper[a], cells[a]);
    if (!axis.ok()) {
      return axis.status();
    }
    axes[a] = std::move(*axis);
  }
  Result<TensorGrid<Dim>> grid = MakeTensorGrid<Dim>(axes);
  if (!grid.ok()) {
    return grid.status();
  }
  return MakeBoxMesh<Dim>(*grid, type);
}

/**
 * @brief A mesh made by MakeDistanceMesh() and what the generator did.
 * @tparam Dim The dimension, 1 to 3.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
struct DistanceMesh {
  UnstructuredMesh<Dim> mesh;       ///< The mesh.
  extent_t boundary_vertices = 0;   ///< Vertices of boundary facets.
  extent_t projected_vertices = 0;  ///< Of those, the ones projected.
};

namespace internal_kernels_mesh_generation {

/**
 * @brief Newton's method for a point on @f$d = 0@f$ from `x` (see the file
 *   comment).
 * @param[in] d The function.
 * @param[in] x The start.
 * @param[in] h The background cell width.
 * @param[out] y The target.
 * @return 1 converged, 0 not (vanishing gradient or no convergence; `y` is
 *   then `x`), -1 a value that is not finite.
 */
template <std::size_t Dim, typename F>
[[nodiscard]] int Project(F& d, const GeometryPoint<Dim>& x, double h,
                          GeometryPoint<Dim>& y) noexcept {
  const double step = 1e-6 * h;
  const double tol = 1e-12 * h;
  y = x;
  for (int it = 0; it <= 20; ++it) {
    const double v = static_cast<double>(d(y));
    if (!std::isfinite(v)) {
      return -1;
    }
    if (std::fabs(v) <= tol) {
      return 1;
    }
    if (it == 20) {
      break;
    }
    GeometryPoint<Dim> g{};
    double g2 = 0.0;
    for (std::size_t k = 0; k < Dim; ++k) {
      GeometryPoint<Dim> p = y;
      GeometryPoint<Dim> m = y;
      p[k] += step;
      m[k] -= step;
      const double dp = static_cast<double>(d(p));
      const double dm = static_cast<double>(d(m));
      if (!std::isfinite(dp) || !std::isfinite(dm)) {
        return -1;
      }
      g[k] = (dp - dm) / (2.0 * step);
      g2 += g[k] * g[k];
    }
    if (!(g2 > 0.0)) {
      break;
    }
    for (std::size_t k = 0; k < Dim; ++k) {
      y[k] -= v * g[k] / g2;
    }
  }
  y = x;
  return 0;
}

/**
 * @brief The signed measure of cell `c` with vertex `v` moved to `at`.
 * @param[in] m The mesh.
 * @param[in] x The current coordinates.
 * @param[in] c The cell.
 * @param[in] v The moved vertex.
 * @param[in] at Its trial position.
 * @return The signed measure.
 */
template <std::size_t Dim>
[[nodiscard]] double SimplexMeasure(const UnstructuredMesh<Dim>& m,
                                    const HostVector<double>& x, index_t c,
                                    index_t v,
                                    const GeometryPoint<Dim>& at) noexcept {
  namespace um = internal_kernels_unstructured_mesh;
  um::CellPoints<Dim> p{};
  const auto dd = static_cast<index_t>(Dim);
  for (int j = 0; j <= static_cast<int>(Dim); ++j) {
    const index_t w = m.CellVertex(c, j);
    for (std::size_t k = 0; k < Dim; ++k) {
      p.at(static_cast<std::size_t>(j))[k] =
          w == v ? at[k] : x[(w * dd) + static_cast<index_t>(k)];
    }
  }
  if constexpr (Dim == 1) {
    return p[1][0] - p[0][0];
  } else if constexpr (Dim == 2) {
    const GeometryPoint<2> a = um::Sub(p[1], p[0]);
    const GeometryPoint<2> b = um::Sub(p[2], p[0]);
    return 0.5 * um::Det2(a[0], b[0], a[1], b[1]);
  } else {
    return um::Det3(um::Sub(p[1], p[0]), um::Sub(p[2], p[0]),
                    um::Sub(p[3], p[0])) /
           6.0;
  }
}

}  // namespace internal_kernels_mesh_generation

/**
 * @brief A simplicial mesh of @f$\{d \le 0\}@f$ (see the file comment).
 * @tparam Dim The dimension, 1 to 3.
 * @tparam F A callable `double(const GeometryPoint<Dim>&)`; it must not
 *   throw (the generator is noexcept).
 * @param[in] distance The function @f$d@f$.
 * @param[in] lower The lower corner of the background box.
 * @param[in] upper The upper corner.
 * @param[in] cells The background cells per axis.
 * @return The mesh and its counts. kNumerical: a value of @f$d@f$ that is
 *   not finite. kInvalidArgument: a background vertex on the box's
 *   boundary with @f$d \le 0@f$, or no background cell with every vertex
 *   at @f$d \le 0@f$. Or the failure of MakeBoxMesh().
 * @ingroup imce_kernels
 */
template <std::size_t Dim, typename F>
  requires GeometryDimension<Dim> &&
           std::is_invocable_r_v<double, F&, const GeometryPoint<Dim>&>
[[nodiscard]] Result<DistanceMesh<Dim>> MakeDistanceMesh(
    F&& distance, const GeometryPoint<Dim>& lower,
    const GeometryPoint<Dim>& upper,
    const std::array<extent_t, Dim>& cells) noexcept;

namespace internal_kernels_mesh_generation {

/**
 * @brief Steps 1 and 2: the background, the values of @f$d@f$ and the kept
 *   cells.
 * @param[in] d The function.
 * @param[in] bg The background mesh.
 * @param[in] lower The box's lower corner.
 * @param[in] upper The box's upper corner.
 * @param[out] x The kept vertices' coordinates.
 * @param[out] conn The kept cells, renumbered.
 * @return OK or the refusal of MakeDistanceMesh().
 */
template <std::size_t Dim, typename F>
[[nodiscard]] Status KeepInside(F& d, const UnstructuredMesh<Dim>& bg,
                                const GeometryPoint<Dim>& lower,
                                const GeometryPoint<Dim>& upper,
                                HostVector<double>& x,
                                HostVector<index_t>& conn) noexcept {
  const extent_t nv = bg.vertex_count();
  const int n = CellVertexCount(bg.cell_type());
  Result<HostVector<index_t>> renum = MakeHostVector<index_t>(nv, -2);
  if (!renum.ok()) {
    return renum.status();
  }
  for (index_t v = 0; v < nv; ++v) {
    const GeometryPoint<Dim> p = bg.Vertex(v);
    const double value = static_cast<double>(d(p));
    if (!std::isfinite(value)) {
      return Status(ErrorCode::kNumerical, "the function is not finite");
    }
    bool on_box = false;
    for (std::size_t k = 0; k < Dim; ++k) {
      on_box = on_box || p[k] == lower[k] || p[k] == upper[k];
    }
    if (on_box && value <= 0.0) {
      return Status(ErrorCode::kInvalidArgument,
                    "the domain reaches the background box");
    }
    (*renum)[v] = value <= 0.0 ? -1 : -2;  // -1 inside, -2 outside
  }
  extent_t kept = 0;
  for (index_t c = 0; c < bg.cell_count(); ++c) {
    bool in = true;
    for (int j = 0; j < n; ++j) {
      in = in && (*renum)[bg.CellVertex(c, j)] != -2;
    }
    kept += in ? 1 : 0;
  }
  if (kept == 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "no background cell lies inside the domain");
  }
  Result<HostVector<index_t>> cs = MakeHostVector<index_t>(kept * n, 0);
  Result<HostVector<bool>> used = MakeHostVector<bool>(nv, false);
  if (!cs.ok() || !used.ok()) {
    return cs.ok() ? used.status() : cs.status();
  }
  index_t w = 0;
  for (index_t c = 0; c < bg.cell_count(); ++c) {
    bool in = true;
    for (int j = 0; j < n; ++j) {
      in = in && (*renum)[bg.CellVertex(c, j)] != -2;
    }
    for (int j = 0; in && j < n; ++j) {
      (*used)[bg.CellVertex(c, j)] = true;
      (*cs)[w++] = bg.CellVertex(c, j);
    }
  }
  extent_t nk = 0;
  for (index_t v = 0; v < nv; ++v) {
    (*renum)[v] = (*used)[v] ? nk++ : -1;
  }
  const auto dd = static_cast<index_t>(Dim);
  Result<HostVector<double>> xs = MakeHostVector<double>(nk * dd, 0.0);
  if (!xs.ok()) {
    return xs.status();
  }
  for (index_t v = 0; v < nv; ++v) {
    if ((*renum)[v] >= 0) {
      const GeometryPoint<Dim> p = bg.Vertex(v);
      for (std::size_t k = 0; k < Dim; ++k) {
        (*xs)[((*renum)[v] * dd) + static_cast<index_t>(k)] = p[k];
      }
    }
  }
  for (index_t i = 0; i < w; ++i) {
    (*cs)[i] = (*renum)[(*cs)[i]];
  }
  x = std::move(*xs);
  conn = std::move(*cs);
  return Status::Ok();
}

/**
 * @brief Step 3 for one vertex: the largest accepted step towards `y`.
 * @param[in] m The kept mesh (before any move).
 * @param[in,out] x The current coordinates.
 * @param[in] v The vertex.
 * @param[in] y The target.
 * @return The accepted fraction @f$s@f$, or 0 when none is.
 */
template <std::size_t Dim>
[[nodiscard]] double MoveVertex(const UnstructuredMesh<Dim>& m,
                                const HostVector<double>& x, index_t v,
                                const GeometryPoint<Dim>& y) noexcept {
  const auto dd = static_cast<index_t>(Dim);
  GeometryPoint<Dim> from{};
  for (std::size_t k = 0; k < Dim; ++k) {
    from[k] = x[(v * dd) + static_cast<index_t>(k)];
  }
  double s = 1.0;
  for (int i = 0; i <= 8; ++i, s *= 0.5) {
    GeometryPoint<Dim> at{};
    for (std::size_t k = 0; k < Dim; ++k) {
      at[k] = from[k] + (s * (y[k] - from[k]));
    }
    bool ok = true;
    for (const index_t c : m.VertexCells(v)) {
      ok = ok && SimplexMeasure(m, x, c, v, at) >= 0.25 * m.CellMeasure(c);
    }
    if (ok) {
      for (std::size_t k = 0; k < Dim; ++k) {
        x[(v * dd) + static_cast<index_t>(k)] = at[k];
      }
      return s;
    }
  }
  return 0.0;
}

}  // namespace internal_kernels_mesh_generation

template <std::size_t Dim, typename F>
  requires GeometryDimension<Dim> &&
           std::is_invocable_r_v<double, F&, const GeometryPoint<Dim>&>
Result<DistanceMesh<Dim>> MakeDistanceMesh(
    F&& distance, const GeometryPoint<Dim>& lower,
    const GeometryPoint<Dim>& upper,
    const std::array<extent_t, Dim>& cells) noexcept {
  namespace detail = internal_kernels_mesh_generation;
  constexpr CellType kType = internal_kernels_mesh_generation::Simplex(Dim);
  Result<UnstructuredMesh<Dim>> bg =
      MakeBoxMesh<Dim>(lower, upper, cells, kType);
  if (!bg.ok()) {
    return bg.status();
  }
  double h = std::numeric_limits<double>::infinity();
  for (std::size_t a = 0; a < Dim; ++a) {
    h = std::fmin(h, (upper[a] - lower[a]) / static_cast<double>(cells[a]));
  }
  detail::HostVector<double> x;
  detail::HostVector<index_t> conn;
  Status s = detail::KeepInside<Dim>(distance, *bg, lower, upper, x, conn);
  if (!s.ok()) {
    return s;
  }
  Result<UnstructuredMesh<Dim>> kept = MakeUnstructuredMesh<Dim>(
      kType, x.span(), conn.span(), MeshOrientation::kRequirePositive);
  if (!kept.ok()) {
    return kept.status();
  }
  const UnstructuredMesh<Dim>& m = *kept;
  Result<detail::HostVector<bool>> on =
      detail::MakeHostVector<bool>(m.vertex_count(), false);
  if (!on.ok()) {
    return on.status();
  }
  for (const index_t f : m.BoundaryFacets()) {
    for (int j = 0; j < FacetVertexCount(kType); ++j) {
      (*on)[m.FacetVertex(f, j)] = true;
    }
  }
  DistanceMesh<Dim> out;
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    out.boundary_vertices += (*on)[v] ? 1 : 0;
  }
  // Sweeps over the boundary vertices not yet projected: a vertex blocked
  // by a neighbour may move once the neighbour has.
  const auto dd = static_cast<index_t>(Dim);
  for (int sweep = 0; sweep < 4; ++sweep) {
    for (index_t v = 0; v < m.vertex_count(); ++v) {
      if (!(*on)[v]) {
        continue;
      }
      GeometryPoint<Dim> at{};
      for (std::size_t k = 0; k < Dim; ++k) {
        at[k] = x[(v * dd) + static_cast<index_t>(k)];
      }
      GeometryPoint<Dim> y{};
      const int r = detail::Project<Dim>(distance, at, h, y);
      if (r < 0) {
        return Status(ErrorCode::kNumerical, "the function is not finite");
      }
      // A partial step (or none) leaves the vertex for the next sweep.
      if (r == 1 && detail::MoveVertex(m, x, v, y) == 1.0) {
        ++out.projected_vertices;
        (*on)[v] = false;
      }
    }
  }
  Result<UnstructuredMesh<Dim>> moved = MakeUnstructuredMesh<Dim>(
      kType, x.span(), conn.span(), MeshOrientation::kRequirePositive);
  if (!moved.ok()) {
    return moved.status();
  }
  out.mesh = std::move(*moved);
  return out;
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_MESH_GENERATION_H_
