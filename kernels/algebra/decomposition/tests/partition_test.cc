// SPDX-License-Identifier: Apache-2.0
// imce.kernels.algebra.decomposition.partition: GridPartition(),
// CoordinateBisection() and MakeSubdomainPartition() against owners,
// subdomains and multiplicities worked out by hand in the comments, and
// their refusals.
#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include "decomposition_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/domain_decomposition.h"
#include "imce/kernels/mesh/mesh_generation.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/unstructured_mesh.h"

namespace imce::decomposition_test {
namespace {

using Ints = std::vector<index_t>;

Ints Owners(const Ints& points, const Ints& parts) {
  const Result<Ints> r = GridPartition(points, parts);
  EXPECT_TRUE(r.ok()) << r.status().message();
  return r.ok() ? *r : Ints{};
}

// The bits of every element.
std::vector<std::uint64_t> Bits(const std::vector<double>& v) {
  std::vector<std::uint64_t> out(v.size());
  for (std::size_t i = 0; i < v.size(); ++i) {
    out[i] = std::bit_cast<std::uint64_t>(v[i]);
  }
  return out;
}

TEST(GridPartition, BoxesWorkedOutByHand) {
  // floor(i p / N): 6 points in 3 boxes, 5 points in 2 boxes.
  EXPECT_EQ(Owners({6}, {3}), (Ints{0, 0, 1, 1, 2, 2}));
  EXPECT_EQ(Owners({5}, {2}), (Ints{0, 0, 0, 1, 1}));
  // 4 x 3 points in 2 x 3 boxes: box = i0 / 2 + 2 i1.
  EXPECT_EQ(Owners({4, 3}, {2, 3}), (Ints{0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5}));
  // 2 x 2 x 2 points in 2 x 1 x 2 boxes: box = i0 + 2 i2.
  EXPECT_EQ(Owners({2, 2, 2}, {2, 1, 2}), (Ints{0, 1, 0, 1, 2, 3, 2, 3}));
  // As many boxes as points, and one box.
  EXPECT_EQ(Owners({3}, {3}), (Ints{0, 1, 2}));
  EXPECT_EQ(Owners({2, 2}, {1, 1}), (Ints{0, 0, 0, 0}));
  // kMaxSubdomains boxes are accepted.
  const Ints many = Owners({64, 64}, {64, 64});
  ASSERT_EQ(many.size(), 4096U);
  EXPECT_EQ(many.back(), 4095);
}

TEST(GridPartition, Refusals) {
  struct Case {
    Ints points;
    Ints parts;
    ErrorCode code;
  };
  const std::vector<Case> cases = {
      {{}, {}, ErrorCode::kShape},
      {{2, 2, 2, 2}, {1, 1, 1, 1}, ErrorCode::kShape},
      {{2, 2}, {1}, ErrorCode::kShape},
      {{0}, {1}, ErrorCode::kInvalidArgument},
      {{4}, {0}, ErrorCode::kInvalidArgument},
      {{4}, {5}, ErrorCode::kInvalidArgument},
      {{4}, {-1}, ErrorCode::kInvalidArgument},
      {{(index_t{1} << 31) + 1}, {1}, ErrorCode::kInvalidArgument},
      {{65536, 65536}, {1, 1}, ErrorCode::kInvalidArgument},
      {{100, 100}, {65, 64}, ErrorCode::kInvalidArgument},
  };
  for (std::size_t i = 0; i < cases.size(); ++i) {
    const Ints points = cases[i].points;
    const Ints parts = cases[i].parts;
    const Result<Ints> r = GridPartition(points, parts);
    EXPECT_EQ(points, cases[i].points) << "case " << i;
    EXPECT_EQ(parts, cases[i].parts) << "case " << i;
    ASSERT_FALSE(r.ok()) << "case " << i;
    EXPECT_EQ(r.status().code(), cases[i].code) << "case " << i;
  }
}

Ints Bisect(const std::vector<double>& x, int d, index_t parts) {
  const Result<Ints> r = CoordinateBisection(x, d, parts);
  EXPECT_TRUE(r.ok()) << r.status().message();
  return r.ok() ? *r : Ints{};
}

TEST(CoordinateBisection, SplitsWorkedOutByHand) {
  // Sorted by x the points are 1, 5, 3, 0, 4, 2. Two parts: the first
  // floor(6 * 1 / 2) = 3 points form part 0.
  const std::vector<double> x = {0.5, 0.1, 0.9, 0.3, 0.7, 0.2};
  EXPECT_EQ(Bisect(x, 1, 2), (Ints{1, 0, 1, 0, 1, 0}));
  // Three parts: floor(6 / 3) = 2 points {1, 5} for part 0, then the four
  // others split 2 + 2 into parts 1 and 2.
  EXPECT_EQ(Bisect(x, 1, 3), (Ints{1, 0, 2, 1, 2, 0}));
  // One part each.
  EXPECT_EQ(Bisect(x, 1, 6), (Ints{3, 0, 5, 2, 4, 1}));
  EXPECT_EQ(Bisect(x, 1, 1), (Ints{0, 0, 0, 0, 0, 0}));
  // 4 x 2 points (x = k mod 4, y = k div 4): the x extent 3 is the
  // largest, so the halves are x <= 1 and x >= 2; inside each half the
  // extents 1 and 1 tie and x (the first axis) is split again.
  std::vector<double> grid;
  for (const double y : {0.0, 1.0}) {
    for (const double x : {0.0, 1.0, 2.0, 3.0}) {
      grid.push_back(x);
      grid.push_back(y);
    }
  }
  EXPECT_EQ(Bisect(grid, 2, 4), (Ints{0, 1, 2, 3, 0, 1, 2, 3}));
  // Ties in the coordinate go by point number: three equal points.
  EXPECT_EQ(Bisect({1.0, 1.0, 1.0}, 1, 2), (Ints{0, 1, 1}));
  // 3D: the z extent is the largest.
  EXPECT_EQ(Bisect({0, 0, 0, 0.1, 0, 5, 0.2, 0.1, 1, 0, 0.1, 4}, 3, 2),
            (Ints{0, 1, 0, 1}));
}

TEST(CoordinateBisection, VerticesOfABoxMesh) {
  // 25 vertices of a 4 x 4 square mesh into 4 parts: 12 + 13 points,
  // then 6 + 6 and 6 + 7 (floor(m / 2) first).
  const Result<UnstructuredMesh<2>> mesh =
      MakeBoxMesh<2>(GeometryPoint<2>{0.0, 0.0}, GeometryPoint<2>{1.0, 1.0},
                     {4, 4}, CellType::kQuadrilateral);
  ASSERT_TRUE(mesh.ok());
  std::vector<double> x;
  for (index_t v = 0; v < mesh->vertex_count(); ++v) {
    x.push_back(mesh->Vertex(v)[0]);
    x.push_back(mesh->Vertex(v)[1]);
  }
  const Ints owner = Bisect(x, 2, 4);
  std::array<int, 4> count{};
  for (const index_t s : owner) {
    ASSERT_GE(s, 0);
    ASSERT_LT(s, 4);
    ++count[static_cast<std::size_t>(s)];
  }
  EXPECT_EQ(count, (std::array<int, 4>{6, 6, 6, 7}));
  // Vertex 0 (the corner (0, 0)) and vertex 24 (the corner (1, 1)).
  EXPECT_EQ(owner[0], 0);
  EXPECT_EQ(owner[24], 3);
}

TEST(CoordinateBisection, Refusals) {
  const double big = std::ldexp(1.0, 501);
  const double small = std::ldexp(1.0, -501);
  struct Case {
    std::vector<double> x;
    int d;
    index_t parts;
    ErrorCode code;
  };
  const std::vector<Case> cases = {
      {{0.0, 1.0}, 0, 1, ErrorCode::kInvalidArgument},
      {{0.0, 1.0, 2.0, 3.0}, 4, 1, ErrorCode::kInvalidArgument},
      {{0.0, 1.0, 2.0}, 2, 1, ErrorCode::kShape},
      {{0.0, 1.0}, 1, 0, ErrorCode::kInvalidArgument},
      {{0.0, 1.0}, 1, 3, ErrorCode::kInvalidArgument},
      {{0.0, std::numeric_limits<double>::quiet_NaN()},
       1,
       1,
       ErrorCode::kInvalidArgument},
      {{0.0, std::numeric_limits<double>::infinity()},
       1,
       1,
       ErrorCode::kInvalidArgument},
      {{0.0, big}, 1, 1, ErrorCode::kInvalidArgument},
      {{0.0, -small}, 1, 1, ErrorCode::kInvalidArgument},
  };
  for (std::size_t i = 0; i < cases.size(); ++i) {
    const std::vector<double> x = cases[i].x;
    const Result<Ints> r = CoordinateBisection(x, cases[i].d, cases[i].parts);
    EXPECT_EQ(Bits(x), Bits(cases[i].x)) << "case " << i;
    ASSERT_FALSE(r.ok()) << "case " << i;
    EXPECT_EQ(r.status().code(), cases[i].code) << "case " << i;
  }
  // 4097 parts of 4097 points.
  std::vector<double> many(4097);
  for (std::size_t k = 0; k < many.size(); ++k) {
    many[k] = static_cast<double>(k);
  }
  const std::vector<std::uint64_t> many_bits = Bits(many);
  const Result<Ints> r = CoordinateBisection(many, 1, 4097);
  EXPECT_EQ(Bits(many), many_bits);
  ASSERT_FALSE(r.ok());
  EXPECT_EQ(r.status().code(), ErrorCode::kInvalidArgument);
  // The edges of the domain are accepted.
  const std::vector<double> edges = {std::ldexp(1.0, 500),
                                     -std::ldexp(1.0, 500),
                                     std::ldexp(1.0, -500),
                                     -std::ldexp(1.0, -500),
                                     0.0,
                                     -0.0};
  EXPECT_TRUE(CoordinateBisection(edges, 1, 6).ok());
}

// The tridiagonal matrix of order n with 2 on the diagonal and -1 off it.
CsrMatrix<double> Path(index_t n) { return Csr(n, GridLaplacian({n})); }

std::vector<Ints> Subdomains(const SubdomainPartition& p) {
  std::vector<Ints> out;
  for (index_t s = 0; s < p.subdomains(); ++s) {
    const std::span<const index_t> m = p.subdomain(s);
    out.emplace_back(m.begin(), m.end());
  }
  return out;
}

TEST(SubdomainPartition, PathGrownByLayers) {
  const CsrMatrix<double> a = Path(6);
  const Ints owner = {0, 0, 0, 1, 1, 1};
  const std::vector<std::vector<Ints>> expected = {
      {{0, 1, 2}, {3, 4, 5}},
      {{0, 1, 2, 3}, {2, 3, 4, 5}},
      {{0, 1, 2, 3, 4}, {1, 2, 3, 4, 5}},
  };
  const std::vector<Ints> multiplicity = {
      {1, 1, 1, 1, 1, 1}, {1, 1, 2, 2, 1, 1}, {1, 2, 2, 2, 2, 1}};
  for (index_t overlap = 0; overlap <= 2; ++overlap) {
    const Result<SubdomainPartition> p =
        MakeSubdomainPartition(a, owner, 2, overlap);
    ASSERT_TRUE(p.ok());
    EXPECT_EQ(p->unknowns(), 6);
    EXPECT_EQ(p->subdomains(), 2);
    EXPECT_EQ(p->overlap(), overlap);
    EXPECT_EQ(Ints(p->owner().begin(), p->owner().end()), owner);
    EXPECT_EQ(Subdomains(*p), expected[static_cast<std::size_t>(overlap)]);
    EXPECT_EQ(Ints(p->multiplicity().begin(), p->multiplicity().end()),
              multiplicity[static_cast<std::size_t>(overlap)]);
  }
  // A large overlap stops growing at the whole path (kMaxOverlap).
  const Result<SubdomainPartition> all =
      MakeSubdomainPartition(a, owner, 2, 64);
  ASSERT_TRUE(all.ok());
  EXPECT_EQ(Subdomains(*all),
            (std::vector<Ints>{{0, 1, 2, 3, 4, 5}, {0, 1, 2, 3, 4, 5}}));
}

TEST(SubdomainPartition, GridOfFourBoxes) {
  // 4 x 4 points numbered x + 4 y, cores {0,1,4,5}, {2,3,6,7},
  // {8,9,12,13}, {10,11,14,15}. One layer adds the four neighbours.
  const CsrMatrix<double> a = Csr(16, GridLaplacian({4, 4}));
  const Result<Ints> owner = GridPartition(Ints{4, 4}, Ints{2, 2});
  ASSERT_TRUE(owner.ok());
  EXPECT_EQ(*owner, (Ints{0, 0, 1, 1, 0, 0, 1, 1, 2, 2, 3, 3, 2, 2, 3, 3}));
  const Result<SubdomainPartition> one =
      MakeSubdomainPartition(a, *owner, 4, 1);
  ASSERT_TRUE(one.ok());
  EXPECT_EQ(Subdomains(*one),
            (std::vector<Ints>{{0, 1, 2, 4, 5, 6, 8, 9},
                               {1, 2, 3, 5, 6, 7, 10, 11},
                               {4, 5, 8, 9, 10, 12, 13, 14},
                               {6, 7, 9, 10, 11, 13, 14, 15}}));
  const Ints m1 = {1, 2, 2, 1, 2, 3, 3, 2, 2, 3, 3, 2, 1, 2, 2, 1};
  EXPECT_EQ(Ints(one->multiplicity().begin(), one->multiplicity().end()), m1);
  // The restrictions: every unknown is owned in exactly one subdomain that
  // contains it (sum_s R~_s^T R_s = I), and lies in as many subdomains as
  // its multiplicity (sum_s R_s^T R_s = diag(m)).
  for (index_t i = 0; i < 16; ++i) {
    int owned = 0;
    int in = 0;
    for (index_t s = 0; s < 4; ++s) {
      for (const index_t k : one->subdomain(s)) {
        if (k == i) {
          ++in;
          owned += (*owner)[static_cast<std::size_t>(i)] == s ? 1 : 0;
        }
      }
    }
    EXPECT_EQ(owned, 1) << i;
    EXPECT_EQ(in, m1[static_cast<std::size_t>(i)]) << i;
  }
  // Two layers: subdomain 0 adds 3, 7, 10, 12 and 13.
  const Result<SubdomainPartition> two =
      MakeSubdomainPartition(a, *owner, 4, 2);
  ASSERT_TRUE(two.ok());
  const std::span<const index_t> s0 = two->subdomain(0);
  EXPECT_EQ(Ints(s0.begin(), s0.end()),
            (Ints{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 13}));
}

TEST(SubdomainPartition, GraphIsTheSymmetrisedNonzeroPattern) {
  // a_32 stored without a_23: still an edge, so one layer adds 3 to the
  // core {0, 1, 2}. a_23 and a_32 stored as explicit zeros: no edge, so
  // the core {0, 1, 2, 3} is disconnected.
  Entries e = EntriesOf(Path(6));
  e.erase({2, 3});
  const Result<SubdomainPartition> p =
      MakeSubdomainPartition(Csr(6, e), Ints{0, 0, 0, 1, 1, 1}, 2, 1);
  ASSERT_TRUE(p.ok());
  EXPECT_EQ(Subdomains(*p), (std::vector<Ints>{{0, 1, 2, 3}, {2, 3, 4, 5}}));
  e[{2, 3}] = 0.0;
  e[{3, 2}] = 0.0;
  const Result<SubdomainPartition> q =
      MakeSubdomainPartition(Csr(6, e), Ints{0, 0, 0, 0, 1, 1}, 2, 0);
  ASSERT_FALSE(q.ok());
  EXPECT_EQ(q.status().code(), ErrorCode::kInvalidArgument);
  EXPECT_NE(std::string(q.status().message()).find("subdomain 0"),
            std::string::npos);
}

TEST(SubdomainPartition, Refusals) {
  const CsrMatrix<double> a = Path(6);
  struct Case {
    Ints owner;
    index_t subdomains;
    index_t overlap;
    ErrorCode code;
    const char* message;  // a part of the message, or empty
  };
  const std::vector<Case> cases = {
      {{0, 0, 0, 1, 1}, 2, 0, ErrorCode::kShape, ""},
      {{0, 0, 0, 1, 1, 2}, 2, 0, ErrorCode::kIndex, ""},
      {{0, 0, 0, 1, 1, -1}, 2, 0, ErrorCode::kIndex, ""},
      {{0, 0, 0, 1, 1, 1}, 0, 0, ErrorCode::kInvalidArgument, ""},
      {{0, 0, 0, 1, 1, 1}, 4097, 0, ErrorCode::kInvalidArgument, ""},
      {{0, 0, 0, 1, 1, 1}, 2, -1, ErrorCode::kInvalidArgument, ""},
      {{0, 0, 0, 1, 1, 1}, 2, 65, ErrorCode::kInvalidArgument, ""},
      {{0, 0, 0, 2, 2, 2}, 3, 0, ErrorCode::kInvalidArgument, "subdomain 1"},
      {{0, 0, 1, 0, 0, 0}, 2, 0, ErrorCode::kInvalidArgument, "subdomain 0"},
  };
  const std::vector<std::uint64_t> before = CsrBits(a);
  for (std::size_t i = 0; i < cases.size(); ++i) {
    const Ints owner = cases[i].owner;
    const Result<SubdomainPartition> p =
        MakeSubdomainPartition(a, owner, cases[i].subdomains, cases[i].overlap);
    EXPECT_EQ(CsrBits(a), before) << "case " << i;
    EXPECT_EQ(owner, cases[i].owner) << "case " << i;
    ASSERT_FALSE(p.ok()) << "case " << i;
    EXPECT_EQ(p.status().code(), cases[i].code) << "case " << i;
    EXPECT_NE(std::string(p.status().message()).find(cases[i].message),
              std::string::npos)
        << "case " << i;
  }
  // Not square.
  Array<index_t, 1> o = HostArrayOf(Ints{0, 1, 2});
  Array<index_t, 1> c = HostArrayOf(Ints{0, 2});
  Array<double, 1> v = HostArrayOf(std::vector<double>{1.0, 1.0});
  const Result<CsrMatrix<double>> wide = MakeCsr<double>(2, 3, o, c, v);
  ASSERT_TRUE(wide.ok());
  const std::vector<std::uint64_t> wide_bits = CsrBits(*wide);
  const Ints two_owners = {0, 0};
  const Result<SubdomainPartition> p =
      MakeSubdomainPartition(*wide, two_owners, 1, 0);
  EXPECT_EQ(CsrBits(*wide), wide_bits);
  EXPECT_EQ(two_owners, (Ints{0, 0}));
  ASSERT_FALSE(p.ok());
  EXPECT_EQ(p.status().code(), ErrorCode::kShape);
  // kMaxSubdomains singleton cores of a path of 4096 are accepted; 4097
  // singleton cores of a path of 4097 are refused (only the count fails).
  for (const index_t n : {index_t{4096}, index_t{4097}}) {
    const CsrMatrix<double> path = Path(n);
    Ints owner(static_cast<std::size_t>(n));
    for (index_t k = 0; k < n; ++k) {
      owner[static_cast<std::size_t>(k)] = k;
    }
    const std::vector<std::uint64_t> path_bits = CsrBits(path);
    const Ints owner_before = owner;
    const Result<SubdomainPartition> q =
        MakeSubdomainPartition(path, owner, n, 0);
    EXPECT_EQ(CsrBits(path), path_bits);
    EXPECT_EQ(owner, owner_before);
    if (n == 4096) {
      ASSERT_TRUE(q.ok()) << q.status().message();
      EXPECT_EQ(q->subdomains(), 4096);
    } else {
      ASSERT_FALSE(q.ok());
      EXPECT_EQ(q.status().code(), ErrorCode::kInvalidArgument);
    }
  }
  // The edges of the ranges are accepted.
  EXPECT_TRUE(MakeSubdomainPartition(a, Ints{0, 1, 2, 3, 4, 5}, 6, 64).ok());
  EXPECT_TRUE(MakeSubdomainPartition(a, Ints{0, 1, 2, 3, 4, 5}, 6, 0).ok());
  EXPECT_TRUE(MakeSubdomainPartition(a, Ints(6, 0), 1, 64).ok());
}

TEST(SubdomainPartition, DefaultIsEmpty) {
  const SubdomainPartition p;
  EXPECT_EQ(p.unknowns(), 0);
  EXPECT_EQ(p.subdomains(), 0);
  EXPECT_EQ(p.overlap(), 0);
  EXPECT_TRUE(p.owner().empty());
  EXPECT_TRUE(p.multiplicity().empty());
}

}  // namespace
}  // namespace imce::decomposition_test
