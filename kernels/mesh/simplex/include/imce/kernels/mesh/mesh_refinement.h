// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Uniform refinement of unstructured meshes: every cell split into
 *   @f$2^D@f$ children.
 *
 * Written from the definitions. RefineUniformly() adds one vertex at the
 * midpoint @f$(a + b) / 2@f$ of every edge (of every interval in 1D), for
 * hexahedra one at the vertex average of every face, and for
 * quadrilaterals and hexahedra one at the vertex average of every cell
 * (CellCentroid()). The new vertices are numbered after the old ones,
 * which keep their numbers and coordinates: first one per edge in edge
 * order (per cell in 1D), then one per face in facet order (hexahedra),
 * then one per cell in cell order (quadrilaterals and hexahedra). Each new
 * vertex is computed once, so the refined mesh is conforming.
 *
 * Child @f$k@f$ of cell @f$c@f$ is cell @f$c \cdot 2^D + k@f$. With
 * @f$m_{ij}@f$ the midpoint of the edge from local vertex @f$i@f$ to
 * @f$j@f$:
 *
 * - interval @f$(0, 1)@f$: @f$(0, m_{01})@f$, @f$(m_{01}, 1)@f$;
 * - triangle: @f$(0, m_{01}, m_{02})@f$, @f$(m_{01}, 1, m_{12})@f$,
 *   @f$(m_{02}, m_{12}, 2)@f$, @f$(m_{01}, m_{12}, m_{02})@f$;
 * - tetrahedron (Bey's refinement, the interior diagonal
 *   @f$m_{02} m_{13}@f$): the four corner tetrahedra
 *   @f$(0, m_{01}, m_{02}, m_{03})@f$, @f$(m_{01}, 1, m_{12}, m_{13})@f$,
 *   @f$(m_{02}, m_{12}, 2, m_{23})@f$, @f$(m_{03}, m_{13}, m_{23}, 3)@f$,
 *   then @f$(m_{01}, m_{02}, m_{03}, m_{13})@f$,
 *   @f$(m_{01}, m_{02}, m_{13}, m_{12})@f$,
 *   @f$(m_{02}, m_{03}, m_{13}, m_{23})@f$,
 *   @f$(m_{02}, m_{12}, m_{23}, m_{13})@f$;
 * - quadrilateral and hexahedron: the images of the @f$2^D@f$ half-size
 *   reference boxes, child @f$k@f$ holding parent corner @f$k@f$, each
 *   listed in the reference order.
 *
 * Every child of a positive interval, simplex or quadrilateral is
 * positive; a hexahedron whose trilinear map is not orientation-keeping
 * inside can give a child that is not, and the refinement is then refused.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_MESH_REFINEMENT_H_
#define IMCE_KERNELS_MESH_MESH_REFINEMENT_H_

#include <array>
#include <cstddef>
#include <span>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/unstructured_mesh.h"

namespace imce {

/**
 * @brief The number of children of a cell under RefineUniformly():
 *   @f$2^D@f$.
 * @param[in] type The cell type.
 * @return 2, 4 or 8.
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr int RefinementChildren(CellType type) noexcept {
  return 1 << CellTypeDimension(type);
}

namespace internal_kernels_mesh_refinement {

using internal_kernels_unstructured_mesh::HostVector;
using internal_kernels_unstructured_mesh::MakeHostVector;

/**
 * @brief The children of a simplex or an interval as local points: corners
 *   @f$0..D@f$, then the edge midpoints by local edge (an interval's
 *   midpoint is point 2).
 * @param[in] type The cell type.
 * @param[in] k The child.
 * @return Its local points.
 */
[[nodiscard]] constexpr std::array<int, 4> SimplexChild(CellType type,
                                                        int k) noexcept {
  // Triangle points: 3 = m12 (edge 0), 4 = m20 (edge 1), 5 = m01 (edge 2).
  constexpr std::array<std::array<int, 4>, 4> kTriangle{
      {{0, 5, 4}, {5, 1, 3}, {4, 3, 2}, {5, 3, 4}}};
  // Tetrahedron points: 4 = m01, 5 = m02, 6 = m03, 7 = m12, 8 = m13,
  // 9 = m23 (the edge order of CellEdgeVertices()).
  constexpr std::array<std::array<int, 4>, 8> kTetrahedron{{{0, 4, 5, 6},
                                                            {4, 1, 7, 8},
                                                            {5, 7, 2, 9},
                                                            {6, 8, 9, 3},
                                                            {4, 5, 6, 8},
                                                            {4, 5, 8, 7},
                                                            {5, 6, 8, 9},
                                                            {5, 7, 9, 8}}};
  const auto i = static_cast<std::size_t>(k);
  if (type == CellType::kInterval) {
    return i == 0 ? std::array<int, 4>{0, 2} : std::array<int, 4>{2, 1};
  }
  return type == CellType::kTriangle ? kTriangle.at(i) : kTetrahedron.at(i);
}

/**
 * @brief The reference corners of a tensor cell as lattice points of
 *   @f$\{0, 1\}^D@f$ (the reference order).
 * @param[in] c The corner.
 * @return Its coordinates.
 */
[[nodiscard]] constexpr std::array<int, 3> Corner(int c) noexcept {
  constexpr std::array<std::array<int, 3>, 8> kCorner{{{0, 0, 0},
                                                       {1, 0, 0},
                                                       {1, 1, 0},
                                                       {0, 1, 0},
                                                       {0, 0, 1},
                                                       {1, 0, 1},
                                                       {1, 1, 1},
                                                       {0, 1, 1}}};
  return kCorner.at(static_cast<std::size_t>(c));
}

/**
 * @brief The new vertices of a cell of a tensor type on the lattice
 *   @f$\{0, 1, 2\}^D@f$ (twice the reference coordinates).
 * @param[in] mesh The coarse mesh.
 * @param[in] c The cell.
 * @param[in] base The first new vertex of edges, faces and cells.
 * @return The vertex at lattice point @f$(a, b, c)@f$, index
 *   @f$a + 3b + 9c@f$.
 */
template <std::size_t Dim>
[[nodiscard]] std::array<index_t, 27> TensorLattice(
    const UnstructuredMesh<Dim>& mesh, index_t c,
    const std::array<index_t, 3>& base) noexcept {
  const CellType type = mesh.cell_type();
  std::array<index_t, 27> l{};
  const auto at = [](const std::array<int, 3>& p) {
    return static_cast<std::size_t>(p[0]) +
           (3 * static_cast<std::size_t>(p[1])) +
           (9 * static_cast<std::size_t>(p[2]));
  };
  const int corners = CellVertexCount(type);
  for (int v = 0; v < corners; ++v) {
    std::array<int, 3> p = Corner(v);
    for (int& x : p) {
      x *= 2;
    }
    l.at(at(p)) = mesh.CellVertex(c, v);
  }
  for (int e = 0; e < CellEdgeCount(type); ++e) {
    const std::array<int, 2> ev = CellEdgeVertices(type, e);
    const std::array<int, 3> a = Corner(ev[0]);
    const std::array<int, 3> b = Corner(ev[1]);
    l.at(at({a[0] + b[0], a[1] + b[1], a[2] + b[2]})) =
        base[0] + mesh.CellEdge(c, e);
  }
  if constexpr (Dim == 3) {
    for (int f = 0; f < CellFacetCount(type); ++f) {
      const std::array<int, 4> fv = CellFacetVertices(type, f);
      std::array<int, 3> s{};
      for (const int v : fv) {
        const std::array<int, 3> p = Corner(v);
        for (std::size_t k = 0; k < 3; ++k) {
          s.at(k) += p.at(k);
        }
      }
      l.at(at({s[0] / 2, s[1] / 2, s[2] / 2})) = base[1] + mesh.CellFacet(c, f);
    }
  }
  l.at(at({1, 1, Dim == 3 ? 1 : 0})) = base[2] + c;
  return l;
}

/**
 * @brief The coordinates of the refined mesh.
 * @param[in] mesh The coarse mesh.
 * @param[in] counts The new vertices of edges, faces and cells.
 * @param[out] x The coordinates, @f$D@f$ per vertex.
 */
template <std::size_t Dim>
void RefinedCoordinates(const UnstructuredMesh<Dim>& mesh,
                        const std::array<extent_t, 3>& counts,
                        const HostVector<double>& x) noexcept {
  const auto d = static_cast<index_t>(Dim);
  index_t next = 0;
  const auto put = [&](const GeometryPoint<Dim>& p) {
    for (std::size_t k = 0; k < Dim; ++k) {
      x[(next * d) + static_cast<index_t>(k)] = p[k];
    }
    ++next;
  };
  for (index_t v = 0; v < mesh.vertex_count(); ++v) {
    put(mesh.Vertex(v));
  }
  for (index_t e = 0; e < counts[0]; ++e) {
    GeometryPoint<Dim> a{};
    GeometryPoint<Dim> b{};
    if constexpr (Dim == 1) {
      a = mesh.Vertex(mesh.CellVertex(e, 0));
      b = mesh.Vertex(mesh.CellVertex(e, 1));
    } else {
      a = mesh.Vertex(mesh.EdgeVertex(e, 0));
      b = mesh.Vertex(mesh.EdgeVertex(e, 1));
    }
    for (std::size_t k = 0; k < Dim; ++k) {
      a[k] = 0.5 * (a[k] + b[k]);
    }
    put(a);
  }
  for (index_t f = 0; f < counts[1]; ++f) {
    GeometryPoint<Dim> s{};
    for (int j = 0; j < 4; ++j) {
      const GeometryPoint<Dim> p = mesh.Vertex(mesh.FacetVertex(f, j));
      for (std::size_t k = 0; k < Dim; ++k) {
        s[k] += p[k];
      }
    }
    for (std::size_t k = 0; k < Dim; ++k) {
      s[k] /= 4.0;
    }
    put(s);
  }
  for (index_t c = 0; c < counts[2]; ++c) {
    put(mesh.CellCentroid(c));
  }
}

/**
 * @brief The children's vertex lists.
 * @param[in] mesh The coarse mesh.
 * @param[in] base The first new vertex of edges, faces and cells.
 * @param[out] conn The connectivity of the refined mesh.
 */
template <std::size_t Dim>
void RefinedCells(const UnstructuredMesh<Dim>& mesh,
                  const std::array<index_t, 3>& base,
                  const HostVector<index_t>& conn) noexcept {
  const CellType type = mesh.cell_type();
  const int n = CellVertexCount(type);
  const int children = RefinementChildren(type);
  const bool tensor =
      type == CellType::kQuadrilateral || type == CellType::kHexahedron;
  index_t w = 0;
  for (index_t c = 0; c < mesh.cell_count(); ++c) {
    if constexpr (Dim >= 2) {
      if (tensor) {
        const std::array<index_t, 27> l = TensorLattice(mesh, c, base);
        for (int k = 0; k < children; ++k) {
          const std::array<int, 3> o = Corner(k);
          for (int j = 0; j < n; ++j) {
            const std::array<int, 3> p = Corner(j);
            const std::size_t i = static_cast<std::size_t>(o[0] + p[0]) +
                                  (3 * static_cast<std::size_t>(o[1] + p[1])) +
                                  (9 * static_cast<std::size_t>(o[2] + p[2]));
            conn[w++] = l.at(i);
          }
        }
        continue;
      }
    }
    std::array<index_t, 10> lp{};
    for (int j = 0; j < n; ++j) {
      lp.at(static_cast<std::size_t>(j)) = mesh.CellVertex(c, j);
    }
    if constexpr (Dim == 1) {
      lp[2] = base[0] + c;
    } else {
      for (int e = 0; e < CellEdgeCount(type); ++e) {
        lp.at(static_cast<std::size_t>(n) + static_cast<std::size_t>(e)) =
            base[0] + mesh.CellEdge(c, e);
      }
    }
    for (int k = 0; k < children; ++k) {
      const std::array<int, 4> ch = SimplexChild(type, k);
      for (int j = 0; j < n; ++j) {
        conn[w++] =
            lp.at(static_cast<std::size_t>(ch.at(static_cast<std::size_t>(j))));
      }
    }
  }
}

/**
 * @brief The vertex count of the refined mesh, checked against
 *   kMaxMeshEntities with its cell count before anything is allocated.
 * @param[in] type The cell type.
 * @param[in] vertices The coarse vertices.
 * @param[in] edges The coarse edges (cells in 1D).
 * @param[in] faces The coarse faces of hexahedra (0 otherwise).
 * @param[in] cells The coarse cells, at least 1.
 * @return The refined vertex count, or kShape when it or the refined cell
 *   count @f$2^D@f$ cells exceeds kMaxMeshEntities, or for a count below 0.
 */
[[nodiscard]] inline Result<extent_t> RefinedVertices(CellType type,
                                                      extent_t vertices,
                                                      extent_t edges,
                                                      extent_t faces,
                                                      extent_t cells) noexcept {
  const bool tensor =
      type == CellType::kQuadrilateral || type == CellType::kHexahedron;
  const extent_t cap = kMaxMeshEntities;
  if (vertices < 0 || edges < 0 || faces < 0 || cells < 1 || vertices > cap ||
      edges > 12 * cap || faces > 6 * cap || cells > cap) {
    return Status(ErrorCode::kShape, "a count is outside the mesh limits");
  }
  // Each term is at most 12 * 2^31, so the sum does not overflow.
  const extent_t total = vertices + edges + faces + (tensor ? cells : 0);
  if (total > cap || cells > cap / RefinementChildren(type)) {
    return Status(ErrorCode::kShape,
                  "the refined mesh has more than 2^31 vertices or cells");
  }
  return total;
}

}  // namespace internal_kernels_mesh_refinement

/**
 * @brief The uniform refinement of a mesh (see the file comment).
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] mesh The coarse mesh, not empty.
 * @return The refined mesh, made by MakeUnstructuredMesh() with
 *   MeshOrientation::kRequirePositive (no child is reordered); kShape for
 *   an empty mesh or when the refined mesh would have more than
 *   kMaxMeshEntities vertices or cells (checked before any allocation);
 *   kInvalidArgument for a child that is not positive; or the failure of
 *   an allocation.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<UnstructuredMesh<Dim>> RefineUniformly(
    const UnstructuredMesh<Dim>& mesh) noexcept {
  namespace detail = internal_kernels_mesh_refinement;
  const CellType type = mesh.cell_type();
  const extent_t nc = mesh.cell_count();
  if (nc < 1) {
    return Status(ErrorCode::kShape, "the mesh is empty");
  }
  const bool tensor =
      type == CellType::kQuadrilateral || type == CellType::kHexahedron;
  const extent_t edges = Dim == 1 ? nc : mesh.edge_count();
  const extent_t faces = type == CellType::kHexahedron ? mesh.facet_count() : 0;
  const extent_t centres = tensor ? nc : 0;
  Result<extent_t> counted =
      detail::RefinedVertices(type, mesh.vertex_count(), edges, faces, nc);
  if (!counted.ok()) {
    return counted.status();
  }
  const extent_t vertices = *counted;
  const extent_t children = RefinementChildren(type);
  const std::array<index_t, 3> base{mesh.vertex_count(),
                                    mesh.vertex_count() + edges,
                                    mesh.vertex_count() + edges + faces};
  const extent_t n = CellVertexCount(type);
  Result<detail::HostVector<double>> x = detail::MakeHostVector<double>(
      vertices * static_cast<extent_t>(Dim), 0.0);
  if (!x.ok()) {
    return x.status();
  }
  Result<detail::HostVector<index_t>> conn =
      detail::MakeHostVector<index_t>(nc * children * n, index_t{});
  if (!conn.ok()) {
    return conn.status();
  }
  detail::RefinedCoordinates(mesh, {edges, faces, centres}, *x);
  detail::RefinedCells(mesh, base, *conn);
  return MakeUnstructuredMesh<Dim>(type, x->span(), conn->span(),
                                   MeshOrientation::kRequirePositive);
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_MESH_REFINEMENT_H_
