// SPDX-License-Identifier: Apache-2.0
// Tests of TreeMesh (kernels/mesh/adapt/include/imce/kernels/mesh/
// tree_mesh.h) against hand-derived cases and brute-force oracles written
// here: leaf boxes on the integer lattice, 2:1 balance over every pair of
// touching leaves, hanging vertices found by scanning every leaf, boundary
// faces from the anchors, and a multilinear evaluator.
#include "imce/kernels/mesh/tree_mesh.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <map>
#include <set>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "adapt_test_support.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/adapt_transfer.h"
#include "imce/kernels/mesh/shapes.h"

namespace imce {
namespace {

using adapt_test::Lcg;
using adapt_test::RandomMarks;

constexpr int kL = 20;  // the lattice level, as documented

template <std::size_t D>
using Lattice = std::array<std::int64_t, D>;

template <std::size_t D>
struct Box {
  Lattice<D> lo{};
  Lattice<D> hi{};
  int level = 0;
};

template <std::size_t D>
Box<D> LeafBox(const TreeMesh<D>& m, index_t c) {
  Box<D> b;
  b.level = m.LeafLevel(c);
  const Lattice<D> a = m.LeafAnchor(c);
  for (std::size_t k = 0; k < D; ++k) {
    b.lo[k] = a[k] << (kL - b.level);
    b.hi[k] = (a[k] + 1) << (kL - b.level);
  }
  return b;
}

template <std::size_t D>
bool Touch(const Box<D>& a, const Box<D>& b) {
  for (std::size_t k = 0; k < D; ++k) {
    if (a.lo[k] > b.hi[k] || b.lo[k] > a.hi[k]) {
      return false;
    }
  }
  return true;
}

template <std::size_t D>
bool Overlap(const Box<D>& a, const Box<D>& b) {
  for (std::size_t k = 0; k < D; ++k) {
    if (a.lo[k] >= b.hi[k] || b.lo[k] >= a.hi[k]) {
      return false;
    }
  }
  return true;
}

template <std::size_t D>
Lattice<D> Corner(const Box<D>& b, int k) {
  Lattice<D> g{};
  for (std::size_t a = 0; a < D; ++a) {
    g[a] = ((k >> a) & 1) != 0 ? b.hi[a] : b.lo[a];
  }
  return g;
}

// The documented coordinate of a lattice point.
template <std::size_t D>
GeometryPoint<D> Coordinates(const GeometryPoint<D>& lo,
                             const GeometryPoint<D>& hi,
                             const std::array<extent_t, D>& roots,
                             const Lattice<D>& g) {
  GeometryPoint<D> x{};
  for (std::size_t a = 0; a < D; ++a) {
    const double t = static_cast<double>(g[a]) /
                     static_cast<double>(roots[a] * (extent_t{1} << kL));
    x[a] = lo[a] + ((hi[a] - lo[a]) * t);
  }
  return x;
}

// Lattice points ordered with axis D-1 most significant.
template <std::size_t D>
bool Before(const Lattice<D>& a, const Lattice<D>& b) {
  for (std::size_t k = D; k-- > 0;) {
    if (a[k] != b[k]) {
      return a[k] < b[k];
    }
  }
  return false;
}

// Whether a and b have the same bits (so -0.0 differs from 0.0).
bool SameBits(double a, double b) {
  return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

// An expected constraint: the hanging point and the lattice points of its
// masters.
template <std::size_t D>
using Expected = std::map<Lattice<D>, std::set<Lattice<D>>>;

// The hanging vertices of m by scanning every leaf: a vertex strictly
// inside one axis range (an edge) or, in 3D, two (a face) of a leaf box,
// at its midpoint along those axes; the masters are the box corners on
// that edge or face. Adds a failure for a vertex strictly inside a leaf,
// off a midpoint, or seen differently by two leaves.
template <std::size_t D>
Expected<D> HangingOracle(const TreeMesh<D>& m) {
  Expected<D> out;
  std::vector<Box<D>> boxes;
  boxes.reserve(static_cast<std::size_t>(m.leaf_count()));
  for (index_t c = 0; c < m.leaf_count(); ++c) {
    boxes.push_back(LeafBox(m, c));
  }
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    const Lattice<D> g = m.VertexLattice(v);
    for (const Box<D>& b : boxes) {
      bool in = true;
      std::vector<std::size_t> axes;
      for (std::size_t a = 0; a < D; ++a) {
        in = in && g[a] >= b.lo[a] && g[a] <= b.hi[a];
        if (g[a] > b.lo[a] && g[a] < b.hi[a]) {
          axes.push_back(a);
        }
      }
      if (!in || axes.empty()) {
        continue;
      }
      EXPECT_LT(axes.size(), D) << "a vertex lies inside a leaf";
      std::set<Lattice<D>> masters;
      for (const std::size_t a : axes) {
        EXPECT_EQ(2 * g[a], b.lo[a] + b.hi[a]) << "hanging off a midpoint";
      }
      for (int s = 0; s < (1 << axes.size()); ++s) {
        Lattice<D> p = g;
        for (std::size_t i = 0; i < axes.size(); ++i) {
          p[axes[i]] = ((s >> i) & 1) != 0 ? b.hi[axes[i]] : b.lo[axes[i]];
        }
        masters.insert(p);
      }
      const auto it = out.find(g);
      if (it == out.end()) {
        out.emplace(g, masters);
      } else {
        EXPECT_EQ(it->second, masters) << "two leaves disagree";
      }
    }
  }
  return out;
}

// The leaves of m cover the box without overlap and are balanced; returns
// their boxes.
template <std::size_t D>
std::vector<Box<D>> CheckLeaves(const TreeMesh<D>& m,
                                const std::array<extent_t, D>& roots) {
  std::vector<Box<D>> boxes;
  adapt_test::Int volume = 0;
  extent_t outside = 0;
  for (index_t c = 0; c < m.leaf_count(); ++c) {
    const Box<D> b = LeafBox(m, c);
    boxes.push_back(b);
    for (std::size_t a = 0; a < D; ++a) {
      if (b.lo[a] < 0 || b.hi[a] > roots[a] * (extent_t{1} << kL)) {
        ++outside;
      }
    }
    adapt_test::Int v = 1;
    for (std::size_t a = 0; a < D; ++a) {
      v *= b.hi[a] - b.lo[a];
    }
    volume += v;
  }
  adapt_test::Int full = 1;
  for (std::size_t a = 0; a < D; ++a) {
    full *= roots[a] * (extent_t{1} << kL);
  }
  // Inside the box, of the box's volume and without overlap: a cover.
  EXPECT_EQ(outside, 0);
  EXPECT_TRUE(volume == full) << "the leaves do not cover the box";
  extent_t overlaps = 0;
  extent_t unbalanced = 0;
  for (std::size_t i = 0; i < boxes.size(); ++i) {
    for (std::size_t j = i + 1; j < boxes.size(); ++j) {
      overlaps += Overlap(boxes[i], boxes[j]) ? 1 : 0;
      if (Touch(boxes[i], boxes[j]) &&
          std::abs(boxes[i].level - boxes[j].level) > 1) {
        ++unbalanced;
      }
    }
  }
  EXPECT_EQ(overlaps, 0);
  EXPECT_EQ(unbalanced, 0);
  return boxes;
}

// Vertices: the set of leaf corners, in increasing order, with the
// documented coordinates; each leaf's corners in Morton order.
template <std::size_t D>
void CheckVertices(const TreeMesh<D>& m, const GeometryPoint<D>& lo,
                   const GeometryPoint<D>& hi,
                   const std::array<extent_t, D>& roots,
                   const std::vector<Box<D>>& boxes) {
  constexpr int kC = 1 << D;
  std::set<Lattice<D>> corners;
  for (index_t c = 0; c < m.leaf_count(); ++c) {
    for (int k = 0; k < kC; ++k) {
      const Lattice<D> g = Corner(boxes[static_cast<std::size_t>(c)], k);
      corners.insert(g);
      ASSERT_EQ(m.VertexLattice(m.LeafVertex(c, k)), g);
    }
  }
  ASSERT_EQ(static_cast<extent_t>(corners.size()), m.vertex_count());
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    const Lattice<D> g = m.VertexLattice(v);
    EXPECT_TRUE(corners.count(g) == 1);
    if (v > 0) {
      EXPECT_TRUE(Before<D>(m.VertexLattice(v - 1), g));
    }
    const GeometryPoint<D> x = Coordinates<D>(lo, hi, roots, g);
    for (std::size_t a = 0; a < D; ++a) {
      EXPECT_TRUE(SameBits(m.Vertex(v)[a], x[a]));
    }
  }
}

// Hanging vertices and their constraints against the oracle.
template <std::size_t D>
void CheckConstraints(const TreeMesh<D>& m) {
  const Expected<D> hanging = HangingOracle(m);
  ASSERT_EQ(m.hanging_count(), static_cast<extent_t>(hanging.size()));
  index_t previous = -1;
  for (const HangingConstraint& h : m.Constraints()) {
    EXPECT_GT(h.vertex, previous);
    previous = h.vertex;
    EXPECT_TRUE(m.VertexHanging(h.vertex));
    const auto it = hanging.find(m.VertexLattice(h.vertex));
    ASSERT_TRUE(it != hanging.end());
    ASSERT_EQ(static_cast<std::size_t>(h.count), it->second.size());
    std::set<Lattice<D>> masters;
    for (int j = 0; j < h.count; ++j) {
      const auto k = static_cast<std::size_t>(j);
      masters.insert(m.VertexLattice(h.masters[k]));
      EXPECT_EQ(h.weights[k], h.count == 2 ? 0.5 : 0.25);
      EXPECT_FALSE(m.VertexHanging(h.masters[k])) << "a master hangs";
      if (j > 0) {
        EXPECT_LT(h.masters[k - 1], h.masters[k]);
      }
    }
    EXPECT_EQ(masters, it->second);
  }
  extent_t flagged = 0;
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    flagged += m.VertexHanging(v) ? 1 : 0;
  }
  EXPECT_EQ(flagged, m.hanging_count());
}

// Boundary faces: exactly the faces on the box boundary, each once, in
// order of leaf then face; their measures add up to the box's surface.
template <std::size_t D>
void CheckBoundary(const TreeMesh<D>& m, const std::array<extent_t, D>& roots,
                   const std::vector<Box<D>>& boxes) {
  std::vector<std::pair<index_t, int>> expected;
  for (index_t c = 0; c < m.leaf_count(); ++c) {
    const Box<D>& b = boxes[static_cast<std::size_t>(c)];
    for (std::size_t a = 0; a < D; ++a) {
      if (b.lo[a] == 0) {
        expected.emplace_back(c, static_cast<int>(2 * a));
      }
      if (b.hi[a] == roots[a] * (extent_t{1} << kL)) {
        expected.emplace_back(c, static_cast<int>((2 * a) + 1));
      }
    }
  }
  ASSERT_EQ(m.BoundaryFaces().size(), expected.size());
  adapt_test::Int surface = 0;
  for (std::size_t i = 0; i < expected.size(); ++i) {
    EXPECT_EQ(m.BoundaryFaces()[i].leaf, expected[i].first);
    EXPECT_EQ(m.BoundaryFaces()[i].face, expected[i].second);
    const Box<D>& b = boxes[static_cast<std::size_t>(expected[i].first)];
    adapt_test::Int area = 1;
    for (std::size_t a = 0; a < D; ++a) {
      if (static_cast<int>(a) != expected[i].second / 2) {
        area *= b.hi[a] - b.lo[a];
      }
    }
    surface += area;
  }
  adapt_test::Int box_surface = 0;
  for (std::size_t a = 0; a < D; ++a) {
    adapt_test::Int area = 2;
    for (std::size_t k = 0; k < D; ++k) {
      if (k != a) {
        area *= roots[k] * (extent_t{1} << kL);
      }
    }
    box_surface += area;
  }
  EXPECT_TRUE(surface == box_surface);
}

// Checks everything the header states about the leaves, vertices, balance,
// constraints, boundary faces and measures of m against the oracles.
template <std::size_t D>
void CheckMesh(const TreeMesh<D>& m, const GeometryPoint<D>& lo,
               const GeometryPoint<D>& hi,
               const std::array<extent_t, D>& roots) {
  const std::vector<Box<D>> boxes = CheckLeaves<D>(m, roots);
  CheckVertices<D>(m, lo, hi, roots, boxes);
  CheckConstraints<D>(m);
  CheckBoundary<D>(m, roots, boxes);
  // Measures: the product of the extents.
  for (index_t c = 0; c < m.leaf_count(); ++c) {
    double expected_measure = 1.0;
    for (std::size_t a = 0; a < D; ++a) {
      expected_measure *=
          (hi[a] - lo[a]) / static_cast<double>(roots[a] << m.LeafLevel(c));
    }
    EXPECT_DOUBLE_EQ(m.LeafMeasure(c), expected_measure);
  }
}

// Every observable part of two meshes is equal.
template <std::size_t D>
void ExpectSame(const TreeMesh<D>& a, const TreeMesh<D>& b) {
  ASSERT_EQ(a.leaf_count(), b.leaf_count());
  ASSERT_EQ(a.vertex_count(), b.vertex_count());
  ASSERT_EQ(a.hanging_count(), b.hanging_count());
  EXPECT_EQ(a.roots(), b.roots());
  EXPECT_EQ(a.limits().max_level, b.limits().max_level);
  EXPECT_EQ(a.limits().max_entities, b.limits().max_entities);
  for (index_t c = 0; c < a.leaf_count(); ++c) {
    EXPECT_EQ(a.LeafLevel(c), b.LeafLevel(c));
    EXPECT_EQ(a.LeafAnchor(c), b.LeafAnchor(c));
    for (int k = 0; k < (1 << D); ++k) {
      EXPECT_EQ(a.LeafVertex(c, k), b.LeafVertex(c, k));
    }
  }
  for (index_t v = 0; v < a.vertex_count(); ++v) {
    EXPECT_EQ(a.VertexLattice(v), b.VertexLattice(v));
    EXPECT_EQ(a.Vertex(v), b.Vertex(v));
    EXPECT_EQ(a.VertexHanging(v), b.VertexHanging(v));
  }
  for (std::size_t i = 0; i < a.Constraints().size(); ++i) {
    EXPECT_EQ(a.Constraints()[i].vertex, b.Constraints()[i].vertex);
    EXPECT_EQ(a.Constraints()[i].count, b.Constraints()[i].count);
    EXPECT_EQ(a.Constraints()[i].masters, b.Constraints()[i].masters);
    EXPECT_EQ(a.Constraints()[i].weights, b.Constraints()[i].weights);
  }
  ASSERT_EQ(a.BoundaryFaces().size(), b.BoundaryFaces().size());
  for (std::size_t i = 0; i < a.BoundaryFaces().size(); ++i) {
    EXPECT_EQ(a.BoundaryFaces()[i].leaf, b.BoundaryFaces()[i].leaf);
    EXPECT_EQ(a.BoundaryFaces()[i].face, b.BoundaryFaces()[i].face);
  }
}

template <std::size_t D>
TreeMesh<D> Make(const GeometryPoint<D>& lo, const GeometryPoint<D>& hi,
                 const std::array<extent_t, D>& roots,
                 const AdaptLimits& limits = AdaptLimits{}) {
  Result<TreeMesh<D>> r = MakeTreeMesh<D>(lo, hi, roots, limits);
  EXPECT_TRUE(r.ok());
  return r.ok() ? *r : TreeMesh<D>{};
}

// The leaf whose (level, anchor) is given, or -1.
template <std::size_t D>
index_t FindLeaf(const TreeMesh<D>& m, int level, const Lattice<D>& anchor) {
  for (index_t c = 0; c < m.leaf_count(); ++c) {
    if (m.LeafLevel(c) == level && m.LeafAnchor(c) == anchor) {
      return c;
    }
  }
  return -1;
}

template <std::size_t D>
std::vector<std::uint8_t> Only(const TreeMesh<D>& m,
                               std::initializer_list<index_t> leaves) {
  std::vector<std::uint8_t> marks(static_cast<std::size_t>(m.leaf_count()), 0);
  for (const index_t c : leaves) {
    marks.at(static_cast<std::size_t>(c)) = 1;
  }
  return marks;
}

TEST(TreeMesh, RootsCoordinatesAndOrder) {
  const GeometryPoint<2> lo{-1.0, 0.5};
  const GeometryPoint<2> hi{2.0, 1.5};
  const std::array<extent_t, 2> roots{3, 2};
  const TreeMesh<2> m = Make<2>(lo, hi, roots);
  ASSERT_EQ(m.leaf_count(), 6);
  ASSERT_EQ(m.vertex_count(), 12);
  EXPECT_EQ(m.hanging_count(), 0);
  // Roots in anchor order, axis 0 fastest; vertices likewise.
  const std::array<Lattice<2>, 6> anchors{
      {{0, 0}, {1, 0}, {2, 0}, {0, 1}, {1, 1}, {2, 1}}};
  for (index_t c = 0; c < 6; ++c) {
    EXPECT_EQ(m.LeafLevel(c), 0);
    EXPECT_EQ(m.LeafAnchor(c), anchors[static_cast<std::size_t>(c)]);
  }
  for (index_t v = 0; v < 12; ++v) {
    const Lattice<2> g{(v % 4) << kL, (v / 4) << kL};
    EXPECT_EQ(m.VertexLattice(v), g);
    const index_t column = v % 4;
    const index_t row = v / 4;
    const GeometryPoint<2> x{-1.0 + (3.0 * (static_cast<double>(column) / 3.0)),
                             0.5 + (1.0 * (static_cast<double>(row) / 2.0))};
    EXPECT_TRUE(SameBits(m.Vertex(v)[0], x[0]));
    EXPECT_TRUE(SameBits(m.Vertex(v)[1], x[1]));
  }
  // Leaf 4 (anchor (1, 1)) has the corners 5, 6, 9, 10 in Morton order.
  EXPECT_EQ(m.LeafVertex(4, 0), 5);
  EXPECT_EQ(m.LeafVertex(4, 1), 6);
  EXPECT_EQ(m.LeafVertex(4, 2), 9);
  EXPECT_EQ(m.LeafVertex(4, 3), 10);
  EXPECT_EQ(m.BoundaryFaces().size(), 10U);
  CheckMesh<2>(m, lo, hi, roots);
}

// One root [0, 1]^2: refine it, then leaf (0, 0) of level 1, then leaf
// (1, 0) of level 2, whose children touch the level-1 leaf (1, 0), which
// the balance must split; derived by hand.
TEST(TreeMesh, QuadtreeHandCase) {
  const GeometryPoint<2> lo{0.0, 0.0};
  const GeometryPoint<2> hi{1.0, 1.0};
  TreeMesh<2> m = Make<2>(lo, hi, {1, 1});
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  ASSERT_EQ(m.leaf_count(), 4);
  ASSERT_TRUE(m.Refine(Only(m, {FindLeaf<2>(m, 1, {0, 0})})).ok());
  ASSERT_EQ(m.leaf_count(), 7);
  ASSERT_EQ(m.vertex_count(), 14);
  ASSERT_EQ(m.hanging_count(), 2);
  ASSERT_TRUE(m.Refine(Only(m, {FindLeaf<2>(m, 2, {1, 0})})).ok());
  const std::array<std::pair<int, Lattice<2>>, 13> leaves{{{2, {0, 0}},
                                                           {3, {2, 0}},
                                                           {3, {3, 0}},
                                                           {3, {2, 1}},
                                                           {3, {3, 1}},
                                                           {2, {0, 1}},
                                                           {2, {1, 1}},
                                                           {2, {2, 0}},
                                                           {2, {3, 0}},
                                                           {2, {2, 1}},
                                                           {2, {3, 1}},
                                                           {1, {0, 1}},
                                                           {1, {1, 1}}}};
  ASSERT_EQ(m.leaf_count(), 13);
  for (index_t c = 0; c < 13; ++c) {
    EXPECT_EQ(m.LeafLevel(c), leaves[static_cast<std::size_t>(c)].first);
    EXPECT_EQ(m.LeafAnchor(c), leaves[static_cast<std::size_t>(c)].second);
  }
  // Counted by hand: 15 points of spacing 1/4 in [0, 1] x [0, 1/2], 5 more
  // of spacing 1/8 in [1/4, 1/2] x [0, 1/4] and 3 on the line y = 1.
  EXPECT_EQ(m.vertex_count(), 23);
  // The hanging vertices in eighths and their masters, by hand.
  const std::vector<std::pair<Lattice<2>, std::set<Lattice<2>>>> hanging{
      {{2, 1}, {{2, 0}, {2, 2}}},   // on x = 1/4 of leaf (0, 0) of level 2
      {{4, 1}, {{4, 0}, {4, 2}}},   // on x = 1/2 of leaf (2, 0) of level 2
      {{3, 2}, {{2, 2}, {4, 2}}},   // on y = 1/4 of leaf (1, 1) of level 2
      {{2, 4}, {{0, 4}, {4, 4}}},   // on y = 1/2 of leaf (0, 1) of level 1
      {{6, 4}, {{4, 4}, {8, 4}}}};  // on y = 1/2 of leaf (1, 1) of level 1
  ASSERT_EQ(m.hanging_count(), 5);
  std::map<Lattice<2>, std::set<Lattice<2>>> found;
  for (const HangingConstraint& h : m.Constraints()) {
    const auto eighths = [&](index_t v) {
      Lattice<2> g = m.VertexLattice(v);
      g[0] >>= kL - 3;
      g[1] >>= kL - 3;
      return g;
    };
    ASSERT_EQ(h.count, 2);
    found[eighths(h.vertex)] = {eighths(h.masters[0]), eighths(h.masters[1])};
    EXPECT_EQ(h.weights[0], 0.5);
    EXPECT_EQ(h.weights[1], 0.5);
  }
  for (const auto& [g, masters] : hanging) {
    ASSERT_TRUE(found.count(g) == 1);
    EXPECT_EQ(found[g], masters);
  }
  CheckMesh<2>(m, lo, hi, {1, 1});
}

// One root [0, 1]^3 refined, then its child 0: the hanging vertices are the
// 19 new points of the quarter lattice {0, 1, 2}^3 that lie on the faces
// x_a = 1/2 (a coordinate 2) of the refined child: three face centres
// (one 2, two 1s) with four masters and nine edge midpoints (one 1, the
// others in {0, 2}, at least one 2) with two, derived by hand.
TEST(TreeMesh, OctreeHandCase) {
  const GeometryPoint<3> lo{0.0, 0.0, 0.0};
  const GeometryPoint<3> hi{1.0, 1.0, 1.0};
  TreeMesh<3> m = Make<3>(lo, hi, {1, 1, 1});
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  ASSERT_EQ(m.leaf_count(), 15);
  EXPECT_EQ(m.vertex_count(), 27 + 19);
  std::map<Lattice<3>, std::set<Lattice<3>>> expected;
  for (std::int64_t x = 0; x <= 2; ++x) {
    for (std::int64_t y = 0; y <= 2; ++y) {
      for (std::int64_t z = 0; z <= 2; ++z) {
        const Lattice<3> p{x, y, z};
        int ones = 0;
        int twos = 0;
        for (const std::int64_t c : p) {
          ones += c == 1 ? 1 : 0;
          twos += c == 2 ? 1 : 0;
        }
        if (ones == 0 || twos == 0) {
          continue;
        }
        std::set<Lattice<3>> masters;
        for (int s = 0; s < (1 << ones); ++s) {
          Lattice<3> q = p;
          int i = 0;
          for (std::int64_t& c : q) {
            if (c == 1) {
              c = ((s >> i++) & 1) != 0 ? 2 : 0;
            }
          }
          masters.insert(q);
        }
        expected[p] = masters;
      }
    }
  }
  ASSERT_EQ(expected.size(), 12U);
  ASSERT_EQ(m.hanging_count(), 12);
  for (const HangingConstraint& h : m.Constraints()) {
    const auto quarters = [&](index_t v) {
      Lattice<3> g = m.VertexLattice(v);
      for (std::int64_t& c : g) {
        c >>= kL - 2;
      }
      return g;
    };
    const auto it = expected.find(quarters(h.vertex));
    ASSERT_TRUE(it != expected.end());
    std::set<Lattice<3>> masters;
    for (int j = 0; j < h.count; ++j) {
      masters.insert(quarters(h.masters[static_cast<std::size_t>(j)]));
      EXPECT_EQ(h.weights[static_cast<std::size_t>(j)], 1.0 / h.count);
    }
    EXPECT_EQ(masters, it->second);
  }
  CheckMesh<3>(m, lo, hi, {1, 1, 1});
}

template <std::size_t D>
void RandomRounds(const GeometryPoint<D>& lo, const GeometryPoint<D>& hi,
                  const std::array<extent_t, D>& roots, std::uint64_t seed,
                  int rounds) {
  TreeMesh<D> m = Make<D>(lo, hi, roots);
  Lcg rng(seed);
  for (int r = 0; r < rounds; ++r) {
    const std::vector<std::uint8_t> marks = RandomMarks(rng, m.leaf_count(), 4);
    std::set<std::pair<int, Lattice<D>>> marked;
    for (index_t c = 0; c < m.leaf_count(); ++c) {
      if (marks[static_cast<std::size_t>(c)] != 0) {
        marked.emplace(m.LeafLevel(c), m.LeafAnchor(c));
      }
    }
    ASSERT_TRUE(m.Refine(marks).ok());
    // Every marked leaf was split: it is gone and its 2^D children are
    // leaves.
    std::set<std::pair<int, Lattice<D>>> leaves;
    for (index_t c = 0; c < m.leaf_count(); ++c) {
      leaves.emplace(m.LeafLevel(c), m.LeafAnchor(c));
    }
    for (const auto& [level, anchor] : marked) {
      EXPECT_EQ(leaves.count({level, anchor}), 0U);
      for (int k = 0; k < (1 << D); ++k) {
        Lattice<D> child{};
        for (std::size_t a = 0; a < D; ++a) {
          child[a] = (2 * anchor[a]) + ((k >> a) & 1);
        }
        EXPECT_EQ(leaves.count({level + 1, child}), 1U);
      }
    }
    CheckMesh<D>(m, lo, hi, roots);
  }
  for (int r = 0; r < rounds; ++r) {
    const extent_t before = m.leaf_count();
    ASSERT_TRUE(m.Coarsen(RandomMarks(rng, m.leaf_count(), 2)).ok());
    EXPECT_LE(m.leaf_count(), before);
    CheckMesh<D>(m, lo, hi, roots);
  }
}

TEST(TreeMesh, RandomAdaptationKeepsBalanceAndConstraints2D) {
  RandomRounds<2>({-1.0, 2.0}, {0.5, 4.0}, {2, 3}, 11, 6);
}

TEST(TreeMesh, RandomAdaptationKeepsBalanceAndConstraints3D) {
  RandomRounds<3>({0.0, -1.0, 0.25}, {1.0, 1.0, 0.75}, {1, 2, 1}, 12, 4);
}

// Refining, then coarsening with exactly the leaves the refinement created
// marked (those deeper than the old leaf that holds them), restores the
// mesh.
template <std::size_t D>
void RefineThenCoarsen(const std::array<extent_t, D>& roots,
                       std::uint64_t seed) {
  GeometryPoint<D> lo{};
  GeometryPoint<D> hi{};
  for (std::size_t a = 0; a < D; ++a) {
    hi[a] = 1.0 + static_cast<double>(a);
  }
  TreeMesh<D> m = Make<D>(lo, hi, roots);
  Lcg rng(seed);
  for (int r = 0; r < 3; ++r) {
    ASSERT_TRUE(m.Refine(RandomMarks(rng, m.leaf_count(), 3)).ok());
  }
  for (int r = 0; r < 4; ++r) {
    const TreeMesh<D> before = m;
    AdaptTransfer t;
    ASSERT_TRUE(m.Refine(RandomMarks(rng, m.leaf_count(), 3), &t).ok());
    std::vector<std::uint8_t> created(static_cast<std::size_t>(m.leaf_count()));
    for (index_t c = 0; c < m.leaf_count(); ++c) {
      // The old leaf of new leaf c: the one whose box holds its box.
      const Box<D> b = LeafBox(m, c);
      index_t holder = -1;
      for (index_t o = 0; o < before.leaf_count(); ++o) {
        const Box<D> q = LeafBox(before, o);
        bool in = true;
        for (std::size_t a = 0; a < D; ++a) {
          in = in && q.lo[a] <= b.lo[a] && b.hi[a] <= q.hi[a];
        }
        holder = in ? o : holder;
      }
      ASSERT_GE(holder, 0);
      created[static_cast<std::size_t>(c)] =
          m.LeafLevel(c) > before.LeafLevel(holder) ? 1 : 0;
    }
    ASSERT_TRUE(m.Coarsen(created).ok());
    ExpectSame<D>(m, before);
  }
}

TEST(TreeMesh, RefineThenCoarsenRestoresTheMesh2D) {
  RefineThenCoarsen<2>({3, 2}, 21);
}

TEST(TreeMesh, RefineThenCoarsenRestoresTheMesh3D) {
  RefineThenCoarsen<3>({1, 2, 2}, 22);
}

// Coarsening keeps the balance: a family is merged only when the merged
// cell touches no leaf two levels finer, and passes repeat, so a family
// that waits for a finer one later in the order is merged in the same call.
TEST(TreeMesh, CoarseningKeepsTheBalance) {
  const GeometryPoint<2> lo{0.0, 0.0};
  const GeometryPoint<2> hi{1.0, 1.0};
  TreeMesh<2> m = Make<2>(lo, hi, {1, 1});
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  ASSERT_TRUE(m.Refine(Only(m, {FindLeaf<2>(m, 1, {0, 0})})).ok());
  ASSERT_TRUE(m.Refine(Only(m, {FindLeaf<2>(m, 2, {1, 0})})).ok());
  // The level-2 family of the level-1 cell (1, 0) (leaves 7 to 10) touches
  // the level-3 leaves (3, 0) and (3, 1): merging it alone is refused.
  const TreeMesh<2> hand = m;
  ASSERT_TRUE(m.Coarsen(Only(m, {7, 8, 9, 10})).ok());
  ExpectSame<2>(m, hand);
  // With the level-3 family (leaves 1 to 4) marked too, both merge.
  ASSERT_TRUE(m.Coarsen(Only(m, {1, 2, 3, 4, 7, 8, 9, 10})).ok());
  EXPECT_EQ(m.leaf_count(), 7);
  EXPECT_EQ(FindLeaf<2>(m, 1, {1, 0}), 4);
  CheckMesh<2>(m, lo, hi, {1, 1});

  // Mirror image along x: the level-3 family comes after the level-2 family
  // that waits for it, so a second pass merges the latter.
  TreeMesh<2> w = Make<2>(lo, hi, {1, 1});
  ASSERT_TRUE(w.Refine(Only(w, {0})).ok());
  ASSERT_TRUE(w.Refine(Only(w, {FindLeaf<2>(w, 1, {1, 0})})).ok());
  ASSERT_TRUE(w.Refine(Only(w, {FindLeaf<2>(w, 2, {2, 0})})).ok());
  // Leaves: level-2 family of (0, 0) first (0 to 3), then the level-3
  // children of (2, 0) (4 to 7), then (3, 0), (2, 1), (3, 1) of level 2.
  ASSERT_EQ(w.leaf_count(), 13);
  EXPECT_EQ(FindLeaf<2>(w, 2, {0, 0}), 0);
  EXPECT_EQ(FindLeaf<2>(w, 3, {4, 0}), 4);
  ASSERT_TRUE(w.Coarsen(Only(w, {0, 1, 2, 3, 4, 5, 6, 7})).ok());
  EXPECT_EQ(w.leaf_count(), 7);
  EXPECT_EQ(FindLeaf<2>(w, 1, {0, 0}), 0);
  EXPECT_EQ(FindLeaf<2>(w, 2, {2, 0}), 1);
  CheckMesh<2>(w, lo, hi, {1, 1});
  // A family with an unmarked child, and a root, are never merged.
  const TreeMesh<2> before = w;
  ASSERT_TRUE(w.Coarsen(Only(w, {1, 2, 3})).ok());
  ExpectSame<2>(w, before);
  TreeMesh<2> root = Make<2>(lo, hi, {1, 1});
  const TreeMesh<2> root_before = root;
  ASSERT_TRUE(root.Coarsen(Only(root, {0})).ok());
  ExpectSame<2>(root, root_before);
}

// The multilinear function with nodal values u on m at x: interpolated in a
// leaf whose box holds x.
template <std::size_t D>
double Evaluate(const TreeMesh<D>& m, std::span<const double> u,
                const GeometryPoint<D>& x) {
  for (index_t c = 0; c < m.leaf_count(); ++c) {
    const GeometryPoint<D> a = m.Vertex(m.LeafVertex(c, 0));
    const GeometryPoint<D> b = m.Vertex(m.LeafVertex(c, (1 << D) - 1));
    bool in = true;
    for (std::size_t k = 0; k < D; ++k) {
      in = in && x[k] >= a[k] && x[k] <= b[k];
    }
    if (!in) {
      continue;
    }
    double s = 0.0;
    for (int k = 0; k < (1 << D); ++k) {
      double w = 1.0;
      for (std::size_t i = 0; i < D; ++i) {
        const double t = (x[i] - a[i]) / (b[i] - a[i]);
        w *= ((k >> i) & 1) != 0 ? t : 1.0 - t;
      }
      s += w * u[static_cast<std::size_t>(m.LeafVertex(c, k))];
    }
    return s;
  }
  return std::nan("");
}

template <std::size_t D>
double Multilinear(const GeometryPoint<D>& x) {
  if constexpr (D == 2) {
    return 1.0 + x[0] - (2.0 * x[1]) + (3.0 * x[0] * x[1]);
  } else {
    return 1.0 + x[0] - (2.0 * x[1]) + (0.5 * x[2]) + (3.0 * x[0] * x[1]) -
           (x[0] * x[2]) + (x[1] * x[2]) + (2.0 * x[0] * x[1] * x[2]);
  }
}

template <std::size_t D>
std::vector<double> Apply(const AdaptTransfer& t, std::span<const double> u,
                          extent_t n) {
  std::vector<double> out(static_cast<std::size_t>(n));
  EXPECT_TRUE(TransferVertexValues(t, u, out).ok());
  return out;
}

// The value each hanging vertex of m must have by the oracle's
// constraints (the mean of its masters' values in u, summed in increasing
// vertex number), by vertex.
template <std::size_t D>
std::map<index_t, double> OracleConstrained(const TreeMesh<D>& m,
                                            std::span<const double> u) {
  std::map<Lattice<D>, index_t> index;
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    index.emplace(m.VertexLattice(v), v);
  }
  std::map<index_t, double> out;
  for (const auto& [g, masters] : HangingOracle(m)) {
    std::vector<index_t> numbers;
    for (const Lattice<D>& q : masters) {
      numbers.push_back(index.at(q));
    }
    std::sort(numbers.begin(), numbers.end());
    double sum = 0.0;
    for (const index_t q : numbers) {
      sum += u[static_cast<std::size_t>(q)];
    }
    out.emplace(index.at(g), sum / static_cast<double>(masters.size()));
  }
  return out;
}

// Random values at the vertices of m, the hanging ones set to the
// oracle's constraint (masters never hang).
template <std::size_t D>
std::vector<double> RandomConforming(const TreeMesh<D>& m, Lcg& rng) {
  std::vector<double> u(static_cast<std::size_t>(m.vertex_count()));
  for (double& x : u) {
    x = rng.Uniform() - 0.5;
  }
  for (const auto& [v, x] : OracleConstrained<D>(m, u)) {
    u[static_cast<std::size_t>(v)] = x;
  }
  return u;
}

// ApplyConstraints on inconsistent values: each hanging vertex gets the
// oracle's mean of its masters, every other vertex keeps its value.
template <std::size_t D>
void CheckApplyConstraints(const TreeMesh<D>& m, Lcg& rng) {
  std::vector<double> w(static_cast<std::size_t>(m.vertex_count()));
  for (double& x : w) {
    x = rng.Uniform() - 0.5;
  }
  const std::vector<double> before = w;
  ASSERT_TRUE(m.ApplyConstraints(w).ok());
  const std::map<index_t, double> expected = OracleConstrained<D>(m, before);
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    const auto i = static_cast<std::size_t>(v);
    const auto it = expected.find(v);
    if (it == expected.end()) {
      EXPECT_EQ(w[i], before[i]);
    } else {
      EXPECT_NEAR(w[i], it->second, 1e-15);
    }
  }
}

// One round of VertexTransfer: the values at every vertex and, after a
// refinement, at random points; counts the vertices that started to hang
// and changed value.
template <std::size_t D>
void CheckVertexRound(const TreeMesh<D>& old, const TreeMesh<D>& m, bool refine,
                      std::span<const double> u, std::span<const double> nu,
                      std::span<const double> np, const GeometryPoint<D>& lo,
                      const GeometryPoint<D>& hi, Lcg& rng, extent_t& changed) {
  std::map<GeometryPoint<D>, index_t> old_index;
  for (index_t o = 0; o < old.vertex_count(); ++o) {
    old_index.emplace(old.Vertex(o), o);
  }
  const Expected<D> old_hanging = HangingOracle(old);
  const Expected<D> new_hanging = HangingOracle(m);
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    const auto i = static_cast<std::size_t>(v);
    // A multilinear function stays exact at every vertex.
    EXPECT_NEAR(np[i], Multilinear<D>(m.Vertex(v)), 1e-14);
    // A vertex that existed keeps its value (on coarsening unless it
    // hangs now: then its constraint gives it, checked above).
    const GeometryPoint<D> x = m.Vertex(v);
    const auto o = old_index.find(x);
    if (!refine) {
      ASSERT_TRUE(o != old_index.end()) << "coarsening added a vertex";
    }
    if (o != old_index.end() && (refine || !m.VertexHanging(v))) {
      EXPECT_EQ(nu[i], u[static_cast<std::size_t>(o->second)]);
    }
    // Started to hang (by the oracles) and changed value.
    if (!refine && new_hanging.contains(m.VertexLattice(v)) &&
        !old_hanging.contains(m.VertexLattice(v)) &&
        std::fabs(nu[i] - u[static_cast<std::size_t>(o->second)]) > 1e-12) {
      ++changed;
    }
    if (refine) {
      // The new function is the old one: at each new vertex.
      EXPECT_NEAR(nu[i], Evaluate<D>(old, u, x), 1e-14);
    }
  }
  if (refine) {
    // ... and at points inside the leaves.
    for (int k = 0; k < 100; ++k) {
      GeometryPoint<D> x{};
      for (std::size_t a = 0; a < D; ++a) {
        x[a] = lo[a] + ((hi[a] - lo[a]) * rng.Uniform());
      }
      const double a = Evaluate<D>(old, u, x);
      const double b = Evaluate<D>(m, nu, x);
      ASSERT_TRUE(std::isfinite(a) && std::isfinite(b));
      EXPECT_NEAR(a, b, 1e-13);
    }
  }
}

template <std::size_t D>
void VertexTransfer(const std::array<extent_t, D>& roots, std::uint64_t seed) {
  GeometryPoint<D> lo{};
  GeometryPoint<D> hi{};
  for (std::size_t a = 0; a < D; ++a) {
    lo[a] = -0.5 * static_cast<double>(a);
    hi[a] = 1.0 + static_cast<double>(a);
  }
  TreeMesh<D> m = Make<D>(lo, hi, roots);
  Lcg rng(seed);
  // A smooth function at the vertices (no vertex hangs yet).
  std::vector<double> u(static_cast<std::size_t>(m.vertex_count()));
  std::vector<double> p(u.size());
  const auto smooth = [](const GeometryPoint<D>& x) {
    double s = 0.0;
    for (std::size_t a = 0; a < D; ++a) {
      s += std::sin((3.0 * x[a]) + static_cast<double>(a));
    }
    return s;
  };
  for (index_t v = 0; v < m.vertex_count(); ++v) {
    u[static_cast<std::size_t>(v)] = smooth(m.Vertex(v));
    p[static_cast<std::size_t>(v)] = Multilinear<D>(m.Vertex(v));
  }
  extent_t changed = 0;
  for (int r = 0; r < 6; ++r) {
    const bool refine = r < 4;
    if (!refine) {
      // A field the coarsening must change where a vertex starts to hang.
      u = RandomConforming<D>(m, rng);
    }
    const TreeMesh<D> old = m;
    AdaptTransfer t;
    ASSERT_TRUE((refine ? m.Refine(RandomMarks(rng, m.leaf_count(), 3), &t)
                        : m.Coarsen(RandomMarks(rng, m.leaf_count(), 1), &t))
                    .ok());
    EXPECT_EQ(t.old_vertices, old.vertex_count());
    EXPECT_EQ(t.old_cells, old.leaf_count());
    const std::vector<double> nu = Apply<D>(t, u, m.vertex_count());
    const std::vector<double> np = Apply<D>(t, p, m.vertex_count());
    // The new values satisfy the constraints found by the oracle.
    const std::map<index_t, double> constrained = OracleConstrained<D>(m, nu);
    ASSERT_EQ(static_cast<extent_t>(constrained.size()), m.hanging_count());
    for (const auto& [v, x] : constrained) {
      EXPECT_NEAR(nu[static_cast<std::size_t>(v)], x, 1e-15);
    }
    CheckVertexRound<D>(old, m, refine, u, nu, np, lo, hi, rng, changed);
    CheckApplyConstraints<D>(m, rng);
    u = nu;
    p = np;
  }
  // Some vertex started to hang and its value changed to its constraint.
  EXPECT_GT(changed, 0);
}

TEST(TreeMesh, VertexTransfer2D) { VertexTransfer<2>({2, 2}, 31); }

TEST(TreeMesh, VertexTransfer3D) { VertexTransfer<3>({1, 1, 2}, 32); }

template <std::size_t D>
void CellTransfer(std::uint64_t seed) {
  GeometryPoint<D> lo{};
  GeometryPoint<D> hi{};
  std::array<extent_t, D> roots{};
  for (std::size_t a = 0; a < D; ++a) {
    hi[a] = 2.0 - (0.5 * static_cast<double>(a));
    roots[a] = 2;
  }
  TreeMesh<D> m = Make<D>(lo, hi, roots);
  Lcg rng(seed);
  extent_t unequal_merges = 0;
  for (int r = 0; r < 7; ++r) {
    // Independent values on the current leaves, so siblings differ.
    std::vector<double> u(static_cast<std::size_t>(m.leaf_count()));
    for (double& x : u) {
      x = rng.Uniform() - 0.25;
    }
    const TreeMesh<D> old = m;
    AdaptTransfer t;
    const bool refine = r % 2 == 0 || r < 3;
    ASSERT_TRUE((refine ? m.Refine(RandomMarks(rng, m.leaf_count(), 3), &t)
                        : m.Coarsen(RandomMarks(rng, m.leaf_count(), 1), &t))
                    .ok());
    std::vector<double> nu(static_cast<std::size_t>(m.leaf_count()));
    ASSERT_TRUE(TransferCellValues(t, u, nu).ok());
    double before = 0.0;
    double scale = 0.0;
    for (index_t c = 0; c < old.leaf_count(); ++c) {
      before += old.LeafMeasure(c) * u[static_cast<std::size_t>(c)];
      scale += old.LeafMeasure(c) * std::fabs(u[static_cast<std::size_t>(c)]);
    }
    double after = 0.0;
    for (index_t c = 0; c < m.leaf_count(); ++c) {
      after += m.LeafMeasure(c) * nu[static_cast<std::size_t>(c)];
      // The old leaves inside or around new leaf c, found by boxes.
      const Box<D> b = LeafBox(m, c);
      double sum = 0.0;
      int inside = 0;
      std::set<double> values;
      for (index_t o = 0; o < old.leaf_count(); ++o) {
        const Box<D> q = LeafBox(old, o);
        bool around = true;
        bool within = true;
        for (std::size_t a = 0; a < D; ++a) {
          around = around && q.lo[a] <= b.lo[a] && b.hi[a] <= q.hi[a];
          within = within && b.lo[a] <= q.lo[a] && q.hi[a] <= b.hi[a];
        }
        if (around) {
          // Refined or kept: the old value itself.
          EXPECT_EQ(nu[static_cast<std::size_t>(c)],
                    u[static_cast<std::size_t>(o)]);
        } else if (within) {
          sum += u[static_cast<std::size_t>(o)];
          values.insert(u[static_cast<std::size_t>(o)]);
          ++inside;
        }
      }
      if (inside > 0) {
        // Merged: the mean of its 2^D children.
        EXPECT_EQ(inside, 1 << D);
        EXPECT_NEAR(nu[static_cast<std::size_t>(c)], sum / (1 << D),
                    4 * 0x1p-52 * (std::fabs(sum) + 1.0));
        unequal_merges += values.size() > 1 ? 1 : 0;
      }
    }
    // The integral is conserved.
    EXPECT_NEAR(after, before, 64 * 0x1p-52 * scale);
  }
  // Families with unequal values were merged.
  EXPECT_GT(unequal_merges, 0);
}

TEST(TreeMesh, CellTransferCopiesAndConserves2D) { CellTransfer<2>(41); }

TEST(TreeMesh, CellTransferCopiesAndConserves3D) { CellTransfer<3>(42); }

// Twenty refinements towards the corner (0, 0) reach the lattice level;
// the next one is refused by name and changes nothing.
TEST(TreeMesh, DeepestLevel) {
  const GeometryPoint<2> lo{0.0, 0.0};
  const GeometryPoint<2> hi{1.0, 1.0};
  TreeMesh<2> m = Make<2>(lo, hi, {1, 1});
  for (int l = 0; l < kMaxAdaptLevel; ++l) {
    ASSERT_EQ(FindLeaf<2>(m, l, {0, 0}), 0);
    ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  }
  ASSERT_EQ(m.LeafLevel(0), kMaxAdaptLevel);
  EXPECT_EQ(m.Vertex(m.LeafVertex(0, 3))[0], 0x1p-20);
  EXPECT_EQ(m.Vertex(m.LeafVertex(0, 3))[1], 0x1p-20);
  CheckMesh<2>(m, lo, hi, {1, 1});
  const TreeMesh<2> before = m;
  AdaptTransfer t = adapt_test::SentinelTransfer();
  const Status s = m.Refine(Only(m, {0}), &t);
  EXPECT_EQ(s.code(), ErrorCode::kOverflow);
  EXPECT_NE(s.message().find("maximum level"), std::string_view::npos);
  EXPECT_TRUE(adapt_test::SameTransfer(t, adapt_test::SentinelTransfer()));
  ExpectSame<2>(m, before);
}

// A non-dyadic root box is refined (vertices sit on an integer lattice and
// are mapped to the box, no midpoint is ever rounded): [0, s]^2, s the
// double 0.3, refined at its corner (0, 0) twenty times (with the 2:1
// balance) has, before each refinement and after the last (levels l =
// 0..20), the leaf at that corner of level l with far corner exactly
// (s 2^-l, s 2^-l), and leaf measures (long double, from the corners)
// adding up to s^2 within 2^-46 of it; [0, 0.3] x [0.1, 0.7] refined
// uniformly three times has 64 leaves of level 3 with distinct anchors in
// [0, 8)^2, each corner within 2^-52 on each axis of
// lo + (hi - lo) (i + bit) / 8 (i the anchor, bit the corner's offset;
// long double from the double endpoints), and leaf measures adding up to
// (hi_0 - lo_0)(hi_1 - lo_1) within 2^-46 of it.
TEST(TreeMesh, NonDyadicRootBox) {
  const auto area_of = [](const TreeMesh<2>& m) {
    long double total = 0;
    for (index_t c = 0; c < m.leaf_count(); ++c) {
      const GeometryPoint<2> a = m.Vertex(m.LeafVertex(c, 0));
      const GeometryPoint<2> b = m.Vertex(m.LeafVertex(c, 3));
      total +=
          (static_cast<long double>(b[0]) - static_cast<long double>(a[0])) *
          (static_cast<long double>(b[1]) - static_cast<long double>(a[1]));
    }
    return total;
  };
  const long double side = 0.3;  // the double 0.3, promoted
  const long double square = side * side;
  TreeMesh<2> corner = Make<2>({0.0, 0.0}, {0.3, 0.3}, {1, 1});
  for (int l = 0; l < kMaxAdaptLevel; ++l) {
    std::vector<std::uint8_t> marks(
        static_cast<std::size_t>(corner.leaf_count()), 0);
    index_t at = -1;
    for (index_t c = 0; c < corner.leaf_count(); ++c) {
      if (corner.LeafAnchor(c) == std::array<std::int64_t, 2>{0, 0}) {
        at = c;
      }
    }
    ASSERT_GE(at, 0);
    EXPECT_EQ(corner.LeafLevel(at), l);
    const double far = std::ldexp(0.3, -l);
    EXPECT_EQ(corner.Vertex(corner.LeafVertex(at, 3)),
              (GeometryPoint<2>{far, far}));
    EXPECT_LE(std::fabs(static_cast<double>(area_of(corner) - square)),
              0x1p-46 * static_cast<double>(square))
        << "level " << l;
    marks[static_cast<std::size_t>(at)] = 1;
    ASSERT_TRUE(corner.Refine(marks).ok()) << "level " << l;
  }
  // After the twentieth refinement: the level-20 corner leaf.
  index_t deepest = -1;
  for (index_t c = 0; c < corner.leaf_count(); ++c) {
    if (corner.LeafAnchor(c) == std::array<std::int64_t, 2>{0, 0}) {
      deepest = c;
    }
  }
  ASSERT_GE(deepest, 0);
  EXPECT_EQ(corner.LeafLevel(deepest), kMaxAdaptLevel);
  const double finest = std::ldexp(0.3, -kMaxAdaptLevel);
  EXPECT_EQ(corner.Vertex(corner.LeafVertex(deepest, 3)),
            (GeometryPoint<2>{finest, finest}));
  EXPECT_LE(std::fabs(static_cast<double>(area_of(corner) - square)),
            0x1p-46 * static_cast<double>(square));
  const GeometryPoint<2> lo{0.0, 0.1};
  const GeometryPoint<2> hi{0.3, 0.7};
  TreeMesh<2> box = Make<2>(lo, hi, {1, 1});
  for (int l = 0; l < 3; ++l) {
    ASSERT_TRUE(box.Refine(std::vector<std::uint8_t>(
                               static_cast<std::size_t>(box.leaf_count()), 1))
                    .ok());
  }
  ASSERT_EQ(box.leaf_count(), 64);
  // The endpoints are promoted before every subtraction.
  const long double area =
      (static_cast<long double>(hi[0]) - static_cast<long double>(lo[0])) *
      (static_cast<long double>(hi[1]) - static_cast<long double>(lo[1]));
  EXPECT_LE(std::fabs(static_cast<double>(area_of(box) - area)),
            0x1p-46 * static_cast<double>(area));
  // Each leaf is the box cell (i, j) of its anchor (i, j) at level 3, all 64
  // distinct, and its corner k (bit a set: upper on axis a) is within
  // 2^-52 of lo + (hi - lo) (i_a + bit) / 8 on each axis, evaluated in long
  // double from the double endpoints in that order.
  std::set<std::array<std::int64_t, 2>> cells;
  for (index_t c = 0; c < box.leaf_count(); ++c) {
    const std::array<std::int64_t, 2> g = box.LeafAnchor(c);
    ASSERT_EQ(box.LeafLevel(c), 3);
    std::array<std::int64_t, 2> ij{};
    for (std::size_t a = 0; a < 2; ++a) {
      ij[a] = g[a];
      ASSERT_TRUE(ij[a] >= 0 && ij[a] < 8);
    }
    cells.insert(ij);
    for (int k = 0; k < 4; ++k) {
      const GeometryPoint<2> x = box.Vertex(box.LeafVertex(c, k));
      for (std::size_t a = 0; a < 2; ++a) {
        const long double lower = lo[a];
        const long double upper = hi[a];
        const long double want =
            lower + ((upper - lower) *
                     static_cast<long double>(ij[a] + ((k >> a) & 1)) / 8);
        EXPECT_LE(std::fabs(static_cast<long double>(x[a]) - want), 0x1p-52L)
            << c << " " << k << " " << a;
      }
    }
  }
  EXPECT_EQ(cells.size(), 64U);
}

TEST(TreeMesh, MakeRefusals) {
  const GeometryPoint<2> lo{0.0, 0.0};
  const GeometryPoint<2> hi{1.0, 1.0};
  const auto code = [](const GeometryPoint<2>& a, const GeometryPoint<2>& b,
                       const std::array<extent_t, 2>& n, const AdaptLimits& l) {
    return MakeTreeMesh<2>(a, b, n, l).status().code();
  };
  const AdaptLimits ok{};
  for (const double bad : {std::nan(""), HUGE_VAL, -HUGE_VAL, 0x1p501, -0x1p501,
                           0x1p-501, 0x1p-1074, 0x1.fffffffffffffp1023}) {
    EXPECT_EQ(code({bad, 0.0}, hi, {1, 1}, ok), ErrorCode::kInvalidArgument);
    EXPECT_EQ(code(lo, {1.0, bad}, {1, 1}, ok), ErrorCode::kInvalidArgument);
  }
  EXPECT_EQ(code(lo, {0.0, 1.0}, {1, 1}, ok), ErrorCode::kInvalidArgument);
  EXPECT_EQ(code(lo, {-1.0, 1.0}, {1, 1}, ok), ErrorCode::kInvalidArgument);
  for (const double edge : {0x1p500, 0x1p-500}) {
    EXPECT_TRUE(MakeTreeMesh<2>({-edge, 0.0}, {edge, 1.0}, {1, 1}).ok());
  }
  EXPECT_EQ(code(lo, hi, {0, 1}, ok), ErrorCode::kShape);
  EXPECT_EQ(code(lo, hi, {1, (extent_t{1} << 20) + 1}, ok), ErrorCode::kShape);
  for (const AdaptLimits bad :
       {AdaptLimits{-1, 100}, AdaptLimits{21, 100}, AdaptLimits{5, 0},
        AdaptLimits{5, kMaxAdaptEntities + 1}}) {
    EXPECT_EQ(code(lo, hi, {1, 1}, bad), ErrorCode::kInvalidArgument);
  }
  // 4 roots but 9 corners: above a limit of 8.
  EXPECT_EQ(code(lo, hi, {2, 2}, AdaptLimits{20, 8}), ErrorCode::kOverflow);
  EXPECT_TRUE(MakeTreeMesh<2>(lo, hi, {2, 2}, AdaptLimits{20, 9}).ok());
  EXPECT_EQ(MakeTreeMesh<3>({0.0, 0.0, 0.0}, {1.0, 1.0, 1.0}, {2, 1, 1},
                            AdaptLimits{20, 11})
                .status()
                .code(),
            ErrorCode::kOverflow);
}

TEST(TreeMesh, AdaptRefusalsChangeNothing) {
  const GeometryPoint<3> lo{0.0, 0.0, 0.0};
  const GeometryPoint<3> hi{1.0, 1.0, 1.0};
  TreeMesh<3> m = Make<3>(lo, hi, {2, 1, 1}, AdaptLimits{1, 40});
  ASSERT_TRUE(m.Refine(Only(m, {0})).ok());
  ASSERT_EQ(m.leaf_count(), 9);
  const TreeMesh<3> before = m;
  const AdaptTransfer sentinel = adapt_test::SentinelTransfer();
  AdaptTransfer t = sentinel;
  // Marks of the wrong size.
  for (const std::size_t n : {std::size_t{8}, std::size_t{10}}) {
    const std::vector<std::uint8_t> marks(n, 1);
    EXPECT_EQ(m.Refine(marks, &t).code(), ErrorCode::kShape);
    ExpectSame<3>(m, before);
    EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
    EXPECT_EQ(m.Coarsen(marks, &t).code(), ErrorCode::kShape);
    ExpectSame<3>(m, before);
    EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
  }
  // A leaf at the maximum level 1.
  const Status level = m.Refine(Only(m, {0}), &t);
  EXPECT_EQ(level.code(), ErrorCode::kOverflow);
  EXPECT_NE(level.message().find("maximum level"), std::string_view::npos);
  ExpectSame<3>(m, before);
  EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
  // Splitting the other root gives 16 leaves and 45 vertices: above 40.
  const Status many = m.Refine(Only(m, {8}), &t);
  EXPECT_EQ(many.code(), ErrorCode::kOverflow);
  ExpectSame<3>(m, before);
  EXPECT_TRUE(adapt_test::SameTransfer(t, sentinel));
  // Values of the wrong size.
  std::vector<double> values(static_cast<std::size_t>(m.vertex_count()) + 1);
  for (std::size_t i = 0; i < values.size(); ++i) {
    values[i] = static_cast<double>(i * i);
  }
  const std::vector<double> sentinel_values = values;
  EXPECT_EQ(m.ApplyConstraints(values).code(), ErrorCode::kShape);
  EXPECT_EQ(values, sentinel_values);
}

TEST(AdaptTransfer, Refusals) {
  TreeMesh<2> m = Make<2>({0.0, 0.0}, {1.0, 1.0}, {1, 1});
  AdaptTransfer t;
  ASSERT_TRUE(m.Refine(Only(m, {0}), &t).ok());
  const std::vector<double> four(4, 1.0);
  const std::vector<double> one(1, 1.0);
  std::vector<double> nine(9, -1.0);
  std::vector<double> eight(8, -1.0);
  std::vector<double> out4(4, -1.0);
  const auto untouched = [](const std::vector<double>& out, double value) {
    for (const double x : out) {
      EXPECT_EQ(x, value);
    }
  };
  EXPECT_EQ(TransferVertexValues(t, one, nine).code(), ErrorCode::kShape);
  untouched(nine, -1.0);
  EXPECT_EQ(TransferVertexValues(t, four, eight).code(), ErrorCode::kShape);
  untouched(eight, -1.0);
  EXPECT_EQ(TransferCellValues(t, four, out4).code(), ErrorCode::kShape);
  untouched(out4, -1.0);
  EXPECT_EQ(TransferCellValues(t, one, nine).code(), ErrorCode::kShape);
  untouched(nine, -1.0);
  ASSERT_TRUE(TransferVertexValues(t, four, nine).ok());
  ASSERT_TRUE(TransferCellValues(t, one, out4).ok());
  out4.assign(4, -1.0);
  // A source outside the old values, first or last.
  std::vector<double> keep(9, -3.0);
  for (const bool last : {false, true}) {
    for (const index_t source : {index_t{4}, index_t{-1}}) {
      AdaptTransfer bad = t;
      bad.vertex_sources[last ? bad.vertex_sources.size() - 1 : 0] = source;
      EXPECT_EQ(TransferVertexValues(bad, four, keep).code(),
                ErrorCode::kIndex);
      untouched(keep, -3.0);
      AdaptTransfer bad_cells = t;
      bad_cells.cell_sources[last ? bad_cells.cell_sources.size() - 1 : 0] =
          source < 0 ? source : 1;
      EXPECT_EQ(TransferCellValues(bad_cells, one, out4).code(),
                ErrorCode::kIndex);
      untouched(out4, -1.0);
    }
  }
  // No cell rows.
  AdaptTransfer vertices_only = t;
  vertices_only.cell_offsets.clear();
  std::vector<double> cells(4, -5.0);
  EXPECT_EQ(TransferCellValues(vertices_only, one, cells).code(),
            ErrorCode::kInvalidState);
  untouched(cells, -5.0);
}

// The old and new values may share storage: the result is that of
// separate arrays.
TEST(AdaptTransfer, OverlappingValues) {
  TreeMesh<2> m = Make<2>({0.0, 0.0}, {1.0, 1.0}, {1, 1});
  AdaptTransfer t;
  ASSERT_TRUE(m.Refine(Only(m, {0}), &t).ok());
  const std::vector<double> old{0.0, 2.0, 4.0, 6.0};
  std::vector<double> expected(9);
  ASSERT_TRUE(TransferVertexValues(t, old, expected).ok());
  // By hand: the centre is the mean 3, the edge midpoints the means of
  // their ends, the corners keep their values.
  EXPECT_EQ(expected, (std::vector<double>{0, 1, 2, 2, 3, 4, 4, 5, 6}));
  std::vector<double> buffer(9, -1.0);
  std::copy(old.begin(), old.end(), buffer.begin());
  const std::span<double> all(buffer);
  ASSERT_TRUE(TransferVertexValues(t, all.first(4), all).ok());
  EXPECT_EQ(buffer, expected);

  // Cells: two roots, the second refined, then coarsened back; the new
  // values are written over the old ones shifted by one.
  TreeMesh<2> w = Make<2>({0.0, 0.0}, {2.0, 1.0}, {2, 1});
  ASSERT_TRUE(w.Refine(Only(w, {1})).ok());
  AdaptTransfer c;
  ASSERT_TRUE(w.Coarsen(Only(w, {1, 2, 3, 4}), &c).ok());
  ASSERT_EQ(w.leaf_count(), 2);
  std::vector<double> cells{1.0, 2.0, 3.0, 4.0, 5.0};
  const std::span<double> span(cells);
  ASSERT_TRUE(TransferCellValues(c, span, span.subspan(1, 2)).ok());
  EXPECT_EQ(cells[1], 1.0);
  EXPECT_EQ(cells[2], 3.5);
}

TEST(TreeMesh, DefaultMeshIsEmpty) {
  const TreeMesh<3> m;
  EXPECT_EQ(m.leaf_count(), 0);
  EXPECT_EQ(m.vertex_count(), 0);
  EXPECT_EQ(m.hanging_count(), 0);
  EXPECT_TRUE(m.BoundaryFaces().empty());
  EXPECT_EQ(TreeMesh<2>::dimension(), 2U);
}

}  // namespace
}  // namespace imce
