// SPDX-License-Identifier: Apache-2.0
// imce.kernels.mesh.simplex.mesh_refinement: RefineUniformly. The children
// are rebuilt here from the definitions of the file comment of
// mesh_refinement.h (midpoints, Bey's tetrahedra, half-size reference
// boxes through the test's own multilinear map), and compared with the
// refined mesh vertex by vertex.
#include "imce/kernels/mesh/mesh_refinement.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/mesh_generation.h"
#include "imce/kernels/mesh/unstructured_mesh.h"
#include "mesh_test_support.h"

namespace imce {
namespace {

using namespace internal_mesh_simplex_test;  // NOLINT(google-build-using-namespace)

// Children of tensor cells hold face and cell centres, vertex averages
// whose summation order is not specified: compared to 4 * 2^-52 times the
// largest coordinate magnitude (4, below) of the fixtures.
constexpr double kAverageTolerance = 4 * 4 * 0x1p-52;
// Sums of child measures against the parent: 16 * 2^-52 relative (at most
// eight rounded terms, each itself rounded).
constexpr double kMeasureTolerance = 16 * 0x1p-52;

template <std::size_t D>
P<D> Mid(const P<D>& a, const P<D>& b) {
  P<D> m{};
  for (std::size_t k = 0; k < D; ++k) {
    m[k] = 0.5 * (a[k] + b[k]);
  }
  return m;
}

// The expected children of a cell, from the file comment.
template <std::size_t D>
std::vector<std::vector<P<D>>> ExpectedChildren(CellType type,
                                                const std::vector<P<D>>& v) {
  if (type == CellType::kInterval) {
    const P<D> m = Mid(v[0], v[1]);
    return {{v[0], m}, {m, v[1]}};
  }
  if (type == CellType::kTriangle) {
    const P<D> m01 = Mid(v[0], v[1]);
    const P<D> m02 = Mid(v[0], v[2]);
    const P<D> m12 = Mid(v[1], v[2]);
    return {
        {v[0], m01, m02}, {m01, v[1], m12}, {m02, m12, v[2]}, {m01, m12, m02}};
  }
  if (type == CellType::kTetrahedron) {
    const P<D> m01 = Mid(v[0], v[1]);
    const P<D> m02 = Mid(v[0], v[2]);
    const P<D> m03 = Mid(v[0], v[3]);
    const P<D> m12 = Mid(v[1], v[2]);
    const P<D> m13 = Mid(v[1], v[3]);
    const P<D> m23 = Mid(v[2], v[3]);
    return {{v[0], m01, m02, m03}, {m01, v[1], m12, m13}, {m02, m12, v[2], m23},
            {m03, m13, m23, v[3]}, {m01, m02, m03, m13},  {m01, m02, m13, m12},
            {m02, m03, m13, m23},  {m02, m12, m23, m13}};
  }
  // Tensor cells: child k holds parent corner k; its corners are the
  // images of the half-size reference box's corners.
  const std::array<std::array<int, 3>, 8> ref{{{0, 0, 0},
                                               {1, 0, 0},
                                               {1, 1, 0},
                                               {0, 1, 0},
                                               {0, 0, 1},
                                               {1, 0, 1},
                                               {1, 1, 1},
                                               {0, 1, 1}}};
  std::vector<std::vector<P<D>>> out;
  for (std::size_t k = 0; k < v.size(); ++k) {
    std::vector<P<D>> child;
    for (std::size_t j = 0; j < v.size(); ++j) {
      P<D> xi{};
      for (std::size_t a = 0; a < D; ++a) {
        xi[a] = 0.5 * (ref.at(k).at(a) + ref.at(j).at(a));
      }
      child.push_back(Multilinear(v, xi));
    }
    out.push_back(child);
  }
  return out;
}

// A facet as the sorted list of its vertices' coordinates, each rounded
// to a multiple of 2^-30 for ordering (the fixtures' distinct points
// differ by far more), with the exact points kept for comparison.
template <std::size_t D>
using FacetPoints = std::vector<P<D>>;

template <std::size_t D>
bool PointLess(const P<D>& a, const P<D>& b) {
  for (std::size_t k = 0; k < D; ++k) {
    const double x = std::round(a[k] * 0x1p30);
    const double y = std::round(b[k] * 0x1p30);
    if (x != y) {
      return x < y;
    }
  }
  return false;
}

template <std::size_t D>
void SortFacet(FacetPoints<D>& f) {
  std::sort(f.begin(), f.end(), PointLess<D>);
}

template <std::size_t D>
bool FacetLess(const FacetPoints<D>& a, const FacetPoints<D>& b) {
  return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
                                      PointLess<D>);
}

// The children of a coarse boundary facet, from the definitions: a vertex
// stays; an edge (a, b) splits at its midpoint; a triangle into four by
// its edge midpoints; a quadrilateral (a, b, c, d) into four by its edge
// midpoints and its vertex average.
template <std::size_t D>
std::vector<FacetPoints<D>> FacetChildren(const FacetPoints<D>& v) {
  if (v.size() == 1) {
    return {v};
  }
  if (v.size() == 2) {
    const P<D> m = Mid(v[0], v[1]);
    return {{v[0], m}, {m, v[1]}};
  }
  if (v.size() == 3) {
    const P<D> m01 = Mid(v[0], v[1]);
    const P<D> m02 = Mid(v[0], v[2]);
    const P<D> m12 = Mid(v[1], v[2]);
    return {
        {v[0], m01, m02}, {m01, v[1], m12}, {m02, m12, v[2]}, {m01, m12, m02}};
  }
  P<D> c{};
  for (std::size_t k = 0; k < D; ++k) {
    c[k] = (v[0][k] + v[1][k] + v[2][k] + v[3][k]) / 4;
  }
  std::vector<FacetPoints<D>> out;
  out.reserve(4);
  for (std::size_t i = 0; i < 4; ++i) {
    out.push_back(
        {v[i], Mid(v[i], v[(i + 1) % 4]), c, Mid(v[i], v[(i + 3) % 4])});
  }
  return out;
}

// The fine boundary facets equal the children of the coarse ones: the
// same number, and, sorted, each equal to its expected one within `tol`.
template <std::size_t D>
void CheckBoundary(const UnstructuredMesh<D>& coarse,
                   const UnstructuredMesh<D>& fine, double tol) {
  const int n = FacetVertexCount(coarse.cell_type());
  std::vector<FacetPoints<D>> expected;
  for (const index_t f : coarse.BoundaryFacets()) {
    FacetPoints<D> v;
    for (int j = 0; j < n; ++j) {
      v.push_back(At(coarse, coarse.FacetVertex(f, j)));
    }
    for (FacetPoints<D>& child : FacetChildren(v)) {
      SortFacet(child);
      expected.push_back(child);
    }
  }
  std::vector<FacetPoints<D>> got;
  for (const index_t f : fine.BoundaryFacets()) {
    FacetPoints<D> v;
    for (int j = 0; j < n; ++j) {
      v.push_back(At(fine, fine.FacetVertex(f, j)));
    }
    SortFacet(v);
    got.push_back(v);
  }
  std::sort(expected.begin(), expected.end(), FacetLess<D>);
  std::sort(got.begin(), got.end(), FacetLess<D>);
  ASSERT_EQ(got.size(), expected.size());
  for (std::size_t i = 0; i < got.size(); ++i) {
    for (std::size_t j = 0; j < got[i].size(); ++j) {
      for (std::size_t k = 0; k < D; ++k) {
        if (tol == 0.0) {
          EXPECT_EQ(Bits(got[i][j][k]), Bits(expected[i][j][k]))
              << i << " " << j;
        } else {
          EXPECT_NEAR(got[i][j][k], expected[i][j][k], tol) << i << " " << j;
        }
      }
    }
    // No fine boundary facet twice.
    EXPECT_TRUE(i == 0 || FacetLess<D>(got[i - 1], got[i])) << i;
  }
}

// Refines `coarse` and checks counts, kept vertices, edge midpoints,
// every child against ExpectedChildren(), measures and conformity.
template <std::size_t D>
void CheckRefinement(const UnstructuredMesh<D>& coarse) {
  const CellType type = coarse.cell_type();
  SCOPED_TRACE(static_cast<int>(type));
  Result<UnstructuredMesh<D>> r = RefineUniformly(coarse);
  ASSERT_TRUE(r.ok()) << r.status().message();
  const UnstructuredMesh<D>& fine = *r;
  const bool tensor =
      type == CellType::kQuadrilateral || type == CellType::kHexahedron;
  const extent_t edges = D == 1 ? coarse.cell_count() : coarse.edge_count();
  const extent_t faces =
      type == CellType::kHexahedron ? coarse.facet_count() : 0;
  EXPECT_EQ(fine.vertex_count(), coarse.vertex_count() + edges + faces +
                                     (tensor ? coarse.cell_count() : 0));
  const extent_t kids = extent_t{1} << D;
  ASSERT_EQ(fine.cell_count(), kids * coarse.cell_count());
  EXPECT_EQ(fine.repaired_cells(), 0);
  for (index_t v = 0; v < coarse.vertex_count(); ++v) {
    for (std::size_t k = 0; k < D; ++k) {
      EXPECT_EQ(Bits(fine.Vertex(v)[k]), Bits(coarse.Vertex(v)[k]));
    }
  }
  for (index_t e = 0; e < edges; ++e) {
    P<D> a{};
    P<D> b{};
    if constexpr (D == 1) {
      a = At(coarse, coarse.CellVertex(e, 0));
      b = At(coarse, coarse.CellVertex(e, 1));
    } else {
      a = At(coarse, coarse.EdgeVertex(e, 0));
      b = At(coarse, coarse.EdgeVertex(e, 1));
    }
    const P<D> m = Mid(a, b);
    for (std::size_t k = 0; k < D; ++k) {
      EXPECT_EQ(Bits(fine.Vertex(coarse.vertex_count() + e)[k]), Bits(m[k]));
    }
  }
  for (index_t c = 0; c < coarse.cell_count(); ++c) {
    const std::vector<std::vector<P<D>>> expected =
        ExpectedChildren<D>(type, CellCorners(coarse, c));
    double sum = 0.0;
    for (index_t k = 0; k < kids; ++k) {
      const std::vector<P<D>> got = CellCorners(fine, (c * kids) + k);
      for (std::size_t j = 0; j < got.size(); ++j) {
        for (std::size_t a = 0; a < D; ++a) {
          if (tensor) {
            EXPECT_NEAR(got[j][a], expected.at(k)[j][a], kAverageTolerance);
          } else {
            EXPECT_EQ(Bits(got[j][a]), Bits(expected.at(k)[j][a]))
                << c << " " << k << " " << j;
          }
        }
      }
      EXPECT_GT(fine.CellMeasure((c * kids) + k), 0.0);
      sum += fine.CellMeasure((c * kids) + k);
    }
    EXPECT_NEAR(sum, coarse.CellMeasure(c),
                kMeasureTolerance * coarse.CellMeasure(c));
  }
  // Conforming: each boundary facet splits into 2^(D-1).
  EXPECT_EQ(
      fine.BoundaryFacets().size(),
      coarse.BoundaryFacets().size() * static_cast<std::size_t>(kids / 2));
  // And into exactly its children, each once.
  CheckBoundary(coarse, fine, tensor ? kAverageTolerance : 0.0);
}

TEST(MeshRefinement, ChildrenEqualTheDefinitions) {
  for (const CellType t : {CellType::kTriangle, CellType::kQuadrilateral}) {
    Result<UnstructuredMesh<2>> m =
        MakeBoxMesh<2>({-1.0, 0.5}, {3.0, 2.0}, {3, 2}, t);
    ASSERT_TRUE(m.ok());
    CheckRefinement(*m);
  }
  for (const CellType t : {CellType::kTetrahedron, CellType::kHexahedron}) {
    Result<UnstructuredMesh<3>> m =
        MakeBoxMesh<3>({0.0, -1.0, 0.25}, {1.0, 1.0, 4.0}, {2, 1, 2}, t);
    ASSERT_TRUE(m.ok());
    CheckRefinement(*m);
  }
  Result<UnstructuredMesh<1>> m1 =
      MakeBoxMesh<1>({-1.0}, {2.0}, {5}, CellType::kInterval);
  ASSERT_TRUE(m1.ok());
  CheckRefinement(*m1);
}

TEST(MeshRefinement, GeneralCellsRefineByTheirMaps) {
  // A general triangle, tetrahedron, convex quadrilateral and the
  // hexahedron with a bilinear top (volume 2).
  Result<UnstructuredMesh<2>> t = MakeUnstructuredMesh<2>(
      CellType::kTriangle, std::vector<double>{0.1, 0.2, 2.3, 0.4, 0.7, 1.9},
      std::vector<index_t>{0, 1, 2});
  Result<UnstructuredMesh<3>> te =
      MakeUnstructuredMesh<3>(CellType::kTetrahedron,
                              std::vector<double>{0.1, 0.0, 0.3, 1.7, 0.2, 0.1,
                                                  0.4, 1.3, 0.2, 0.3, 0.2, 1.1},
                              std::vector<index_t>{0, 1, 2, 3});
  Result<UnstructuredMesh<2>> q = MakeUnstructuredMesh<2>(
      CellType::kQuadrilateral, std::vector<double>{0, 0, 2, 0, 3, 2, 0, 1},
      std::vector<index_t>{0, 1, 2, 3});
  Result<UnstructuredMesh<3>> h = MakeUnstructuredMesh<3>(
      CellType::kHexahedron,
      std::vector<double>{0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0,
                          0, 0, 1, 1, 0, 2, 1, 1, 3, 0, 1, 2},
      std::vector<index_t>{0, 1, 2, 3, 4, 5, 6, 7});
  // Corner heights 1, 2, 4, 2: a non-planar top.
  Result<UnstructuredMesh<3>> hb = MakeUnstructuredMesh<3>(
      CellType::kHexahedron,
      std::vector<double>{0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0,
                          0, 0, 1, 1, 0, 2, 1, 1, 4, 0, 1, 2},
      std::vector<index_t>{0, 1, 2, 3, 4, 5, 6, 7});
  ASSERT_TRUE(t.ok() && te.ok() && q.ok() && h.ok() && hb.ok());
  CheckRefinement(*t);
  CheckRefinement(*te);
  CheckRefinement(*q);
  CheckRefinement(*h);
  CheckRefinement(*hb);
}

TEST(MeshRefinement, TwoLevelsKeepTheTotalMeasure) {
  Result<UnstructuredMesh<3>> m = MakeBoxMesh<3>(
      {0.0, 0.0, 0.0}, {1.0, 2.0, 3.0}, {2, 2, 2}, CellType::kTetrahedron);
  ASSERT_TRUE(m.ok());
  Result<UnstructuredMesh<3>> a = RefineUniformly(*m);
  ASSERT_TRUE(a.ok());
  Result<UnstructuredMesh<3>> b = RefineUniformly(*a);
  ASSERT_TRUE(b.ok());
  EXPECT_EQ(b->cell_count(), 48 * 64);
  double total = 0.0;
  for (index_t c = 0; c < b->cell_count(); ++c) {
    total += b->CellMeasure(c);
  }
  EXPECT_NEAR(total, 6.0, 1e-13);
  // V - E + F - C of a box stays 1.
  EXPECT_EQ(
      b->vertex_count() - b->edge_count() + b->facet_count() - b->cell_count(),
      1);
}

TEST(MeshRefinement, RefusesAnEmptyMeshAndAnInvalidChild) {
  const UnstructuredMesh<2> empty;
  const Result<UnstructuredMesh<2>> e = RefineUniformly(empty);
  ASSERT_FALSE(e.ok());
  EXPECT_EQ(e.status().code(), ErrorCode::kShape);
  // A hexahedron (coordinates in eighths) whose corner determinants are
  // all positive while its trilinear Jacobian is negative at a corner of
  // a child: accepted as a cell, its refinement refused.
  const std::vector<P<3>> v{{-4, -3, 4}, {12, -4, 4}, {4, 6, -1}, {4, 12, 4},
                            {-1, -1, 8}, {4, -3, 7},  {5, 12, 4}, {-3, 7, 12}};
  std::vector<double> x;
  std::vector<P<3>> corners;
  for (const P<3>& p : v) {
    corners.push_back({p[0] / 8, p[1] / 8, p[2] / 8});
    x.insert(x.end(), corners.back().begin(), corners.back().end());
  }
  double lowest = 1.0;
  for (int c = 0; c < 8; ++c) {
    const P<3> xi{c == 1 || c == 2 || c == 5 || c == 6 ? 1.0 : 0.0,
                  c == 2 || c == 3 || c == 6 || c == 7 ? 1.0 : 0.0,
                  c >= 4 ? 1.0 : 0.0};
    lowest = std::fmin(lowest, MultilinearJacobian(corners, xi));
  }
  EXPECT_GT(lowest, 0.0);
  double inner = 1.0;
  for (int a = 0; a <= 2; ++a) {
    for (int b = 0; b <= 2; ++b) {
      for (int c = 0; c <= 2; ++c) {
        inner = std::fmin(
            inner, MultilinearJacobian(corners, {0.5 * a, 0.5 * b, 0.5 * c}));
      }
    }
  }
  EXPECT_LT(inner, 0.0);
  Result<UnstructuredMesh<3>> h = MakeUnstructuredMesh<3>(
      CellType::kHexahedron, x, std::vector<index_t>{0, 1, 2, 3, 4, 5, 6, 7});
  ASSERT_TRUE(h.ok()) << h.status().message();
  const Result<UnstructuredMesh<3>> r = RefineUniformly(*h);
  ASSERT_FALSE(r.ok());
  EXPECT_EQ(r.status().code(), ErrorCode::kInvalidArgument);
}

// The count check that runs before any allocation, on its own, at and
// above the limit 2^31 (meshes that large are not built in a test).
TEST(MeshRefinement, CountsAboveTheLimitAreRefusedBeforeAllocation) {
  namespace detail = internal_kernels_mesh_refinement;
  constexpr extent_t kCap = extent_t{1} << 31;
  // Tetrahedra: 8 children, so 2^28 cells are the most.
  EXPECT_TRUE(
      detail::RefinedVertices(CellType::kTetrahedron, 10, 20, 0, kCap / 8)
          .ok());
  EXPECT_EQ(
      detail::RefinedVertices(CellType::kTetrahedron, 10, 20, 0, (kCap / 8) + 1)
          .status()
          .code(),
      ErrorCode::kShape);
  // Triangles: 4 children; hexahedra add faces and centres.
  EXPECT_EQ(
      detail::RefinedVertices(CellType::kTriangle, 1, 1, 0, (kCap / 4) + 1)
          .status()
          .code(),
      ErrorCode::kShape);
  EXPECT_EQ(*detail::RefinedVertices(CellType::kHexahedron, 27, 54, 36, 8),
            27 + 54 + 36 + 8);
  EXPECT_EQ(*detail::RefinedVertices(CellType::kQuadrilateral, 9, 12, 0, 4),
            9 + 12 + 4);
  EXPECT_EQ(*detail::RefinedVertices(CellType::kTriangle, kCap - 5, 5, 0, 1),
            kCap);
  EXPECT_EQ(detail::RefinedVertices(CellType::kTriangle, kCap - 5, 6, 0, 1)
                .status()
                .code(),
            ErrorCode::kShape);
  // Sums of counts that would overflow 32 bits are counted in 64.
  EXPECT_EQ(detail::RefinedVertices(CellType::kHexahedron, kCap, 12 * kCap,
                                    6 * kCap, kCap)
                .status()
                .code(),
            ErrorCode::kShape);
}

}  // namespace
}  // namespace imce
