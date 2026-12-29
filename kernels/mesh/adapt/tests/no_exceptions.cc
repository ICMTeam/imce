// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions (imce.kernels.mesh.adapt.no_exceptions):
// instantiates every public template of kernels.mesh.adapt and calls every
// public function; building it is the test.
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels.h"
#include "imce/kernels/mesh/adapt_transfer.h"
#include "imce/kernels/mesh/bisection_mesh.h"
#include "imce/kernels/mesh/mesh_generation.h"
#include "imce/kernels/mesh/red_green_mesh.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/tree_mesh.h"
#include "imce/kernels/mesh/unstructured_mesh.h"

namespace imce {
namespace {

template <std::size_t D>
bool UseTree() {
  GeometryPoint<D> lo{};
  GeometryPoint<D> hi{};
  std::array<extent_t, D> roots{};
  for (std::size_t a = 0; a < D; ++a) {
    hi[a] = 1.0;
    roots[a] = 2;
  }
  Result<TreeMesh<D>> r = MakeTreeMesh<D>(lo, hi, roots, AdaptLimits{});
  if (!r.ok() || !ValidAdaptLimits(r->limits())) {
    return false;
  }
  TreeMesh<D> m = *r;
  AdaptTransfer t;
  std::vector<std::uint8_t> marks(static_cast<std::size_t>(m.leaf_count()), 1);
  bool ok = m.Refine(marks, &t).ok();
  std::vector<double> u(static_cast<std::size_t>(t.old_vertices), 1.0);
  std::vector<double> w(static_cast<std::size_t>(m.vertex_count()));
  ok = ok && TransferVertexValues(t, u, w).ok() && m.ApplyConstraints(w).ok();
  std::vector<double> q(static_cast<std::size_t>(t.old_cells), 1.0);
  std::vector<double> z(static_cast<std::size_t>(m.leaf_count()));
  ok = ok && TransferCellValues(t, q, z).ok();
  marks.assign(static_cast<std::size_t>(m.leaf_count()), 1);
  ok = ok && m.Coarsen(marks, &t).ok();
  ok = ok && m.LeafLevel(0) >= 0 && m.LeafAnchor(0)[0] >= 0 &&
       m.LeafVertex(0, 0) >= 0 && m.LeafMeasure(0) > 0.0 &&
       m.VertexLattice(0)[0] >= 0 && m.Vertex(0)[0] >= 0.0 &&
       !m.VertexHanging(0) && m.hanging_count() >= 0 &&
       m.Constraints().size() <= 1000 && !m.BoundaryFaces().empty() &&
       m.roots()[0] == 2 && TreeMesh<D>::dimension() == D;
  return ok;
}

template <std::size_t D>
bool UseBisection(CellType type) {
  GeometryPoint<D> lo{};
  GeometryPoint<D> hi{};
  std::array<extent_t, D> cells{};
  for (std::size_t a = 0; a < D; ++a) {
    hi[a] = 1.0;
    cells[a] = 2;
  }
  Result<UnstructuredMesh<D>> box = MakeBoxMesh<D>(lo, hi, cells, type);
  if (!box.ok()) {
    return false;
  }
  Result<BisectionMesh<D>> r = MakeBisectionMesh<D>(*box);
  if (!r.ok()) {
    return false;
  }
  BisectionMesh<D> m = *r;
  AdaptTransfer t;
  std::vector<std::uint8_t> marks(static_cast<std::size_t>(m.cell_count()), 1);
  bool ok = m.Refine(marks, &t).ok();
  marks.assign(static_cast<std::size_t>(m.cell_count()), 1);
  ok = ok && m.Coarsen(marks, &t).ok() && m.Mesh().ok();
  ok = ok && m.CellVertex(0, 0) >= 0 && m.CellTag(0) >= 1 &&
       m.CellLevel(0) >= 0 && m.CellRoot(0) >= 0 && m.root_count() > 0 &&
       m.vertex_count() > 0 && m.Vertex(0)[0] >= 0.0 &&
       m.limits().max_level == kMaxAdaptLevel &&
       BisectionMesh<D>::cell_type() == type &&
       BisectionMesh<D>::dimension() == D;
  return ok;
}

bool UseRedGreen() {
  Result<UnstructuredMesh<2>> box =
      MakeBoxMesh<2>({0.0, 0.0}, {1.0, 1.0}, {2, 2}, CellType::kTriangle);
  if (!box.ok()) {
    return false;
  }
  Result<RedGreenMesh> r = MakeRedGreenMesh(*box);
  if (!r.ok()) {
    return false;
  }
  RedGreenMesh m = *r;
  AdaptTransfer t;
  std::vector<std::uint8_t> marks(static_cast<std::size_t>(m.cell_count()), 0);
  marks[0] = 1;
  bool ok = m.Refine(marks, &t).ok();
  marks.assign(static_cast<std::size_t>(m.cell_count()), 1);
  ok = ok && m.Coarsen(marks, &t).ok() && m.Mesh().ok();
  ok = ok && m.CellVertex(0, 0) >= 0 && !m.CellGreen(0) &&
       m.CellLevel(0) >= 0 && m.CellRoot(0) >= 0 && m.red_leaf_count() > 0 &&
       m.vertex_count() > 0 && m.Vertex(0)[0] >= 0.0 &&
       m.limits().max_entities == kMaxAdaptEntities;
  return ok;
}

[[maybe_unused]] bool AdaptNoExceptions() {
  return UseTree<2>() && UseTree<3>() &&
         UseBisection<1>(CellType::kInterval) &&
         UseBisection<2>(CellType::kTriangle) &&
         UseBisection<3>(CellType::kTetrahedron) && UseRedGreen();
}

}  // namespace
}  // namespace imce
