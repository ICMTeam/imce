// SPDX-License-Identifier: Apache-2.0
// imce.kernels.algebra.decomposition.schwarz: the Schwarz preconditioners
// applied to unit vectors against the matrices of their definitions formed
// in long double by the test (its own overlap growth, local inverses by
// Gaussian elimination, the coarse matrix and the coarse corrections),
// symmetry and positive definiteness, equalities that hold bit for bit,
// determinism, the report, the named failures and the refusals.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "decomposition_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/domain_decomposition.h"
#include "imce/kernels/algebra/linear_operator.h"

namespace imce::decomposition_test {
namespace {

using Ints = std::vector<index_t>;

// Agreement of an applied preconditioner with the matrix of its
// definition, relative to the largest entry: the local and coarse systems
// of these problems have condition numbers below 100, so their rounding
// stays far below 2^-40.
constexpr long double kAgreement = 0x1p-40L;

// Omega_s grown by `overlap` layers of the graph of the dense A (the
// test's own breadth-first growth).
std::vector<Ints> Grow(const Dense& a, std::size_t n, const Ints& owner,
                       index_t parts, index_t overlap) {
  std::vector<Ints> out;
  for (index_t s = 0; s < parts; ++s) {
    std::set<index_t> in;
    for (std::size_t i = 0; i < n; ++i) {
      if (owner[i] == s) {
        in.insert(static_cast<index_t>(i));
      }
    }
    for (index_t layer = 0; layer < overlap; ++layer) {
      std::set<index_t> next = in;
      for (const index_t i : in) {
        for (std::size_t j = 0; j < n; ++j) {
          const auto ii = static_cast<std::size_t>(i);
          if (a[(ii * n) + j] != 0.0L || a[(j * n) + ii] != 0.0L) {
            next.insert(static_cast<index_t>(j));
          }
        }
      }
      in = next;
    }
    out.emplace_back(in.begin(), in.end());
  }
  return out;
}

// The matrix of the preconditioner of the file, in long double.
Dense Reference(const Dense& a, std::size_t n, const Ints& owner, index_t parts,
                index_t overlap, const SchwarzOptions& o) {
  const std::vector<Ints> omega = Grow(a, n, owner, parts, overlap);
  Dense m1(n * n, 0.0L);
  for (index_t s = 0; s < parts; ++s) {
    const Ints& w = omega[static_cast<std::size_t>(s)];
    const std::size_t k = w.size();
    Dense as(k * k);
    for (std::size_t i = 0; i < k; ++i) {
      const auto gi = static_cast<std::size_t>(w[i]);
      for (std::size_t j = 0; j < k; ++j) {
        as[(i * k) + j] = a[(gi * n) + static_cast<std::size_t>(w[j])];
      }
      if (o.method == SchwarzMethod::kOptimizedRestricted) {
        long double t = 0.0L;
        for (std::size_t j = 0; j < n; ++j) {
          if (std::find(w.begin(), w.end(), static_cast<index_t>(j)) ==
              w.end()) {
            t += std::fabs(a[(gi * n) + j]);
          }
        }
        as[(i * k) + i] -= (1.0L - o.robin_weight) * t;
      }
    }
    const Dense inv = DenseInverse(as, k);
    for (std::size_t i = 0; i < k; ++i) {
      const auto gi = static_cast<std::size_t>(w[i]);
      const bool keep = o.method == SchwarzMethod::kAdditive || owner[gi] == s;
      for (std::size_t j = 0; j < k && keep; ++j) {
        m1[(gi * n) + static_cast<std::size_t>(w[j])] += inv[(i * k) + j];
      }
    }
  }
  if (o.coarse == SchwarzCoarse::kNone) {
    return m1;
  }
  const auto p = static_cast<std::size_t>(parts);
  Dense a0(p * p, 0.0L);
  for (std::size_t i = 0; i < n; ++i) {
    for (std::size_t j = 0; j < n; ++j) {
      a0[(static_cast<std::size_t>(owner[i]) * p) +
         static_cast<std::size_t>(owner[j])] += a[(i * n) + j];
    }
  }
  const Dense a0inv = DenseInverse(a0, p);
  Dense q(n * n);
  for (std::size_t i = 0; i < n; ++i) {
    for (std::size_t j = 0; j < n; ++j) {
      q[(i * n) + j] = a0inv[(static_cast<std::size_t>(owner[i]) * p) +
                             static_cast<std::size_t>(owner[j])];
    }
  }
  if (o.coarse == SchwarzCoarse::kAdditive) {
    for (std::size_t i = 0; i < n * n; ++i) {
      m1[i] += q[i];
    }
    return m1;
  }
  // Q + (I - Q A) M1 (I - A Q).
  Dense left = Multiply(q, a, n);
  Dense right = Multiply(a, q, n);
  for (std::size_t i = 0; i < n * n; ++i) {
    left[i] = -left[i];
    right[i] = -right[i];
  }
  for (std::size_t i = 0; i < n; ++i) {
    left[(i * n) + i] += 1.0L;
    right[(i * n) + i] += 1.0L;
  }
  Dense m = Multiply(Multiply(left, m1, n), right, n);
  for (std::size_t i = 0; i < n * n; ++i) {
    m[i] += q[i];
  }
  return m;
}

// The matrix of `m` from its application to the unit vectors.
Dense Applied(const LinearOperator<double>& m, std::size_t n) {
  Dense out(n * n);
  for (std::size_t j = 0; j < n; ++j) {
    std::vector<double> e(n, 0.0);
    e[j] = 1.0;
    Array<double, 1> x = HostVector(e);
    Array<double, 1> y = HostVector(std::vector<double>(n, 0.0));
    const Status s = m.Apply(Transpose::kNo, 1.0, x.view(), 0.0, y.view());
    EXPECT_TRUE(s.ok()) << s.message();
    for (std::size_t i = 0; i < n; ++i) {
      out[(i * n) + j] = y.view()(static_cast<index_t>(i));
    }
  }
  return out;
}

// The test problems: 1D path of 10 in 3 parts, 2D 4 x 4 with the
// coefficient 1 + x + 2 y in 2 x 2 boxes, 3D 3 x 3 x 3 in 2 x 2 x 2 boxes.
struct Problem {
  std::string name;
  Entries entries;
  index_t n = 0;
  Ints owner;
  index_t parts = 0;
};

std::vector<Problem> Problems() {
  std::vector<Problem> out;
  const auto make = [&](const std::string& name, const Ints& points,
                        const Ints& boxes, bool varying) {
    Problem p;
    p.name = name;
    p.entries = varying ? GridLaplacian(points,
                                        [](const std::array<double, 3>& x) {
                                          return 1.0 + x[0] + (2.0 * x[1]);
                                        })
                        : GridLaplacian(points);
    p.n = 1;
    p.parts = 1;
    for (std::size_t k = 0; k < points.size(); ++k) {
      p.n *= points[k];
      p.parts *= boxes[k];
    }
    p.owner = *GridPartition(points, boxes);
    out.push_back(p);
  };
  make("1D", {10}, {3}, false);
  make("2D", {4, 4}, {2, 2}, true);
  make("3D", {3, 3, 3}, {2, 2, 2}, false);
  return out;
}

Result<SchwarzPreconditioner> Build(const Problem& p, index_t overlap,
                                    const SchwarzOptions& o,
                                    SchwarzReport* report = nullptr) {
  const CsrMatrix<double> a = Csr(p.n, p.entries);
  const Result<SubdomainPartition> part =
      MakeSubdomainPartition(a, p.owner, p.parts, overlap);
  EXPECT_TRUE(part.ok());
  return MakeSchwarz(a, *part, o, report);
}

std::vector<SchwarzOptions> AllOptions() {
  std::vector<SchwarzOptions> out;
  for (const SchwarzMethod m :
       {SchwarzMethod::kAdditive, SchwarzMethod::kRestricted,
        SchwarzMethod::kOptimizedRestricted}) {
    for (const SchwarzCoarse c :
         {SchwarzCoarse::kNone, SchwarzCoarse::kAdditive,
          SchwarzCoarse::kBalanced}) {
      SchwarzOptions o;
      o.method = m;
      o.coarse = c;
      o.robin_weight = m == SchwarzMethod::kOptimizedRestricted ? 0.3 : 1.0;
      out.push_back(o);
    }
  }
  return out;
}

std::string Label(const Problem& p, index_t overlap, const SchwarzOptions& o) {
  return p.name + " overlap=" + std::to_string(overlap) +
         " method=" + std::to_string(static_cast<int>(o.method)) +
         " coarse=" + std::to_string(static_cast<int>(o.coarse));
}

TEST(Schwarz, ProblemsAreExactlySymmetric) {
  // The definition and the SPD statements of the tests below need
  // a_ij = a_ji bit for bit (the face coefficient is evaluated at the
  // same midpoint from both sides).
  for (const Problem& p : Problems()) {
    for (const auto& [rc, v] : p.entries) {
      const auto other = p.entries.find({rc.second, rc.first});
      ASSERT_NE(other, p.entries.end()) << p.name;
      EXPECT_EQ(std::bit_cast<std::uint64_t>(other->second),
                std::bit_cast<std::uint64_t>(v))
          << p.name << " " << rc.first << " " << rc.second;
    }
  }
}

TEST(Schwarz, EqualsTheMatrixOfItsDefinition) {
  for (const Problem& p : Problems()) {
    const auto n = static_cast<std::size_t>(p.n);
    const Dense a = ToDense(Csr(p.n, p.entries));
    for (index_t overlap = 0; overlap <= 2; ++overlap) {
      for (const SchwarzOptions& o : AllOptions()) {
        const std::string what = Label(p, overlap, o);
        const Result<SchwarzPreconditioner> m = Build(p, overlap, o);
        ASSERT_TRUE(m.ok()) << what << ": " << m.status().message();
        const Dense expected = Reference(a, n, p.owner, p.parts, overlap, o);
        const Dense got = Applied(*m, n);
        EXPECT_LE(MaxDiff(got, expected), kAgreement * MaxAbs(expected))
            << what;
      }
    }
  }
}

TEST(Schwarz, AdditiveIsSymmetricPositiveDefiniteRestrictedIsNot) {
  for (const Problem& p : Problems()) {
    const auto n = static_cast<std::size_t>(p.n);
    for (index_t overlap = 0; overlap <= 2; ++overlap) {
      for (const SchwarzOptions& o : AllOptions()) {
        const std::string what = Label(p, overlap, o);
        const Result<SchwarzPreconditioner> m = Build(p, overlap, o);
        ASSERT_TRUE(m.ok()) << what;
        Dense got = Applied(*m, n);
        if (o.method == SchwarzMethod::kAdditive) {
          EXPECT_LE(Asymmetry(got, n), kAgreement * MaxAbs(got)) << what;
          Dense sym(n * n);
          for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
              sym[(i * n) + j] = 0.5L * (got[(i * n) + j] + got[(j * n) + i]);
            }
          }
          EXPECT_TRUE(PositiveDefinite(sym, n)) << what;
        } else if (overlap > 0 && o.coarse == SchwarzCoarse::kNone) {
          EXPECT_GE(Asymmetry(got, n), 1e-3L * MaxAbs(got)) << what;
        }
      }
    }
  }
}

bool SameBits(const Dense& a, const Dense& b) {
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::bit_cast<std::uint64_t>(static_cast<double>(a[i])) !=
        std::bit_cast<std::uint64_t>(static_cast<double>(b[i]))) {
      return false;
    }
  }
  return true;
}

TEST(Schwarz, BitForBitEqualities) {
  for (const Problem& p : Problems()) {
    const auto n = static_cast<std::size_t>(p.n);
    for (const SchwarzCoarse c :
         {SchwarzCoarse::kNone, SchwarzCoarse::kAdditive,
          SchwarzCoarse::kBalanced}) {
      SchwarzOptions as;
      as.coarse = c;
      SchwarzOptions ras = as;
      ras.method = SchwarzMethod::kRestricted;
      SchwarzOptions oras = ras;
      oras.method = SchwarzMethod::kOptimizedRestricted;
      // Overlap 0: restricted = additive (R~_s = R_s).
      EXPECT_TRUE(
          SameBits(Applied(*Build(p, 0, as), n), Applied(*Build(p, 0, ras), n)))
          << p.name;
      for (index_t overlap = 0; overlap <= 2; ++overlap) {
        // theta = 1: optimised = restricted.
        EXPECT_TRUE(SameBits(Applied(*Build(p, overlap, ras), n),
                             Applied(*Build(p, overlap, oras), n)))
            << p.name << " overlap=" << overlap;
        // Two builds from the same input give the same bits.
        oras.robin_weight = 0.3;
        EXPECT_TRUE(SameBits(Applied(*Build(p, overlap, oras), n),
                             Applied(*Build(p, overlap, oras), n)))
            << p.name << " overlap=" << overlap;
        oras.robin_weight = 1.0;
      }
    }
  }
}

TEST(Schwarz, Report) {
  // 1D path of 10, cores {0..3}, {4..6}, {7..9}; one layer gives 5, 5 and
  // 4 unknowns; each local matrix is tridiagonal, so its Cholesky factor
  // (minimum degree eliminates an end of the path first: no fill) has
  // 2 m - 1 entries: 9 + 9 + 7.
  const Problem p = Problems()[0];
  SchwarzOptions o;
  o.coarse = SchwarzCoarse::kBalanced;
  SchwarzReport r;
  ASSERT_TRUE(Build(p, 1, o, &r).ok());
  EXPECT_EQ(r.failure, DecompositionFailure::kNone);
  EXPECT_EQ(r.subdomain, -1);
  EXPECT_EQ(r.subdomains, 3);
  EXPECT_EQ(r.unknowns, 10);
  EXPECT_EQ(r.subdomain_unknowns, 14);
  EXPECT_EQ(r.coarse_order, 3);
  EXPECT_EQ(r.factor_entries, 25);
  o.coarse = SchwarzCoarse::kNone;
  ASSERT_TRUE(Build(p, 1, o, &r).ok());
  EXPECT_EQ(r.coarse_order, 0);
  // 2D, one layer: 4 subdomains of 8 unknowns.
  ASSERT_TRUE(Build(Problems()[1], 1, o, &r).ok());
  EXPECT_EQ(r.subdomains, 4);
  EXPECT_EQ(r.unknowns, 16);
  EXPECT_EQ(r.subdomain_unknowns, 32);
}

TEST(Schwarz, SingularSubdomainIsNamed) {
  // The block of subdomain 0 is [[1, 1], [1, 1]]: Cholesky meets the pivot
  // 0, the LU fallback reports it singular.
  Entries e;
  e[{0, 0}] = 1.0;
  e[{0, 1}] = 1.0;
  e[{1, 0}] = 1.0;
  e[{1, 1}] = 1.0;
  e[{1, 2}] = 0.5;
  e[{2, 1}] = 0.5;
  e[{2, 2}] = 1.0;
  const CsrMatrix<double> a = Csr(3, e);
  const Result<SubdomainPartition> part =
      MakeSubdomainPartition(a, Ints{0, 0, 1}, 2, 0);
  ASSERT_TRUE(part.ok());
  SchwarzReport r;
  const Result<SchwarzPreconditioner> m =
      MakeSchwarz(a, *part, SchwarzOptions{}, &r);
  ASSERT_FALSE(m.ok());
  EXPECT_EQ(m.status().code(), ErrorCode::kNumerical);
  EXPECT_EQ(r.failure, DecompositionFailure::kSingularSubdomain);
  EXPECT_EQ(r.subdomain, 0);
  EXPECT_EQ(r.subdomains, 2);
}

TEST(Schwarz, SingularCoarseIsNamed) {
  // The Neumann path [[1, -1], [-1, 2, -1], [-1, 2, -1], [-1, 1]]: its
  // blocks are positive definite, Z^T A Z = [[1, -1], [-1, 1]] is not.
  Entries e = GridLaplacian({4});
  e[{0, 0}] = 1.0;
  e[{3, 3}] = 1.0;
  const CsrMatrix<double> a = Csr(4, e);
  const Result<SubdomainPartition> part =
      MakeSubdomainPartition(a, Ints{0, 0, 1, 1}, 2, 0);
  ASSERT_TRUE(part.ok());
  for (const SchwarzCoarse c :
       {SchwarzCoarse::kAdditive, SchwarzCoarse::kBalanced}) {
    SchwarzOptions o;
    o.coarse = c;
    SchwarzReport r;
    const Result<SchwarzPreconditioner> m = MakeSchwarz(a, *part, o, &r);
    ASSERT_FALSE(m.ok());
    EXPECT_EQ(m.status().code(), ErrorCode::kNumerical);
    EXPECT_EQ(r.failure, DecompositionFailure::kSingularCoarse);
    EXPECT_EQ(r.subdomain, -1);
    EXPECT_EQ(r.coarse_order, 2);
  }
  // Without a coarse space it is built.
  EXPECT_TRUE(MakeSchwarz(a, *part, SchwarzOptions{}).ok());
}

SchwarzReport Sentinel() {
  SchwarzReport r;
  r.failure = DecompositionFailure::kSingularCoarse;
  r.subdomain = 77;
  r.subdomains = 78;
  r.unknowns = 79;
  r.subdomain_unknowns = 80;
  r.coarse_order = 81;
  r.factor_entries = 82;
  return r;
}

void ExpectSentinel(const SchwarzReport& r, const std::string& what) {
  const SchwarzReport s = Sentinel();
  EXPECT_EQ(r.failure, s.failure) << what;
  EXPECT_EQ(r.subdomain, s.subdomain) << what;
  EXPECT_EQ(r.subdomains, s.subdomains) << what;
  EXPECT_EQ(r.unknowns, s.unknowns) << what;
  EXPECT_EQ(r.subdomain_unknowns, s.subdomain_unknowns) << what;
  EXPECT_EQ(r.coarse_order, s.coarse_order) << what;
  EXPECT_EQ(r.factor_entries, s.factor_entries) << what;
}

TEST(Schwarz, RefusalsWriteNothing) {
  const CsrMatrix<double> a = Csr(6, GridLaplacian({6}));
  const Result<SubdomainPartition> part =
      MakeSubdomainPartition(a, Ints{0, 0, 0, 1, 1, 1}, 2, 1);
  ASSERT_TRUE(part.ok());
  const std::vector<std::uint64_t> before = CsrBits(a);
  const Ints owner(part->owner().begin(), part->owner().end());
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  struct Case {
    SchwarzMethod method;
    SchwarzCoarse coarse;
    double theta;
  };
  constexpr auto kAs = SchwarzMethod::kAdditive;
  constexpr auto kRas = SchwarzMethod::kRestricted;
  constexpr auto kOras = SchwarzMethod::kOptimizedRestricted;
  constexpr auto kNone = SchwarzCoarse::kNone;
  const std::vector<Case> cases = {
      // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
      {static_cast<SchwarzMethod>(3), kNone, 1.0},
      // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
      {kAs, static_cast<SchwarzCoarse>(3), 1.0},
      {kAs, kNone, 0.5},
      {kRas, kNone, 0.5},
      {kAs, kNone, nan},
      {kOras, kNone, 0.0},
      {kOras, kNone, -0.5},
      {kOras, kNone, 1.5},
      {kOras, kNone, nan},
      {kOras, kNone, inf},
      {kOras, kNone, std::ldexp(1.0, -501)},
  };
  for (std::size_t i = 0; i < cases.size(); ++i) {
    SchwarzOptions o;
    o.method = cases[i].method;
    o.coarse = cases[i].coarse;
    o.robin_weight = cases[i].theta;
    SchwarzReport r = Sentinel();
    const Result<SchwarzPreconditioner> m = MakeSchwarz(a, *part, o, &r);
    EXPECT_EQ(CsrBits(a), before) << "case " << i;
    EXPECT_EQ(Ints(part->owner().begin(), part->owner().end()), owner)
        << "case " << i;
    ASSERT_FALSE(m.ok()) << "case " << i;
    EXPECT_EQ(m.status().code(), ErrorCode::kInvalidArgument) << "case " << i;
    ExpectSentinel(r, "case " + std::to_string(i));
  }
  // A partition of another order, and a matrix that is not square.
  const CsrMatrix<double> b = Csr(5, GridLaplacian({5}));
  SchwarzReport r = Sentinel();
  const std::vector<std::uint64_t> b_before = CsrBits(b);
  Result<SchwarzPreconditioner> m = MakeSchwarz(b, *part, SchwarzOptions{}, &r);
  EXPECT_EQ(CsrBits(b), b_before);
  EXPECT_EQ(Ints(part->owner().begin(), part->owner().end()), owner);
  ASSERT_FALSE(m.ok());
  EXPECT_EQ(m.status().code(), ErrorCode::kShape);
  ExpectSentinel(r, "order");
  Array<index_t, 1> o = HostArrayOf(Ints{0, 1, 2, 3, 4, 5, 6});
  Array<index_t, 1> c = HostArrayOf(Ints{0, 1, 2, 3, 4, 5});
  Array<double, 1> v = HostArrayOf(std::vector<double>(6, 1.0));
  const Result<CsrMatrix<double>> wide = MakeCsr<double>(6, 7, o, c, v);
  ASSERT_TRUE(wide.ok());
  const std::vector<std::uint64_t> wide_bits = CsrBits(*wide);
  m = MakeSchwarz(*wide, *part, SchwarzOptions{}, &r);
  EXPECT_EQ(CsrBits(*wide), wide_bits);
  EXPECT_EQ(Ints(part->owner().begin(), part->owner().end()), owner);
  ASSERT_FALSE(m.ok());
  EXPECT_EQ(m.status().code(), ErrorCode::kShape);
  ExpectSentinel(r, "not square");
  // An empty partition of an empty matrix.
  m = MakeSchwarz(CsrMatrix<double>(), SubdomainPartition(), SchwarzOptions{},
                  &r);
  ASSERT_FALSE(m.ok());
  EXPECT_EQ(m.status().code(), ErrorCode::kInvalidArgument);
  ExpectSentinel(r, "empty");
  // The edges of theta are accepted.
  for (const double theta : {std::ldexp(1.0, -500), 1.0}) {
    SchwarzOptions edge;
    edge.method = kOras;
    edge.robin_weight = theta;
    EXPECT_TRUE(MakeSchwarz(a, *part, edge).ok()) << theta;
  }
}

TEST(Schwarz, MovedFromFailsByName) {
  const Problem p = Problems()[0];
  Result<SchwarzPreconditioner> m = Build(p, 1, SchwarzOptions{});
  ASSERT_TRUE(m.ok());
  SchwarzPreconditioner taken = std::move(*m);
  Array<double, 1> x = HostVector(std::vector<double>(10, 1.0));
  Array<double, 1> y = HostVector(std::vector<double>(10, 0.0));
  EXPECT_TRUE(taken.Apply(Transpose::kNo, 1.0, x.view(), 0.0, y.view()).ok());
  // NOLINTNEXTLINE(bugprone-use-after-move): the moved-from state is tested.
  const Status s = m->Apply(Transpose::kNo, 1.0, x.view(), 0.0, y.view());
  EXPECT_EQ(s.code(), ErrorCode::kInvalidState);
  // With alpha = 0 Apply() needs no data: it scales y by beta and returns
  // OK, as for every LinearOperator.
  Array<double, 1> z = HostVector(std::vector<double>(10, 3.0));
  // NOLINTNEXTLINE(bugprone-use-after-move): the moved-from state is tested.
  EXPECT_TRUE(m->Apply(Transpose::kNo, 0.0, x.view(), 0.5, z.view()).ok());
  EXPECT_EQ(Values(z), std::vector<double>(10, 1.5));
}

}  // namespace
}  // namespace imce::decomposition_test
