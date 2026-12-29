// SPDX-License-Identifier: Apache-2.0
// Tests of RedGreenMesh (kernels/mesh/adapt/include/imce/kernels/mesh/
// red_green_mesh.h) against hand-derived cases and the oracles of
// adapt_test_support.h: exact conformity, areas (a red cell 4^-level of
// its root, a green one half of that), boundary length, and a brute-force
// evaluator of piecewise linear functions.
#include "imce/kernels/mesh/red_green_mesh.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

#include "adapt_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/adapt_transfer.h"
#include "imce/kernels/mesh/mesh_generation.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/unstructured_mesh.h"

namespace imce {
namespace {

using adapt_test::Lcg;
using adapt_test::RandomMarks;

// The unit square as the triangles (0, 1, 3) and (0, 3, 2) of the corners
// 0 (0, 0), 1 (1, 0), 2 (0, 1), 3 (1, 1).
UnstructuredMesh<2> Square() {
  const std::array<double, 8> x{0, 0, 1, 0, 0, 1, 1, 1};
  const std::array<index_t, 6> c{0, 1, 3, 0, 3, 2};
  Result<UnstructuredMesh<2>> m =
      MakeUnstructuredMesh<2>(CellType::kTriangle, x, c);
  EXPECT_TRUE(m.ok());
  return std::move(*m);
}

RedGreenMesh Make(const UnstructuredMesh<2>& mesh,
                  const AdaptLimits& limits = AdaptLimits{}) {
  Result<RedGreenMesh> r = MakeRedGreenMesh(mesh, limits);
  EXPECT_TRUE(r.ok());
  return r.ok() ? *r : RedGreenMesh{};
}

std::vector<std::uint8_t> Only(const RedGreenMesh& m,
                               std::initializer_list<index_t> cells) {
  std::vector<std::uint8_t> marks(static_cast<std::size_t>(m.cell_count()), 0);
  for (const index_t c : cells) {
    marks.at(static_cast<std::size_t>(c)) = 1;
  }
  return marks;
}

void ExpectSame(const RedGreenMesh& a, const RedGreenMesh& b) {
  ASSERT_EQ(a.cell_count(), b.cell_count());
  ASSERT_EQ(a.vertex_count(), b.vertex_count());
  EXPECT_EQ(a.root_count(), b.root_count());
  EXPECT_EQ(a.limits().max_level, b.limits().max_level);
  EXPECT_EQ(a.limits().max_entities, b.limits().max_entities);
  EXPECT_EQ(a.red_leaf_count(), b.red_leaf_count());
  for (index_t v = 0; v < a.vertex_count(); ++v) {
    EXPECT_EQ(a.Vertex(v), b.Vertex(v));
  }
  for (index_t c = 0; c < a.cell_count(); ++c) {
    for (int j = 0; j < 3; ++j) {
      EXPECT_EQ(a.CellVertex(c, j), b.CellVertex(c, j));
    }
    EXPECT_EQ(a.CellGreen(c), b.CellGreen(c));
    EXPECT_EQ(a.CellLevel(c), b.CellLevel(c));
    EXPECT_EQ(a.CellRoot(c), b.CellRoot(c));
  }
}

void ExpectCells(const RedGreenMesh& m,
                 const std::vector<std::array<index_t, 3>>& cells,
                 const std::vector<bool>& green) {
  ASSERT_EQ(m.cell_count(), static_cast<extent_t>(cells.size()));
  for (index_t c = 0; c < m.cell_count(); ++c) {
    const auto i = static_cast<std::size_t>(c);
    for (int j = 0; j < 3; ++j) {
      EXPECT_EQ(m.CellVertex(c, j), cells[i][static_cast<std::size_t>(j)])
          << "cell " << c;
    }
    EXPECT_EQ(m.CellGreen(c), green[i]) << "cell " << c;
  }
}

// Derived by hand from the rules of the header. Refining cell 0
// (0, 1, 3) red adds m_13 = 4 (1, 1/2), m_30 = 5 (1/2, 1/2) and
// m_01 = 6 (1/2, 0) in the order of the edges opposite corners 0, 1, 2;
// cell (0, 3, 2) then has its edge (0, 3), opposite corner 2, hanging and
// becomes the green pair (2, 0, 5), (2, 5, 3).
TEST(RedGreenMesh, HandCases) {
  RedGreenMesh m = Make(Square());
  ASSERT_EQ(m.cell_count(), 2);
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  ASSERT_EQ(m.vertex_count(), 7);
  EXPECT_EQ(m.Vertex(4), (GeometryPoint<2>{1.0, 0.5}));
  EXPECT_EQ(m.Vertex(5), (GeometryPoint<2>{0.5, 0.5}));
  EXPECT_EQ(m.Vertex(6), (GeometryPoint<2>{0.5, 0.0}));
  ExpectCells(
      m, {{0, 6, 5}, {6, 1, 4}, {5, 4, 3}, {4, 5, 6}, {2, 0, 5}, {2, 5, 3}},
      {false, false, false, false, true, true});
  EXPECT_EQ(m.red_leaf_count(), 5);
  const RedGreenMesh one = m;

  // Marking a green cell refines its red leaf (0, 3, 2) red: m_32 = 7,
  // m_20 = 8 are new, m_03 = 5 exists.
  ASSERT_TRUE(m.Refine(Only(m, {4})).ok());
  ASSERT_EQ(m.vertex_count(), 9);
  EXPECT_EQ(m.Vertex(7), (GeometryPoint<2>{0.5, 1.0}));
  EXPECT_EQ(m.Vertex(8), (GeometryPoint<2>{0.0, 0.5}));
  ExpectCells(m,
              {{0, 6, 5},
               {6, 1, 4},
               {5, 4, 3},
               {4, 5, 6},
               {0, 5, 8},
               {5, 3, 7},
               {8, 7, 2},
               {7, 8, 5}},
              std::vector<bool>(8, false));

  // Closure: refining (6, 1, 4) and (5, 4, 3) leaves (4, 5, 6) with two
  // hanging edges, so it is refined red; then (0, 3, 2) has the hanging
  // edge (0, 3) whose half (5, 3) is hanging, so it is refined red too.
  // Then (0, 6, 5) (edge (6, 5) hanging) and (5, 3, 7) (edge (5, 3)) are
  // green pairs: 2 + 4 + 4 + 4 + 1 + 2 + 1 + 1 = 19 cells and
  // 7 + 3 + 3 + 1 + 2 = 16 vertices.
  m = one;
  ASSERT_TRUE(m.Refine(Only(m, {1, 2})).ok());
  EXPECT_EQ(m.cell_count(), 19);
  EXPECT_EQ(m.vertex_count(), 16);
  std::set<std::array<GeometryPoint<2>, 3>> greens;
  for (index_t c = 0; c < m.cell_count(); ++c) {
    if (m.CellGreen(c)) {
      greens.insert({m.Vertex(m.CellVertex(c, 0)), m.Vertex(m.CellVertex(c, 1)),
                     m.Vertex(m.CellVertex(c, 2))});
    }
  }
  const std::set<std::array<GeometryPoint<2>, 3>> expected{
      {{{0.0, 0.0}, {0.5, 0.0}, {0.5, 0.25}}},
      {{{0.0, 0.0}, {0.5, 0.25}, {0.5, 0.5}}},
      {{{0.5, 1.0}, {0.5, 0.5}, {0.75, 0.75}}},
      {{{0.5, 1.0}, {0.75, 0.75}, {1.0, 1.0}}}};
  EXPECT_EQ(greens, expected);
  Result<UnstructuredMesh<2>> u = m.Mesh();
  ASSERT_TRUE(u.ok());
  EXPECT_EQ(adapt_test::NonConformities<2>(*u), 0);
  EXPECT_EQ(u->repaired_cells(), 0);
}

TEST(RedGreenMesh, CoarseningNeedsTheWholeFamily) {
  RedGreenMesh m = Make(Square());
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  const RedGreenMesh before = m;
  for (index_t skip = 0; skip < 4; ++skip) {
    std::vector<std::uint8_t> marks(6, 1);
    marks[static_cast<std::size_t>(skip)] = 0;
    ASSERT_TRUE(m.Coarsen(marks).ok());
    ExpectSame(m, before);
  }
  // The four children marked (the green pair need not be): merged.
  ASSERT_TRUE(m.Coarsen(Only(m, {0, 1, 2, 3})).ok());
  ExpectSame(m, Make(Square()));
  // Roots are never coarsened.
  ASSERT_TRUE(m.Coarsen(std::vector<std::uint8_t>(2, 1)).ok());
  ExpectSame(m, Make(Square()));
  // In the closure case of HandCases the cells are, depth first: the green
  // pair of (0, 6, 5) (0, 1), the children of (6, 1, 4) (2 to 5), of
  // (5, 4, 3) (6 to 9) and of (4, 5, 6) (10 to 13), then (0, 5, 8) (14),
  // the green pair of (5, 3, 7) (15, 16), (8, 7, 2) (17), (7, 8, 5) (18).
  RedGreenMesh w = Make(Square());
  ASSERT_TRUE(w.Refine(Only(w, {0})).ok());
  ASSERT_TRUE(w.Refine(Only(w, {1, 2})).ok());
  ASSERT_EQ(w.cell_count(), 19);
  const RedGreenMesh closed = w;
  // Restoring (4, 5, 6) alone would leave its edges (6, 4) and (4, 5)
  // hanging (its neighbours (6, 1, 4) and (5, 4, 3) stay refined): refused.
  ASSERT_TRUE(w.Coarsen(Only(w, {10, 11, 12, 13})).ok());
  ExpectSame(w, closed);
  // With the children of (6, 1, 4) marked too, both are restored: then
  // (4, 5, 6) has the one hanging edge (4, 5) (a green pair) and
  // (0, 6, 5) none: 1 + 1 + 4 + 2 + 1 + 2 + 1 + 1 = 13 cells.
  ASSERT_TRUE(w.Coarsen(Only(w, {2, 3, 4, 5, 10, 11, 12, 13})).ok());
  EXPECT_EQ(w.cell_count(), 13);
  EXPECT_FALSE(w.CellGreen(0));
  EXPECT_FALSE(w.CellGreen(1));
  EXPECT_TRUE(w.CellGreen(6));
  EXPECT_TRUE(w.CellGreen(7));
  Result<UnstructuredMesh<2>> u = w.Mesh();
  ASSERT_TRUE(u.ok());
  EXPECT_EQ(adapt_test::NonConformities<2>(*u), 0);
}

// Random red refinements keep the mesh conforming; areas follow the
// levels; the area and boundary length add up.
TEST(RedGreenMesh, RandomRefinementConforms) {
  const GeometryPoint<2> lo{0.0, 0.0};
  const GeometryPoint<2> hi{3.0, 1.0};
  Result<UnstructuredMesh<2>> box =
      MakeBoxMesh<2>(lo, hi, {4, 2}, CellType::kTriangle);
  ASSERT_TRUE(box.ok());
  RedGreenMesh m = Make(*box);
  Lcg rng(81);
  for (int r = 0; r < 6; ++r) {
    ASSERT_TRUE(m.Refine(RandomMarks(rng, m.cell_count(), 4)).ok());
    Result<UnstructuredMesh<2>> u = m.Mesh();
    ASSERT_TRUE(u.ok());
    EXPECT_EQ(u->repaired_cells(), 0);
    EXPECT_EQ(adapt_test::NonConformities<2>(*u), 0);
    double area = 0.0;
    for (index_t c = 0; c < m.cell_count(); ++c) {
      const double root = box->CellMeasure(m.CellRoot(c));
      const double expected =
          std::ldexp(root, (-2 * m.CellLevel(c)) - (m.CellGreen(c) ? 1 : 0));
      EXPECT_NEAR(u->CellMeasure(c), expected, 1e-13 * root);
      area += u->CellMeasure(c);
    }
    EXPECT_NEAR(area, 3.0, 1e-13);
    EXPECT_NEAR(adapt_test::BoundaryMeasure<2>(*u), 8.0, 1e-13);
    for (index_t v = 0; v < box->vertex_count(); ++v) {
      EXPECT_EQ(m.Vertex(v), box->Vertex(v));
    }
  }
  // Coarsening everything, call after call, returns the initial mesh.
  for (int r = 0; r < 64; ++r) {
    const extent_t before = m.cell_count();
    ASSERT_TRUE(m.Coarsen(std::vector<std::uint8_t>(
                              static_cast<std::size_t>(m.cell_count()), 1))
                    .ok());
    Result<UnstructuredMesh<2>> u = m.Mesh();
    ASSERT_TRUE(u.ok());
    EXPECT_EQ(adapt_test::NonConformities<2>(*u), 0);
    if (m.cell_count() == before) {
      break;
    }
  }
  ExpectSame(m, Make(*box));
}

// Refining and then coarsening, call after call, with the cells of a level
// above that of the old cell holding their centroid marked, restores the
// mesh.
TEST(RedGreenMesh, RefineThenCoarsenRestoresTheMesh) {
  Result<UnstructuredMesh<2>> box =
      MakeBoxMesh<2>({0.0, 0.0}, {1.0, 3.0}, {2, 3}, CellType::kTriangle);
  ASSERT_TRUE(box.ok());
  RedGreenMesh m = Make(*box);
  Lcg rng(82);
  for (int r = 0; r < 3; ++r) {
    ASSERT_TRUE(m.Refine(RandomMarks(rng, m.cell_count(), 3)).ok());
  }
  for (int r = 0; r < 3; ++r) {
    const RedGreenMesh before = m;
    Result<UnstructuredMesh<2>> old = before.Mesh();
    ASSERT_TRUE(old.ok());
    ASSERT_TRUE(m.Refine(RandomMarks(rng, m.cell_count(), 3)).ok());
    for (int k = 0; k < 64; ++k) {
      Result<UnstructuredMesh<2>> now = m.Mesh();
      ASSERT_TRUE(now.ok());
      std::vector<std::uint8_t> created(
          static_cast<std::size_t>(m.cell_count()));
      for (index_t c = 0; c < m.cell_count(); ++c) {
        const index_t h =
            adapt_test::CellHolding<2>(*old, now->CellCentroid(c));
        ASSERT_GE(h, 0);
        created[static_cast<std::size_t>(c)] =
            m.CellLevel(c) > before.CellLevel(h) ? 1 : 0;
      }
      const extent_t n = m.cell_count();
      ASSERT_TRUE(m.Coarsen(created).ok());
      if (m.cell_count() == n) {
        break;
      }
    }
    ExpectSame(m, before);
  }
}

TEST(RedGreenMesh, VertexTransfer) {
  Result<UnstructuredMesh<2>> box =
      MakeBoxMesh<2>({0.0, 0.0}, {1.0, 1.0}, {2, 2}, CellType::kTriangle);
  ASSERT_TRUE(box.ok());
  RedGreenMesh m = Make(*box);
  Lcg rng(83);
  std::vector<double> u(static_cast<std::size_t>(m.vertex_count()));
  std::vector<double> p(u.size());
  const auto linear = [](const GeometryPoint<2>& x) {
    return 0.25 - x[0] + (3.0 * x[1]);
  };
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    const GeometryPoint<2> x = m.Vertex(v);
    u[static_cast<std::size_t>(v)] = std::exp(x[0]) * std::sin(3.0 * x[1]);
    p[static_cast<std::size_t>(v)] = linear(x);
  }
  for (int r = 0; r < 7; ++r) {
    Result<UnstructuredMesh<2>> old = m.Mesh();
    ASSERT_TRUE(old.ok());
    const extent_t old_vertices = m.vertex_count();
    AdaptTransfer t;
    const bool refine = r < 5;
    ASSERT_TRUE((refine ? m.Refine(RandomMarks(rng, m.cell_count(), 3), &t)
                        : m.Coarsen(RandomMarks(rng, m.cell_count(), 1), &t))
                    .ok());
    EXPECT_EQ(t.old_vertices, old_vertices);
    std::vector<double> nu(static_cast<std::size_t>(m.vertex_count()));
    std::vector<double> np(nu.size());
    ASSERT_TRUE(TransferVertexValues(t, u, nu).ok());
    ASSERT_TRUE(TransferVertexValues(t, p, np).ok());
    for (index_t v = 0; v < m.vertex_count(); ++v) {
      const auto i = static_cast<std::size_t>(v);
      const GeometryPoint<2> x = m.Vertex(v);
      EXPECT_NEAR(np[i], linear(x), 1e-14);
      if (refine) {
        if (v < old_vertices) {
          EXPECT_EQ(nu[i], u[i]);
        }
        // The old function's value at the vertex.
        EXPECT_NEAR(nu[i], adapt_test::EvaluateP1<2>(*old, u, x), 1e-14);
      } else {
        index_t o = -1;
        for (index_t k = 0; k < old->vertex_count(); ++k) {
          o = old->Vertex(k) == x ? k : o;
        }
        ASSERT_GE(o, 0);
        EXPECT_EQ(nu[i], u[static_cast<std::size_t>(o)]);
      }
    }
    // No cell transfer.
    std::vector<double> q(static_cast<std::size_t>(old->cell_count()), 1.0);
    std::vector<double> nq(static_cast<std::size_t>(m.cell_count()), 2.0);
    EXPECT_EQ(TransferCellValues(t, q, nq).code(), ErrorCode::kInvalidState);
    for (const double x : nq) {
      EXPECT_EQ(x, 2.0);
    }
    u = nu;
    p = np;
  }
}

// At the resolution: the triangle (1, 0), (1 + 2d, 0), (1, 2d), d = 2^-52,
// with u = 0, 1, 2 at its corners (the linear field (x - 1) / (2d) + y / d)
// refined red at its exact midpoints: by hand m_12 = (1 + d, d) with
// u = 3/2, m_20 = (1, d) with u = 1, m_01 = (1 + d, 0) with u = 1/2, and
// four children of area d^2 / 2 each.
TEST(RedGreenMesh, AtTheResolution) {
  const double d = 0x1p-52;
  const std::array<double, 6> x{1.0, 0.0, 1.0 + (2 * d), 0.0, 1.0, 2 * d};
  const std::array<index_t, 3> c{0, 1, 2};
  Result<UnstructuredMesh<2>> mesh =
      MakeUnstructuredMesh<2>(CellType::kTriangle, x, c);
  ASSERT_TRUE(mesh.ok());
  RedGreenMesh m = Make(*mesh);
  AdaptTransfer t;
  ASSERT_TRUE(m.Refine(Only(m, {0}), &t).ok());
  ASSERT_EQ(m.vertex_count(), 6);
  EXPECT_EQ(m.Vertex(3), (GeometryPoint<2>{1.0 + d, d}));
  EXPECT_EQ(m.Vertex(4), (GeometryPoint<2>{1.0, d}));
  EXPECT_EQ(m.Vertex(5), (GeometryPoint<2>{1.0 + d, 0.0}));
  const std::vector<double> u{0.0, 1.0, 2.0};
  std::vector<double> nu(6);
  ASSERT_TRUE(TransferVertexValues(t, u, nu).ok());
  EXPECT_EQ(nu, (std::vector<double>{0.0, 1.0, 2.0, 1.5, 1.0, 0.5}));
  Result<UnstructuredMesh<2>> fine = m.Mesh();
  ASSERT_TRUE(fine.ok());
  ASSERT_EQ(fine->cell_count(), 4);
  for (index_t k = 0; k < 4; ++k) {
    EXPECT_EQ(fine->CellMeasure(k), 0x1p-105);
  }
}

// A refused call changes nothing: the mesh and every transfer field.
void ExpectRefused(RedGreenMesh& m, bool refine,
                   const std::vector<std::uint8_t>& marks,
                   std::string_view word) {
  const RedGreenMesh before = m;
  const AdaptTransfer sentinel = adapt_test::SentinelTransfer();
  AdaptTransfer t = sentinel;
  const Status s = refine ? m.Refine(marks, &t) : m.Coarsen(marks, &t);
  EXPECT_EQ(s.code(), ErrorCode::kNumerical);
  EXPECT_NE(s.message().find(word), std::string_view::npos) << s.message();
  ExpectSame(m, before);
  EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
}

RedGreenMesh FromPoints(const std::vector<double>& x,
                        const std::vector<index_t>& c) {
  Result<UnstructuredMesh<2>> mesh =
      MakeUnstructuredMesh<2>(CellType::kTriangle, x, c);
  EXPECT_TRUE(mesh.ok());
  return mesh.ok() ? Make(*mesh) : RedGreenMesh{};
}

// Midpoints that are not exact refuse the whole call (d = 2^-52,
// P(i, j) = (1 + i d, 1 + j d)): the edge (1, 0)-(1 + d, 0); the
// reviewer's triangle (1, 0), (1 + 3d, 0), (1 + 3d, 2d); the reviewer's
// coarsening fixture P(0,0), P(2,3), P(5,10), P(8,0), whose refinement is
// refused already; and two disjoint triangles P(0,2), P(8,3), P(0,10) and
// P(2,2), P(1,0), P(3,0), where the rounded midpoint P(4,2) would put
// P(2,2) inside a new edge. A degenerate green cell is refused by Refine
// and by Coarsen: A = (8, 0), B = (12, 0), C = (-2^54, 2) and
// D = (-12, -2^56 - 384), triangles (A, B, C) and (B, A, D); the green
// cell (C, A, m) of (A, B, C) at m = (10, 0) has rounded differences
// (2^54, -2) twice (a zero determinant with or without fused
// multiply-add), while every red child of both is regular.
TEST(RedGreenMesh, NumericalRefusals) {
  const double d = 0x1p-52;
  const std::string_view inexact = "not exactly representable";
  RedGreenMesh a = FromPoints({1.0, 0.0, 1.0, 1.0, 1.0 + d, 0.0}, {0, 1, 2});
  ExpectRefused(a, true, {1}, inexact);
  RedGreenMesh b = FromPoints(
      {1.0, 0.0, 1.0 + (3 * d), 0.0, 1.0 + (3 * d), 2 * d}, {0, 1, 2});
  ExpectRefused(b, true, {1}, inexact);
  const auto p = [d](double i, double j) {
    return std::array<double, 2>{1.0 + (i * d), 1.0 + (j * d)};
  };
  std::vector<double> four;
  for (const std::array<double, 2>& q : {p(0, 0), p(2, 3), p(5, 10), p(8, 0)}) {
    four.insert(four.end(), q.begin(), q.end());
  }
  RedGreenMesh e = FromPoints(four, {0, 1, 2, 1, 0, 3});
  ExpectRefused(e, true, {1, 1}, inexact);
  std::vector<double> two;
  for (const std::array<double, 2>& q :
       {p(0, 2), p(8, 3), p(0, 10), p(2, 2), p(1, 0), p(3, 0)}) {
    two.insert(two.end(), q.begin(), q.end());
  }
  RedGreenMesh f = FromPoints(two, {0, 1, 2, 3, 4, 5});
  ExpectRefused(f, true, {1, 0}, inexact);
  const std::vector<double> flat{8.0,     0.0, 12.0,  0.0,
                                 -0x1p54, 2.0, -12.0, -0x1p56 - 384.0};
  RedGreenMesh g = FromPoints(flat, {0, 1, 2, 1, 0, 3});
  // Refining (B, A, D) alone makes (A, B, C) the green pair.
  ExpectRefused(g, true, {0, 1}, "degenerate");
  // Refining both is regular; restoring (A, B, C) alone makes it green.
  ASSERT_TRUE(g.Refine(std::vector<std::uint8_t>{1, 1}).ok());
  ASSERT_EQ(g.cell_count(), 8);
  ExpectRefused(g, false, {1, 1, 1, 1, 0, 0, 0, 0}, "degenerate");
}

TEST(RedGreenMesh, Refusals) {
  Result<UnstructuredMesh<2>> quads =
      MakeBoxMesh<2>({0.0, 0.0}, {1.0, 1.0}, {1, 1}, CellType::kQuadrilateral);
  ASSERT_TRUE(quads.ok());
  EXPECT_EQ(MakeRedGreenMesh(*quads).status().code(), ErrorCode::kUnsupported);
  EXPECT_EQ(MakeRedGreenMesh(UnstructuredMesh<2>{}).status().code(),
            ErrorCode::kUnsupported);
  const UnstructuredMesh<2> square = Square();
  for (const AdaptLimits bad :
       {AdaptLimits{-1, 100}, AdaptLimits{21, 100}, AdaptLimits{5, 0},
        AdaptLimits{5, kMaxAdaptEntities + 1}}) {
    EXPECT_EQ(MakeRedGreenMesh(square, bad).status().code(),
              ErrorCode::kInvalidArgument);
  }
  EXPECT_EQ(MakeRedGreenMesh(square, AdaptLimits{20, 3}).status().code(),
            ErrorCode::kOverflow);

  RedGreenMesh m = Make(square, AdaptLimits{1, 7});
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  ASSERT_EQ(m.cell_count(), 6);
  ASSERT_EQ(m.vertex_count(), 7);
  const RedGreenMesh before = m;
  const AdaptTransfer sentinel = adapt_test::SentinelTransfer();
  AdaptTransfer t = sentinel;
  for (const std::size_t n : {std::size_t{5}, std::size_t{7}}) {
    const std::vector<std::uint8_t> marks(n, 1);
    EXPECT_EQ(m.Refine(marks, &t).code(), ErrorCode::kShape);
    ExpectSame(m, before);
    EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
    EXPECT_EQ(m.Coarsen(marks, &t).code(), ErrorCode::kShape);
    ExpectSame(m, before);
    EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
  }
  // Cell 0 is of level 1, the limit.
  const Status level = m.Refine(Only(m, {0}), &t);
  EXPECT_EQ(level.code(), ErrorCode::kOverflow);
  EXPECT_NE(level.message().find("maximum level"), std::string_view::npos);
  ExpectSame(m, before);
  EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
  // Refining the green pair's root red gives 8 cells and 9 vertices.
  const Status many = m.Refine(Only(m, {4}), &t);
  EXPECT_EQ(many.code(), ErrorCode::kOverflow);
  ExpectSame(m, before);
  EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
}

TEST(RedGreenMesh, DefaultMeshIsEmpty) {
  const RedGreenMesh m;
  EXPECT_EQ(m.cell_count(), 0);
  EXPECT_EQ(m.vertex_count(), 0);
  EXPECT_EQ(m.red_leaf_count(), 0);
}

}  // namespace
}  // namespace imce
