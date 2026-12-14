// SPDX-License-Identifier: Apache-2.0
// Tests of kernels.mesh: the expected coordinates are stated from the
// definition of the mesh (node a + i h with h = (b - a) / N, ends exact,
// centre a + (i + 1/2) h), in exact binary values where the arithmetic is
// exact, and otherwise computed in the test from that definition.
#include "imce/kernels/mesh/uniform_mesh.h"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {
namespace {

UniformMesh Mesh(double lower, double upper, extent_t cells,
                 MeshBoundary boundary = MeshBoundary::kBounded) {
  Result<UniformMesh> mesh = MakeUniformMesh(lower, upper, cells, boundary);
  EXPECT_TRUE(mesh.ok()) << mesh.status().message();
  return *mesh;
}

// A rank-1 view of `memory` (a vector the test owns), labelled `space`.
ArrayView<double, 1> ViewOf(std::vector<double>& memory,
                            MemorySpace space = MemorySpace::kHost) {
  const auto size = static_cast<extent_t>(memory.size());
  const View<double> elements(memory.data(), size, space);
  Result<ArrayView<double, 1>> view =
      MakeArrayView(elements, *MakeLayout(*MakeExtents(size), LayoutLeft{}));
  EXPECT_TRUE(view.ok());
  return *view;
}

TEST(UniformMesh, HasTheNodesAndCentresOfItsDefinition) {
  // [0, 1] in four cells: every value is exact in binary.
  const UniformMesh mesh = Mesh(0.0, 1.0, 4);
  EXPECT_EQ(mesh.lower(), 0.0);
  EXPECT_EQ(mesh.upper(), 1.0);
  EXPECT_EQ(mesh.length(), 1.0);
  EXPECT_EQ(mesh.width(), 0.25);
  EXPECT_EQ(mesh.cells(), 4);
  EXPECT_EQ(mesh.nodes(), 5);
  EXPECT_FALSE(mesh.periodic());
  EXPECT_EQ(mesh.boundary(), MeshBoundary::kBounded);
  const double nodes[] = {0.0, 0.25, 0.5, 0.75, 1.0};
  for (index_t i = 0; i <= 4; ++i) {
    EXPECT_EQ(mesh.Node(i), nodes[i]) << i;
  }
  const double centres[] = {0.125, 0.375, 0.625, 0.875};
  for (index_t i = 0; i < 4; ++i) {
    EXPECT_EQ(mesh.Centre(i), centres[i]) << i;
  }
}

TEST(UniformMesh, KeepsItsEndsExactly) {
  // 0.1 and 0.7 are not binary fractions; the ends are returned as given and
  // the other nodes are a + i h from the rounded width.
  const UniformMesh mesh = Mesh(0.1, 0.7, 3);
  const double width = (0.7 - 0.1) / 3.0;
  EXPECT_EQ(mesh.width(), width);
  EXPECT_EQ(mesh.Node(0), 0.1);
  EXPECT_EQ(mesh.Node(1), 0.1 + width);
  EXPECT_EQ(mesh.Node(2), 0.1 + (2.0 * width));
  EXPECT_EQ(mesh.Node(3), 0.7);
  EXPECT_EQ(mesh.Centre(2), 0.1 + (2.5 * width));
}

TEST(UniformMesh, APeriodicMeshHasOneNodePerCell) {
  const UniformMesh mesh = Mesh(-1.0, 1.0, 8, MeshBoundary::kPeriodic);
  EXPECT_TRUE(mesh.periodic());
  EXPECT_EQ(mesh.nodes(), 8);
  EXPECT_EQ(mesh.width(), 0.25);
  EXPECT_EQ(mesh.Node(3), -0.25);
  EXPECT_EQ(mesh.Node(8), 1.0);
  EXPECT_EQ(mesh.Centre(7), 0.875);
}

TEST(UniformMesh, ABoundedMeshRefusesCellsOutsideIt) {
  const UniformMesh mesh = Mesh(0.0, 1.0, 4);
  for (index_t i = 0; i < 4; ++i) {
    Result<index_t> cell = mesh.Cell(i);
    ASSERT_TRUE(cell.ok());
    EXPECT_EQ(*cell, i);
  }
  for (const index_t i :
       {index_t{-1}, index_t{4}, std::numeric_limits<index_t>::min(),
        std::numeric_limits<index_t>::max()}) {
    EXPECT_EQ(mesh.Cell(i).status().code(), ErrorCode::kIndex) << i;
  }
}

TEST(UniformMesh, APeriodicMeshWrapsEveryIndex) {
  const UniformMesh mesh = Mesh(0.0, 1.0, 4, MeshBoundary::kPeriodic);
  struct Case {
    index_t index;
    index_t cell;
  };
  // The largest and smallest index_t: 2^63 - 1 = 4 (2^61 - 1) + 3 and
  // -2^63 = 4 (-2^61) + 0.
  const Case cases[] = {{0, 0},
                        {3, 3},
                        {4, 0},
                        {9, 1},
                        {-1, 3},
                        {-4, 0},
                        {-5, 3},
                        {std::numeric_limits<index_t>::max(), 3},
                        {std::numeric_limits<index_t>::min(), 0}};
  for (const Case& c : cases) {
    Result<index_t> cell = mesh.Cell(c.index);
    ASSERT_TRUE(cell.ok()) << c.index;
    EXPECT_EQ(*cell, c.cell) << c.index;
  }
}

TEST(UniformMesh, LocatesAPointInABoundedMesh) {
  const UniformMesh mesh = Mesh(0.0, 1.0, 4);
  struct Case {
    double x;
    index_t cell;
  };
  // A node belongs to the cell on its right; the upper end to the last cell.
  const Case cases[] = {{0.0, 0},  {0.1, 0},  {0.25, 1}, {0.49, 1}, {0.5, 2},
                        {0.74, 2}, {0.75, 3}, {0.99, 3}, {1.0, 3}};
  for (const Case& c : cases) {
    Result<index_t> cell = mesh.Locate(c.x);
    ASSERT_TRUE(cell.ok()) << c.x;
    EXPECT_EQ(*cell, c.cell) << c.x;
  }
  for (const double x :
       {-0.0625, 1.0625, std::nextafter(1.0, 2.0), std::nextafter(0.0, -1.0)}) {
    EXPECT_EQ(mesh.Locate(x).status().code(), ErrorCode::kIndex) << x;
  }
  for (const double x : {std::numeric_limits<double>::quiet_NaN(),
                         std::numeric_limits<double>::infinity(),
                         -std::numeric_limits<double>::infinity()}) {
    EXPECT_EQ(mesh.Locate(x).status().code(), ErrorCode::kInvalidArgument);
  }
}

TEST(UniformMesh, LocateAgreesWithTheNodes) {
  // A mesh whose nodes are rounded: for points throughout it, and for each
  // node and its neighbouring doubles, the cell c found satisfies
  // Node(c) <= x < Node(c + 1), or x = b in the last cell.
  const UniformMesh mesh = Mesh(0.1, 0.7, 7);
  std::vector<double> points;
  for (int k = 0; k <= 1000; ++k) {
    points.push_back(0.1 + (0.6 * k / 1000.0));
  }
  for (index_t i = 0; i <= 7; ++i) {
    points.push_back(mesh.Node(i));
    points.push_back(std::nextafter(mesh.Node(i), 0.0));
    points.push_back(std::nextafter(mesh.Node(i), 1.0));
  }
  int located = 0;
  for (const double x : points) {
    if (x < 0.1 || x > 0.7) {
      continue;
    }
    Result<index_t> cell = mesh.Locate(x);
    ASSERT_TRUE(cell.ok()) << x;
    const index_t c = *cell;
    ASSERT_GE(c, 0);
    ASSERT_LT(c, 7);
    EXPECT_LE(mesh.Node(c), x);
    if (x == 0.7) {
      EXPECT_EQ(c, 6);
    } else {
      EXPECT_LT(x, mesh.Node(c + 1)) << x;
    }
    ++located;
  }
  EXPECT_GT(located, 1000);
}

TEST(UniformMesh, LocatesAPointInAPeriodicMeshModuloThePeriod) {
  const UniformMesh mesh = Mesh(0.0, 1.0, 4, MeshBoundary::kPeriodic);
  struct Case {
    double x;
    index_t cell;
  };
  // The upper end is the image of the lower one, in cell 0; a point one or
  // more periods away is in the cell of its image.
  const Case cases[] = {{0.0, 0},    {1.0, 0},     {0.875, 3},
                        {-0.125, 3}, {-1.0, 0},    {2.625, 2},
                        {-3.5, 2},   {1024.25, 1}, {-0.0, 0}};
  for (const Case& c : cases) {
    Result<index_t> cell = mesh.Locate(c.x);
    ASSERT_TRUE(cell.ok()) << c.x;
    EXPECT_EQ(*cell, c.cell) << c.x;
  }
  // Just below a whole number of periods: fmod gives a remainder just below
  // the period, which maps to the last cell (or rounds to b, the image of
  // a, in cell 0).
  Result<index_t> below = mesh.Locate(std::nextafter(3.0, 0.0));
  ASSERT_TRUE(below.ok());
  EXPECT_TRUE(*below == 3 || *below == 0);
  EXPECT_EQ(
      mesh.Locate(std::numeric_limits<double>::quiet_NaN()).status().code(),
      ErrorCode::kInvalidArgument);
}

TEST(UniformMesh, LocatesFarPointsOfAPeriodicMeshWithoutRoundingThemAway) {
  // [-1, 1] in two cells, [-1, 0) and [0, 1): 2^54 is 0 modulo 2, so it lies
  // in cell 1, although 2^54 - (-1) rounds to 2^54, which would give cell 0.
  const UniformMesh small = Mesh(-1.0, 1.0, 2, MeshBoundary::kPeriodic);
  Result<index_t> far = small.Locate(0x1p54);
  ASSERT_TRUE(far.ok());
  EXPECT_EQ(*far, 1);
  Result<index_t> far_below = small.Locate(-0x1p54 - 0x1p2);
  ASSERT_TRUE(far_below.ok());
  EXPECT_EQ(*far_below, 1);
  Result<index_t> odd = small.Locate(0x1p52 + 1.0);
  ASSERT_TRUE(odd.ok());
  EXPECT_EQ(*odd, 0);  // 2^52 + 1 is 1, the image of -1, modulo 2.

  // [-2^1023, 0] in two cells of width 2^1022: x - a would overflow for
  // these points. 1.5 * 2^1023 and -1.5 * 2^1023 are both -2^1022 modulo
  // 2^1023, the first node of cell 1; the largest double is
  // -2^971 modulo 2^1023, also in cell 1; 2^1022 is the image of a + 2^1022
  // = -2^1022 too, and 0x1p1021 that of -0.75 * 2^1023, in cell 0.
  const UniformMesh huge = Mesh(-0x1p1023, 0.0, 2, MeshBoundary::kPeriodic);
  struct Case {
    double x;
    index_t cell;
  };
  const Case cases[] = {{1.5 * 0x1p1023, 1},
                        {-1.5 * 0x1p1023, 1},
                        {std::numeric_limits<double>::max(), 1},
                        {-std::numeric_limits<double>::max(), 0},
                        {0x1p1022, 1},
                        {0x1p1021, 0}};
  for (const Case& c : cases) {
    Result<index_t> cell = huge.Locate(c.x);
    ASSERT_TRUE(cell.ok()) << c.x;
    EXPECT_EQ(*cell, c.cell) << c.x;
  }
}

TEST(UniformMesh, KeepsAPointOfThePeriodAsItIs) {
  // [-1, 1] in two cells: -2^-55 lies in cell 0, although its offset from
  // a, 1 - 2^-55, rounds to 1; points in [a, b) are not reduced. The upper
  // end is the image of a (cell 0), and the double just below it is in the
  // last cell.
  const UniformMesh mesh = Mesh(-1.0, 1.0, 2, MeshBoundary::kPeriodic);
  struct Case {
    double x;
    index_t cell;
  };
  const Case cases[] = {{-0x1p-55, 0},
                        {-1.0, 0},
                        {1.0, 0},
                        {std::nextafter(1.0, 0.0), 1},
                        {std::nextafter(-1.0, -2.0), 1},
                        {0.0, 1}};
  for (const Case& c : cases) {
    Result<index_t> cell = mesh.Locate(c.x);
    ASSERT_TRUE(cell.ok()) << c.x;
    EXPECT_EQ(*cell, c.cell) << c.x;
  }
}

TEST(UniformMesh, KeepsEveryNodeAndCentreInTheInterval) {
  // [0, 15 d] in ten cells, d the smallest subnormal: the width 1.5 d rounds
  // to 2 d, so a + 9 h = 18 d would pass b = 15 d; the nodes and centres are
  // limited to b and are non-decreasing.
  const double d = std::numeric_limits<double>::denorm_min();
  const UniformMesh mesh = Mesh(0.0, 15.0 * d, 10);
  EXPECT_EQ(mesh.width(), 2.0 * d);
  for (index_t i = 0; i <= 10; ++i) {
    EXPECT_GE(mesh.Node(i), 0.0) << i;
    EXPECT_LE(mesh.Node(i), 15.0 * d) << i;
    if (i > 0) {
      EXPECT_LE(mesh.Node(i - 1), mesh.Node(i)) << i;
    }
  }
  EXPECT_EQ(mesh.Node(9), 15.0 * d);
  for (index_t i = 0; i < 10; ++i) {
    EXPECT_LE(mesh.Centre(i), 15.0 * d) << i;
  }
  for (index_t c = 0; c < 10; ++c) {
    Result<index_t> located = mesh.Locate(mesh.Centre(c));
    ASSERT_TRUE(located.ok());
    EXPECT_LE(mesh.Node(*located), mesh.Centre(c));
  }
}

TEST(MakeUniformMesh, RefusesWhatCannotBeAMesh) {
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  struct Case {
    double lower;
    double upper;
    extent_t cells;
    ErrorCode code;
  };
  const double one_ulp_above_one = std::nextafter(1.0, 2.0);
  const Case cases[] = {
      {nan, 1.0, 4, ErrorCode::kInvalidArgument},
      {0.0, nan, 4, ErrorCode::kInvalidArgument},
      {-inf, 1.0, 4, ErrorCode::kInvalidArgument},
      {0.0, inf, 4, ErrorCode::kInvalidArgument},
      {1.0, 1.0, 4, ErrorCode::kInvalidArgument},
      {1.0, 0.0, 4, ErrorCode::kInvalidArgument},
      {0.0, 1.0, 0, ErrorCode::kShape},
      {0.0, 1.0, -1, ErrorCode::kShape},
      // b - a = 2e308 overflows.
      {-1e308, 1e308, 4, ErrorCode::kInvalidArgument},
      // Two cells in one spacing of doubles (2^-52 at 1).
      {1.0, one_ulp_above_one, 2, ErrorCode::kInvalidArgument},
      // Five cells in 3 d (d the smallest subnormal, the spacing there):
      // the rounded width 3d / 5 = d would pass the check, the length does
      // not.
      {0.0, 3.0 * std::numeric_limits<double>::denorm_min(), 5,
       ErrorCode::kInvalidArgument},
  };
  for (const Case& c : cases) {
    for (const MeshBoundary boundary :
         {MeshBoundary::kBounded, MeshBoundary::kPeriodic}) {
      EXPECT_EQ(
          MakeUniformMesh(c.lower, c.upper, c.cells, boundary).status().code(),
          c.code)
          << c.lower << " " << c.upper << " " << c.cells;
    }
  }
  // [0, 1] holds 2^53 spacings of 2^-53 (the spacing just below 1): 2^53
  // cells are allowed, 2^53 + 1 are not, although 2^53 + 1 converts to the
  // double 2^53.
  for (const MeshBoundary boundary :
       {MeshBoundary::kBounded, MeshBoundary::kPeriodic}) {
    EXPECT_TRUE(MakeUniformMesh(0.0, 1.0, extent_t{1} << 53, boundary).ok());
    EXPECT_EQ(MakeUniformMesh(0.0, 1.0, (extent_t{1} << 53) + 1, boundary)
                  .status()
                  .code(),
              ErrorCode::kInvalidArgument);
  }
  // One cell of one spacing, and the widest finite interval, are meshes.
  EXPECT_TRUE(MakeUniformMesh(1.0, one_ulp_above_one, 1).ok());
  EXPECT_TRUE(MakeUniformMesh(-1e308, 7e307, 3).ok());
}

TEST(FillNodes, WritesEveryDistinctNode) {
  const UniformMesh bounded = Mesh(0.0, 1.0, 4);
  std::vector<double> five(5, -1.0);
  ASSERT_TRUE(FillNodes(bounded, ViewOf(five)).ok());
  EXPECT_EQ(five, (std::vector<double>{0.0, 0.25, 0.5, 0.75, 1.0}));

  const UniformMesh periodic = Mesh(0.0, 1.0, 4, MeshBoundary::kPeriodic);
  std::vector<double> four(4, -1.0);
  ASSERT_TRUE(FillNodes(periodic, ViewOf(four)).ok());
  EXPECT_EQ(four, (std::vector<double>{0.0, 0.25, 0.5, 0.75}));

  std::vector<double> centres(4, -1.0);
  ASSERT_TRUE(FillCentres(bounded, ViewOf(centres)).ok());
  EXPECT_EQ(centres, (std::vector<double>{0.125, 0.375, 0.625, 0.875}));
}

TEST(FillNodes, RefusesAVectorOfAnotherSizeOrInDeviceMemory) {
  const UniformMesh mesh = Mesh(0.0, 1.0, 4);
  std::vector<double> four(4, -1.0);
  std::vector<double> five(5, -1.0);
  EXPECT_EQ(FillNodes(mesh, ViewOf(four)).code(), ErrorCode::kShape);
  EXPECT_EQ(FillCentres(mesh, ViewOf(five)).code(), ErrorCode::kShape);
  EXPECT_EQ(FillNodes(mesh, ViewOf(five, MemorySpace::kDevice)).code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(FillCentres(mesh, ViewOf(four, MemorySpace::kDevice)).code(),
            ErrorCode::kMemoryAccess);
  EXPECT_EQ(four, std::vector<double>(4, -1.0));
  EXPECT_EQ(five, std::vector<double>(5, -1.0));
}

}  // namespace
}  // namespace imce
