// SPDX-License-Identifier: Apache-2.0
// imce.kernels.mesh.simplex.mesh_generation: box meshes from tensor grids
// and the distance-function generator. Box cells are written out from the
// definitions (node identifiers axis 0 fastest, Kuhn's six tetrahedra);
// the agreement with the tensor grid uses the grid's own accessors
// (kernels.mesh.grid, an input of the node). Generator bounds come from
// the construction (the quality floor, the cell diameter) and from the
// exact measures of disks, annuli, balls and intervals.
#include "imce/kernels/mesh/mesh_generation.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/tensor_grid.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/mesh/unstructured_mesh.h"
#include "mesh_test_support.h"

namespace imce {
namespace {

using namespace internal_mesh_simplex_test;  // NOLINT(google-build-using-namespace)

GridAxis Axis(const std::vector<double>& nodes,
              MeshBoundary b = MeshBoundary::kBounded) {
  Result<GridAxis> a = MakeAxis(std::span<const double>(nodes), b);
  EXPECT_TRUE(a.ok());
  return std::move(*a);
}

template <std::size_t D>
TensorGrid<D> Grid(std::array<GridAxis, D> axes) {
  Result<TensorGrid<D>> g = MakeTensorGrid<D>(axes);
  EXPECT_TRUE(g.ok());
  return std::move(*g);
}

std::vector<index_t> Cell(const UnstructuredMesh<2>& m, index_t c) {
  std::vector<index_t> v;
  v.reserve(static_cast<std::size_t>(CellVertexCount(m.cell_type())));
  for (int j = 0; j < CellVertexCount(m.cell_type()); ++j) {
    v.push_back(m.CellVertex(c, j));
  }
  return v;
}

TEST(BoxMesh, TrianglesAndQuadrilateralsOfANonUniformGrid) {
  const std::vector<double> x{0, 0.25, 1, 3};
  const std::vector<double> y{-1, 0, 2};
  std::array<GridAxis, 2> axes{Axis(x), Axis(y)};
  const TensorGrid<2> grid = Grid<2>(std::move(axes));
  Result<UnstructuredMesh<2>> t = MakeBoxMesh<2>(grid, CellType::kTriangle);
  Result<UnstructuredMesh<2>> q =
      MakeBoxMesh<2>(grid, CellType::kQuadrilateral);
  ASSERT_TRUE(t.ok() && q.ok());
  ASSERT_EQ(t->vertex_count(), 12);
  ASSERT_EQ(q->vertex_count(), 12);
  for (index_t j = 0; j < 3; ++j) {
    for (index_t i = 0; i < 4; ++i) {
      // Node (i, j) is vertex i + 4 j, at the bits of the grid's nodes.
      EXPECT_EQ(Bits(t->Vertex(i + (4 * j))[0]), Bits(x.at(i)));
      EXPECT_EQ(Bits(t->Vertex(i + (4 * j))[1]), Bits(y.at(j)));
      EXPECT_EQ(Bits(q->Vertex(i + (4 * j))[0]), Bits(x.at(i)));
      EXPECT_EQ(Bits(q->Vertex(i + (4 * j))[1]), Bits(y.at(j)));
    }
  }
  ASSERT_EQ(t->cell_count(), 12);
  ASSERT_EQ(q->cell_count(), 6);
  for (index_t j = 0; j < 2; ++j) {
    for (index_t i = 0; i < 3; ++i) {
      const index_t g = i + (3 * j);
      const index_t n00 = i + (4 * j);
      const index_t n10 = n00 + 1;
      const index_t n01 = n00 + 4;
      const index_t n11 = n00 + 5;
      EXPECT_EQ(Cell(*t, 2 * g), (std::vector<index_t>{n00, n10, n11}));
      EXPECT_EQ(Cell(*t, (2 * g) + 1), (std::vector<index_t>{n00, n11, n01}));
      EXPECT_EQ(Cell(*q, g), (std::vector<index_t>{n00, n10, n11, n01}));
      const double area = (x.at(i + 1) - x.at(i)) * (y.at(j + 1) - y.at(j));
      EXPECT_EQ(q->CellMeasure(g), area);
      EXPECT_EQ(t->CellMeasure(2 * g) + t->CellMeasure((2 * g) + 1), area);
    }
  }
}

TEST(BoxMesh, KuhnTetrahedraAndHexahedraOfTheUnitCube) {
  Result<UnstructuredMesh<3>> t = MakeBoxMesh<3>(
      {0.0, 0.0, 0.0}, {1.0, 1.0, 1.0}, {1, 1, 1}, CellType::kTetrahedron);
  ASSERT_TRUE(t.ok());
  // Node (a, b, c) is a + 2 b + 4 c. Paths for the permutations
  // (012) (021) (102) (120) (201) (210), odd ones with the last two
  // vertices swapped.
  const std::array<std::array<index_t, 4>, 6> kuhn{{{0, 1, 3, 7},
                                                    {0, 1, 7, 5},
                                                    {0, 2, 7, 3},
                                                    {0, 2, 6, 7},
                                                    {0, 4, 5, 7},
                                                    {0, 4, 7, 6}}};
  ASSERT_EQ(t->cell_count(), 6);
  for (index_t c = 0; c < 6; ++c) {
    for (int j = 0; j < 4; ++j) {
      EXPECT_EQ(t->CellVertex(c, j), kuhn.at(c).at(j)) << c;
    }
    EXPECT_EQ(SimplexMeasure<3>(CellCorners(*t, c)), 1.0 / 6.0);
  }
  Result<UnstructuredMesh<3>> h = MakeBoxMesh<3>(
      {0.0, 0.0, 0.0}, {1.0, 1.0, 1.0}, {1, 1, 1}, CellType::kHexahedron);
  ASSERT_TRUE(h.ok());
  const std::array<index_t, 8> hex{0, 1, 3, 2, 4, 5, 7, 6};
  for (int j = 0; j < 8; ++j) {
    EXPECT_EQ(h->CellVertex(0, j), hex.at(j));
  }
  Result<UnstructuredMesh<1>> i =
      MakeBoxMesh<1>({-1.0}, {2.0}, {3}, CellType::kInterval);
  ASSERT_TRUE(i.ok());
  ASSERT_EQ(i->vertex_count(), 4);
  ASSERT_EQ(i->cell_count(), 3);
  for (index_t c = 0; c < 3; ++c) {
    EXPECT_EQ(i->CellVertex(c, 0), c);
    EXPECT_EQ(i->CellVertex(c, 1), c + 1);
  }
  for (index_t v = 0; v < 4; ++v) {
    EXPECT_EQ(i->Vertex(v)[0], -1.0 + static_cast<double>(v));
  }
}

// A non-uniform 3D grid: every vertex has the bits of the grid's node,
// every hexahedron the grid cell's volume, and the hexahedron located at
// interior points is the cell the grid locates.
TEST(BoxMesh, AgreesWithTheTensorGrid) {
  std::array<GridAxis, 3> axes{Axis({0, 0.1, 0.35, 1}), Axis({-2, -1.5, 0}),
                               Axis({1, 1.2, 1.25, 2, 4})};
  const TensorGrid<3> grid = Grid<3>(std::move(axes));
  Result<UnstructuredMesh<3>> h = MakeBoxMesh<3>(grid, CellType::kHexahedron);
  ASSERT_TRUE(h.ok());
  ASSERT_EQ(h->vertex_count(), grid.node_count());
  ASSERT_EQ(h->cell_count(), grid.cell_count());
  for (index_t v = 0; v < h->vertex_count(); ++v) {
    const Result<GridIndex<3>> n = grid.NodeIndex(v);
    ASSERT_TRUE(n.ok());
    const Result<GeometryPoint<3>> p = grid.NodePoint(*n);
    ASSERT_TRUE(p.ok());
    for (std::size_t k = 0; k < 3; ++k) {
      EXPECT_EQ(Bits(h->Vertex(v)[k]), Bits((*p)[k]));
    }
  }
  for (index_t c = 0; c < h->cell_count(); ++c) {
    const Result<double> vol = grid.CellVolume(*grid.CellIndex(c));
    ASSERT_TRUE(vol.ok());
    EXPECT_NEAR(h->CellMeasure(c), *vol, 8 * 0x1p-52 * *vol);
  }
  Lcg rng(11);
  for (int i = 0; i < 200; ++i) {
    const GeometryPoint<3> x{rng.Next(), -2.0 + (2.0 * rng.Next()),
                             1.0 + (3.0 * rng.Next())};
    const Result<GridIndex<3>> g = grid.Locate(x);
    const Result<MeshLocation<3>> m = h->Locate(x);
    ASSERT_TRUE(g.ok() && m.ok());
    EXPECT_EQ(m->cell, *grid.CellId(*g)) << i;
  }
}

TEST(BoxMesh, RefusesPeriodicAxesWrongTypesAndTooManyEntities) {
  std::array<GridAxis, 2> axes{Axis({0, 1, 2}, MeshBoundary::kPeriodic),
                               Axis({0, 1})};
  const TensorGrid<2> periodic = Grid<2>(std::move(axes));
  EXPECT_EQ(MakeBoxMesh<2>(periodic, CellType::kTriangle).status().code(),
            ErrorCode::kInvalidArgument);
  std::array<GridAxis, 2> b{Axis({0, 1}), Axis({0, 1})};
  const TensorGrid<2> plain = Grid<2>(std::move(b));
  EXPECT_EQ(MakeBoxMesh<2>(plain, CellType::kTetrahedron).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeBoxMesh<2>(plain, CellType::kInterval).status().code(),
            ErrorCode::kInvalidArgument);
  // 65537^2 > 2^31 nodes: refused before any allocation.
  std::array<GridAxis, 2> big;
  for (GridAxis& a : big) {
    Result<GridAxis> u = MakeUniformAxis(0.0, 1.0, 65536);
    ASSERT_TRUE(u.ok());
    a = std::move(*u);
  }
  const TensorGrid<2> wide = Grid<2>(std::move(big));
  EXPECT_EQ(MakeBoxMesh<2>(wide, CellType::kQuadrilateral).status().code(),
            ErrorCode::kShape);
  // 1025 x 1025 x 401 nodes fit, 6 * 1024 * 1024 * 400 > 2^31 cells do not.
  std::array<GridAxis, 3> deep;
  const std::array<extent_t, 3> n{1024, 1024, 400};
  for (std::size_t a = 0; a < 3; ++a) {
    Result<GridAxis> u = MakeUniformAxis(0.0, 1.0, n.at(a));
    ASSERT_TRUE(u.ok());
    deep.at(a) = std::move(*u);
  }
  const TensorGrid<3> tall = Grid<3>(std::move(deep));
  EXPECT_EQ(MakeBoxMesh<3>(tall, CellType::kTetrahedron).status().code(),
            ErrorCode::kShape);
  // The bounds form passes on the axis refusals.
  EXPECT_EQ(MakeBoxMesh<2>({0.0, 0.0}, {1.0, 1.0}, {0, 2}, CellType::kTriangle)
                .status()
                .code(),
            ErrorCode::kShape);
  EXPECT_EQ(MakeBoxMesh<2>({1.0, 0.0}, {1.0, 1.0}, {2, 2}, CellType::kTriangle)
                .status()
                .code(),
            ErrorCode::kInvalidArgument);
}

// What every generated mesh satisfies by construction: each cell keeps at
// least a quarter of its background measure h^D / D!, every vertex lies in
// {d <= 1e-12 h} (d convex, so a partial move stays inside), every
// boundary vertex lies within one cell diameter sqrt(D) h of {d = 0} (d a
// signed distance), and the counts are consistent. Returns the measure.
template <std::size_t D, typename F>
double CheckGenerated(F d, double half, extent_t n) {
  GeometryPoint<D> lo{};
  GeometryPoint<D> hi{};
  std::array<extent_t, D> cells{};
  lo.fill(-half);
  hi.fill(half);
  cells.fill(n);
  Result<DistanceMesh<D>> r = MakeDistanceMesh<D>(d, lo, hi, cells);
  EXPECT_TRUE(r.ok()) << r.status().message();
  if (!r.ok()) {
    return 0.0;
  }
  const UnstructuredMesh<D>& m = r->mesh;
  const double h = 2.0 * half / static_cast<double>(n);
  double factorial = 1.0;
  for (std::size_t k = 2; k <= D; ++k) {
    factorial *= static_cast<double>(k);
  }
  const double floor = 0.25 * std::pow(h, static_cast<double>(D)) / factorial;
  double total = 0.0;
  for (index_t c = 0; c < m.cell_count(); ++c) {
    EXPECT_GE(m.CellMeasure(c), floor * (1.0 - 1e-12)) << c;
    total += m.CellMeasure(c);
  }
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    EXPECT_LE(d(m.Vertex(v)), 1e-12 * h);
  }
  std::vector<bool> on(static_cast<std::size_t>(m.vertex_count()), false);
  for (const index_t f : m.BoundaryFacets()) {
    for (int j = 0; j < FacetVertexCount(m.cell_type()); ++j) {
      on[static_cast<std::size_t>(m.FacetVertex(f, j))] = true;
    }
  }
  extent_t count = 0;
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    if (on[static_cast<std::size_t>(v)]) {
      ++count;
      EXPECT_LE(std::fabs(d(m.Vertex(v))),
                std::sqrt(static_cast<double>(D)) * h);
    }
  }
  EXPECT_EQ(r->boundary_vertices, count);
  EXPECT_LE(r->projected_vertices, count);
  return total;
}

double Disk(const GeometryPoint<2>& x) { return std::hypot(x[0], x[1]) - 1.0; }

TEST(DistanceMesh, DiskAreaErrorIsWithinTwoHSquared) {
  double previous = 1.0;
  for (const extent_t n : {20, 40, 80, 160}) {
    const double h = 2.5 / static_cast<double>(n);
    const double err =
        std::fabs(CheckGenerated<2>(Disk, 1.25, n) - std::numbers::pi);
    EXPECT_LE(err, 2.0 * h * h) << n;
    EXPECT_LT(err, previous) << n;
    previous = err;
  }
  // At 160 cells per axis at least 95 % of the boundary vertices are
  // projected onto the circle: counted here from the mesh, the vertices
  // of boundary facets with |d| <= 1e-12 h.
  Result<DistanceMesh<2>> r =
      MakeDistanceMesh<2>(Disk, {-1.25, -1.25}, {1.25, 1.25}, {160, 160});
  ASSERT_TRUE(r.ok());
  const UnstructuredMesh<2>& m = r->mesh;
  const double h = 2.5 / 160.0;
  std::vector<bool> on(static_cast<std::size_t>(m.vertex_count()), false);
  for (const index_t f : m.BoundaryFacets()) {
    for (int j = 0; j < 2; ++j) {
      on[static_cast<std::size_t>(m.FacetVertex(f, j))] = true;
    }
  }
  extent_t boundary = 0;
  extent_t projected = 0;
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    if (on[static_cast<std::size_t>(v)]) {
      ++boundary;
      projected += std::fabs(Disk(m.Vertex(v))) <= 1e-12 * h ? 1 : 0;
    }
  }
  EXPECT_GE(static_cast<double>(r->projected_vertices),
            0.95 * static_cast<double>(r->boundary_vertices));
  EXPECT_EQ(r->boundary_vertices, boundary);
  EXPECT_GE(static_cast<double>(projected),
            0.95 * static_cast<double>(boundary));
  // The generator's own count is not above what the mesh shows.
  EXPECT_LE(r->projected_vertices, projected);
}

TEST(DistanceMesh, AnnulusHasItsTopologyAndArea) {
  // 1/2 <= |x| <= 1: d = | |x| - 3/4 | - 1/4, area 3 pi / 4 (not convex:
  // only the area and topology are checked, with the bounds that need no
  // convexity).
  const auto annulus = [](const GeometryPoint<2>& x) {
    return std::fabs(std::hypot(x[0], x[1]) - 0.75) - 0.25;
  };
  for (const extent_t n : {20, 40, 80, 160}) {
    GeometryPoint<2> lo{-1.25, -1.25};
    GeometryPoint<2> hi{1.25, 1.25};
    Result<DistanceMesh<2>> r = MakeDistanceMesh<2>(annulus, lo, hi, {n, n});
    ASSERT_TRUE(r.ok());
    const UnstructuredMesh<2>& m = r->mesh;
    double total = 0.0;
    for (index_t c = 0; c < m.cell_count(); ++c) {
      total += m.CellMeasure(c);
    }
    const double h = 2.5 / static_cast<double>(n);
    EXPECT_LE(std::fabs(total - (0.75 * std::numbers::pi)), 2.0 * h * h) << n;
    // V - E + C of an annulus is 0.
    EXPECT_EQ(m.vertex_count() - m.edge_count() + m.cell_count(), 0) << n;
  }
}

TEST(DistanceMesh, BallVolumeConverges) {
  const auto ball = [](const GeometryPoint<3>& x) {
    return std::hypot(x[0], x[1], x[2]) - 1.0;
  };
  const double exact = 4.0 * std::numbers::pi / 3.0;
  double previous = exact;
  for (const extent_t n : {8, 16, 32}) {
    const double err = std::fabs(CheckGenerated<3>(ball, 1.25, n) - exact);
    EXPECT_LT(err, previous) << n;
    previous = err;
  }
  // Below 2 % at 32 cells per axis.
  EXPECT_LT(previous, 0.02 * exact);
}

TEST(DistanceMesh, IntervalEndsAreProjected) {
  const auto seg = [](const GeometryPoint<1>& x) {
    return std::fabs(x[0] - 0.3) - 1.0;
  };
  for (const extent_t n : {7, 14, 28}) {
    Result<DistanceMesh<1>> r = MakeDistanceMesh<1>(seg, {-2.0}, {2.0}, {n});
    ASSERT_TRUE(r.ok());
    EXPECT_EQ(r->boundary_vertices, 2);
    EXPECT_EQ(r->projected_vertices, 2);
    const UnstructuredMesh<1>& m = r->mesh;
    const double h = 4.0 / static_cast<double>(n);
    double lo = 1e9;
    double hi = -1e9;
    double total = 0.0;
    for (index_t v = 0; v < m.vertex_count(); ++v) {
      lo = std::fmin(lo, m.Vertex(v)[0]);
      hi = std::fmax(hi, m.Vertex(v)[0]);
    }
    for (index_t c = 0; c < m.cell_count(); ++c) {
      total += m.CellMeasure(c);
    }
    EXPECT_NEAR(lo, -0.7, 1e-12 * h);
    EXPECT_NEAR(hi, 1.3, 1e-12 * h);
    EXPECT_NEAR(total, 2.0, 4e-12 * h);
  }
}

TEST(DistanceMesh, RefusesNonFiniteValuesAndBadDomains) {
  const GeometryPoint<2> lo{-2.0, -2.0};
  const GeometryPoint<2> hi{2.0, 2.0};
  const std::array<extent_t, 2> n{8, 8};
  // Not finite at a background vertex.
  const auto nan_at_origin = [](const GeometryPoint<2>& x) {
    return x[0] == 0.0 && x[1] == 0.0 ? kNaN : Disk(x);
  };
  EXPECT_EQ(MakeDistanceMesh<2>(nan_at_origin, lo, hi, n).status().code(),
            ErrorCode::kNumerical);
  // Finite at the background vertices (multiples of 1/2), not finite
  // elsewhere: the projection's evaluations fail.
  const auto inf_off_lattice = [](const GeometryPoint<2>& x) {
    const bool lattice =
        std::fmod(2.0 * x[0], 1.0) == 0.0 && std::fmod(2.0 * x[1], 1.0) == 0.0;
    return lattice ? Disk(x) : kInf;
  };
  EXPECT_EQ(MakeDistanceMesh<2>(inf_off_lattice, lo, hi, n).status().code(),
            ErrorCode::kNumerical);
  // The domain reaches the box.
  const auto half_plane = [](const GeometryPoint<2>& x) { return x[0]; };
  EXPECT_EQ(MakeDistanceMesh<2>(half_plane, lo, hi, n).status().code(),
            ErrorCode::kInvalidArgument);
  // No background cell inside: a disk of radius 0.1 around a vertex.
  const auto dot = [](const GeometryPoint<2>& x) {
    return std::hypot(x[0], x[1]) - 0.1;
  };
  EXPECT_EQ(MakeDistanceMesh<2>(dot, lo, hi, n).status().code(),
            ErrorCode::kInvalidArgument);
  // The box's refusals pass through.
  EXPECT_EQ(MakeDistanceMesh<2>(Disk, lo, hi, {0, 8}).status().code(),
            ErrorCode::kShape);
}

}  // namespace
}  // namespace imce
