// SPDX-License-Identifier: Apache-2.0
// imce.kernels.mesh.grid.tensor_grid: tensor grids in 1D to 3D. Expected
// values are written from the definitions (dyadic coordinates, so they are
// exact), from UniformMesh (kernels.mesh, an input of the node) and from
// brute-force searches written independently of the code under test.
#include "imce/kernels/mesh/tensor_grid.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/quadrature/rule.h"

namespace imce {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kTiny = std::numeric_limits<double>::denorm_min();

// Numbers outside the numeric domain (docs/OS.md): not finite, or nonzero
// of magnitude outside [2^-500, 2^500].
const std::vector<double>& OutsideDomain() {
  static const std::vector<double> values = {
      kNaN,      kInf,     -kInf,
      0x1p501,   -0x1p501, 0x1p-501,
      -0x1p-501, kTiny,    std::numeric_limits<double>::max()};
  return values;
}

GridAxis Uniform(double a, double b, extent_t n,
                 MeshBoundary boundary = MeshBoundary::kBounded) {
  Result<GridAxis> axis = MakeUniformAxis(a, b, n, boundary);
  EXPECT_TRUE(axis.ok()) << axis.status().message();
  return std::move(*axis);
}

GridAxis Nodes(std::vector<double> x,
               MeshBoundary boundary = MeshBoundary::kBounded) {
  Result<GridAxis> axis = MakeAxis(std::span<const double>(x), boundary);
  EXPECT_TRUE(axis.ok()) << axis.status().message();
  return std::move(*axis);
}

template <std::size_t Dim>
TensorGrid<Dim> Grid(std::array<GridAxis, Dim> axes) {
  Result<TensorGrid<Dim>> grid = MakeTensorGrid<Dim>(axes);
  EXPECT_TRUE(grid.ok()) << grid.status().message();
  return std::move(*grid);
}

// --- Axes -------------------------------------------------------------

TEST(GridAxis, UniformNodesFromTheDefinition) {
  const GridAxis a = Uniform(0.0, 1.0, 4);
  ASSERT_EQ(a.cells(), 4);
  EXPECT_EQ(a.nodes(), 5);
  EXPECT_TRUE(a.uniform());
  EXPECT_FALSE(a.periodic());
  const double x[] = {0.0, 0.25, 0.5, 0.75, 1.0};
  for (index_t i = 0; i <= 4; ++i) {
    EXPECT_EQ(a.Node(i), x[i]);
  }
  for (index_t i = 0; i < 4; ++i) {
    EXPECT_EQ(a.Width(i), 0.25);
    EXPECT_EQ(a.Centre(i), 0.125 + (0.25 * static_cast<double>(i)));
  }
  const GridAxis b = Uniform(-1.0, 2.0, 3, MeshBoundary::kPeriodic);
  EXPECT_TRUE(b.periodic());
  EXPECT_EQ(b.nodes(), 3);
  EXPECT_EQ(b.Node(0), -1.0);
  EXPECT_EQ(b.Node(1), 0.0);
  EXPECT_EQ(b.Node(2), 1.0);
  EXPECT_EQ(b.Node(3), 2.0);
  EXPECT_EQ(b.lower(), -1.0);
  EXPECT_EQ(b.upper(), 2.0);
}

TEST(GridAxis, NonUniformNodesWidthsAndCentres) {
  const GridAxis a = Nodes({0.0, 0.25, 1.0, 3.0});
  EXPECT_FALSE(a.uniform());
  ASSERT_EQ(a.cells(), 3);
  EXPECT_EQ(a.Width(0), 0.25);
  EXPECT_EQ(a.Width(1), 0.75);
  EXPECT_EQ(a.Width(2), 2.0);
  EXPECT_EQ(a.Centre(0), 0.125);
  EXPECT_EQ(a.Centre(1), 0.625);
  EXPECT_EQ(a.Centre(2), 2.0);
}

// The 1D mesh is the same interface: a UniformMesh converts exactly, and
// MakeUniformAxis() computes the nodes UniformMesh computes.
TEST(GridAxis, UniformMeshIsTheSameInterface) {
  struct Case {
    double a, b;
    extent_t n;
    MeshBoundary boundary;
  };
  const Case cases[] = {{0.0, 1.0, 10, MeshBoundary::kBounded},
                        {0.1, 0.7, 7, MeshBoundary::kBounded},
                        {-3.3, 1e3, 33, MeshBoundary::kPeriodic},
                        {1.0, 1.0 + 0x1p-40, 5, MeshBoundary::kPeriodic},
                        {-2.0, 5.0, 1, MeshBoundary::kBounded}};
  for (const Case& c : cases) {
    const Result<UniformMesh> mesh = MakeUniformMesh(c.a, c.b, c.n, c.boundary);
    ASSERT_TRUE(mesh.ok());
    const Result<GridAxis> converted = MakeAxis(*mesh);
    ASSERT_TRUE(converted.ok());
    const GridAxis direct = Uniform(c.a, c.b, c.n, c.boundary);
    for (const GridAxis* axis : {&*converted, &direct}) {
      EXPECT_TRUE(axis->uniform());
      EXPECT_EQ(axis->cells(), mesh->cells());
      EXPECT_EQ(axis->nodes(), mesh->nodes());
      EXPECT_EQ(axis->periodic(), mesh->periodic());
      for (index_t i = 0; i <= c.n; ++i) {
        EXPECT_EQ(axis->Node(i), mesh->Node(i)) << i;
      }
      for (index_t i = 0; i < c.n; ++i) {
        // Both are the cell's midpoint up to rounding.
        const double scale = std::fmax(std::fabs(c.a), std::fabs(c.b));
        EXPECT_LE(std::fabs(axis->Centre(i) - mesh->Centre(i)),
                  4.0 * 0x1p-52 * scale);
      }
      for (index_t i = -3 * c.n; i <= 3 * c.n; ++i) {
        const Result<index_t> ours = axis->Cell(i);
        const Result<index_t> theirs = mesh->Cell(i);
        ASSERT_EQ(ours.ok(), theirs.ok()) << i;
        if (ours.ok()) {
          EXPECT_EQ(*ours, *theirs);
        } else {
          EXPECT_EQ(ours.status().code(), ErrorCode::kIndex);
        }
      }
      std::vector<double> points;
      for (index_t i = 0; i <= c.n; ++i) {
        const double x = mesh->Node(i);
        points.push_back(x);
        points.push_back(std::nextafter(x, -kInf));
        points.push_back(std::nextafter(x, kInf));
        if (i < c.n) {
          points.push_back(mesh->Centre(i));
        }
      }
      for (const double x : points) {
        if (x != 0.0 && (std::fabs(x) < 0x1p-500 || std::fabs(x) > 0x1p500)) {
          // Outside the numeric domain (next to a node at 0): refused by the
          // grid by design, checked in LocateOnANonUniformAxis.
          continue;
        }
        const Result<index_t> ours = axis->Locate(x);
        const Result<index_t> theirs = mesh->Locate(x);
        ASSERT_EQ(ours.ok(), theirs.ok()) << x;
        if (ours.ok()) {
          EXPECT_EQ(*ours, *theirs) << x;
        } else {
          EXPECT_EQ(ours.status().code(), theirs.status().code());
        }
      }
    }
    const Result<TensorGrid<1>> grid = MakeTensorGrid(*mesh);
    ASSERT_TRUE(grid.ok());
    EXPECT_EQ(grid->cell_count(), mesh->cells());
    EXPECT_EQ(grid->node_count(), mesh->nodes());
    EXPECT_EQ(grid->axis(0).Node(c.n), mesh->Node(c.n));
  }
}

TEST(GridAxis, UniformRefusals) {
  for (const double x : OutsideDomain()) {
    for (const auto& [a, b] : {std::pair{x, 1.0}, std::pair{-1.0, x}}) {
      const Result<GridAxis> axis = MakeUniformAxis(a, b, 4);
      ASSERT_FALSE(axis.ok()) << a << " " << b;
      EXPECT_EQ(axis.status().code(), ErrorCode::kInvalidArgument);
    }
  }
  EXPECT_EQ(MakeUniformAxis(1.0, 1.0, 4).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeUniformAxis(2.0, 1.0, 4).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(MakeUniformAxis(0.0, 1.0, 0).status().code(), ErrorCode::kShape);
  EXPECT_EQ(MakeUniformAxis(0.0, 1.0, -1).status().code(), ErrorCode::kShape);
  EXPECT_EQ(MakeUniformAxis(0.0, 1.0, kMaxGridAxisCells + 1).status().code(),
            ErrorCode::kShape);
  // Four cells in [1, 1 + 2^-52] would need nodes between two neighbours.
  EXPECT_EQ(MakeUniformAxis(1.0, 1.0 + 0x1p-52, 4).status().code(),
            ErrorCode::kInvalidArgument);
  // The domain ends are accepted.
  EXPECT_TRUE(MakeUniformAxis(-0x1p500, 0x1p500, 2).ok());
  EXPECT_TRUE(MakeUniformAxis(0.0, 0x1p-500, 1).ok());
  EXPECT_TRUE(MakeUniformAxis(-0x1p-500, 0.0, 1).ok());
}

TEST(GridAxis, NodeListRefusals) {
  const auto code = [](std::vector<double> x) {
    return MakeAxis(std::span<const double>(x)).status().code();
  };
  EXPECT_EQ(code({}), ErrorCode::kShape);
  EXPECT_EQ(code({1.0}), ErrorCode::kShape);
  EXPECT_EQ(code({0.0, 0.0, 1.0}), ErrorCode::kInvalidArgument);
  EXPECT_EQ(code({0.0, 2.0, 1.0}), ErrorCode::kInvalidArgument);
  EXPECT_EQ(code({1.0, 0.0}), ErrorCode::kInvalidArgument);
  EXPECT_EQ(code({0.0, kNaN, 1.0}), ErrorCode::kInvalidArgument);
  EXPECT_EQ(code({0.0, kInf}), ErrorCode::kInvalidArgument);
  EXPECT_EQ(code({-kInf, 0.0}), ErrorCode::kInvalidArgument);
  EXPECT_EQ(code({0.0, 1.0}), ErrorCode::kOk);
}

TEST(GridAxis, LocateOnANonUniformAxis) {
  const GridAxis a = Nodes({0.0, 0.25, 1.0, 3.0});
  const GridAxis p = Nodes({0.0, 0.25, 1.0, 3.0}, MeshBoundary::kPeriodic);
  const std::pair<double, index_t> cases[] = {
      {0.0, 0},  {-0.0, 0}, {0.125, 0}, {std::nextafter(0.25, 0.0), 0},
      {0.25, 1}, {0.5, 1},  {1.0, 2},   {2.5, 2}};
  for (const auto& [x, c] : cases) {
    EXPECT_EQ(*a.Locate(x), c) << x;
    EXPECT_EQ(*p.Locate(x), c) << x;
  }
  EXPECT_EQ(*a.Locate(3.0), 2);
  EXPECT_EQ(*p.Locate(3.0), 0);
  for (const double x : {-0.5, -0x1p-400, 3.5}) {
    EXPECT_EQ(a.Locate(x).status().code(), ErrorCode::kIndex) << x;
    EXPECT_EQ(p.Locate(x).status().code(), ErrorCode::kIndex) << x;
  }
  // 2^-501 lies in [0, 3] but outside the numeric domain.
  for (const double x : OutsideDomain()) {
    EXPECT_EQ(a.Locate(x).status().code(), ErrorCode::kInvalidArgument) << x;
  }
}

// Bisection against a linear scan written from the definition.
TEST(GridAxis, LocateAgreesWithALinearScan) {
  std::vector<double> x = {-1.0};
  for (int i = 1; i <= 40; ++i) {
    x.push_back(x.back() + (0.01 * (1 + (i * 7) % 13)));
  }
  const GridAxis a = Nodes(x);
  for (int k = 0; k <= 2000; ++k) {
    const double t = x.front() + ((x.back() - x.front()) * k / 2000.0);
    index_t expected = -1;
    for (std::size_t i = 0; i + 1 < x.size(); ++i) {
      if (x[i] <= t && t < x[i + 1]) {
        expected = static_cast<index_t>(i);
      }
    }
    if (t == x.back()) {
      expected = static_cast<index_t>(x.size()) - 2;
    }
    EXPECT_EQ(*a.Locate(t), expected) << t;
  }
}

// --- Grids: counts, numbering, geometry --------------------------------

TEST(TensorGrid, CountsAndNumberingIn3D) {
  const TensorGrid<3> g = Grid<3>(
      {Uniform(0.0, 1.0, 2), Uniform(0.0, 1.0, 3, MeshBoundary::kPeriodic),
       Uniform(0.0, 1.0, 4)});
  EXPECT_EQ(g.dimension(), 3U);
  EXPECT_EQ(g.cell_count(), 24);
  EXPECT_EQ(g.node_count(), 3 * 3 * 5);
  EXPECT_EQ(g.cell_extents(), (GridIndex<3>{2, 3, 4}));
  EXPECT_EQ(g.node_extents(), (GridIndex<3>{3, 3, 5}));
  // Axis 0 fastest: c0 + N0 (c1 + N1 c2).
  EXPECT_EQ(*g.CellId({1, 2, 3}), 1 + (2 * (2 + (3 * 3))));
  EXPECT_EQ(*g.NodeId({2, 1, 4}), 2 + (3 * (1 + (3 * 4))));
  index_t expected = 0;
  for (index_t c2 = 0; c2 < 4; ++c2) {
    for (index_t c1 = 0; c1 < 3; ++c1) {
      for (index_t c0 = 0; c0 < 2; ++c0) {
        EXPECT_EQ(*g.CellId({c0, c1, c2}), expected);
        EXPECT_EQ(*g.CellIndex(expected), (GridIndex<3>{c0, c1, c2}));
        ++expected;
      }
    }
  }
  for (index_t id = 0; id < g.node_count(); ++id) {
    EXPECT_EQ(*g.NodeId(*g.NodeIndex(id)), id);
  }
  EXPECT_EQ(g.CellIndex(-1).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(g.CellIndex(24).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(g.NodeIndex(45).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(g.CellId({2, 0, 0}).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(g.CellId({0, -1, 0}).status().code(), ErrorCode::kIndex);
  // The periodic axis has 3 distinct nodes.
  EXPECT_EQ(g.NodeId({0, 3, 0}).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(g.NodePoint({0, 3, 0}).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(g.CellCentre({0, 0, 4}).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(g.CellVolume({0, 0, 4}).status().code(), ErrorCode::kIndex);
}

TEST(TensorGrid, OneTwoAndThreeDimensionsShareTheInterface) {
  const TensorGrid<1> g1 = Grid<1>({Nodes({0.0, 0.5, 2.0})});
  EXPECT_EQ(g1.cell_count(), 2);
  EXPECT_EQ(*g1.CellVolume({1}), 1.5);
  EXPECT_EQ((*g1.CellCentre({1}))[0], 1.25);
  const TensorGrid<2> g2 =
      Grid<2>({Nodes({0.0, 0.5, 2.0}), Nodes({-1.0, 0.0, 0.25})});
  EXPECT_EQ(g2.cell_count(), 4);
  EXPECT_EQ(*g2.CellVolume({1, 0}), 1.5);
  EXPECT_EQ(*g2.CellVolume({1, 1}), 0.375);
  EXPECT_EQ(*g2.CellCentre({0, 1}), (GeometryPoint<2>{0.25, 0.125}));
  EXPECT_EQ(*g2.CellWidths({0, 1}), (GeometryPoint<2>{0.5, 0.25}));
  EXPECT_EQ(*g2.NodePoint({2, 0}), (GeometryPoint<2>{2.0, -1.0}));
  const TensorGrid<3> g3 = Grid<3>(
      {Nodes({0.0, 0.5, 2.0}), Nodes({-1.0, 0.0, 0.25}), Nodes({4.0, 8.0})});
  EXPECT_EQ(*g3.CellVolume({1, 1, 0}), 1.5);
  EXPECT_EQ(*g3.NodePoint({1, 2, 1}), (GeometryPoint<3>{0.5, 0.25, 8.0}));
  // The volumes add up to the box, exactly for these dyadic widths.
  double total = 0.0;
  for (index_t id = 0; id < g3.cell_count(); ++id) {
    total += *g3.CellVolume(*g3.CellIndex(id));
  }
  EXPECT_EQ(total, 2.0 * 1.25 * 4.0);
}

TEST(TensorGrid, GridRefusals) {
  std::array<GridAxis, 2> axes{Uniform(0.0, 1.0, 2), GridAxis()};
  const Result<TensorGrid<2>> empty = MakeTensorGrid<2>(axes);
  EXPECT_EQ(empty.status().code(), ErrorCode::kShape);
  EXPECT_EQ(axes[0].cells(), 2);  // unchanged on failure
  // (2^14 + 1)^3 > 2^40 nodes.
  constexpr extent_t kBig = extent_t{1} << 14;
  std::array<GridAxis, 3> big{Uniform(0.0, 1.0, kBig), Uniform(0.0, 1.0, kBig),
                              Uniform(0.0, 1.0, kBig)};
  EXPECT_EQ(MakeTensorGrid<3>(big).status().code(), ErrorCode::kShape);
  EXPECT_EQ(big[2].cells(), kBig);
  // (2^20 - 1 + 1)^2 = 2^40 nodes is the limit, accepted.
  constexpr extent_t kEdge = (extent_t{1} << 20) - 1;
  std::array<GridAxis, 2> edge{Uniform(0.0, 1.0, kEdge),
                               Uniform(0.0, 1.0, kEdge)};
  const Result<TensorGrid<2>> limit = MakeTensorGrid<2>(edge);
  ASSERT_TRUE(limit.ok());
  EXPECT_EQ(limit->node_count(), extent_t{1} << 40);
  EXPECT_EQ(edge[0].cells(), 0);  // moved into the grid
}

// --- Neighbours, faces and normals -------------------------------------

TEST(TensorGrid, OutwardNormals) {
  EXPECT_EQ(OutwardNormal<1>({0, GridSide::kLower}), (GeometryPoint<1>{-1.0}));
  EXPECT_EQ(OutwardNormal<2>({1, GridSide::kUpper}),
            (GeometryPoint<2>{0.0, 1.0}));
  EXPECT_EQ(OutwardNormal<3>({2, GridSide::kLower}),
            (GeometryPoint<3>{0.0, 0.0, -1.0}));
  EXPECT_EQ(OutwardNormal<3>({0, GridSide::kUpper}),
            (GeometryPoint<3>{1.0, 0.0, 0.0}));
  EXPECT_EQ((GridBoundaryPart{2, GridSide::kUpper}.id()), 5U);
  EXPECT_EQ((GridBoundaryPart{0, GridSide::kLower}.id()), 0U);
}

TEST(TensorGrid, NeighboursBoundedAndPeriodic) {
  // Axis 0 bounded with 3 cells, axis 1 periodic with 2.
  const TensorGrid<2> g = Grid<2>(
      {Uniform(0.0, 3.0, 3), Uniform(0.0, 2.0, 2, MeshBoundary::kPeriodic)});
  auto n = *g.Neighbour({1, 0}, 0, GridSide::kUpper);
  EXPECT_FALSE(n.boundary);
  EXPECT_EQ(n.cell, (GridIndex<2>{2, 0}));
  n = *g.Neighbour({1, 0}, 0, GridSide::kLower);
  EXPECT_EQ(n.cell, (GridIndex<2>{0, 0}));
  n = *g.Neighbour({0, 1}, 0, GridSide::kLower);
  EXPECT_TRUE(n.boundary);
  EXPECT_EQ(n.part, (GridBoundaryPart{0, GridSide::kLower}));
  EXPECT_EQ(n.cell, (GridIndex<2>{0, 1}));
  n = *g.Neighbour({2, 1}, 0, GridSide::kUpper);
  EXPECT_TRUE(n.boundary);
  EXPECT_EQ(n.part, (GridBoundaryPart{0, GridSide::kUpper}));
  // Periodic: cell 0 and cell 1 are neighbours on both sides.
  n = *g.Neighbour({2, 0}, 1, GridSide::kLower);
  EXPECT_FALSE(n.boundary);
  EXPECT_EQ(n.cell, (GridIndex<2>{2, 1}));
  n = *g.Neighbour({2, 1}, 1, GridSide::kUpper);
  EXPECT_EQ(n.cell, (GridIndex<2>{2, 0}));
  // A periodic axis of one cell is its own neighbour.
  const TensorGrid<1> one =
      Grid<1>({Uniform(0.0, 1.0, 1, MeshBoundary::kPeriodic)});
  const auto self = *one.Neighbour({0}, 0, GridSide::kUpper);
  EXPECT_FALSE(self.boundary);
  EXPECT_EQ(self.cell, (GridIndex<1>{0}));
  EXPECT_EQ(g.Neighbour({3, 0}, 0, GridSide::kLower).status().code(),
            ErrorCode::kIndex);
  EXPECT_EQ(g.Neighbour({0, 0}, 2, GridSide::kLower).status().code(),
            ErrorCode::kIndex);
}

TEST(TensorGrid, FacesFromTheDefinition) {
  // x nodes 0, 1, 3 (bounded); y nodes 0, 0.5, 2 (periodic, 2 cells).
  const TensorGrid<2> g =
      Grid<2>({Nodes({0.0, 1.0, 3.0}),
               Nodes({0.0, 0.5, 2.0}, MeshBoundary::kPeriodic)});
  EXPECT_EQ(g.face_extents(0), (GridIndex<2>{3, 2}));
  EXPECT_EQ(g.face_extents(1), (GridIndex<2>{2, 2}));
  EXPECT_EQ(g.face_count(0), 6);
  EXPECT_EQ(g.face_count(1), 4);
  // Interior x-face at x = 1, second y-cell [0.5, 2].
  GridFace<2> f = *g.Face(0, {1, 1});
  EXPECT_EQ(f.centre, (GeometryPoint<2>{1.0, 1.25}));
  EXPECT_EQ(f.area, 1.5);
  EXPECT_EQ(f.normal, (GeometryPoint<2>{1.0, 0.0}));
  EXPECT_TRUE(f.has_lower && f.has_upper);
  EXPECT_FALSE(f.boundary);
  EXPECT_EQ(f.lower, (GridIndex<2>{0, 1}));
  EXPECT_EQ(f.upper, (GridIndex<2>{1, 1}));
  // Boundary x-faces.
  f = *g.Face(0, {0, 0});
  EXPECT_TRUE(f.boundary);
  EXPECT_FALSE(f.has_lower);
  EXPECT_EQ(f.part, (GridBoundaryPart{0, GridSide::kLower}));
  EXPECT_EQ(f.upper, (GridIndex<2>{0, 0}));
  EXPECT_EQ(f.lower, (GridIndex<2>{0, 0}));
  EXPECT_EQ(f.area, 0.5);
  f = *g.Face(0, {2, 1});
  EXPECT_TRUE(f.boundary);
  EXPECT_FALSE(f.has_upper);
  EXPECT_EQ(f.part, (GridBoundaryPart{0, GridSide::kUpper}));
  EXPECT_EQ(f.lower, (GridIndex<2>{1, 1}));
  EXPECT_EQ(f.centre, (GeometryPoint<2>{3.0, 1.25}));
  // Periodic y-face 0 joins y-cell 1 (below) to y-cell 0 (above).
  f = *g.Face(1, {1, 0});
  EXPECT_FALSE(f.boundary);
  EXPECT_EQ(f.lower, (GridIndex<2>{1, 1}));
  EXPECT_EQ(f.upper, (GridIndex<2>{1, 0}));
  EXPECT_EQ(f.centre, (GeometryPoint<2>{2.0, 0.0}));
  EXPECT_EQ(f.area, 2.0);
  EXPECT_EQ(f.normal, (GeometryPoint<2>{0.0, 1.0}));
  EXPECT_EQ(g.Face(0, {3, 0}).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(g.Face(1, {0, 2}).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(g.Face(2, {0, 0}).status().code(), ErrorCode::kIndex);
  // A face in 1D is a point of measure 1.
  const TensorGrid<1> g1 = Grid<1>({Nodes({0.0, 2.0})});
  EXPECT_EQ(g1.Face(0, {1})->area, 1.0);
}

// Every face of every cell: Neighbour() and Face() agree, each cell's
// outward area vectors sum to zero, and the boundary faces cover the box's
// sides (areas from the definition).
TEST(TensorGrid, FacesAndNeighboursAgreeIn3D) {
  const TensorGrid<3> g =
      Grid<3>({Nodes({0.0, 0.5, 2.0}),
               Nodes({-1.0, 0.0, 0.25, 1.0}, MeshBoundary::kPeriodic),
               Nodes({0.0, 4.0})});
  std::array<double, 6> boundary_area{};
  for (std::size_t a = 0; a < 3; ++a) {
    for (index_t id = 0; id < g.face_count(a); ++id) {
      const GridIndex<3> fi = *TensorGrid<3>::Index(id, g.face_extents(a));
      const GridFace<3> f = *g.Face(a, fi);
      if (f.boundary) {
        boundary_area[f.part.id()] += f.area;
        continue;
      }
      const auto up = *g.Neighbour(f.lower, a, GridSide::kUpper);
      const auto down = *g.Neighbour(f.upper, a, GridSide::kLower);
      EXPECT_EQ(up.cell, f.upper);
      EXPECT_EQ(down.cell, f.lower);
    }
  }
  EXPECT_EQ(boundary_area[0], 2.0 * 4.0);  // x = 0: y-length 2, z-length 4
  EXPECT_EQ(boundary_area[1], 2.0 * 4.0);
  EXPECT_EQ(boundary_area[2], 0.0);  // periodic y has no boundary
  EXPECT_EQ(boundary_area[3], 0.0);
  EXPECT_EQ(boundary_area[4], 2.0 * 2.0);  // z = 0: x-length 2, y-length 2
  EXPECT_EQ(boundary_area[5], 2.0 * 2.0);
  for (index_t id = 0; id < g.cell_count(); ++id) {
    const GridIndex<3> c = *g.CellIndex(id);
    GeometryPoint<3> closure{};
    for (std::size_t a = 0; a < 3; ++a) {
      for (const GridSide side : {GridSide::kLower, GridSide::kUpper}) {
        // The lower face of cell c is face c; the upper one is face c + 1,
        // modulo N on a periodic axis.
        GridIndex<3> fi = c;
        if (side == GridSide::kUpper) {
          fi[a] =
              g.axis(a).periodic() ? (c[a] + 1) % g.axis(a).cells() : c[a] + 1;
        }
        const GridFace<3> f = *g.Face(a, fi);
        const double sign = side == GridSide::kUpper ? 1.0 : -1.0;
        for (std::size_t b = 0; b < 3; ++b) {
          closure[b] += sign * f.area * f.normal[b];
        }
      }
    }
    EXPECT_EQ(closure, (GeometryPoint<3>{0.0, 0.0, 0.0})) << id;
  }
}

// --- Refinement ---------------------------------------------------------

TEST(TensorGrid, RefinementKeepsCoarseNodes) {
  const TensorGrid<2> coarse =
      Grid<2>({Nodes({0.0, 1.0, 3.0}),
               Nodes({0.0, 0.5, 2.0}, MeshBoundary::kPeriodic)});
  const Result<TensorGrid<2>> fine = Refine<2>(coarse, {2, 4});
  ASSERT_TRUE(fine.ok());
  EXPECT_EQ(fine->cell_extents(), (GridIndex<2>{4, 8}));
  EXPECT_TRUE(fine->axis(1).periodic());
  EXPECT_FALSE(fine->axis(0).periodic());
  const double x[] = {0.0, 0.5, 1.0, 2.0, 3.0};
  for (index_t i = 0; i <= 4; ++i) {
    EXPECT_EQ(fine->axis(0).Node(i), x[i]);
  }
  const double y[] = {0.0, 0.125, 0.25, 0.375, 0.5, 0.875, 1.25, 1.625, 2.0};
  for (index_t i = 0; i <= 8; ++i) {
    EXPECT_EQ(fine->axis(1).Node(i), y[i]);
  }
  // Every fine cell lies in its parent and the fine volumes add up.
  std::vector<double> sum(static_cast<std::size_t>(coarse.cell_count()), 0.0);
  for (index_t id = 0; id < fine->cell_count(); ++id) {
    const GridIndex<2> c = *fine->CellIndex(id);
    const GridIndex<2> p = *ParentCell<2>(c, {2, 4});
    for (std::size_t a = 0; a < 2; ++a) {
      EXPECT_GE(fine->axis(a).Node(c[a]), coarse.axis(a).Node(p[a]));
      EXPECT_LE(fine->axis(a).Node(c[a] + 1), coarse.axis(a).Node(p[a] + 1));
    }
    sum[static_cast<std::size_t>(*coarse.CellId(p))] += *fine->CellVolume(c);
  }
  for (index_t id = 0; id < coarse.cell_count(); ++id) {
    EXPECT_EQ(sum[static_cast<std::size_t>(id)],
              *coarse.CellVolume(*coarse.CellIndex(id)));
  }
}

TEST(TensorGrid, RefinementOfANonDyadicAxis) {
  const TensorGrid<1> coarse = Grid<1>({Uniform(0.1, 0.7, 3)});
  const TensorGrid<1> fine = std::move(*Refine<1>(coarse, {3}));
  for (index_t i = 0; i <= 3; ++i) {
    EXPECT_EQ(fine.axis(0).Node(3 * i), coarse.axis(0).Node(i));
  }
  for (index_t i = 0; i < 9; ++i) {
    // Each fine width is a third of its parent's, to rounding.
    const double parent = coarse.axis(0).Width(i / 3);
    EXPECT_NEAR(fine.axis(0).Width(i), parent / 3.0, 4.0 * 0x1p-52);
  }
  EXPECT_FALSE(fine.axis(0).uniform());
  EXPECT_TRUE(Refine<1>(coarse, {1})->axis(0).uniform());
}

TEST(TensorGrid, RefinementRefusals) {
  const TensorGrid<2> g =
      Grid<2>({Uniform(0.0, 1.0, 2), Uniform(1.0, 1.0 + 0x1p-50, 2)});
  EXPECT_EQ(Refine<2>(g, {0, 1}).status().code(), ErrorCode::kShape);
  EXPECT_EQ(Refine<2>(g, {1, -2}).status().code(), ErrorCode::kShape);
  EXPECT_EQ(Refine<2>(g, {kMaxGridAxisCells, 1}).status().code(),
            ErrorCode::kShape);
  // [1, 1 + 2^-50] in 2 cells of 2^-51; halving them twice more is too fine.
  EXPECT_EQ(Refine<2>(g, {1, 4}).status().code(), ErrorCode::kInvalidArgument);
  EXPECT_TRUE(Refine<2>(g, {1, 2}).ok());
  EXPECT_EQ(ParentCell<2>({-1, 0}, {1, 1}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(ParentCell<2>({0, 0}, {1, 0}).status().code(),
            ErrorCode::kInvalidArgument);
}

// --- Graphs -------------------------------------------------------------

std::vector<index_t> Row(const GridGraph& g, index_t v) {
  const auto off = g.offsets.view();
  const auto adj = g.adjacent.view();
  std::vector<index_t> row;
  for (index_t k = off(v); k < off(v + 1); ++k) {
    row.push_back(adj(k));
  }
  return row;
}

TEST(TensorGrid, CellGraphsIn1D) {
  const TensorGrid<1> b = Grid<1>({Uniform(0.0, 1.0, 4)});
  const GridGraph gb = std::move(*CellGraph(b));
  ASSERT_EQ(gb.offsets.size(), 5);
  EXPECT_EQ(Row(gb, 0), (std::vector<index_t>{1}));
  EXPECT_EQ(Row(gb, 1), (std::vector<index_t>{0, 2}));
  EXPECT_EQ(Row(gb, 3), (std::vector<index_t>{2}));
  EXPECT_EQ(gb.adjacent.size(), 6);
  const auto periodic = [](extent_t n) {
    return Grid<1>({Uniform(0.0, 1.0, n, MeshBoundary::kPeriodic)});
  };
  EXPECT_EQ(Row(*CellGraph(periodic(1)), 0), (std::vector<index_t>{}));
  EXPECT_EQ(Row(*CellGraph(periodic(2)), 0), (std::vector<index_t>{1}));
  EXPECT_EQ(Row(*CellGraph(periodic(2)), 1), (std::vector<index_t>{0}));
  EXPECT_EQ(Row(*CellGraph(periodic(3)), 0), (std::vector<index_t>{1, 2}));
  EXPECT_EQ(Row(*CellGraph(periodic(5)), 4), (std::vector<index_t>{0, 3}));
}

TEST(TensorGrid, NodeGraphIn2D) {
  // 2 x 1 bounded cells: nodes 3 x 2, ids i + 3 j.
  const TensorGrid<2> g = Grid<2>({Uniform(0.0, 2.0, 2), Uniform(0.0, 1.0, 1)});
  const GridGraph n = std::move(*NodeGraph(g));
  ASSERT_EQ(n.offsets.size(), 7);
  EXPECT_EQ(Row(n, 0), (std::vector<index_t>{1, 3}));
  EXPECT_EQ(Row(n, 1), (std::vector<index_t>{0, 2, 4}));
  EXPECT_EQ(Row(n, 2), (std::vector<index_t>{1, 5}));
  EXPECT_EQ(Row(n, 4), (std::vector<index_t>{1, 3, 5}));
  EXPECT_EQ(n.adjacent.size(), 14);  // 7 edges, both directions
  // The periodic y-axis of one cell has one distinct node row.
  const TensorGrid<2> p = Grid<2>(
      {Uniform(0.0, 2.0, 2), Uniform(0.0, 1.0, 1, MeshBoundary::kPeriodic)});
  const GridGraph np = std::move(*NodeGraph(p));
  ASSERT_EQ(np.offsets.size(), 4);
  EXPECT_EQ(Row(np, 1), (std::vector<index_t>{0, 2}));
}

// A brute-force definition: two cells share a face when their boxes meet
// in a set of dimension D - 1, i.e. they coincide along every axis but one,
// where their intervals touch (also across the period).
TEST(TensorGrid, CellGraphMatchesBoxContactIn3D) {
  const TensorGrid<3> g = Grid<3>(
      {Uniform(0.0, 3.0, 3, MeshBoundary::kPeriodic), Uniform(0.0, 1.0, 1),
       Uniform(0.0, 2.0, 2, MeshBoundary::kPeriodic)});
  const GridGraph graph = std::move(*CellGraph(g));
  for (index_t u = 0; u < g.cell_count(); ++u) {
    std::vector<index_t> expected;
    const GridIndex<3> cu = *g.CellIndex(u);
    for (index_t v = 0; v < g.cell_count(); ++v) {
      if (v == u) {
        continue;
      }
      const GridIndex<3> cv = *g.CellIndex(v);
      int touching = 0;
      int equal = 0;
      for (std::size_t a = 0; a < 3; ++a) {
        const GridAxis& ax = g.axis(a);
        const double lu = ax.Node(cu[a]);
        const double hu = ax.Node(cu[a] + 1);
        const double lv = ax.Node(cv[a]);
        const double hv = ax.Node(cv[a] + 1);
        const double period = ax.upper() - ax.lower();
        const bool touch =
            hu == lv || hv == lu ||
            (ax.periodic() && (hu - period == lv || hv - period == lu));
        if (cu[a] == cv[a]) {
          ++equal;
        } else if (touch) {
          ++touching;
        }
      }
      if (equal == 2 && touching == 1) {
        expected.push_back(v);
      }
    }
    EXPECT_EQ(Row(graph, u), expected) << u;
  }
}

// --- Sampling -----------------------------------------------------------

Array<double, 1> Vector(extent_t n) {
  return std::move(*CreateArray<double>(MemorySpace::kHost, *MakeExtents(n)));
}

TEST(TensorGrid, NodeAndCellSamples) {
  const TensorGrid<3> g = Grid<3>(
      {Nodes({0.0, 0.5, 2.0}), Uniform(-1.0, 1.0, 2, MeshBoundary::kPeriodic),
       Nodes({4.0, 8.0})});
  const auto f = [](const GeometryPoint<3>& p) noexcept {
    return p[0] + (2.0 * p[1]) + (4.0 * p[2]);
  };
  Array<double, 1> nodes = Vector(g.node_count());
  ASSERT_TRUE(SampleNodes(g, f, nodes.view()).ok());
  // Node (i, j, k): x in {0, 0.5, 2}, y in {-1, 0}, z in {4, 8}.
  const double x[] = {0.0, 0.5, 2.0};
  const double y[] = {-1.0, 0.0};
  const double z[] = {4.0, 8.0};
  for (index_t k = 0; k < 2; ++k) {
    for (index_t j = 0; j < 2; ++j) {
      for (index_t i = 0; i < 3; ++i) {
        EXPECT_EQ(nodes.view()(i + (3 * (j + (2 * k)))),
                  x[i] + (2.0 * y[j]) + (4.0 * z[k]));
      }
    }
  }
  Array<double, 1> cells = Vector(g.cell_count());
  ASSERT_TRUE(SampleCells(g, f, cells.view()).ok());
  const double cx[] = {0.25, 1.25};
  const double cy[] = {-0.5, 0.5};
  for (index_t j = 0; j < 2; ++j) {
    for (index_t i = 0; i < 2; ++i) {
      EXPECT_EQ(cells.view()(i + (2 * j)), cx[i] + (2.0 * cy[j]) + 24.0);
    }
  }
}

// The exact mean of x^p over [a, b]: (b^(p+1) - a^(p+1)) / ((p + 1)(b - a)).
double Mean(int p, double a, double b) {
  return (std::pow(b, p + 1) - std::pow(a, p + 1)) / ((p + 1) * (b - a));
}

TEST(TensorGrid, CellAveragesAreExactForPolynomials) {
  const TensorGrid<3> g = Grid<3>(
      {Nodes({0.0, 0.3, 1.1}), Nodes({-1.0, 0.7}), Nodes({0.5, 0.9, 2.0})});
  const Result<QuadratureRule> rule = MakeGaussLegendreRule(3);  // degree 5
  ASSERT_TRUE(rule.ok());
  const auto f = [](const GeometryPoint<3>& p) noexcept {
    return std::pow(p[0], 5) * std::pow(p[1], 4) * std::pow(p[2], 3);
  };
  Array<double, 1> avg = Vector(g.cell_count());
  ASSERT_TRUE(SampleCellAverages(g, *rule, f, avg.view()).ok());
  for (index_t id = 0; id < g.cell_count(); ++id) {
    const GridIndex<3> c = *g.CellIndex(id);
    double expected = 1.0;
    const int powers[] = {5, 4, 3};
    for (std::size_t a = 0; a < 3; ++a) {
      expected *=
          Mean(powers[a], g.axis(a).Node(c[a]), g.axis(a).Node(c[a] + 1));
    }
    EXPECT_NEAR(avg.view()(id), expected, 1e-13 * std::fabs(expected)) << id;
  }
  // The midpoint rule is exact for a linear function, and its "average" of
  // x^2 misses the exact mean by h^2 / 12 on each cell.
  const TensorGrid<1> line = Grid<1>({Nodes({0.0, 0.5, 2.0})});
  Array<double, 1> sq = Vector(2);
  ASSERT_TRUE(
      SampleCellAverages(
          line, MidpointRule(),
          [](const GeometryPoint<1>& p) noexcept { return p[0] * p[0]; },
          sq.view())
          .ok());
  EXPECT_EQ(sq.view()(0), 0.0625);
  EXPECT_NEAR(Mean(2, 0.0, 0.5) - sq.view()(0), 0.25 / 12.0, 1e-15);
  EXPECT_NEAR(Mean(2, 0.5, 2.0) - sq.view()(1), 2.25 / 12.0, 1e-15);
}

TEST(TensorGrid, SamplingRefusals) {
  const TensorGrid<2> g = Grid<2>({Uniform(0.0, 1.0, 2), Uniform(0.0, 1.0, 3)});
  const auto f = [](const GeometryPoint<2>&) noexcept { return 1.0; };
  Array<double, 1> small = Vector(5);
  for (index_t i = 0; i < 5; ++i) {
    small.view()(i) = -7.0;
  }
  EXPECT_EQ(SampleNodes(g, f, small.view()).code(), ErrorCode::kShape);
  EXPECT_EQ(SampleCells(g, f, small.view()).code(), ErrorCode::kShape);
  EXPECT_EQ(SampleCellAverages(g, MidpointRule(), f, small.view()).code(),
            ErrorCode::kShape);
  for (index_t i = 0; i < 5; ++i) {
    EXPECT_EQ(small.view()(i), -7.0);
  }
  // Host memory labelled as device memory is refused before any write.
  std::array<double, 12> host{};
  host.fill(-7.0);
  const auto label = [&](extent_t n) {
    return *MakeArrayView(View<double>(host.data(), n, MemorySpace::kDevice),
                          *MakeLayout(*MakeExtents(n), LayoutLeft{}));
  };
  EXPECT_EQ(SampleNodes(g, f, label(12)).code(), ErrorCode::kMemoryAccess);
  EXPECT_EQ(SampleCells(g, f, label(6)).code(), ErrorCode::kMemoryAccess);
  EXPECT_EQ(SampleCellAverages(g, MidpointRule(), f, label(6)).code(),
            ErrorCode::kMemoryAccess);
  for (const double v : host) {
    EXPECT_EQ(v, -7.0);
  }
}

// --- Point location in a grid -------------------------------------------

TEST(TensorGrid, LocateIn3D) {
  const TensorGrid<3> g = Grid<3>(
      {Nodes({0.0, 0.5, 2.0}), Uniform(-1.0, 1.0, 4, MeshBoundary::kPeriodic),
       Nodes({4.0, 8.0})});
  EXPECT_EQ(*g.Locate({0.7, -0.25, 5.0}), (GridIndex<3>{1, 1, 0}));
  EXPECT_EQ(*g.Locate({2.0, 1.0, 8.0}), (GridIndex<3>{1, 0, 0}));
  EXPECT_EQ(*g.Locate({0.0, -1.0, 4.0}), (GridIndex<3>{0, 0, 0}));
  EXPECT_EQ(g.Locate({2.5, 0.0, 5.0}).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(g.Locate({1.0, 0.0, 3.0}).status().code(), ErrorCode::kIndex);
  for (const double x : OutsideDomain()) {
    for (std::size_t a = 0; a < 3; ++a) {
      GeometryPoint<3> p{1.0, 0.0, 5.0};
      p[a] = x;
      EXPECT_EQ(g.Locate(p).status().code(), ErrorCode::kInvalidArgument)
          << a << " " << x;
    }
  }
  // A coordinate outside the domain is reported before a point outside
  // the box.
  EXPECT_EQ(g.Locate({9.0, kNaN, 5.0}).status().code(),
            ErrorCode::kInvalidArgument);
  // Each located cell contains the point (brute force over a lattice).
  for (int i = 0; i <= 20; ++i) {
    for (int j = 0; j <= 20; ++j) {
      const GeometryPoint<3> p{0.1 * i, -1.0 + (0.1 * j), 4.0 + (0.2 * i)};
      const GridIndex<3> c = *g.Locate(p);
      for (std::size_t a = 0; a < 3; ++a) {
        const GridAxis& ax = g.axis(a);
        if (p[a] == ax.upper()) {
          EXPECT_EQ(c[a], ax.periodic() ? 0 : ax.cells() - 1);
        } else {
          EXPECT_LE(ax.Node(c[a]), p[a]);
          EXPECT_LT(p[a], ax.Node(c[a] + 1));
        }
      }
    }
  }
}

}  // namespace
}  // namespace imce
