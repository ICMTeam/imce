// SPDX-License-Identifier: Apache-2.0
// imce.kernels.mesh.simplex.periodic_matching: MatchPeriodicFacets. The
// expected pairs come from a brute-force search over all pairs of boundary
// facets written here from the definition, and from the counts of facets
// and nodes on the faces of box meshes.
#include "imce/kernels/mesh/periodic_matching.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <utility>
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

using Pairs = std::vector<std::pair<index_t, index_t>>;

// Every (f, g) of distinct boundary facets whose vertices correspond one to
// one within tol in the max norm after translating f by t.
template <std::size_t D>
Pairs BruteFacets(const UnstructuredMesh<D>& m, const P<D>& t, double tol) {
  Pairs out;
  const int n = FacetVertexCount(m.cell_type());
  for (const index_t f : m.BoundaryFacets()) {
    for (const index_t g : m.BoundaryFacets()) {
      if (f == g) {
        continue;
      }
      std::vector<bool> used(static_cast<std::size_t>(n), false);
      bool all = true;
      for (int i = 0; i < n && all; ++i) {
        const P<D> x = At(m, m.FacetVertex(f, i));
        int hits = 0;
        for (int j = 0; j < n; ++j) {
          const P<D> y = At(m, m.FacetVertex(g, j));
          bool near = true;
          for (std::size_t k = 0; k < D; ++k) {
            near = near && std::fabs(y[k] - (x[k] + t[k])) <= tol;
          }
          if (near && !used[static_cast<std::size_t>(j)]) {
            used[static_cast<std::size_t>(j)] = true;
            ++hits;
          }
        }
        all = hits == 1;
      }
      if (all) {
        out.emplace_back(f, g);
      }
    }
  }
  return out;
}

template <std::size_t D>
Pairs Facets(const PeriodicMatching& p) {
  Pairs out;
  for (const PeriodicPair& q : p.facets()) {
    out.emplace_back(q.source, q.target);
  }
  return out;
}

// Box [0, 1]^D: facets on the face x_a = 0 match those on x_a = 1, and
// every node on x_a = 0 is paired with the node on x_a = 1 at the same
// other coordinates.
template <std::size_t D>
void CheckBox(CellType type, const std::array<extent_t, D>& n, std::size_t a,
              std::size_t facets_on_face) {
  SCOPED_TRACE(static_cast<int>(type));
  GeometryPoint<D> lo{};
  GeometryPoint<D> hi{};
  hi.fill(1.0);
  Result<UnstructuredMesh<D>> m = MakeBoxMesh<D>(lo, hi, n, type);
  ASSERT_TRUE(m.ok());
  GeometryPoint<D> t{};
  t[a] = 1.0;
  P<D> tp{};
  tp[a] = 1.0;
  const Result<PeriodicMatching> r = MatchPeriodicFacets(*m, t, 0.0);
  ASSERT_TRUE(r.ok()) << r.status().message();
  const Pairs got = Facets<D>(*r);
  EXPECT_EQ(got, BruteFacets(*m, tp, 0.0));
  EXPECT_EQ(got.size(), facets_on_face);
  std::size_t nodes = 1;
  for (std::size_t k = 0; k < D; ++k) {
    nodes *= k == a ? 1 : static_cast<std::size_t>(n.at(k) + 1);
  }
  ASSERT_EQ(r->vertices().size(), nodes);
  index_t previous = -1;
  for (const PeriodicPair& q : r->vertices()) {
    EXPECT_LT(previous, q.source);
    previous = q.source;
    const P<D> x = At(*m, q.source);
    const P<D> y = At(*m, q.target);
    for (std::size_t k = 0; k < D; ++k) {
      EXPECT_EQ(y[k], x[k] + tp[k]);
    }
    EXPECT_EQ(x[a], 0.0);
  }
}

TEST(PeriodicMatching, BoxFacesMatchAcrossThePeriod) {
  CheckBox<1>(CellType::kInterval, {4}, 0, 1);
  CheckBox<2>(CellType::kTriangle, {3, 4}, 0, 4);
  CheckBox<2>(CellType::kTriangle, {3, 4}, 1, 3);
  CheckBox<2>(CellType::kQuadrilateral, {3, 4}, 1, 3);
  // Kuhn's subdivision splits each boundary square into two triangles.
  CheckBox<3>(CellType::kTetrahedron, {2, 3, 2}, 0, 12);
  CheckBox<3>(CellType::kTetrahedron, {2, 3, 2}, 2, 12);
  CheckBox<3>(CellType::kHexahedron, {2, 3, 2}, 1, 4);
}

// Vertices moved by up to 2^-30 in each coordinate: matched within 2^-28,
// and the same as the brute force within 2^-40 (where nothing matches).
TEST(PeriodicMatching, ToleranceDecidesPerturbedMatches) {
  Result<UnstructuredMesh<2>> box =
      MakeBoxMesh<2>({0.0, 0.0}, {1.0, 1.0}, {4, 4}, CellType::kTriangle);
  ASSERT_TRUE(box.ok());
  std::vector<double> x;
  Lcg rng(3);
  for (index_t v = 0; v < box->vertex_count(); ++v) {
    for (std::size_t k = 0; k < 2; ++k) {
      x.push_back(box->Vertex(v)[k] + (0x1p-30 * (rng.Next() - 0.5)));
    }
  }
  std::vector<index_t> c;
  for (index_t i = 0; i < box->cell_count(); ++i) {
    for (int j = 0; j < 3; ++j) {
      c.push_back(box->CellVertex(i, j));
    }
  }
  Result<UnstructuredMesh<2>> m =
      MakeUnstructuredMesh<2>(CellType::kTriangle, x, c);
  ASSERT_TRUE(m.ok());
  for (const double tol : {0x1p-28, 0x1p-40}) {
    const Result<PeriodicMatching> r =
        MatchPeriodicFacets<2>(*m, {1.0, 0.0}, tol);
    ASSERT_TRUE(r.ok());
    EXPECT_EQ(Facets<2>(*r), BruteFacets<2>(*m, {1.0, 0.0}, tol));
    EXPECT_EQ(r->facets().size(), tol > 0x1p-30 ? 4U : 0U);
  }
}

// A = 2^15, d = 2^-37: the right edge (A, 0)-(A + d, 1) of the
// quadrilateral (0,0), (A,0), (A + d, 1), (d, 1), translated by (-A, 0),
// is exactly the left edge, while the first coordinates of the two edges'
// vertex averages, A + d/2 rounded to A and d/2, differ by d/2 = 2^-38
// after the translation.
TEST(PeriodicMatching, ExactMatchesSurviveRoundedAverages) {
  constexpr double kA = 0x1p15;
  constexpr double kD = 0x1p-37;
  Result<UnstructuredMesh<2>> m = MakeUnstructuredMesh<2>(
      CellType::kQuadrilateral,
      std::vector<double>{0, 0, kA, 0, kA + kD, 1, kD, 1},
      std::vector<index_t>{0, 1, 2, 3});
  ASSERT_TRUE(m.ok());
  const Result<PeriodicMatching> r =
      MatchPeriodicFacets<2>(*m, {-kA, 0.0}, 0.0);
  ASSERT_TRUE(r.ok()) << r.status().message();
  const Pairs brute = BruteFacets<2>(*m, {-kA, 0.0}, 0.0);
  ASSERT_EQ(brute.size(), 1U);
  EXPECT_EQ(Facets<2>(*r), brute);
}

// The quadrilateral (0,0), (1,0), (1,1), (0,1/16), translated by (1, 0)
// with tolerance 1/8: both vertices of the short left edge land near the
// vertex (1, 0) of the right edge and none near (1, 1), so no one-to-one
// correspondence exists: no match, not an ambiguity.
TEST(PeriodicMatching, CollisionsWithoutACorrespondenceAreNoMatch) {
  Result<UnstructuredMesh<2>> m =
      MakeUnstructuredMesh<2>(CellType::kQuadrilateral,
                              std::vector<double>{0, 0, 1, 0, 1, 1, 0, 0.0625},
                              std::vector<index_t>{0, 1, 2, 3});
  ASSERT_TRUE(m.ok());
  const Result<PeriodicMatching> r =
      MatchPeriodicFacets<2>(*m, {1.0, 0.0}, 0.125);
  ASSERT_TRUE(r.ok()) << r.status().message();
  EXPECT_TRUE(r->facets().empty());
  EXPECT_TRUE(r->vertices().empty());
  EXPECT_EQ(Facets<2>(*r), BruteFacets<2>(*m, {1.0, 0.0}, 0.125));
}

void ExpectInvalid(const Result<PeriodicMatching>& r) {
  ASSERT_FALSE(r.ok());
  EXPECT_EQ(r.status().code(), ErrorCode::kInvalidArgument)
      << r.status().message();
}

TEST(PeriodicMatching, RefusesBadArgumentsAndAmbiguity) {
  Result<UnstructuredMesh<2>> m =
      MakeBoxMesh<2>({0.0, 0.0}, {1.0, 1.0}, {2, 2}, CellType::kQuadrilateral);
  ASSERT_TRUE(m.ok());
  ExpectInvalid(MatchPeriodicFacets<2>(*m, {0.0, 0.0}, 0.0));
  ExpectInvalid(MatchPeriodicFacets<2>(*m, {-0.0, 0.0}, 0.0));
  for (const double bad : OutsideDomain()) {
    ExpectInvalid(MatchPeriodicFacets<2>(*m, {bad, 0.0}, 0.0));
    ExpectInvalid(MatchPeriodicFacets<2>(*m, {1.0, bad}, 0.0));
    if (!(bad < 0.0)) {
      ExpectInvalid(MatchPeriodicFacets<2>(*m, {1.0, 0.0}, bad));
    }
  }
  ExpectInvalid(MatchPeriodicFacets<2>(*m, {1.0, 0.0}, -1e-3));
  // The domain ends as the tolerance: 2^-500 matches the two edges of the
  // face x = 0; 2^500 is accepted as a number and then makes every vertex
  // near every other (ambiguous).
  const Result<PeriodicMatching> small =
      MatchPeriodicFacets<2>(*m, {1.0, 0.0}, 0x1p-500);
  ASSERT_TRUE(small.ok());
  EXPECT_EQ(small->facets().size(), 2U);
  ExpectInvalid(MatchPeriodicFacets<2>(*m, {1.0, 0.0}, 0x1p500));
  EXPECT_TRUE(MatchPeriodicFacets<2>(*m, {0x1p500, 0.0}, 0.0).ok());
  EXPECT_TRUE(MatchPeriodicFacets<2>(*m, {0x1p-500, 0.0}, 0.0).ok());
  // A tolerance wider than half the spacing 0.5: a translated vertex is
  // near two vertices of a target facet.
  ExpectInvalid(MatchPeriodicFacets<2>(*m, {1.0, 0.0}, 0.6));
  // Two source edges at x = 0 share the vertex (0, 1), whose images
  // through them are (1, 1) and (1, 1 + 2^-30), two different vertices on
  // the two sides of a crack.
  Result<UnstructuredMesh<2>> crack = MakeUnstructuredMesh<2>(
      CellType::kTriangle,
      std::vector<double>{0, 0, 1, 0, 1, 1, 0, 1, 1, 1 + 0x1p-30, 1, 2, 0, 2},
      std::vector<index_t>{0, 1, 2, 0, 2, 3, 3, 4, 5, 3, 5, 6});
  ASSERT_TRUE(crack.ok()) << crack.status().message();
  ExpectInvalid(MatchPeriodicFacets<2>(*crack, {1.0, 0.0}, 0x1p-28));
  const Result<PeriodicMatching> fine =
      MatchPeriodicFacets<2>(*crack, {1.0, 0.0}, 0x1p-40);
  ASSERT_TRUE(fine.ok());
  EXPECT_EQ(fine->facets().size(), 1U);
}

TEST(PeriodicMatching, RefusesAnEmptyMesh) {
  const UnstructuredMesh<3> empty;
  const Result<PeriodicMatching> r =
      MatchPeriodicFacets<3>(empty, {1.0, 0.0, 0.0}, 0.0);
  ASSERT_FALSE(r.ok());
  EXPECT_EQ(r.status().code(), ErrorCode::kShape);
  PeriodicMatching moved;
  EXPECT_TRUE(moved.facets().empty());
  EXPECT_TRUE(moved.vertices().empty());
}

TEST(PeriodicMatching, MovedFromMatchingIsEmpty) {
  Result<UnstructuredMesh<1>> m =
      MakeBoxMesh<1>({0.0}, {1.0}, {2}, CellType::kInterval);
  ASSERT_TRUE(m.ok());
  Result<PeriodicMatching> r = MatchPeriodicFacets<1>(*m, {1.0}, 0.0);
  ASSERT_TRUE(r.ok());
  ASSERT_EQ(r->facets().size(), 1U);
  EXPECT_EQ(r->facets()[0].source, m->BoundaryFacets()[0]);
  EXPECT_EQ(r->facets()[0].target, m->BoundaryFacets()[1]);
  PeriodicMatching a = std::move(*r);
  PeriodicMatching b;
  b = std::move(a);
  EXPECT_EQ(b.facets().size(), 1U);
  EXPECT_EQ(b.vertices().size(), 1U);
  // NOLINTBEGIN(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_TRUE(a.facets().empty());
  EXPECT_TRUE(a.vertices().empty());
  // NOLINTEND(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
}

}  // namespace
}  // namespace imce
