// SPDX-License-Identifier: Apache-2.0
// Tests of BisectionMesh (kernels/mesh/adapt/include/imce/kernels/mesh/
// bisection_mesh.h) against a hand-derived 2D case and oracles written in
// adapt_test_support.h: exact conformity (no vertex strictly inside an
// edge or face of a cell), measures, boundary measure, and a brute-force
// evaluator of piecewise linear functions.
#include "imce/kernels/mesh/bisection_mesh.h"

#include <gtest/gtest.h>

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
    ASSERT_TRUE(m.Refine(marks).ok());
    Result<UnstructuredMesh<D>> u = m.Mesh();
    ASSERT_TRUE(u.ok());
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
                       std::span<const double> q, std::span<const double> nq) {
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
      const double mean = (q[static_cast<std::size_t>(inside[0])] +
                           q[static_cast<std::size_t>(inside[1])]) /
                          2.0;
      EXPECT_NEAR(nq[i], mean, 2 * 0x1p-52 * (std::fabs(mean) + 1.0));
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
  std::vector<double> q(static_cast<std::size_t>(m.cell_count()));
  for (double& x : q) {
    x = rng.Uniform() - 0.5;
  }
  for (int r = 0; r < 6; ++r) {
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
    CheckCellTransfer<D>(*old, *now, refine, q, nq);
    u = nu;
    p = np;
    q = nq;
  }
}

TEST(BisectionMesh, Transfer1D) { Transfer<1>({4}, {2.0}, 71); }

TEST(BisectionMesh, Transfer2D) { Transfer<2>({2, 2}, {1.0, 2.0}, 72); }

TEST(BisectionMesh, Transfer3D) { Transfer<3>({1, 1, 1}, {1.0, 1.0, 1.0}, 73); }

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
