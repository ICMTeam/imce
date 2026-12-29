// SPDX-License-Identifier: Apache-2.0
// imce.kernels.mesh.simplex.point_location: UnstructuredMesh::Locate.
// Expected cells and reference points come from the definitions:
// barycentric coordinates solved here by Cramer's rule with the test's own
// determinants, axis-aligned boxes of uniform grids, and images of chosen
// reference points under the test's own multilinear map.
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/mesh_generation.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/unstructured_mesh.h"
#include "mesh_test_support.h"

namespace imce {
namespace {

using namespace internal_mesh_simplex_test;  // NOLINT(google-build-using-namespace)

// Reference points are compared to 1e-12 absolute: the location tolerance
// of the specification (kMeshLocateTolerance), for unit-sized cells.
constexpr double kRefTolerance = 1e-12;
// The test's own containment slack in reference coordinates: the same
// 1e-12 as the specification.
constexpr double kSlack = 1e-12;

// The affine reference point of x in simplex v (D + 1 vertices), by
// Cramer's rule on the columns v_k - v_0.
template <std::size_t D>
P<D> SimplexReference(const std::vector<P<D>>& v, const P<D>& x) {
  const P<D> r = Minus(x, v[0]);
  P<D> xi{};
  if constexpr (D == 1) {
    xi[0] = r[0] / (v[1][0] - v[0][0]);
  } else if constexpr (D == 2) {
    const P<2> a = Minus(v[1], v[0]);
    const P<2> b = Minus(v[2], v[0]);
    const double d = Det2(a, b);
    xi = {Det2(r, b) / d, Det2(a, r) / d};
  } else {
    const P<3> a = Minus(v[1], v[0]);
    const P<3> b = Minus(v[2], v[0]);
    const P<3> c = Minus(v[3], v[0]);
    const double d = Det3(a, b, c);
    xi = {Det3(r, b, c) / d, Det3(a, r, c) / d, Det3(a, b, r) / d};
  }
  return xi;
}

template <std::size_t D>
bool InSimplex(const P<D>& xi) {
  double s = 0.0;
  for (std::size_t k = 0; k < D; ++k) {
    if (xi[k] < -kSlack) {
      return false;
    }
    s += xi[k];
  }
  return s <= 1.0 + kSlack;
}

// Random points of the box [-1, 2]^D (and a few outside): the located cell
// is the lowest-index simplex whose barycentric coordinates, solved here,
// are inside, and the returned reference point is those coordinates.
template <std::size_t D>
void CheckSimplexLocation(CellType type, const std::array<extent_t, D>& n) {
  SCOPED_TRACE(static_cast<int>(type));
  GeometryPoint<D> lo{};
  GeometryPoint<D> hi{};
  lo.fill(-1.0);
  hi.fill(2.0);
  Result<UnstructuredMesh<D>> m = MakeBoxMesh<D>(lo, hi, n, type);
  ASSERT_TRUE(m.ok());
  Lcg rng(42);
  for (int i = 0; i < 400; ++i) {
    P<D> x{};
    GeometryPoint<D> g{};
    for (std::size_t k = 0; k < D; ++k) {
      x[k] = -1.25 + (3.5 * rng.Next());
      g[k] = x[k];
    }
    index_t expected = -1;
    P<D> xi{};
    for (index_t c = 0; c < m->cell_count() && expected < 0; ++c) {
      xi = SimplexReference(CellCorners(*m, c), x);
      if (InSimplex(xi)) {
        expected = c;
      }
    }
    const Result<MeshLocation<D>> r = m->Locate(g);
    if (expected < 0) {
      ASSERT_FALSE(r.ok()) << i;
      EXPECT_EQ(r.status().code(), ErrorCode::kIndex);
      continue;
    }
    ASSERT_TRUE(r.ok()) << i;
    EXPECT_EQ(r->cell, expected) << i;
    for (std::size_t k = 0; k < D; ++k) {
      EXPECT_NEAR(r->reference[k], xi[k], kRefTolerance);
    }
  }
}

TEST(PointLocation, SimplicesAgreeWithBarycentricScans) {
  CheckSimplexLocation<1>(CellType::kInterval, {6});
  CheckSimplexLocation<2>(CellType::kTriangle, {5, 4});
  CheckSimplexLocation<3>(CellType::kTetrahedron, {3, 3, 2});
}

// Box cells of a uniform grid of [0, 3]^D with unit cells: the located cell
// is the lowest grid cell (axis 0 fastest) whose closed box holds the
// point, and the reference point is the offset in that box.
template <std::size_t D>
void CheckBoxLocation(CellType type) {
  SCOPED_TRACE(static_cast<int>(type));
  GeometryPoint<D> lo{};
  GeometryPoint<D> hi{};
  hi.fill(3.0);
  std::array<extent_t, D> n{};
  n.fill(3);
  Result<UnstructuredMesh<D>> m = MakeBoxMesh<D>(lo, hi, n, type);
  ASSERT_TRUE(m.ok());
  Lcg rng(7);
  for (int i = 0; i < 300; ++i) {
    GeometryPoint<D> g{};
    for (std::size_t k = 0; k < D; ++k) {
      // Quarter points hit faces, edges and corners often.
      g[k] = std::floor(12.0 * rng.Next()) / 4.0;
    }
    index_t expected = -1;
    for (index_t c = 0; c < 27 && expected < 0; ++c) {
      const std::array<index_t, 3> idx{c % 3, (c / 3) % 3, c / 9};
      // In 2D only the cells of the layer idx[2] = 0 exist.
      bool in = D == 3 || idx[2] == 0;
      for (std::size_t k = 0; k < D && in; ++k) {
        in = g[k] >= static_cast<double>(idx.at(k)) &&
             g[k] <= static_cast<double>(idx.at(k)) + 1.0;
      }
      if (in) {
        expected = idx[0] + (3 * idx[1]) + (9 * idx[2]);
      }
    }
    const Result<MeshLocation<D>> r = m->Locate(g);
    ASSERT_TRUE(r.ok()) << i;
    EXPECT_EQ(r->cell, expected) << i;
    const std::array<index_t, 3> idx{expected % 3, (expected / 3) % 3,
                                     expected / 9};
    for (std::size_t k = 0; k < D; ++k) {
      EXPECT_NEAR(r->reference[k], g[k] - static_cast<double>(idx.at(k)),
                  kRefTolerance);
    }
  }
}

TEST(PointLocation, BoxCellsAgreeWithTheirBoxes) {
  CheckBoxLocation<2>(CellType::kQuadrilateral);
  CheckBoxLocation<3>(CellType::kHexahedron);
}

// Non-affine cells: images under the test's multilinear map of a lattice
// of reference points are located with those reference points; points
// clearly outside are not located.
TEST(PointLocation, NonAffineCellsInvertTheirMaps) {
  const std::vector<P<2>> quad{{0, 0}, {2, 0}, {3, 2}, {0, 1}};
  Result<UnstructuredMesh<2>> mq = MakeUnstructuredMesh<2>(
      CellType::kQuadrilateral, std::vector<double>{0, 0, 2, 0, 3, 2, 0, 1},
      std::vector<index_t>{0, 1, 2, 3});
  ASSERT_TRUE(mq.ok());
  const std::vector<P<3>> hex{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0},
                              {0, 0, 1}, {1, 0, 2}, {1, 1, 3}, {0, 1, 2}};
  std::vector<double> hx;
  for (const P<3>& p : hex) {
    hx.insert(hx.end(), p.begin(), p.end());
  }
  Result<UnstructuredMesh<3>> mh = MakeUnstructuredMesh<3>(
      CellType::kHexahedron, hx, std::vector<index_t>{0, 1, 2, 3, 4, 5, 6, 7});
  ASSERT_TRUE(mh.ok());
  for (int a = 0; a <= 4; ++a) {
    for (int b = 0; b <= 4; ++b) {
      const P<2> xi{0.25 * a, 0.25 * b};
      const P<2> x = Multilinear(quad, xi);
      const Result<MeshLocation<2>> r = mq->Locate({x[0], x[1]});
      ASSERT_TRUE(r.ok()) << a << b;
      EXPECT_EQ(r->cell, 0);
      EXPECT_NEAR(r->reference[0], xi[0], kRefTolerance);
      EXPECT_NEAR(r->reference[1], xi[1], kRefTolerance);
      for (int c = 0; c <= 4; ++c) {
        const P<3> zeta{0.1 + (0.2 * a), 0.1 + (0.2 * b), 0.1 + (0.2 * c)};
        const P<3> y = Multilinear(hex, zeta);
        const Result<MeshLocation<3>> s = mh->Locate({y[0], y[1], y[2]});
        ASSERT_TRUE(s.ok());
        EXPECT_EQ(s->cell, 0);
        for (std::size_t k = 0; k < 3; ++k) {
          EXPECT_NEAR(s->reference[k], zeta[k], kRefTolerance);
        }
      }
    }
  }
  // Outside: beyond the slanted edge (2,0)-(3,2) and above the top.
  EXPECT_EQ(mq->Locate({2.75, 0.25}).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(mh->Locate({0.5, 0.5, 2.9}).status().code(), ErrorCode::kIndex);
}

// A hexahedron map from the definition F(u, v, w) = (u + f, v + f, w),
// f = uv - (31/4)(u - v)(2w - 1): trilinear, injective, with Jacobian
// determinant 1 + u + v > 0. Newton's method from the centre meets a
// singular Jacobian for the point F(3/4, 1/4, 3/4) = (-1, -1.5, 3/4).
P<3> Twisted(const P<3>& z) {
  const double f = (z[0] * z[1]) - (7.75 * (z[0] - z[1]) * ((2 * z[2]) - 1));
  return {z[0] + f, z[1] + f, z[2]};
}

TEST(PointLocation, TwistedHexahedronIsInverted) {
  std::vector<P<3>> corners;
  std::vector<double> x;
  for (const P<3>& c : std::vector<P<3>>{{0, 0, 0},
                                         {1, 0, 0},
                                         {1, 1, 0},
                                         {0, 1, 0},
                                         {0, 0, 1},
                                         {1, 0, 1},
                                         {1, 1, 1},
                                         {0, 1, 1}}) {
    corners.push_back(Twisted(c));
    x.insert(x.end(), corners.back().begin(), corners.back().end());
  }
  Result<UnstructuredMesh<3>> m = MakeUnstructuredMesh<3>(
      CellType::kHexahedron, x, std::vector<index_t>{0, 1, 2, 3, 4, 5, 6, 7});
  ASSERT_TRUE(m.ok()) << m.status().message();
  std::vector<P<3>> zetas{{0.75, 0.25, 0.75}};
  Lcg rng(5);
  for (int i = 0; i < 300; ++i) {
    zetas.push_back({rng.Next(), rng.Next(), rng.Next()});
  }
  for (const P<3>& zeta : zetas) {
    // The test's own map agrees with the multilinear interpolation.
    const P<3> y = Twisted(zeta);
    const P<3> w = Multilinear(corners, zeta);
    for (std::size_t k = 0; k < 3; ++k) {
      ASSERT_NEAR(y[k], w[k], 1e-13);
    }
    const Result<MeshLocation<3>> r = m->Locate({y[0], y[1], y[2]});
    ASSERT_TRUE(r.ok()) << zeta[0] << " " << zeta[1] << " " << zeta[2];
    EXPECT_EQ(r->cell, 0);
    for (std::size_t k = 0; k < 3; ++k) {
      EXPECT_NEAR(r->reference[k], zeta[k], kRefTolerance);
    }
  }
}

// A non-planar bilinear top (corner heights 1, 2, 4, 2).
TEST(PointLocation, NonPlanarTopIsInverted) {
  const std::vector<P<3>> hex{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0},
                              {0, 0, 1}, {1, 0, 2}, {1, 1, 4}, {0, 1, 2}};
  std::vector<double> hx;
  for (const P<3>& p : hex) {
    hx.insert(hx.end(), p.begin(), p.end());
  }
  Result<UnstructuredMesh<3>> mh = MakeUnstructuredMesh<3>(
      CellType::kHexahedron, hx, std::vector<index_t>{0, 1, 2, 3, 4, 5, 6, 7});
  ASSERT_TRUE(mh.ok());
  for (int a = 0; a <= 4; ++a) {
    for (int b = 0; b <= 4; ++b) {
      for (int c = 0; c <= 4; ++c) {
        const P<3> zeta{0.1 + (0.2 * a), 0.1 + (0.2 * b), 0.1 + (0.2 * c)};
        const P<3> y = Multilinear(hex, zeta);
        const Result<MeshLocation<3>> s = mh->Locate({y[0], y[1], y[2]});
        ASSERT_TRUE(s.ok());
        EXPECT_EQ(s->cell, 0);
        for (std::size_t k = 0; k < 3; ++k) {
          EXPECT_NEAR(s->reference[k], zeta[k], kRefTolerance);
        }
      }
    }
  }
  // Above the top at the centre (height 9/4 there).
  EXPECT_EQ(mh->Locate({0.5, 0.5, 2.3}).status().code(), ErrorCode::kIndex);
}

// The triangle (0,0), (1,0), (1,1): the reference point (-7.5e-13,
// -7.5e-13), inside the reference cell within 1e-12, maps to (-1.5e-12,
// -7.5e-13), outside the cell's bounding box widened by 1e-12.
TEST(PointLocation, PointsWithinTheReferenceToleranceAreLocated) {
  Result<UnstructuredMesh<2>> m = MakeUnstructuredMesh<2>(
      CellType::kTriangle, std::vector<double>{0, 0, 1, 0, 1, 1},
      std::vector<index_t>{0, 1, 2});
  ASSERT_TRUE(m.ok());
  const Result<MeshLocation<2>> r = m->Locate({-1.5e-12, -7.5e-13});
  ASSERT_TRUE(r.ok()) << r.status().message();
  EXPECT_EQ(r->cell, 0);
  EXPECT_NEAR(r->reference[0], -7.5e-13, 1e-24);
  EXPECT_NEAR(r->reference[1], -7.5e-13, 1e-24);
  // Beyond the tolerance: (-2.5e-12, -1.25e-12) has reference point
  // (-1.25e-12, -1.25e-12).
  EXPECT_EQ(m->Locate({-2.5e-12, -1.25e-12}).status().code(),
            ErrorCode::kIndex);
}

TEST(PointLocation, SharedFacetsGoToTheLowerCell) {
  Result<UnstructuredMesh<2>> m = MakeUnstructuredMesh<2>(
      CellType::kTriangle, std::vector<double>{0, 0, 1, 0, 1, 1, 0, 1},
      std::vector<index_t>{0, 1, 2, 0, 2, 3});
  ASSERT_TRUE(m.ok());
  // On the shared diagonal and at its ends: cell 0.
  for (const GeometryPoint<2>& x : std::vector<GeometryPoint<2>>{
           {0.5, 0.5}, {0.0, 0.0}, {1.0, 1.0}, {0.25, 0.25}}) {
    const Result<MeshLocation<2>> r = m->Locate(x);
    ASSERT_TRUE(r.ok());
    EXPECT_EQ(r->cell, 0);
  }
  // Inside cell 1 = (0, 2, 3): x = (0.25, 0.75) = 0.25 v2 + 0.5 v3 + 0.25 v0.
  const Result<MeshLocation<2>> r = m->Locate({0.25, 0.75});
  ASSERT_TRUE(r.ok());
  EXPECT_EQ(r->cell, 1);
  EXPECT_NEAR(r->reference[0], 0.25, kRefTolerance);
  EXPECT_NEAR(r->reference[1], 0.5, kRefTolerance);
  // Inside cell 0 = (0, 1, 2): (0.75, 0.25) = 0.5 v1 + 0.25 v2 + 0.25 v0.
  const Result<MeshLocation<2>> s = m->Locate({0.75, 0.25});
  ASSERT_TRUE(s.ok());
  EXPECT_EQ(s->cell, 0);
  EXPECT_NEAR(s->reference[0], 0.5, kRefTolerance);
  EXPECT_NEAR(s->reference[1], 0.25, kRefTolerance);
  // Just outside, and far outside.
  EXPECT_EQ(m->Locate({1.0 + 1e-9, 0.5}).status().code(), ErrorCode::kIndex);
  EXPECT_EQ(m->Locate({-3.0, 7.0}).status().code(), ErrorCode::kIndex);
}

TEST(PointLocation, RefusesPointsOutsideTheNumericDomain) {
  Result<UnstructuredMesh<2>> m = MakeUnstructuredMesh<2>(
      CellType::kTriangle, std::vector<double>{0, 0, 1, 0, 0, 1},
      std::vector<index_t>{0, 1, 2});
  ASSERT_TRUE(m.ok());
  for (const double bad : OutsideDomain()) {
    EXPECT_EQ(m->Locate({bad, 0.25}).status().code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(m->Locate({0.25, bad}).status().code(),
              ErrorCode::kInvalidArgument);
  }
  // The domain ends are accepted: located, or outside the mesh.
  for (const double end : DomainEnds()) {
    const Result<MeshLocation<2>> r = m->Locate({end, 0.0});
    if (end == 0.0 || end == 0x1p-500) {
      ASSERT_TRUE(r.ok()) << end;
      EXPECT_EQ(r->cell, 0);
    } else if (end == -0x1p-500) {
      // Below the cell by 2^-500, within the slack of 1e-12 times its
      // extent: located.
      ASSERT_TRUE(r.ok());
    } else {
      EXPECT_EQ(r.status().code(), ErrorCode::kIndex) << end;
    }
  }
}

}  // namespace
}  // namespace imce
