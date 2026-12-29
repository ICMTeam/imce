// SPDX-License-Identifier: Apache-2.0
// imce.kernels.mesh.simplex.unstructured_mesh: cell types, construction,
// topology, orientation repair, geometry and point location. Expected
// values are written from the definitions (reference cells, dyadic
// coordinates, the shoelace formula, determinants) and from brute-force
// scans written independently of the code under test (mesh_test_support.h).
#include "imce/kernels/mesh/unstructured_mesh.h"

#include <gtest/gtest.h>
#include <sys/mman.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/mesh_generation.h"
#include "imce/kernels/mesh/shapes.h"
#include "mesh_test_support.h"

namespace imce {
namespace {

using namespace internal_mesh_simplex_test;  // NOLINT(google-build-using-namespace)

constexpr std::array<CellType, 5> kTypes{
    CellType::kInterval, CellType::kTriangle, CellType::kQuadrilateral,
    CellType::kTetrahedron, CellType::kHexahedron};

// The spec limit, written independently of the header: 2^31.
constexpr extent_t kSpecMaxEntities = 2147483648;
static_assert(kMaxMeshEntities == kSpecMaxEntities);
static_assert(kMeshLocateTolerance == 1e-12);

// The hexahedron volume is a two-point Gauss sum: exact up to rounding of
// its eight terms, taken as 4 * 2^-52 relative.
constexpr double kHexVolumeTolerance = 4 * 0x1p-52;

template <std::size_t D>
Result<UnstructuredMesh<D>> Make(CellType type, const std::vector<double>& x,
                                 const std::vector<index_t>& c,
                                 MeshOrientation o = MeshOrientation::kRepair) {
  return MakeUnstructuredMesh<D>(type, x, c, o);
}

// The reference cells, written out (the order of the file comment).
std::vector<double> ReferenceCoordinates(CellType type) {
  switch (type) {
    case CellType::kInterval:
      return {0, 1};
    case CellType::kTriangle:
      return {0, 0, 1, 0, 0, 1};
    case CellType::kQuadrilateral:
      return {0, 0, 1, 0, 1, 1, 0, 1};
    case CellType::kTetrahedron:
      return {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
    case CellType::kHexahedron:
      return {0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0,
              0, 0, 1, 1, 0, 1, 1, 1, 1, 0, 1, 1};
  }
  return {};
}

std::vector<index_t> Iota(int n) {
  std::vector<index_t> v;
  v.reserve(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) {
    v.push_back(i);
  }
  return v;
}

TEST(CellTypes, CountsEqualTheDefinitions) {
  // dimension, vertices, facets, vertices per facet, edges
  const std::array<std::array<int, 5>, 5> expected{{{1, 2, 2, 1, 0},
                                                    {2, 3, 3, 2, 3},
                                                    {2, 4, 4, 2, 4},
                                                    {3, 4, 4, 3, 6},
                                                    {3, 8, 6, 4, 12}}};
  for (std::size_t i = 0; i < kTypes.size(); ++i) {
    const CellType t = kTypes.at(i);
    EXPECT_EQ(static_cast<int>(CellTypeDimension(t)), expected.at(i)[0]);
    EXPECT_EQ(CellVertexCount(t), expected.at(i)[1]);
    EXPECT_EQ(CellFacetCount(t), expected.at(i)[2]);
    EXPECT_EQ(FacetVertexCount(t), expected.at(i)[3]);
    EXPECT_EQ(CellEdgeCount(t), expected.at(i)[4]);
  }
}

// The tables of the file comment, written out again.
TEST(CellTypes, FacetAndEdgeTablesEqualTheWrittenTables) {
  const std::vector<std::vector<int>> tet_f{
      {1, 2, 3}, {0, 3, 2}, {0, 1, 3}, {0, 2, 1}};
  const std::vector<std::vector<int>> hex_f{{0, 3, 2, 1}, {4, 5, 6, 7},
                                            {0, 1, 5, 4}, {1, 2, 6, 5},
                                            {2, 3, 7, 6}, {3, 0, 4, 7}};
  const std::vector<std::vector<int>> hex_e{{0, 1}, {1, 2}, {2, 3}, {3, 0},
                                            {4, 5}, {5, 6}, {6, 7}, {7, 4},
                                            {0, 4}, {1, 5}, {2, 6}, {3, 7}};
  const std::vector<std::vector<int>> tet_e{{0, 1}, {0, 2}, {0, 3},
                                            {1, 2}, {1, 3}, {2, 3}};
  for (int j = 0; j < 4; ++j) {
    for (int i = 0; i < 3; ++i) {
      EXPECT_EQ(CellFacetVertices(CellType::kTetrahedron, j)[i], tet_f[j][i]);
    }
  }
  for (int j = 0; j < 6; ++j) {
    for (int i = 0; i < 4; ++i) {
      EXPECT_EQ(CellFacetVertices(CellType::kHexahedron, j)[i], hex_f[j][i]);
    }
  }
  for (int j = 0; j < 12; ++j) {
    EXPECT_EQ(CellEdgeVertices(CellType::kHexahedron, j)[0], hex_e[j][0]);
    EXPECT_EQ(CellEdgeVertices(CellType::kHexahedron, j)[1], hex_e[j][1]);
  }
  for (int j = 0; j < 6; ++j) {
    EXPECT_EQ(CellEdgeVertices(CellType::kTetrahedron, j)[0], tet_e[j][0]);
    EXPECT_EQ(CellEdgeVertices(CellType::kTetrahedron, j)[1], tet_e[j][1]);
  }
  const std::vector<std::vector<int>> tri_f{{1, 2}, {2, 0}, {0, 1}};
  const std::vector<std::vector<int>> quad_f{{0, 1}, {1, 2}, {2, 3}, {3, 0}};
  for (int j = 0; j < 3; ++j) {
    EXPECT_EQ(CellFacetVertices(CellType::kTriangle, j)[0], tri_f[j][0]);
    EXPECT_EQ(CellFacetVertices(CellType::kTriangle, j)[1], tri_f[j][1]);
    EXPECT_EQ(CellEdgeVertices(CellType::kTriangle, j)[0], tri_f[j][0]);
    EXPECT_EQ(CellEdgeVertices(CellType::kTriangle, j)[1], tri_f[j][1]);
  }
  for (int j = 0; j < 4; ++j) {
    EXPECT_EQ(CellFacetVertices(CellType::kQuadrilateral, j)[0], quad_f[j][0]);
    EXPECT_EQ(CellFacetVertices(CellType::kQuadrilateral, j)[1], quad_f[j][1]);
    EXPECT_EQ(CellEdgeVertices(CellType::kQuadrilateral, j)[0], quad_f[j][0]);
    EXPECT_EQ(CellEdgeVertices(CellType::kQuadrilateral, j)[1], quad_f[j][1]);
  }
  EXPECT_EQ(CellFacetVertices(CellType::kInterval, 0)[0], 0);
  EXPECT_EQ(CellFacetVertices(CellType::kInterval, 1)[0], 1);
}

// The measure of each reference cell and its facets: every facet is on the
// boundary, its area vector points away from the cell's vertex average
// and has the facet's measure (computed here from the coordinates), and
// the area vectors of a cell sum to zero.
template <std::size_t D>
void CheckReferenceCell(CellType type, double measure, double tolerance) {
  SCOPED_TRACE(static_cast<int>(type));
  Result<UnstructuredMesh<D>> m =
      Make<D>(type, ReferenceCoordinates(type), Iota(CellVertexCount(type)));
  ASSERT_TRUE(m.ok()) << m.status().message();
  EXPECT_NEAR(m->CellMeasure(0), measure, tolerance);
  EXPECT_EQ(m->facet_count(), CellFacetCount(type));
  EXPECT_EQ(m->BoundaryFacets().size(),
            static_cast<std::size_t>(CellFacetCount(type)));
  EXPECT_EQ(m->repaired_cells(), 0);
  const GeometryPoint<D> centre = m->CellCentroid(0);
  P<D> sum{};
  for (index_t f = 0; f < m->facet_count(); ++f) {
    EXPECT_TRUE(m->BoundaryFacet(f));
    const GeometryPoint<D> n = m->FacetAreaVector(f);
    std::vector<P<D>> fv;
    P<D> mid{};
    for (int j = 0; j < FacetVertexCount(type); ++j) {
      fv.push_back(At(*m, m->FacetVertex(f, j)));
      for (std::size_t k = 0; k < D; ++k) {
        mid[k] += fv.back()[k] / FacetVertexCount(type);
      }
    }
    double dot = 0.0;
    double len2 = 0.0;
    for (std::size_t k = 0; k < D; ++k) {
      dot += n[k] * (mid[k] - centre[k]);
      len2 += n[k] * n[k];
      sum[k] += n[k];
    }
    EXPECT_GT(dot, 0.0) << "facet " << f;
    double area = 1.0;  // a vertex in 1D
    if constexpr (D == 2) {
      area = std::hypot(fv[1][0] - fv[0][0], fv[1][1] - fv[0][1]);
    } else if constexpr (D == 3) {
      // Reference facets are planar: half the norm of the cross product of
      // two edges (triangle) or of the diagonals (quadrilateral).
      const P<3> a = Minus(fv[1], fv[0]);
      const P<3> b = fv.size() == 3 ? Minus(fv[2], fv[0]) : Minus(fv[3], fv[0]);
      const P<3> cr{(a[1] * b[2]) - (a[2] * b[1]),
                    (a[2] * b[0]) - (a[0] * b[2]),
                    (a[0] * b[1]) - (a[1] * b[0])};
      area = std::sqrt((cr[0] * cr[0]) + (cr[1] * cr[1]) + (cr[2] * cr[2])) *
             (fv.size() == 3 ? 0.5 : 1.0);
    }
    EXPECT_NEAR(std::sqrt(len2), area, 1e-15) << "facet " << f;
  }
  for (std::size_t k = 0; k < D; ++k) {
    EXPECT_EQ(sum[k], 0.0);
  }
}

TEST(UnstructuredMesh, ReferenceCellsHaveTheirMeasureAndOutwardFacets) {
  // Exact for the determinant formulas; the hexahedron's two-point Gauss
  // rule has irrational points, so its sum is exact only to rounding:
  // within 4 * 2^-52 of the volume 1.
  CheckReferenceCell<1>(CellType::kInterval, 1.0, 0.0);
  CheckReferenceCell<2>(CellType::kTriangle, 0.5, 0.0);
  CheckReferenceCell<2>(CellType::kQuadrilateral, 1.0, 0.0);
  CheckReferenceCell<3>(CellType::kTetrahedron, 1.0 / 6.0, 0.0);
  CheckReferenceCell<3>(CellType::kHexahedron, 1.0, kHexVolumeTolerance);
}

// The unit square as two triangles, every topological fact written out.
TEST(UnstructuredMesh, TwoTrianglesHaveTheWrittenTopology) {
  Result<UnstructuredMesh<2>> m = Make<2>(
      CellType::kTriangle, {0, 0, 1, 0, 1, 1, 0, 1}, {0, 1, 2, 0, 2, 3});
  ASSERT_TRUE(m.ok());
  EXPECT_EQ(m->vertex_count(), 4);
  EXPECT_EQ(m->cell_count(), 2);
  // Edges by sorted vertices: {0,1} {0,2} {0,3} {1,2} {2,3}.
  ASSERT_EQ(m->facet_count(), 5);
  ASSERT_EQ(m->edge_count(), 5);
  const std::array<std::array<index_t, 2>, 5> edges{
      {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {2, 3}}};
  for (index_t e = 0; e < 5; ++e) {
    EXPECT_EQ(m->EdgeVertex(e, 0), edges.at(e)[0]);
    EXPECT_EQ(m->EdgeVertex(e, 1), edges.at(e)[1]);
  }
  // Cell 0 = (0, 1, 2): facets (1,2) (2,0) (0,1) = edges 3, 1, 0.
  // Cell 1 = (0, 2, 3): facets (2,3) (3,0) (0,2) = edges 4, 2, 1.
  const std::array<std::array<index_t, 3>, 2> cf{{{3, 1, 0}, {4, 2, 1}}};
  for (index_t c = 0; c < 2; ++c) {
    for (int j = 0; j < 3; ++j) {
      EXPECT_EQ(m->CellFacet(c, j), cf.at(c).at(j));
      EXPECT_EQ(m->CellEdge(c, j), cf.at(c).at(j));
    }
  }
  const FacetCells d = m->Facet(1);
  EXPECT_EQ(d.first, 0);
  EXPECT_EQ(d.first_local, 1);
  EXPECT_EQ(d.second, 1);
  EXPECT_EQ(d.second_local, 2);
  // Every facet: (first, first_local, second, second_local).
  const std::array<std::array<index_t, 4>, 5> fc{{{0, 2, -1, -1},
                                                  {0, 1, 1, 2},
                                                  {1, 1, -1, -1},
                                                  {0, 0, -1, -1},
                                                  {1, 0, -1, -1}}};
  for (index_t f = 0; f < 5; ++f) {
    const FacetCells e = m->Facet(f);
    EXPECT_EQ(e.first, fc.at(f)[0]) << f;
    EXPECT_EQ(e.first_local, fc.at(f)[1]) << f;
    EXPECT_EQ(e.second, fc.at(f)[2]) << f;
    EXPECT_EQ(e.second_local, fc.at(f)[3]) << f;
  }
  // Every neighbour entry: cell 0 has only cell 1 across local facet 1,
  // cell 1 only cell 0 across local facet 2.
  const std::array<std::array<index_t, 3>, 2> nb{{{-1, 1, -1}, {-1, -1, 0}}};
  for (index_t c = 0; c < 2; ++c) {
    for (int j = 0; j < 3; ++j) {
      EXPECT_EQ(m->Neighbour(c, j), nb.at(c).at(j)) << c << " " << j;
    }
  }
  EXPECT_EQ(m->FacetVertex(1, 0), 2);  // (2, 0) as cell 0 lists it
  EXPECT_EQ(m->FacetVertex(1, 1), 0);
  EXPECT_FALSE(m->BoundaryFacet(1));
  EXPECT_EQ(m->Neighbour(0, 1), 1);
  EXPECT_EQ(m->Neighbour(1, 2), 0);
  EXPECT_EQ(m->Neighbour(0, 0), -1);
  const std::vector<index_t> boundary(m->BoundaryFacets().begin(),
                                      m->BoundaryFacets().end());
  EXPECT_EQ(boundary, (std::vector<index_t>{0, 2, 3, 4}));
  const std::vector<std::vector<index_t>> vc{{0, 1}, {0}, {0, 1}, {1}};
  for (index_t v = 0; v < 4; ++v) {
    const std::span<const index_t> s = m->VertexCells(v);
    EXPECT_EQ(std::vector<index_t>(s.begin(), s.end()), vc.at(v));
  }
  // Outward normal of the boundary edge (0,1) of cell 0 is -e_y.
  EXPECT_EQ(m->FacetAreaVector(0)[0], 0.0);
  EXPECT_EQ(m->FacetAreaVector(0)[1], -1.0);
  EXPECT_EQ(m->CellMeasure(0), 0.5);
  EXPECT_EQ(m->CellMeasure(1), 0.5);
}

// For every facet of a mesh: its vertex set is the sorted vertex set of a
// local facet of each of its cells, the cells scanned to contain it are
// exactly its cells, the facets are numbered by their sorted vertex lists
// in increasing order, and the cells' area vectors cancel.
template <std::size_t D>
void CheckFacets(const UnstructuredMesh<D>& m) {
  const CellType type = m.cell_type();
  std::vector<index_t> previous;
  std::vector<index_t> boundary;
  for (index_t f = 0; f < m.facet_count(); ++f) {
    std::vector<index_t> fv;
    fv.reserve(static_cast<std::size_t>(FacetVertexCount(type)));
    for (int j = 0; j < FacetVertexCount(type); ++j) {
      fv.push_back(m.FacetVertex(f, j));
    }
    std::sort(fv.begin(), fv.end());
    EXPECT_TRUE(f == 0 || previous < fv) << "facet " << f;
    previous = fv;
    const FacetCells fc = m.Facet(f);
    std::vector<index_t> expected{fc.first};
    if (fc.second >= 0) {
      expected.push_back(fc.second);
      EXPECT_LT(fc.first, fc.second);
      EXPECT_EQ(m.CellFacet(fc.second, fc.second_local), f);
      EXPECT_EQ(m.Neighbour(fc.first, fc.first_local), fc.second);
      EXPECT_EQ(m.Neighbour(fc.second, fc.second_local), fc.first);
    } else {
      boundary.push_back(f);
      EXPECT_EQ(m.Neighbour(fc.first, fc.first_local), -1);
    }
    EXPECT_EQ(m.CellFacet(fc.first, fc.first_local), f);
    EXPECT_EQ(m.BoundaryFacet(f), fc.second < 0);
    if constexpr (D == 1) {
      // A vertex facet lies in the cells that contain the vertex.
      EXPECT_EQ(CellsContaining(m, fv), expected);
    } else {
      EXPECT_EQ(CellsContaining(m, fv), expected) << "facet " << f;
    }
  }
  EXPECT_EQ(std::vector<index_t>(m.BoundaryFacets().begin(),
                                 m.BoundaryFacets().end()),
            boundary);
  for (index_t c = 0; c < m.cell_count(); ++c) {
    P<D> sum{};
    for (int j = 0; j < CellFacetCount(type); ++j) {
      const index_t f = m.CellFacet(c, j);
      const double sign = m.Facet(f).first == c ? 1.0 : -1.0;
      for (std::size_t k = 0; k < D; ++k) {
        sum[k] += sign * m.FacetAreaVector(f)[k];
      }
      std::vector<index_t> local;
      local.reserve(static_cast<std::size_t>(FacetVertexCount(type)));
      for (int i = 0; i < FacetVertexCount(type); ++i) {
        local.push_back(m.CellVertex(c, CellFacetVertices(type, j)[i]));
      }
      std::vector<index_t> fv;
      fv.reserve(static_cast<std::size_t>(FacetVertexCount(type)));
      for (int i = 0; i < FacetVertexCount(type); ++i) {
        fv.push_back(m.FacetVertex(f, i));
      }
      std::sort(local.begin(), local.end());
      std::sort(fv.begin(), fv.end());
      EXPECT_EQ(local, fv);
    }
    for (std::size_t k = 0; k < D; ++k) {
      EXPECT_NEAR(sum[k], 0.0, 1e-15);
    }
  }
}

// Edges: sorted, lower vertex first, each a local edge of a cell, and
// every local edge of every cell listed.
template <std::size_t D>
void CheckEdges(const UnstructuredMesh<D>& m) {
  if constexpr (D >= 2) {
    const CellType type = m.cell_type();
    std::vector<std::array<index_t, 2>> listed;
    for (index_t e = 0; e < m.edge_count(); ++e) {
      listed.push_back({m.EdgeVertex(e, 0), m.EdgeVertex(e, 1)});
      EXPECT_LT(listed.back()[0], listed.back()[1]);
      EXPECT_TRUE(e == 0 || listed[e - 1] < listed.back());
    }
    std::vector<std::array<index_t, 2>> scanned;
    for (index_t c = 0; c < m.cell_count(); ++c) {
      for (int j = 0; j < CellEdgeCount(type); ++j) {
        const std::array<int, 2> ev = CellEdgeVertices(type, j);
        index_t a = m.CellVertex(c, ev[0]);
        index_t b = m.CellVertex(c, ev[1]);
        if (b < a) {
          std::swap(a, b);
        }
        scanned.push_back({a, b});
        const index_t e = m.CellEdge(c, j);
        EXPECT_EQ(m.EdgeVertex(e, 0), a);
        EXPECT_EQ(m.EdgeVertex(e, 1), b);
      }
    }
    std::sort(scanned.begin(), scanned.end());
    scanned.erase(std::unique(scanned.begin(), scanned.end()), scanned.end());
    EXPECT_EQ(scanned, listed);
  }
}

// The cells of every vertex equal a scan; the Euler characteristic of a
// box is 1; the measures add up to the box's.
template <std::size_t D>
void CheckIncidence(const UnstructuredMesh<D>& m, double volume) {
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    const std::span<const index_t> s = m.VertexCells(v);
    EXPECT_EQ(std::vector<index_t>(s.begin(), s.end()),
              CellsContaining(m, {v}));
  }
  extent_t euler = m.vertex_count() - m.cell_count();
  if constexpr (D == 2) {
    euler -= m.edge_count();
    euler += 2 * m.cell_count();
  } else if constexpr (D == 3) {
    euler += -m.edge_count() + m.facet_count();
  }
  // D = 1: V - C; D = 2: V - E + C; D = 3: V - E + F - C.
  EXPECT_EQ(euler, 1);
  double total = 0.0;
  for (index_t c = 0; c < m.cell_count(); ++c) {
    EXPECT_GT(m.CellMeasure(c), 0.0);
    total += m.CellMeasure(c);
  }
  EXPECT_NEAR(total, volume, 1e-14 * volume);
}

template <std::size_t D>
void CheckBox(CellType type, const std::array<extent_t, D>& cells) {
  SCOPED_TRACE(static_cast<int>(type));
  GeometryPoint<D> lo{};
  GeometryPoint<D> hi{};
  double volume = 1.0;
  for (std::size_t k = 0; k < D; ++k) {
    lo[k] = -0.5 * static_cast<double>(k + 1);
    hi[k] = static_cast<double>(k + 1);
    volume *= hi[k] - lo[k];
  }
  Result<UnstructuredMesh<D>> m = MakeBoxMesh<D>(lo, hi, cells, type);
  ASSERT_TRUE(m.ok()) << m.status().message();
  CheckFacets(*m);
  CheckEdges(*m);
  CheckIncidence(*m, volume);
}

TEST(UnstructuredMesh, BoxMeshTopologyEqualsBruteForceScans) {
  CheckBox<1>(CellType::kInterval, {7});
  CheckBox<2>(CellType::kTriangle, {4, 3});
  CheckBox<2>(CellType::kQuadrilateral, {4, 3});
  CheckBox<3>(CellType::kTetrahedron, {3, 2, 2});
  CheckBox<3>(CellType::kHexahedron, {3, 2, 2});
}

// Flips every other cell of a box mesh by the documented reorder (an
// involution), then checks that the repair restores the original lists,
// counts the flipped cells, and that kRequirePositive refuses.
template <std::size_t D>
void CheckRepair(CellType type, const std::array<extent_t, D>& cells,
                 const std::vector<int>& reorder) {
  SCOPED_TRACE(static_cast<int>(type));
  GeometryPoint<D> lo{};
  GeometryPoint<D> hi{};
  hi.fill(1.0);
  Result<UnstructuredMesh<D>> box = MakeBoxMesh<D>(lo, hi, cells, type);
  ASSERT_TRUE(box.ok());
  std::vector<double> x;
  for (index_t v = 0; v < box->vertex_count(); ++v) {
    for (std::size_t k = 0; k < D; ++k) {
      x.push_back(box->Vertex(v)[k]);
    }
  }
  const int n = CellVertexCount(type);
  std::vector<index_t> original;
  std::vector<index_t> flipped;
  for (index_t c = 0; c < box->cell_count(); ++c) {
    for (int j = 0; j < n; ++j) {
      original.push_back(box->CellVertex(c, j));
      flipped.push_back(box->CellVertex(c, c % 2 == 1 ? reorder[j] : j));
    }
  }
  Result<UnstructuredMesh<D>> m = Make<D>(type, x, flipped);
  ASSERT_TRUE(m.ok()) << m.status().message();
  EXPECT_EQ(m->repaired_cells(), box->cell_count() / 2);
  for (index_t c = 0; c < m->cell_count(); ++c) {
    for (int j = 0; j < n; ++j) {
      EXPECT_EQ(m->CellVertex(c, j), original[(c * n) + j]);
    }
    EXPECT_EQ(m->CellMeasure(c), box->CellMeasure(c));
    EXPECT_GT(m->CellMeasure(c), 0.0);
  }
  Result<UnstructuredMesh<D>> strict =
      Make<D>(type, x, flipped, MeshOrientation::kRequirePositive);
  ASSERT_FALSE(strict.ok());
  EXPECT_EQ(strict.status().code(), ErrorCode::kInvalidArgument);
}

TEST(UnstructuredMesh, OrientationRepairReordersNegativeCells) {
  CheckRepair<1>(CellType::kInterval, {4}, {1, 0});
  CheckRepair<2>(CellType::kTriangle, {2, 2}, {0, 2, 1});
  CheckRepair<2>(CellType::kQuadrilateral, {2, 2}, {0, 3, 2, 1});
  CheckRepair<3>(CellType::kTetrahedron, {1, 1, 2}, {0, 1, 3, 2});
  CheckRepair<3>(CellType::kHexahedron, {2, 1, 2}, {0, 3, 2, 1, 4, 7, 6, 5});
}

TEST(UnstructuredMesh, MeasuresOfGeneralCellsEqualExactValues) {
  // A convex quadrilateral: the shoelace area 3.5.
  const std::vector<P<2>> q{{0, 0}, {2, 0}, {3, 2}, {0, 1}};
  EXPECT_EQ(Shoelace(q), 3.5);
  Result<UnstructuredMesh<2>> mq =
      Make<2>(CellType::kQuadrilateral, {0, 0, 2, 0, 3, 2, 0, 1}, {0, 1, 2, 3});
  ASSERT_TRUE(mq.ok());
  EXPECT_EQ(mq->CellMeasure(0), 3.5);
  // A hexahedron over the unit square with corner heights 1, 2, 3, 2: its
  // top is bilinear, so the volume is the mean height, 2.
  Result<UnstructuredMesh<3>> mh = Make<3>(
      CellType::kHexahedron,
      {0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0, 0, 1, 1, 0, 2, 1, 1, 3, 0, 1, 2},
      Iota(8));
  ASSERT_TRUE(mh.ok());
  EXPECT_NEAR(mh->CellMeasure(0), 2.0, 2.0 * kHexVolumeTolerance);
  // Corner heights 1, 2, 4, 2: a non-planar bilinear top z = 1 + x + y +
  // xy, volume its mean over the square, 9/4.
  Result<UnstructuredMesh<3>> mb = Make<3>(
      CellType::kHexahedron,
      {0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0, 0, 1, 1, 0, 2, 1, 1, 4, 0, 1, 2},
      Iota(8));
  ASSERT_TRUE(mb.ok());
  EXPECT_NEAR(mb->CellMeasure(0), 2.25, 2.25 * kHexVolumeTolerance);
  // A tetrahedron with edges 2, 3, 4 along the axes: 4.
  Result<UnstructuredMesh<3>> mt = Make<3>(
      CellType::kTetrahedron, {0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 4}, Iota(4));
  ASSERT_TRUE(mt.ok());
  EXPECT_EQ(mt->CellMeasure(0), 4.0);
  Result<UnstructuredMesh<1>> mi =
      Make<1>(CellType::kInterval, {-0.25, 1.5}, {0, 1});
  ASSERT_TRUE(mi.ok());
  EXPECT_EQ(mi->CellMeasure(0), 1.75);
  const GeometryPoint<2> c = mq->CellCentroid(0);
  EXPECT_EQ(c[0], 1.25);
  EXPECT_EQ(c[1], 0.75);
}

void ExpectRefused(const Status& s, ErrorCode code) {
  EXPECT_FALSE(s.ok());
  EXPECT_EQ(s.code(), code) << s.message();
}

TEST(UnstructuredMesh, RefusesInvalidInputs) {
  const std::vector<double> sq{0, 0, 1, 0, 1, 1, 0, 1};
  const auto refuse2 = [](CellType t, const std::vector<double>& x,
                          const std::vector<index_t>& c, ErrorCode code) {
    ExpectRefused(Make<2>(t, x, c).status(), code);
  };
  // A cell type of another dimension.
  refuse2(CellType::kTetrahedron, sq, {0, 1, 2, 3},
          ErrorCode::kInvalidArgument);
  refuse2(CellType::kInterval, sq, {0, 1}, ErrorCode::kInvalidArgument);
  // Arrays that are not whole vertices or cells; no vertex; no cell.
  refuse2(CellType::kTriangle, {0, 0, 1}, {0, 1, 2}, ErrorCode::kShape);
  refuse2(CellType::kTriangle, sq, {0, 1, 2, 0}, ErrorCode::kShape);
  refuse2(CellType::kTriangle, {}, {}, ErrorCode::kShape);
  refuse2(CellType::kTriangle, sq, {}, ErrorCode::kShape);
  // A coordinate that is not finite.
  for (const double bad : {kNaN, kInf, -kInf}) {
    refuse2(CellType::kTriangle, {0, 0, 1, 0, 0, bad}, {0, 1, 2},
            ErrorCode::kInvalidArgument);
  }
  // A vertex index outside the coordinates.
  refuse2(CellType::kTriangle, sq, {0, 1, 4}, ErrorCode::kIndex);
  refuse2(CellType::kTriangle, sq, {0, -1, 2}, ErrorCode::kIndex);
  // A cell naming a vertex twice.
  refuse2(CellType::kTriangle, sq, {0, 1, 1, 0, 2, 3},
          ErrorCode::kInvalidArgument);
  // A vertex in no cell.
  refuse2(CellType::kTriangle, sq, {0, 1, 2}, ErrorCode::kInvalidArgument);
  // Degenerate: collinear triangle, zero-length interval, flat tetrahedron.
  refuse2(CellType::kTriangle, {0, 0, 1, 1, 2, 2}, {0, 1, 2},
          ErrorCode::kInvalidArgument);
  ExpectRefused(Make<1>(CellType::kInterval, {1, 1}, {0, 1}).status(),
                ErrorCode::kInvalidArgument);
  ExpectRefused(Make<3>(CellType::kTetrahedron,
                        {0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0}, Iota(4))
                    .status(),
                ErrorCode::kInvalidArgument);
  // A non-convex quadrilateral (reflex corner 3) and a self-intersecting
  // one (corners of both signs).
  refuse2(CellType::kQuadrilateral, {0, 0, 2, 0, 2, 2, 1, 0.5}, {0, 1, 2, 3},
          ErrorCode::kInvalidArgument);
  refuse2(CellType::kQuadrilateral, {0, 0, 1, 1, 1, 0, 0, 1}, {0, 1, 2, 3},
          ErrorCode::kInvalidArgument);
}

TEST(UnstructuredMesh, RefusesFoldedHexahedronAndBadTopology) {
  // The unit cube with its top corner 6 pushed through the bottom: the
  // corner determinants take both signs.
  ExpectRefused(
      Make<3>(CellType::kHexahedron, {0, 0, 0, 1, 0, 0, 1,   1,   0,  0, 1, 0,
                                      0, 0, 1, 1, 0, 1, 0.2, 0.2, -2, 0, 1, 1},
              Iota(8))
          .status(),
      ErrorCode::kInvalidArgument);
  // F(u, v, w) = ((1 - 12 w) u, (1 - 5 w / 4) v, w) at the corners: every
  // corner determinant is positive (1 or 11/4) but the Jacobian
  // determinant (1 - 12 w)(1 - 5 w / 4) is negative at all eight Gauss
  // points, and the volume, its integral, is -5/8.
  ExpectRefused(Make<3>(CellType::kHexahedron,
                        {0, 0, 0, 1,   0, 0, 1,   1,     0, 0, 1,     0,
                         0, 0, 1, -11, 0, 1, -11, -0.25, 1, 0, -0.25, 1},
                        Iota(8))
                    .status(),
                ErrorCode::kInvalidArgument);
  // Three triangles on one edge (0, 1): a facet in three cells.
  ExpectRefused(Make<2>(CellType::kTriangle, {0, 0, 1, 0, 0, 1, 0, -1, 2, 2},
                        {0, 1, 2, 1, 0, 3, 0, 1, 4})
                    .status(),
                ErrorCode::kInvalidArgument);
  // Two positive triangles on the same side of edge (0, 1): overlapping,
  // so they see the edge with the same orientation.
  ExpectRefused(
      Make<2>(CellType::kTriangle, {0, 0, 1, 0, 0, 1, 1, 1}, {0, 1, 2, 0, 1, 3})
          .status(),
      ErrorCode::kInvalidArgument);
  // Two positive intervals (0, 1) on [0, 1] and (2, 1) on [0.5, 1]
  // overlap: vertex 1 is the right end (local facet 1) of both.
  ExpectRefused(Make<1>(CellType::kInterval, {0, 1, 0.5}, {0, 1, 2, 1},
                        MeshOrientation::kRequirePositive)
                    .status(),
                ErrorCode::kInvalidArgument);
  ExpectRefused(
      Make<1>(CellType::kInterval, {0, 1, 0.5}, {0, 1, 2, 1}).status(),
      ErrorCode::kInvalidArgument);
}

// 2^31 + 1 vertices (or cells) are refused before the coordinates are
// read: the arrays are a reservation of untouched, zero-filled pages.
TEST(UnstructuredMesh, RefusesMoreThanTwoToTheThirtyOneEntities) {
  // PROT_NONE: any read of the arrays would end the test with a signal,
  // so a refusal shows the counts were checked before any element was read.
  const std::size_t n = static_cast<std::size_t>(kSpecMaxEntities) + 1;
  const std::size_t bytes = 2 * n * sizeof(index_t);
  void* p = mmap(nullptr, bytes, PROT_NONE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  ASSERT_NE(p, MAP_FAILED);
  const std::span<const double> many_x(static_cast<const double*>(p), n);
  const std::span<const index_t> many_c(static_cast<const index_t*>(p), 2 * n);
  // Two vertices and one interval, unreadable as well.
  const std::span<const double> x(static_cast<const double*>(p), 2);
  const std::span<const index_t> c(static_cast<const index_t*>(p), 2);
  ExpectRefused(
      MakeUnstructuredMesh<1>(CellType::kInterval, many_x, c).status(),
      ErrorCode::kShape);
  ExpectRefused(
      MakeUnstructuredMesh<1>(CellType::kInterval, x, many_c).status(),
      ErrorCode::kShape);
  EXPECT_EQ(munmap(p, bytes), 0);
}

TEST(UnstructuredMesh, MovedFromMeshIsEmpty) {
  Result<UnstructuredMesh<2>> m =
      Make<2>(CellType::kTriangle, {0, 0, 1, 0, 0, 1}, {0, 1, 2});
  ASSERT_TRUE(m.ok());
  UnstructuredMesh<2> a = std::move(*m);
  EXPECT_EQ(a.cell_count(), 1);
  UnstructuredMesh<2> b;
  b = std::move(a);
  EXPECT_EQ(b.cell_count(), 1);
  EXPECT_EQ(b.facet_count(), 3);
  // NOLINTBEGIN(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_EQ(a.cell_count(), 0);
  EXPECT_EQ(a.vertex_count(), 0);
  EXPECT_EQ(a.facet_count(), 0);
  EXPECT_EQ(a.edge_count(), 0);
  EXPECT_TRUE(a.BoundaryFacets().empty());
  // NOLINTEND(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  const UnstructuredMesh<3> empty;
  EXPECT_EQ(empty.cell_count(), 0);
  EXPECT_EQ(empty.vertex_count(), 0);
}

}  // namespace
}  // namespace imce
