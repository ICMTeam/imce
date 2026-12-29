// SPDX-License-Identifier: Apache-2.0
// Tests of BisectionMesh (kernels/mesh/adapt/include/imce/kernels/mesh/
// bisection_mesh.h) against a hand-derived 2D case and oracles written in
// adapt_test_support.h: exact conformity (no vertex strictly inside an
// edge or face of a cell), measures, boundary measure, and a brute-force
// evaluator of piecewise linear functions.
#include "imce/kernels/mesh/bisection_mesh.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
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

template <std::size_t D>
UnstructuredMesh<D> Box(const std::array<extent_t, D>& cells,
                        const GeometryPoint<D>& hi) {
  const GeometryPoint<D> lo{};
  const CellType type = BisectionMesh<D>::cell_type();
  Result<UnstructuredMesh<D>> m = MakeBoxMesh<D>(lo, hi, cells, type);
  EXPECT_TRUE(m.ok());
  return m.ok() ? std::move(*m) : UnstructuredMesh<D>{};
}

template <std::size_t D>
BisectionMesh<D> Make(const UnstructuredMesh<D>& mesh,
                      const AdaptLimits& limits = AdaptLimits{}) {
  Result<BisectionMesh<D>> r = MakeBisectionMesh<D>(mesh, limits);
  EXPECT_TRUE(r.ok());
  return r.ok() ? *r : BisectionMesh<D>{};
}

template <std::size_t D>
std::vector<std::uint8_t> Only(const BisectionMesh<D>& m,
                               std::initializer_list<index_t> cells) {
  std::vector<std::uint8_t> marks(static_cast<std::size_t>(m.cell_count()), 0);
  for (const index_t c : cells) {
    marks.at(static_cast<std::size_t>(c)) = 1;
  }
  return marks;
}

template <std::size_t D>
void ExpectSame(const BisectionMesh<D>& a, const BisectionMesh<D>& b) {
  ASSERT_EQ(a.cell_count(), b.cell_count());
  ASSERT_EQ(a.vertex_count(), b.vertex_count());
  EXPECT_EQ(a.root_count(), b.root_count());
  EXPECT_EQ(a.limits().max_level, b.limits().max_level);
  EXPECT_EQ(a.limits().max_entities, b.limits().max_entities);
  for (index_t v = 0; v < a.vertex_count(); ++v) {
    EXPECT_EQ(a.Vertex(v), b.Vertex(v));
  }
  for (index_t c = 0; c < a.cell_count(); ++c) {
    for (int j = 0; j <= static_cast<int>(D); ++j) {
      EXPECT_EQ(a.CellVertex(c, j), b.CellVertex(c, j));
    }
    EXPECT_EQ(a.CellTag(c), b.CellTag(c));
    EXPECT_EQ(a.CellLevel(c), b.CellLevel(c));
    EXPECT_EQ(a.CellRoot(c), b.CellRoot(c));
  }
}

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

// Derived by hand from the bisection rule of the header. The initial
// simplices are (0, 1, 3) and (0, 2, 3), tag 2. Step 1 bisects cell 0 at
// z4 = (1/2, 1/2) on (0, 3); the closure bisects (0, 2, 3) there too.
// Step 2 bisects (0, 1, 4) (tag 1, edge (0, 1)) at z5 = (1/2, 0). Step 3
// bisects (0, 5, 4) (tag 2, edge (0, 4)) at z6 = (1/4, 1/4); the closure
// bisects (0, 2, 4) (tag 1, edge (0, 2)) at z7 = (0, 1/2), then its child
// (0, 7, 4) (tag 2, edge (0, 4)) at z6.
TEST(BisectionMesh, HandCase) {
  BisectionMesh<2> m = Make<2>(Square());
  ASSERT_EQ(m.cell_count(), 2);
  EXPECT_EQ(m.CellVertex(1, 0), 0);
  EXPECT_EQ(m.CellVertex(1, 1), 2);
  EXPECT_EQ(m.CellVertex(1, 2), 3);
  EXPECT_EQ(m.CellTag(0), 2);
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  const std::array<std::array<index_t, 3>, 4> one{
      {{0, 1, 4}, {1, 3, 4}, {0, 2, 4}, {2, 3, 4}}};
  ASSERT_EQ(m.cell_count(), 4);
  ASSERT_EQ(m.vertex_count(), 5);
  EXPECT_EQ(m.Vertex(4), (GeometryPoint<2>{0.5, 0.5}));
  for (index_t c = 0; c < 4; ++c) {
    for (int j = 0; j < 3; ++j) {
      EXPECT_EQ(m.CellVertex(c, j),
                one[static_cast<std::size_t>(c)][static_cast<std::size_t>(j)]);
    }
    EXPECT_EQ(m.CellTag(c), 1);
    EXPECT_EQ(m.CellLevel(c), 1);
  }
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  ASSERT_EQ(m.cell_count(), 5);
  EXPECT_EQ(m.Vertex(5), (GeometryPoint<2>{0.5, 0.0}));
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  const std::array<std::array<index_t, 3>, 8> three{{{0, 5, 6},
                                                     {5, 4, 6},
                                                     {1, 5, 4},
                                                     {1, 3, 4},
                                                     {0, 7, 6},
                                                     {7, 4, 6},
                                                     {2, 7, 4},
                                                     {2, 3, 4}}};
  const std::array<int, 8> tags{1, 1, 2, 1, 1, 1, 2, 1};
  const std::array<int, 8> levels{3, 3, 2, 1, 3, 3, 2, 1};
  ASSERT_EQ(m.cell_count(), 8);
  ASSERT_EQ(m.vertex_count(), 8);
  EXPECT_EQ(m.Vertex(6), (GeometryPoint<2>{0.25, 0.25}));
  EXPECT_EQ(m.Vertex(7), (GeometryPoint<2>{0.0, 0.5}));
  for (index_t c = 0; c < 8; ++c) {
    const auto i = static_cast<std::size_t>(c);
    for (int j = 0; j < 3; ++j) {
      EXPECT_EQ(m.CellVertex(c, j), three[i][static_cast<std::size_t>(j)]);
    }
    EXPECT_EQ(m.CellTag(c), tags[i]);
    EXPECT_EQ(m.CellLevel(c), levels[i]);
    EXPECT_EQ(m.CellRoot(c), c < 4 ? 0 : 1);
  }
  Result<UnstructuredMesh<2>> u = m.Mesh();
  ASSERT_TRUE(u.ok());
  EXPECT_EQ(adapt_test::NonConformities<2>(*u), 0);
}

// Derived by hand from the bisection rule of the header. The intervals
// (0, 1) and (1, 2) of the points 0, 1, 3 (tag 1). Bisecting cell 0 at
// z3 = 1/2 gives (0, 3) and (1, 3), tag 1; bisecting (1, 3) at z4 = 3/4
// gives (1, 4) and (3, 4).
TEST(BisectionMesh, HandCase1D) {
  const std::array<double, 3> x{0.0, 1.0, 3.0};
  const std::array<index_t, 4> c{0, 1, 1, 2};
  Result<UnstructuredMesh<1>> mesh =
      MakeUnstructuredMesh<1>(CellType::kInterval, x, c);
  ASSERT_TRUE(mesh.ok());
  BisectionMesh<1> m = Make<1>(*mesh);
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  ASSERT_EQ(m.cell_count(), 3);
  ASSERT_EQ(m.vertex_count(), 4);
  EXPECT_EQ(m.Vertex(3)[0], 0.5);
  ASSERT_TRUE(m.Refine(Only(m, {1})).ok());
  const std::array<std::array<index_t, 2>, 4> cells{
      {{0, 3}, {1, 4}, {3, 4}, {1, 2}}};
  const std::array<int, 4> levels{1, 2, 2, 0};
  ASSERT_EQ(m.cell_count(), 4);
  ASSERT_EQ(m.vertex_count(), 5);
  EXPECT_EQ(m.Vertex(4)[0], 0.75);
  for (index_t k = 0; k < 4; ++k) {
    const auto i = static_cast<std::size_t>(k);
    EXPECT_EQ(m.CellVertex(k, 0), cells[i][0]);
    EXPECT_EQ(m.CellVertex(k, 1), cells[i][1]);
    EXPECT_EQ(m.CellTag(k), 1);
    EXPECT_EQ(m.CellLevel(k), levels[i]);
    EXPECT_EQ(m.CellRoot(k), k < 3 ? 0 : 1);
  }
}

// Derived by hand from the bisection rule of the header. The Kuhn
// tetrahedron (0, 1, 2, 3) of (0,0,0), (1,0,0), (1,1,0), (1,1,1), tag 3.
// Step 1 bisects it at z4 = (1/2, 1/2, 1/2) on (0, 3): (0, 1, 2, 4) and
// (1, 2, 3, 4), tag 2. Step 2 bisects (0, 1, 2, 4) at z5 = (1/2, 1/2, 0)
// on (0, 2): (0, 1, 5, 4) and (1, 2, 5, 4), tag 1. Step 3 bisects
// (1, 2, 5, 4) at z6 = (1, 1/2, 0) on (1, 2): (1, 6, 5, 4) and
// (2, 6, 5, 4), tag 3; the closure bisects (1, 2, 3, 4), which has the
// edge (1, 2), at z7 = (1, 1/2, 1/2) on (1, 3): (1, 2, 7, 4) and
// (2, 3, 7, 4), tag 1; then (1, 2, 7, 4) at z6: (1, 6, 7, 4) and
// (2, 6, 7, 4), tag 3.
TEST(BisectionMesh, HandCase3D) {
  const std::array<double, 12> x{0, 0, 0, 1, 0, 0, 1, 1, 0, 1, 1, 1};
  const std::array<index_t, 4> c{0, 1, 2, 3};
  Result<UnstructuredMesh<3>> mesh =
      MakeUnstructuredMesh<3>(CellType::kTetrahedron, x, c);
  ASSERT_TRUE(mesh.ok());
  BisectionMesh<3> m = Make<3>(*mesh);
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  ASSERT_EQ(m.cell_count(), 2);
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  ASSERT_EQ(m.cell_count(), 3);
  ASSERT_TRUE(m.Refine(Only(m, {1})).ok());
  const std::array<std::array<index_t, 4>, 6> cells{{{0, 1, 5, 4},
                                                     {1, 6, 5, 4},
                                                     {2, 6, 5, 4},
                                                     {1, 6, 7, 4},
                                                     {2, 6, 7, 4},
                                                     {2, 3, 7, 4}}};
  const std::array<int, 6> tags{1, 3, 3, 3, 3, 1};
  const std::array<int, 6> levels{2, 3, 3, 3, 3, 2};
  const std::array<GeometryPoint<3>, 4> points{
      {{0.5, 0.5, 0.5}, {0.5, 0.5, 0.0}, {1.0, 0.5, 0.0}, {1.0, 0.5, 0.5}}};
  ASSERT_EQ(m.cell_count(), 6);
  ASSERT_EQ(m.vertex_count(), 8);
  for (index_t v = 4; v < 8; ++v) {
    EXPECT_EQ(m.Vertex(v), points[static_cast<std::size_t>(v - 4)]);
  }
  for (index_t k = 0; k < 6; ++k) {
    const auto i = static_cast<std::size_t>(k);
    for (int j = 0; j < 4; ++j) {
      EXPECT_EQ(m.CellVertex(k, j), cells[i][static_cast<std::size_t>(j)]);
    }
    EXPECT_EQ(m.CellTag(k), tags[i]);
    EXPECT_EQ(m.CellLevel(k), levels[i]);
  }
  Result<UnstructuredMesh<3>> u = m.Mesh();
  ASSERT_TRUE(u.ok());
  EXPECT_EQ(adapt_test::NonConformities<3>(*u), 0);
}

// Random bisections keep the mesh conforming; each leaf has the measure of
// its root over 2^level; measures and boundary measure add up.
template <std::size_t D>
void RandomRounds(const std::array<extent_t, D>& cells,
                  const GeometryPoint<D>& hi, std::uint64_t seed, int rounds) {
  const UnstructuredMesh<D> initial = Box<D>(cells, hi);
  BisectionMesh<D> m = Make<D>(initial);
  double volume = 1.0;
  double boundary = 0.0;
  for (std::size_t a = 0; a < D; ++a) {
    volume *= hi[a];
  }
  if constexpr (D == 1) {
    boundary = 2.0;
  } else if constexpr (D == 2) {
    boundary = 2.0 * (hi[0] + hi[1]);
  } else {
    boundary = 2.0 * (hi[0] * hi[1] + hi[1] * hi[2] + hi[0] * hi[2]);
  }
  Lcg rng(seed);
  for (int r = 0; r < rounds; ++r) {
    const std::vector<std::uint8_t> marks = RandomMarks(rng, m.cell_count(), 3);
    const BisectionMesh<D> before = m;
    Result<UnstructuredMesh<D>> old = before.Mesh();
    ASSERT_TRUE(old.ok());
    ASSERT_TRUE(m.Refine(marks).ok());
    Result<UnstructuredMesh<D>> u = m.Mesh();
    ASSERT_TRUE(u.ok());
    // Every marked cell was bisected: the new cells in it are deeper.
    for (index_t c = 0; c < m.cell_count(); ++c) {
      const index_t h = adapt_test::CellHolding<D>(*old, u->CellCentroid(c));
      ASSERT_GE(h, 0);
      if (marks[static_cast<std::size_t>(h)] != 0) {
        EXPECT_GT(m.CellLevel(c), before.CellLevel(h));
      }
    }
    ASSERT_EQ(u->cell_count(), m.cell_count());
    EXPECT_EQ(adapt_test::NonConformities<D>(*u), 0);
    double sum = 0.0;
    for (index_t c = 0; c < m.cell_count(); ++c) {
      const double root = initial.CellMeasure(m.CellRoot(c));
      EXPECT_NEAR(u->CellMeasure(c), std::ldexp(root, -m.CellLevel(c)),
                  1e-13 * root);
      sum += u->CellMeasure(c);
    }
    EXPECT_NEAR(sum, volume, 1e-13 * volume);
    EXPECT_NEAR(adapt_test::BoundaryMeasure<D>(*u), boundary, 1e-13 * boundary);
    // Kept vertices keep their numbers and coordinates.
    for (index_t v = 0; v < initial.vertex_count(); ++v) {
      EXPECT_EQ(m.Vertex(v), initial.Vertex(v));
    }
  }
  // Coarsening everything, call after call, returns the initial mesh.
  for (int r = 0; r < 64; ++r) {
    const extent_t before = m.cell_count();
    ASSERT_TRUE(m.Coarsen(std::vector<std::uint8_t>(
                              static_cast<std::size_t>(m.cell_count()), 1))
                    .ok());
    Result<UnstructuredMesh<D>> u = m.Mesh();
    ASSERT_TRUE(u.ok());
    EXPECT_EQ(adapt_test::NonConformities<D>(*u), 0);
    if (m.cell_count() == before) {
      break;
    }
  }
  const BisectionMesh<D> fresh = Make<D>(initial);
  ExpectSame<D>(m, fresh);
}

TEST(BisectionMesh, RandomBisectionConforms1D) {
  RandomRounds<1>({4}, {3.0}, 51, 8);
}

TEST(BisectionMesh, RandomBisectionConforms2D) {
  RandomRounds<2>({4, 2}, {3.0, 1.0}, 52, 7);
}

TEST(BisectionMesh, RandomBisectionConforms3D) {
  RandomRounds<3>({2, 1, 2}, {1.0, 2.0, 3.0}, 53, 5);
}

// The cell of `old` holding the centroid of cell c of `m`.
template <std::size_t D>
index_t Holder(const UnstructuredMesh<D>& old, const UnstructuredMesh<D>& m,
               index_t c) {
  return adapt_test::CellHolding<D>(old, m.CellCentroid(c));
}

// Refining and then coarsening, call after call, with the cells deeper than
// the old cell holding them marked, restores the mesh.
template <std::size_t D>
void RefineThenCoarsen(const std::array<extent_t, D>& cells,
                       const GeometryPoint<D>& hi, std::uint64_t seed) {
  BisectionMesh<D> m = Make<D>(Box<D>(cells, hi));
  Lcg rng(seed);
  for (int r = 0; r < 3; ++r) {
    ASSERT_TRUE(m.Refine(RandomMarks(rng, m.cell_count(), 3)).ok());
  }
  for (int r = 0; r < 3; ++r) {
    const BisectionMesh<D> before = m;
    Result<UnstructuredMesh<D>> old = before.Mesh();
    ASSERT_TRUE(old.ok());
    ASSERT_TRUE(m.Refine(RandomMarks(rng, m.cell_count(), 3)).ok());
    for (int k = 0; k < 64; ++k) {
      Result<UnstructuredMesh<D>> now = m.Mesh();
      ASSERT_TRUE(now.ok());
      std::vector<std::uint8_t> created(
          static_cast<std::size_t>(m.cell_count()));
      for (index_t c = 0; c < m.cell_count(); ++c) {
        const index_t h = Holder<D>(*old, *now, c);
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
    ExpectSame<D>(m, before);
  }
}

TEST(BisectionMesh, RefineThenCoarsenRestoresTheMesh2D) {
  RefineThenCoarsen<2>({2, 3}, {1.0, 1.5}, 61);
}

TEST(BisectionMesh, RefineThenCoarsenRestoresTheMesh3D) {
  RefineThenCoarsen<3>({1, 2, 1}, {1.0, 1.0, 2.0}, 62);
}

// A vertex is removed only when every leaf around it is marked: with one
// leaf of its patch unmarked nothing changes.
TEST(BisectionMesh, CoarseningNeedsTheWholePatch) {
  BisectionMesh<2> m = Make<2>(Square());
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  const BisectionMesh<2> before = m;
  for (index_t skip = 0; skip < 4; ++skip) {
    std::vector<std::uint8_t> marks(4, 1);
    marks[static_cast<std::size_t>(skip)] = 0;
    ASSERT_TRUE(m.Coarsen(marks).ok());
    ExpectSame<2>(m, before);
  }
  ASSERT_TRUE(m.Coarsen(std::vector<std::uint8_t>(4, 1)).ok());
  ExpectSame<2>(m, Make<2>(Square()));
  // Roots are never coarsened.
  ASSERT_TRUE(m.Coarsen(std::vector<std::uint8_t>(2, 1)).ok());
  ExpectSame<2>(m, Make<2>(Square()));
}

template <std::size_t D>
double Linear(const GeometryPoint<D>& x) {
  double s = 0.5;
  for (std::size_t a = 0; a < D; ++a) {
    s += (1.0 + static_cast<double>(a)) * x[a] * (a % 2 == 0 ? 1.0 : -1.0);
  }
  return s;
}

// Vertex values: an old vertex keeps its value; on refinement a new vertex
// takes the old function's value there and the new function equals the
// old one at random points; a linear function stays exact.
template <std::size_t D>
void CheckVertexTransfer(const UnstructuredMesh<D>& old,
                         const UnstructuredMesh<D>& now, bool refine,
                         std::span<const double> u, std::span<const double> nu,
                         std::span<const double> np, const GeometryPoint<D>& hi,
                         Lcg& rng) {
  for (index_t v = 0; v < now.vertex_count(); ++v) {
    const auto i = static_cast<std::size_t>(v);
    const GeometryPoint<D> x = now.Vertex(v);
    EXPECT_NEAR(np[i], Linear<D>(x), 1e-14);
    if (refine) {
      if (v < old.vertex_count()) {
        EXPECT_EQ(nu[i], u[i]);
      }
      EXPECT_NEAR(nu[i], adapt_test::EvaluateP1<D>(old, u, x), 1e-14);
    } else {
      // Kept vertices keep their values.
      index_t o = -1;
      for (index_t k = 0; k < old.vertex_count(); ++k) {
        o = old.Vertex(k) == x ? k : o;
      }
      ASSERT_GE(o, 0);
      EXPECT_EQ(nu[i], u[static_cast<std::size_t>(o)]);
    }
  }
  if (refine) {
    for (int k = 0; k < 100; ++k) {
      GeometryPoint<D> x{};
      for (std::size_t a = 0; a < D; ++a) {
        x[a] = hi[a] * rng.Uniform();
      }
      const double a = adapt_test::EvaluateP1<D>(old, u, x);
      const double b = adapt_test::EvaluateP1<D>(now, nu, x);
      ASSERT_TRUE(std::isfinite(a) && std::isfinite(b));
      EXPECT_NEAR(a, b, 1e-13);
    }
  }
}

// Cell values: a refined or kept cell takes the value of the old cell
// holding its centroid; a restored parent the mean of the two old cells
// whose centroids it holds. The integral is conserved.
template <std::size_t D>
void CheckCellTransfer(const UnstructuredMesh<D>& old,
                       const UnstructuredMesh<D>& now, bool refine,
                       std::span<const double> q, std::span<const double> nq,
                       extent_t& unequal_merges) {
  double before = 0.0;
  double scale = 0.0;
  for (index_t c = 0; c < old.cell_count(); ++c) {
    before += old.CellMeasure(c) * q[static_cast<std::size_t>(c)];
    scale += old.CellMeasure(c) * std::fabs(q[static_cast<std::size_t>(c)]);
  }
  double after = 0.0;
  for (index_t c = 0; c < now.cell_count(); ++c) {
    const auto i = static_cast<std::size_t>(c);
    after += now.CellMeasure(c) * nq[i];
    if (refine) {
      EXPECT_EQ(nq[i], q[static_cast<std::size_t>(Holder<D>(old, now, c))]);
      continue;
    }
    std::vector<index_t> inside;
    for (index_t o = 0; o < old.cell_count(); ++o) {
      if (adapt_test::CellHolding<D>(now, old.CellCentroid(o)) == c) {
        inside.push_back(o);
      }
    }
    ASSERT_TRUE(inside.size() == 1 || inside.size() == 2);
    if (inside.size() == 1) {
      EXPECT_EQ(nq[i], q[static_cast<std::size_t>(inside[0])]);
    } else {
      const double q0 = q[static_cast<std::size_t>(inside[0])];
      const double q1 = q[static_cast<std::size_t>(inside[1])];
      const double mean = (q0 + q1) / 2.0;
      EXPECT_NEAR(nq[i], mean, 2 * 0x1p-52 * (std::fabs(mean) + 1.0));
      unequal_merges += q0 != q1 ? 1 : 0;
    }
  }
  EXPECT_NEAR(after, before, 64 * 0x1p-52 * scale);
}

template <std::size_t D>
void Transfer(const std::array<extent_t, D>& cells, const GeometryPoint<D>& hi,
              std::uint64_t seed) {
  BisectionMesh<D> m = Make<D>(Box<D>(cells, hi));
  Lcg rng(seed);
  std::vector<double> u(static_cast<std::size_t>(m.vertex_count()));
  std::vector<double> p(u.size());
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    const GeometryPoint<D> x = m.Vertex(v);
    double s = 0.0;
    for (std::size_t a = 0; a < D; ++a) {
      s += std::cos((2.0 * x[a]) + static_cast<double>(a));
    }
    u[static_cast<std::size_t>(v)] = s;
    p[static_cast<std::size_t>(v)] = Linear<D>(x);
  }
  extent_t unequal_merges = 0;
  for (int r = 0; r < 6; ++r) {
    // Independent cell values each round, so siblings differ.
    std::vector<double> q(static_cast<std::size_t>(m.cell_count()));
    for (double& x : q) {
      x = rng.Uniform() - 0.5;
    }
    Result<UnstructuredMesh<D>> old = m.Mesh();
    ASSERT_TRUE(old.ok());
    AdaptTransfer t;
    const bool refine = r < 4;
    ASSERT_TRUE((refine ? m.Refine(RandomMarks(rng, m.cell_count(), 3), &t)
                        : m.Coarsen(RandomMarks(rng, m.cell_count(), 1), &t))
                    .ok());
    EXPECT_EQ(t.old_vertices, old->vertex_count());
    EXPECT_EQ(t.old_cells, old->cell_count());
    Result<UnstructuredMesh<D>> now = m.Mesh();
    ASSERT_TRUE(now.ok());
    std::vector<double> nu(static_cast<std::size_t>(m.vertex_count()));
    std::vector<double> np(nu.size());
    std::vector<double> nq(static_cast<std::size_t>(m.cell_count()));
    ASSERT_TRUE(TransferVertexValues(t, u, nu).ok());
    ASSERT_TRUE(TransferVertexValues(t, p, np).ok());
    ASSERT_TRUE(TransferCellValues(t, q, nq).ok());
    CheckVertexTransfer<D>(*old, *now, refine, u, nu, np, hi, rng);
    CheckCellTransfer<D>(*old, *now, refine, q, nq, unequal_merges);
    u = nu;
    p = np;
  }
  // Pairs with unequal values were merged.
  EXPECT_GT(unequal_merges, 0);
}

TEST(BisectionMesh, Transfer1D) { Transfer<1>({4}, {2.0}, 71); }

TEST(BisectionMesh, Transfer2D) { Transfer<2>({2, 2}, {1.0, 2.0}, 72); }

TEST(BisectionMesh, Transfer3D) { Transfer<3>({1, 1, 1}, {1.0, 1.0, 1.0}, 73); }

// Edges 2d long, d = 2^-52, at the corner `base` (0 here; at 1 the
// simplex is below the resolution bound and refused, see
// NumericalRefusals): an interval, a triangle and a tetrahedron with
// corners u = 0, 1, 2 (and 3) of the linear field u = (x_0 - base) / (2d)
// + x_1 / d (+ 3 x_2 / (2d)), bisected at the exact midpoint of x_0 x_D:
// by hand the new vertex has u = D / 2, each child half the parent's
// measure, and the restored parent of children values 1/4 and 1 the
// value 5/8, conserving the integral.
template <std::size_t D>
std::vector<double> TwoUlpSimplex(double base) {
  const double d = 0x1p-52;
  std::vector<double> x((D + 1) * D, 0.0);
  x[0] = base;
  for (std::size_t j = 1; j <= D; ++j) {
    x[j * D] = j == 1 ? base + (2 * d) : base;
    if (j > 1) {
      x[(j * D) + (j - 1)] = 2 * d;
    }
  }
  return x;
}

template <std::size_t D>
void AtTheResolution() {
  const double d = 0x1p-52;
  const double base = 0.0;
  const std::vector<double> x = TwoUlpSimplex<D>(base);
  std::vector<index_t> c(D + 1);
  for (std::size_t j = 0; j <= D; ++j) {
    c[j] = static_cast<index_t>(j);
  }
  Result<UnstructuredMesh<D>> mesh =
      MakeUnstructuredMesh<D>(BisectionMesh<D>::cell_type(), x, c);
  ASSERT_TRUE(mesh.ok());
  const double parent = mesh->CellMeasure(0);
  BisectionMesh<D> m = Make<D>(*mesh);
  AdaptTransfer t;
  ASSERT_TRUE(m.Refine(Only(m, {0}), &t).ok());
  ASSERT_EQ(m.cell_count(), 2);
  ASSERT_EQ(m.vertex_count(), static_cast<extent_t>(D + 2));
  // z is the midpoint of x_0 = (base, 0, ...) and x_D.
  GeometryPoint<D> z{};
  z[0] = base;
  if constexpr (D == 1) {
    z[0] = base + d;
  } else {
    z[D - 1] = d;
  }
  EXPECT_EQ(m.Vertex(static_cast<index_t>(D + 1)), z);
  std::vector<double> u(D + 1);
  for (std::size_t j = 0; j <= D; ++j) {
    u[j] = static_cast<double>(j);
  }
  std::vector<double> nu(D + 2);
  ASSERT_TRUE(TransferVertexValues(t, u, nu).ok());
  EXPECT_EQ(nu[D + 1], static_cast<double>(D) / 2.0);
  Result<UnstructuredMesh<D>> fine = m.Mesh();
  ASSERT_TRUE(fine.ok());
  EXPECT_EQ(fine->CellMeasure(0), fine->CellMeasure(1));
  EXPECT_NEAR(fine->CellMeasure(0) + fine->CellMeasure(1), parent,
              4 * 0x1p-52 * parent);
  AdaptTransfer back;
  ASSERT_TRUE(m.Coarsen(Only(m, {0, 1}), &back).ok());
  ASSERT_EQ(m.cell_count(), 1);
  const std::vector<double> q{0.25, 1.0};
  std::vector<double> nq(1);
  ASSERT_TRUE(TransferCellValues(back, q, nq).ok());
  EXPECT_EQ(nq[0], 0.625);
  const double before =
      (fine->CellMeasure(0) * q[0]) + (fine->CellMeasure(1) * q[1]);
  EXPECT_NEAR(parent * nq[0], before, 4 * 0x1p-52 * before);
}

TEST(BisectionMesh, AtTheResolution1D) { AtTheResolution<1>(); }

TEST(BisectionMesh, AtTheResolution2D) { AtTheResolution<2>(); }

TEST(BisectionMesh, AtTheResolution3D) { AtTheResolution<3>(); }

// Refine on a fixture of the given vertices and cells is refused with
// kNumerical (its message containing `word`) and changes nothing.
template <std::size_t D>
void ExpectNumericalRefusal(const std::vector<double>& x,
                            const std::vector<index_t>& cells,
                            const std::vector<std::uint8_t>& marks,
                            std::string_view word) {
  Result<UnstructuredMesh<D>> mesh =
      MakeUnstructuredMesh<D>(BisectionMesh<D>::cell_type(), x, cells);
  ASSERT_TRUE(mesh.ok());
  BisectionMesh<D> m = Make<D>(*mesh);
  const BisectionMesh<D> before = m;
  const AdaptTransfer sentinel = adapt_test::SentinelTransfer();
  AdaptTransfer t = sentinel;
  const Status s = m.Refine(marks, &t);
  EXPECT_EQ(s.code(), ErrorCode::kNumerical);
  EXPECT_NE(s.message().find(word), std::string_view::npos) << s.message();
  ExpectSame<D>(m, before);
  EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
}

// Simplices below the resolution bound refuse the whole call (d = 2^-52,
// P(i, j) = (1 + i d, 1 + j d)), the fixtures of the earlier exact-midpoint
// rule, all still refused: [1, 1 + d]; the refinement edge
// (1, 0)-(1 + d, 0); the reviewer's triangle (1, 0), (1 + 3d, 0),
// (1 + 3d, 2d) with refinement edge from (1, 0) to (1 + 3d, 2d); two
// disjoint triangles P(0,2), P(0,10), P(8,3) and P(2,2), P(1,0), P(3,0),
// where the rounded midpoint P(4,2) of the first's refinement edge would
// put P(2,2) inside a new edge; (13, -14), (2^56, -12), (15, -14), whose
// child (2^56, -12), (15, -14), (14, -14) has rounded differences both
// (-2^56, -2) (a zero determinant with or without fused multiply-add);
// and the simplices of AtTheResolution at the corner 1 instead of 0.
TEST(BisectionMesh, NumericalRefusals) {
  const double d = 0x1p-52;
  const std::string_view inexact = "resolution bound";
  ExpectNumericalRefusal<1>({1.0, 1.0 + d}, {0, 1}, {1}, inexact);
  ExpectNumericalRefusal<2>({1.0, 0.0, 1.0, 1.0, 1.0 + d, 0.0}, {0, 1, 2}, {1},
                            inexact);
  ExpectNumericalRefusal<2>(
      {1.0, 0.0, 1.0 + (3 * d), 0.0, 1.0 + (3 * d), 2 * d}, {0, 1, 2}, {1},
      inexact);
  const auto p = [d](double i, double j) {
    return std::array<double, 2>{1.0 + (i * d), 1.0 + (j * d)};
  };
  std::vector<double> two;
  for (const std::array<double, 2>& q :
       {p(0, 2), p(0, 10), p(8, 3), p(2, 2), p(1, 0), p(3, 0)}) {
    two.insert(two.end(), q.begin(), q.end());
  }
  ExpectNumericalRefusal<2>(two, {0, 2, 1, 3, 4, 5}, {1, 0}, inexact);
  ExpectNumericalRefusal<2>({13.0, -14.0, 0x1p56, -12.0, 15.0, -14.0},
                            {0, 1, 2}, {1}, inexact);
  ExpectNumericalRefusal<1>(TwoUlpSimplex<1>(1.0), {0, 1}, {1}, inexact);
  ExpectNumericalRefusal<2>(TwoUlpSimplex<2>(1.0), {0, 1, 2}, {1}, inexact);
  ExpectNumericalRefusal<3>(TwoUlpSimplex<3>(1.0), {0, 1, 2, 3}, {1}, inexact);
  // A cell whose vertices in increasing index give a zero determinant:
  // (2^57 - 128, 2^55), (-16, 0), (-14, -2), positive as listed (1, 2, 0).
  const std::array<double, 6> root{0x1p57 - 128.0, 0x1p55, -16.0, 0.0,
                                   -14.0,          -2.0};
  const std::array<index_t, 3> listed{1, 2, 0};
  Result<UnstructuredMesh<2>> mesh =
      MakeUnstructuredMesh<2>(CellType::kTriangle, root, listed);
  ASSERT_TRUE(mesh.ok());
  EXPECT_EQ(MakeBisectionMesh<2>(*mesh).status().code(), ErrorCode::kNumerical);
}

// Just inside and just outside the resolution bound 2^-32 M, M = 1 (the
// computed rho is exact here): [1 - t, 1] with rho = t; the triangle
// (0, 0), (1, 0), (1/2, t) with rho = t / 1; the tetrahedron (0, 0, 0),
// (1, 0, 0), (0, 1, 0), (0, 0, t) with rho = t / 2 (longest edge squared
// 2); t = 2^-32 (2^-31 in 3D) times 1 +- 2^-10. Inside, the bisection is
// made and its children's measures (long double, from the stored
// coordinates) sum to the parent's within 2^-18 of it; outside, the call
// is refused and changes nothing.
template <std::size_t D>
std::vector<double> NearTheBound(double t) {
  if constexpr (D == 1) {
    return {1.0 - t, 1.0};
  } else if constexpr (D == 2) {
    return {0.0, 0.0, 1.0, 0.0, 0.5, t};
  } else {
    return {0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, t};
  }
}

template <std::size_t D>
void ResolutionBound() {
  std::vector<index_t> c(D + 1);
  for (std::size_t j = 0; j <= D; ++j) {
    c[j] = static_cast<index_t>(j);
  }
  const double unit = D == 3 ? 0x1p-31 : 0x1p-32;
  const std::vector<double> inside = NearTheBound<D>(unit * (1.0 + 0x1p-10));
  Result<UnstructuredMesh<D>> mesh =
      MakeUnstructuredMesh<D>(BisectionMesh<D>::cell_type(), inside, c);
  ASSERT_TRUE(mesh.ok());
  const adapt_test::Real parent =
      adapt_test::SimplexMeasureL<D>(adapt_test::Corners<D>(*mesh, 0));
  BisectionMesh<D> m = Make<D>(*mesh);
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  ASSERT_EQ(m.cell_count(), 2);
  Result<UnstructuredMesh<D>> fine = m.Mesh();
  ASSERT_TRUE(fine.ok());
  const adapt_test::Real sum =
      adapt_test::SimplexMeasureL<D>(adapt_test::Corners<D>(*fine, 0)) +
      adapt_test::SimplexMeasureL<D>(adapt_test::Corners<D>(*fine, 1));
  EXPECT_LE(std::fabs(static_cast<double>(sum - parent)),
            0x1p-18 * static_cast<double>(parent));
  ExpectNumericalRefusal<D>(NearTheBound<D>(unit * (1.0 - 0x1p-10)), c, {1},
                            "resolution bound");
}

TEST(BisectionMesh, ResolutionBound1D) { ResolutionBound<1>(); }

TEST(BisectionMesh, ResolutionBound2D) { ResolutionBound<2>(); }

TEST(BisectionMesh, ResolutionBound3D) { ResolutionBound<3>(); }

// At the bound exactly (the reviewer's interval): [1 - 2^-32, 1] has
// M = 1 and computed rho = 2^-32 exactly, so it is bisected (the bound
// admits equality), into two children of length exactly 2^-33 each, whose
// rho = 2^-33 sits above the children's bound 2^-34 (1 - 2^-15) M of
// adapt_transfer.h; [1 - 2^-32 + 2^-52, 1], rho one ulp below, is refused.
TEST(BisectionMesh, AtTheBoundExactly) {
  Result<UnstructuredMesh<1>> mesh = MakeUnstructuredMesh<1>(
      CellType::kInterval, std::vector<double>{1.0 - 0x1p-32, 1.0},
      std::vector<index_t>{0, 1});
  ASSERT_TRUE(mesh.ok());
  BisectionMesh<1> m = Make<1>(*mesh);
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  Result<UnstructuredMesh<1>> fine = m.Mesh();
  ASSERT_TRUE(fine.ok());
  ASSERT_EQ(fine->cell_count(), 2);
  for (index_t c = 0; c < 2; ++c) {
    const adapt_test::Real length =
        adapt_test::SimplexMeasureL<1>(adapt_test::Corners<1>(*fine, c));
    EXPECT_EQ(length, 0x1p-33L);
    EXPECT_GT(length, 0x1p-34L * (1 - 0x1p-15L));
  }
  ExpectNumericalRefusal<1>({1.0 - 0x1p-32 + 0x1p-52, 1.0}, {0, 1}, {1},
                            "resolution bound");
}

// The vertex-in-cell check refuses a bisection whose new cell holds a
// vertex it does not have (initial meshes that are not a simplicial
// complex): the overlapping [0, 2] and [1, 3]; the triangle (0, 0),
// (4, 0), (0, 4) with the vertex (2, 0) of another triangle on its edge;
// the tetrahedron (0, 0, 0), (4, 0, 0), (0, 4, 0), (0, 0, 4) with the
// vertex (1, 1, 0) of another on its face. The first is bisected each
// time; its child (x_0, x_1, ..., z) has that edge or face.
TEST(BisectionMesh, VertexInCellRefusals) {
  const std::string_view word = "vertex lies in a cell";
  ExpectNumericalRefusal<1>({0.0, 2.0, 1.0, 3.0}, {0, 1, 2, 3}, {1, 0}, word);
  ExpectNumericalRefusal<2>(
      {0.0, 0.0, 4.0, 0.0, 0.0, 4.0, 2.0, 0.0, 0.0, -2.0, 4.0, -2.0},
      {0, 1, 2, 3, 4, 5}, {1, 0}, word);
  ExpectNumericalRefusal<3>(
      {0.0, 0.0, 0.0, 4.0, 0.0, 0.0,  0.0, 4.0, 0.0,  0.0, 0.0, 4.0,
       1.0, 1.0, 0.0, 3.0, 0.0, -2.0, 0.0, 3.0, -2.0, 0.0, 0.0, -2.0},
      {0, 1, 2, 3, 4, 5, 6, 7}, {1, 0}, word);
}

// Non-dyadic meshes (the h = 0.1 interval, and triangles and tetrahedra
// with coordinates 0.1, 0.3, 0.7) refined over six rounds of random marks
// and coarsened over three, every call accepted (so the resolution bound
// and the vertex-in-cell check refuse no cell of these shape-regular
// meshes). Checked against values computed here in long double from the
// stored coordinates, never through the transfer or CellMeasure:
// - vertex values of the linear field f transferred n times are within
//   (l + 1) 2^-53 M |a|_1 + (n + 1) 2^-50 F of f at the stored
//   coordinates (l the maximum cell level, M the largest coordinate of
//   the initial mesh, F = |f0| + M |a|_1);
// - cell values: a refinement changes the integral by at most
//   (l + 1) 2^-48 (M / rho_min) sum |q| |c|, a coarsening by at most
//   (2^-46 sigma + 2^-50) sum |q| |c| (rho_min the smallest |det| / L^(D-1)
//   and sigma the largest L / rho of the cells of both meshes, long double;
//   adapt_transfer.h, bound 6).
template <std::size_t D>
void NonDyadicRounds(std::uint64_t seed) {
  using adapt_test::Real;
  const UnstructuredMesh<D> initial =
      adapt_test::NonDyadicMesh<D>(BisectionMesh<D>::cell_type());
  ASSERT_GT(initial.cell_count(), 0);
  const double big = adapt_test::LargestCoordinate<D>(initial);
  BisectionMesh<D> m = Make<D>(initial);
  const adapt_test::LinearField f;
  Lcg rng(seed);
  std::vector<double> u(static_cast<std::size_t>(m.vertex_count()));
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    u[static_cast<std::size_t>(v)] = static_cast<double>(f.At<D>(m.Vertex(v)));
  }
  int deepest = 0;
  extent_t merged = 0;
  for (int r = 0; r < 9; ++r) {
    const bool refine = r < 6;
    Result<UnstructuredMesh<D>> old = m.Mesh();
    ASSERT_TRUE(old.ok());
    std::vector<double> q(static_cast<std::size_t>(old->cell_count()));
    Real before = 0;
    Real scale = 0;
    for (index_t c = 0; c < old->cell_count(); ++c) {
      q[static_cast<std::size_t>(c)] = rng.Uniform() - 0.25;
      const Real mu =
          adapt_test::SimplexMeasureL<D>(adapt_test::Corners<D>(*old, c));
      before += mu * q[static_cast<std::size_t>(c)];
      scale += mu * std::fabs(q[static_cast<std::size_t>(c)]);
    }
    AdaptTransfer t;
    const Status s = refine
                         ? m.Refine(RandomMarks(rng, m.cell_count(), 3), &t)
                         : m.Coarsen(RandomMarks(rng, m.cell_count(), 1), &t);
    ASSERT_TRUE(s.ok()) << s.message();
    Result<UnstructuredMesh<D>> now = m.Mesh();
    ASSERT_TRUE(now.ok());
    merged += refine ? 0 : old->cell_count() - now->cell_count();
    int level = 0;
    for (index_t c = 0; c < m.cell_count(); ++c) {
      level = std::max(level, m.CellLevel(c));
    }
    deepest = std::max(deepest, level);
    std::vector<double> nu(static_cast<std::size_t>(m.vertex_count()));
    ASSERT_TRUE(TransferVertexValues(t, u, nu).ok());
    const double tol =
        adapt_test::ReproductionTolerance<D>(f, big, level, r + 1);
    for (index_t v = 0; v < m.vertex_count(); ++v) {
      const double got = nu[static_cast<std::size_t>(v)];
      ASSERT_TRUE(std::isfinite(got));
      EXPECT_LE(std::fabs(static_cast<double>(got - f.At<D>(m.Vertex(v)))), tol)
          << "round " << r << " vertex " << v;
    }
    std::vector<double> nq(static_cast<std::size_t>(now->cell_count()));
    ASSERT_TRUE(TransferCellValues(t, q, nq).ok());
    Real after = 0;
    for (index_t c = 0; c < now->cell_count(); ++c) {
      ASSERT_TRUE(std::isfinite(nq[static_cast<std::size_t>(c)]));
      after += adapt_test::SimplexMeasureL<D>(adapt_test::Corners<D>(*now, c)) *
               nq[static_cast<std::size_t>(c)];
    }
    const double bound =
        refine ? adapt_test::RefineConservation<D>(*old, *now, big, level)
               : adapt_test::CoarsenConservation<D>(*old, *now);
    EXPECT_LE(std::fabs(static_cast<double>(after - before)),
              bound * static_cast<double>(scale))
        << "round " << r;
    u = nu;
  }
  // Several levels deep, and coarsening merged cells.
  EXPECT_GE(deepest, 4);
  EXPECT_GT(merged, 0);
}

// Restriction weights are the computed measures, not 1/2: a small
// shape-regular triangle far from the origin, (1.1, 1.3),
// (1.1 + 3s, 1.3 + s), (1.1 + s, 1.3 + 3s), s = 7e-6 (the doubles written
// in hexadecimal), is bisected at the rounded midpoint of its edge x0 x2,
// whose first child has (exact rational, by a script) a measure 2^-37.3
// relative away from half the parent's. Restoring the parent of child
// values 1 and 0 conserves the long double integral within the coarsening
// tolerance, while the weight 1/2 would miss it by more than that.
// The reviewer's unequal children: [1, 1 + N d], d = 2^-52, N = 2^20 + 1,
// meets the bound; its midpoint rounds (to even) to 1 + 2^19 d, so the
// children have lengths 2^19 d and (2^19 + 1) d, and restoring the
// parent of child values 0 and 1 gives (2^19 + 1) / (2^20 + 1) rounded
// once (one exact length over another), where 1/2 would be 4.8e-7 off.
TEST(BisectionMesh, RestrictionUsesTheMeasures1D) {
  const double d = 0x1p-52;
  const double n = 0x1p20 + 1.0;
  Result<UnstructuredMesh<1>> mesh = MakeUnstructuredMesh<1>(
      CellType::kInterval, std::vector<double>{1.0, 1.0 + (n * d)},
      std::vector<index_t>{0, 1});
  ASSERT_TRUE(mesh.ok());
  BisectionMesh<1> m = Make<1>(*mesh);
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  ASSERT_EQ(m.vertex_count(), 3);
  EXPECT_EQ(m.Vertex(2)[0], 1.0 + (0x1p19 * d));
  ASSERT_EQ(m.cell_count(), 2);
  // Child 0 is [1, z].
  EXPECT_EQ(m.Vertex(m.CellVertex(0, 0))[0] + m.Vertex(m.CellVertex(0, 1))[0],
            2.0 + (0x1p19 * d));
  AdaptTransfer t;
  ASSERT_TRUE(m.Coarsen(Only(m, {0, 1}), &t).ok());
  const std::vector<double> q{0.0, 1.0};
  std::vector<double> nq(1);
  ASSERT_TRUE(TransferCellValues(t, q, nq).ok());
  EXPECT_EQ(nq[0], (0x1p19 + 1.0) / (0x1p20 + 1.0));
}

// A coarsening refused by the vertex-in-cell check (the reviewer's
// fixture, d = 2^-52): the disjoint triangles (0, 1), (0, 0), (1, 1 + d)
// and (1/8, 1 + d), (3/8, 1 + d), (1/4, 5/4). Bisecting the first puts
// the rounded midpoint (1/2, 1) on its edge from (0, 1) to (1, 1 + d), and
// no child's bounding box holds (1/8, 1 + d); restoring the first holds
// it within the slack (outside its edge by a determinant of 7d/8), so the
// coarsening is refused and changes nothing.
TEST(BisectionMesh, CoarseningVertexInCellRefusal) {
  const double d = 0x1p-52;
  Result<UnstructuredMesh<2>> mesh = MakeUnstructuredMesh<2>(
      CellType::kTriangle,
      std::vector<double>{0.0, 1.0, 0.0, 0.0, 1.0, 1.0 + d, 0.125, 1.0 + d,
                          0.375, 1.0 + d, 0.25, 1.25},
      std::vector<index_t>{0, 1, 2, 3, 4, 5});
  ASSERT_TRUE(mesh.ok());
  BisectionMesh<2> m = Make<2>(*mesh);
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  ASSERT_EQ(m.cell_count(), 3);
  EXPECT_EQ(m.Vertex(6), (GeometryPoint<2>{0.5, 1.0}));
  const BisectionMesh<2> before = m;
  const AdaptTransfer sentinel = adapt_test::SentinelTransfer();
  AdaptTransfer t = sentinel;
  const Status s = m.Coarsen(Only(m, {0, 1}), &t);
  EXPECT_EQ(s.code(), ErrorCode::kNumerical);
  EXPECT_NE(s.message().find("vertex lies in a cell"), std::string_view::npos)
      << s.message();
  ExpectSame<2>(m, before);
  EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
}

TEST(BisectionMesh, RestrictionUsesTheMeasures) {
  using adapt_test::Real;
  const std::vector<double> x{0x1.199999999999ap+0, 0x1.4cccccccccccdp+0,
                              0x1.199af9ebe9c89p+0, 0x1.4ccd423d9231dp+0,
                              0x1.199a0f0a5efeap+0, 0x1.4cce2d1f1cfbcp+0};
  Result<UnstructuredMesh<2>> mesh = MakeUnstructuredMesh<2>(
      CellType::kTriangle, x, std::vector<index_t>{0, 1, 2});
  ASSERT_TRUE(mesh.ok());
  BisectionMesh<2> m = Make<2>(*mesh);
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  Result<UnstructuredMesh<2>> fine = m.Mesh();
  ASSERT_TRUE(fine.ok());
  ASSERT_EQ(fine->cell_count(), 2);
  AdaptTransfer t;
  ASSERT_TRUE(m.Coarsen(Only(m, {0, 1}), &t).ok());
  Result<UnstructuredMesh<2>> coarse = m.Mesh();
  ASSERT_TRUE(coarse.ok());
  const std::vector<double> q{1.0, 0.0};
  std::vector<double> nq(1);
  ASSERT_TRUE(TransferCellValues(t, q, nq).ok());
  const Real parent =
      adapt_test::SimplexMeasureL<2>(adapt_test::Corners<2>(*coarse, 0));
  const Real first =
      adapt_test::SimplexMeasureL<2>(adapt_test::Corners<2>(*fine, 0));
  const Real second =
      adapt_test::SimplexMeasureL<2>(adapt_test::Corners<2>(*fine, 1));
  const double tol = adapt_test::CoarsenConservation<2>(*fine, *coarse) *
                     static_cast<double>(first);
  EXPECT_LE(std::fabs(static_cast<double>((nq[0] * parent) - first)), tol);
  EXPECT_GT(std::fabs(static_cast<double>((0.5L * parent) - first)), 8 * tol);
  EXPECT_GT(second, 0);
}

TEST(BisectionMesh, NonDyadicRounds1D) { NonDyadicRounds<1>(91); }

TEST(BisectionMesh, NonDyadicRounds2D) { NonDyadicRounds<2>(92); }

TEST(BisectionMesh, NonDyadicRounds3D) { NonDyadicRounds<3>(93); }

TEST(BisectionMesh, Refusals) {
  const GeometryPoint<2> lo{0.0, 0.0};
  const GeometryPoint<2> hi{1.0, 1.0};
  Result<UnstructuredMesh<2>> quads =
      MakeBoxMesh<2>(lo, hi, {2, 2}, CellType::kQuadrilateral);
  ASSERT_TRUE(quads.ok());
  EXPECT_EQ(MakeBisectionMesh<2>(*quads).status().code(),
            ErrorCode::kUnsupported);
  Result<UnstructuredMesh<3>> hexes = MakeBoxMesh<3>(
      {0.0, 0.0, 0.0}, {1.0, 1.0, 1.0}, {1, 1, 1}, CellType::kHexahedron);
  ASSERT_TRUE(hexes.ok());
  EXPECT_EQ(MakeBisectionMesh<3>(*hexes).status().code(),
            ErrorCode::kUnsupported);
  EXPECT_EQ(MakeBisectionMesh<2>(UnstructuredMesh<2>{}).status().code(),
            ErrorCode::kUnsupported);
  EXPECT_EQ(MakeBisectionMesh<3>(UnstructuredMesh<3>{}).status().code(),
            ErrorCode::kUnsupported);
  EXPECT_EQ(MakeBisectionMesh<1>(UnstructuredMesh<1>{}).status().code(),
            ErrorCode::kShape);
  const UnstructuredMesh<2> square = Square();
  for (const AdaptLimits bad :
       {AdaptLimits{-1, 100}, AdaptLimits{21, 100}, AdaptLimits{5, 0},
        AdaptLimits{5, kMaxAdaptEntities + 1}}) {
    EXPECT_EQ(MakeBisectionMesh<2>(square, bad).status().code(),
              ErrorCode::kInvalidArgument);
  }
  // 2 cells but 4 vertices: above a limit of 3.
  EXPECT_EQ(MakeBisectionMesh<2>(square, AdaptLimits{20, 3}).status().code(),
            ErrorCode::kOverflow);

  BisectionMesh<2> m = Make<2>(square, AdaptLimits{1, 7});
  ASSERT_TRUE(m.Refine(Only(m, {1})).ok());
  ASSERT_EQ(m.cell_count(), 4);
  const BisectionMesh<2> before = m;
  const AdaptTransfer sentinel = adapt_test::SentinelTransfer();
  AdaptTransfer t = sentinel;
  for (const std::size_t n : {std::size_t{3}, std::size_t{5}}) {
    const std::vector<std::uint8_t> marks(n, 1);
    EXPECT_EQ(m.Refine(marks, &t).code(), ErrorCode::kShape);
    ExpectSame<2>(m, before);
    EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
    EXPECT_EQ(m.Coarsen(marks, &t).code(), ErrorCode::kShape);
    ExpectSame<2>(m, before);
    EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
  }
  const Status level = m.Refine(Only(m, {2}), &t);
  EXPECT_EQ(level.code(), ErrorCode::kOverflow);
  EXPECT_NE(level.message().find("maximum level"), std::string_view::npos);
  ExpectSame<2>(m, before);
  EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
  // Within the level limit but above 7 cells or vertices: 8 cells.
  BisectionMesh<2> w = Make<2>(square, AdaptLimits{20, 7});
  ASSERT_TRUE(w.Refine(Only(w, {0})).ok());
  const BisectionMesh<2> w_before = w;
  EXPECT_EQ(w.Refine(std::vector<std::uint8_t>(4, 1), &t).code(),
            ErrorCode::kOverflow);
  ExpectSame<2>(w, w_before);
  EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
}

TEST(BisectionMesh, DefaultMeshIsEmpty) {
  const BisectionMesh<3> m;
  EXPECT_EQ(m.cell_count(), 0);
  EXPECT_EQ(m.vertex_count(), 0);
  EXPECT_EQ(BisectionMesh<3>::cell_type(), CellType::kTetrahedron);
  EXPECT_EQ(BisectionMesh<1>::cell_type(), CellType::kInterval);
  EXPECT_EQ(BisectionMesh<2>::dimension(), 2U);
}

}  // namespace
}  // namespace imce
