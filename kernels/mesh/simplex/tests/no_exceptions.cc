// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions (imce.kernels.mesh.simplex.no_exceptions):
// instantiates every public template of kernels.mesh.simplex in 1D, 2D and
// 3D and calls every public function; building it is the test.
#include <array>
#include <cstddef>
#include <filesystem>
#include <string_view>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels.h"
#include "imce/kernels/mesh/mesh_generation.h"
#include "imce/kernels/mesh/mesh_import.h"
#include "imce/kernels/mesh/mesh_refinement.h"
#include "imce/kernels/mesh/periodic_matching.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/unstructured_mesh.h"

namespace imce {
namespace {

template <std::size_t D>
double Distance(const GeometryPoint<D>& x) noexcept {
  double s = 0.0;
  for (const double c : x) {
    s += c * c;
  }
  return s - 1.0;
}

template <std::size_t D>
bool Use(CellType type) {
  GeometryPoint<D> lo{};
  GeometryPoint<D> hi{};
  std::array<extent_t, D> cells{};
  for (std::size_t a = 0; a < D; ++a) {
    lo[a] = -2.0;
    hi[a] = 2.0;
    cells[a] = 4;
  }
  Result<UnstructuredMesh<D>> box = MakeBoxMesh<D>(lo, hi, cells, type);
  if (!box.ok()) {
    return false;
  }
  const UnstructuredMesh<D>& m = *box;
  bool ok = m.cell_count() > 0 && m.vertex_count() > 0 &&
            m.facet_count() > 0 && m.edge_count() >= 0 &&
            m.repaired_cells() == 0 && m.CellVertex(0, 0) >= 0 &&
            m.CellFacet(0, 0) >= 0 && m.Facet(0).first >= 0 &&
            m.FacetVertex(0, 0) >= 0 && m.Neighbour(0, 0) >= -1 &&
            !m.BoundaryFacets().empty() && !m.VertexCells(0).empty() &&
            m.CellMeasure(0) > 0.0 && m.Vertex(0)[0] <= 2.0 &&
            m.CellCentroid(0)[0] <= 2.0 && m.FacetAreaVector(0)[0] <= 1e9 &&
            m.Locate(lo).ok() && m.cell_type() == type &&
            UnstructuredMesh<D>::dimension() == D;
  if constexpr (D >= 2) {
    ok = ok && m.CellEdge(0, 0) >= 0 && m.EdgeVertex(0, 0) >= 0;
  }
  Result<UnstructuredMesh<D>> fine = RefineUniformly(m);
  GeometryPoint<D> t{};
  t[0] = 4.0;
  Result<PeriodicMatching> match = MatchPeriodicFacets(m, t, 1e-12);
  ok = ok && fine.ok() && match.ok() && !match->facets().empty() &&
       !match->vertices().empty();
  Result<UnstructuredMesh<D>> again =
      MakeUnstructuredMesh<D>(type, {}, {}, MeshOrientation::kRequirePositive);
  return ok && !again.ok();
}

template <std::size_t D>
bool UseGenerators() {
  GeometryPoint<D> lo{};
  GeometryPoint<D> hi{};
  std::array<extent_t, D> cells{};
  for (std::size_t a = 0; a < D; ++a) {
    lo[a] = -2.0;
    hi[a] = 2.0;
    cells[a] = 4;
  }
  Result<DistanceMesh<D>> d = MakeDistanceMesh<D>(Distance<D>, lo, hi, cells);
  const std::string_view text = "";
  Result<UnstructuredMesh<D>> g = ReadGmshMesh<D>(text);
  Result<UnstructuredMesh<D>> v = ReadVtkMesh<D>(text);
  Result<UnstructuredMesh<D>> gf =
      ReadGmshMeshFile<D>(std::filesystem::path("missing.msh"), 1024);
  Result<UnstructuredMesh<D>> vf = ReadVtkMeshFile<D>(
      std::filesystem::path("missing.vtk"), 1024, MeshOrientation::kRepair);
  return d.ok() && d->boundary_vertices >= d->projected_vertices &&
         !g.ok() && !v.ok() && !gf.ok() && !vf.ok() &&
         RefinementChildren(CellType::kHexahedron) == 8 &&
         CellTypeDimension(CellType::kTriangle) == 2 &&
         CellEdgeVertices(CellType::kTetrahedron, 0)[1] == 1;
}

[[maybe_unused]] bool UnstructuredNoExceptions() {
  return Use<1>(CellType::kInterval) && Use<2>(CellType::kTriangle) &&
         Use<2>(CellType::kQuadrilateral) && Use<3>(CellType::kTetrahedron) &&
         Use<3>(CellType::kHexahedron) && UseGenerators<1>() &&
         UseGenerators<2>() && UseGenerators<3>();
}

}  // namespace
}  // namespace imce
