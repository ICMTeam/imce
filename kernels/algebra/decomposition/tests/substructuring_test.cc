// SPDX-License-Identifier: Apache-2.0
// imce.kernels.algebra.decomposition.substructuring: the assembled matrix,
// interface, multiplicities and floating substructures against counts
// worked out by hand; the Schur complement, its right-hand side and the
// interior recovery against the explicit Schur matrix of the assembled
// matrix; the BDD preconditioner against the matrix of its definition;
// BDD and FETI solutions against a dense solve; determinism; the named
// failures and the refusals. Every reference is formed in long double by
// the test.
#include "imce/kernels/algebra/substructuring.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "decomposition_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/domain_decomposition.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/linear_operator.h"

namespace imce::decomposition_test {
namespace {

using Ints = std::vector<index_t>;

// Agreement with the matrices of the definitions (condition numbers of the
// local, interior and coarse systems below 100).
constexpr long double kAgreement = 0x1p-40L;

double Varying(const std::array<double, 3>& x) {
  return 1.0 + x[0] + (2.0 * x[1]) + (3.0 * x[2]);
}

// 2D: 4 x 4 cells in 2 x 2 boxes (no floating substructure); 6 x 6 cells
// in 3 x 3 boxes (the centre one floating), with the coefficient
// 1 + x + 2 y; 3D: 4 x 4 x 4 cells in 2 x 2 x 2 boxes.
FeProblem Small() { return FiniteElements<2>(4, 2); }
FeProblem Floating() { return FiniteElements<2>(6, 3, Varying); }
FeProblem Cube() { return FiniteElements<3>(4, 2, Varying); }

std::vector<FeProblem> Three() {
  std::vector<FeProblem> out;
  out.push_back(Small());
  out.push_back(Floating());
  out.push_back(Cube());
  return out;
}

Substructuring Make(const FeProblem& fe, SubstructuringReport* r = nullptr) {
  Result<Substructuring> s = MakeSubstructuring(fe.n, fe.subs, r);
  EXPECT_TRUE(s.ok()) << s.status().message();
  return std::move(s).value();
}

TEST(Substructuring, InterfaceMultiplicityAndFloatingByHand) {
  // 3 x 3 interior vertices (unknown (i - 1) + 3 (j - 1)); the box edges
  // are x = 1/2 and y = 1/2: unknowns 1, 3, 5, 7 shared by 2 boxes and the
  // centre 4 by 4; 4 + 6 multipliers.
  SubstructuringReport r;
  const Substructuring s = Make(Small(), &r);
  EXPECT_EQ(Ints(s.interface().begin(), s.interface().end()),
            (Ints{1, 3, 4, 5, 7}));
  EXPECT_EQ(Ints(s.multiplicity().begin(), s.multiplicity().end()),
            (Ints{1, 2, 1, 2, 4, 2, 1, 2, 1}));
  EXPECT_EQ(r.failure, DecompositionFailure::kNone);
  EXPECT_EQ(r.subdomain, -1);
  EXPECT_EQ(r.subdomains, 4);
  EXPECT_EQ(r.unknowns, 9);
  EXPECT_EQ(r.interface_unknowns, 5);
  EXPECT_EQ(r.floating, 0);
  EXPECT_EQ(r.multipliers, 10);
  EXPECT_EQ(s.unknowns(), 9);
  EXPECT_EQ(s.subdomains(), 4);
  // 5 x 5 interior vertices, box edges at i = 2 and 4: 16 interface
  // unknowns, the four crossings shared by 4 boxes; only the centre box
  // touches no boundary; 12 + 4 * 6 multipliers.
  const Substructuring f = Make(Floating(), &r);
  EXPECT_EQ(r.subdomains, 9);
  EXPECT_EQ(r.interface_unknowns, 16);
  EXPECT_EQ(r.floating, 1);
  EXPECT_EQ(r.multipliers, 36);
  for (index_t q = 0; q < 9; ++q) {
    EXPECT_EQ(f.floating(q), q == 4) << q;
  }
  Ints m(25);
  for (index_t u = 0; u < 25; ++u) {
    const index_t i = (u % 5) + 1;
    const index_t j = (u / 5) + 1;
    const int on = ((i == 2 || i == 4) ? 1 : 0) + ((j == 2 || j == 4) ? 1 : 0);
    // 1, 2 or 4 copies: 2^on.
    m[static_cast<std::size_t>(u)] = index_t{1} << on;
  }
  EXPECT_EQ(Ints(f.multiplicity().begin(), f.multiplicity().end()), m);
}

TEST(Substructuring, AssembledIsTheSumOfTheLocalMatrices) {
  for (const FeProblem& fe : Three()) {
    // Summed in the order of the substructures, in double, by the test.
    Entries sum;
    for (const Substructure& s : fe.subs) {
      for (const auto& [rc, v] : EntriesOf(s.matrix)) {
        sum[{s.unknowns[static_cast<std::size_t>(rc.first)],
             s.unknowns[static_cast<std::size_t>(rc.second)]}] += v;
      }
    }
    const Substructuring s = Make(fe);
    const Entries got = EntriesOf(s.assembled());
    ASSERT_EQ(got.size(), sum.size());
    for (const auto& [rc, v] : sum) {
      EXPECT_EQ(std::bit_cast<std::uint64_t>(got.at(rc)),
                std::bit_cast<std::uint64_t>(v));
    }
  }
}

TEST(Substructuring, FloatingRuleAtItsThreshold) {
  // Row 0 of the centre substructure perturbed on the diagonal by 2^-30
  // and by 2^-34 times the sum of its magnitudes: the first is not
  // floating (|sum| > 2^-32 sum |k|), the second is.
  for (const int e : {-30, -34}) {
    FeProblem fe = Floating();
    Substructure& centre = fe.subs[4];
    double* const v = centre.matrix.values().data();
    ASSERT_NE(v, nullptr);
    const index_t* o = centre.matrix.row_offsets().data();
    const index_t* c = centre.matrix.col_indices().data();
    double size = 0.0;
    index_t diag = -1;
    for (index_t k = o[0]; k < o[1]; ++k) {
      size += std::fabs(v[k]);
      diag = c[k] == 0 ? k : diag;
    }
    v[diag] += std::ldexp(size, e);
    SubstructuringReport r;
    const Substructuring s = Make(fe, &r);
    EXPECT_EQ(s.floating(4), e == -34) << e;
    EXPECT_EQ(r.floating, e == -34 ? 1 : 0) << e;
  }
}

// The dense quantities of the assembled matrix on interior (I) and
// interface (G) unknowns.
struct Split {
  std::size_t n = 0;
  Ints gamma;
  Ints inner;
  Dense a;
  Dense aii_inv;
};

Split SplitOf(const Substructuring& s) {
  Split d;
  d.n = static_cast<std::size_t>(s.unknowns());
  d.gamma.assign(s.interface().begin(), s.interface().end());
  for (index_t i = 0; i < s.unknowns(); ++i) {
    if (std::find(d.gamma.begin(), d.gamma.end(), i) == d.gamma.end()) {
      d.inner.push_back(i);
    }
  }
  d.a = ToDense(s.assembled());
  const std::size_t ni = d.inner.size();
  Dense aii(ni * ni);
  for (std::size_t r = 0; r < ni; ++r) {
    for (std::size_t q = 0; q < ni; ++q) {
      aii[(r * ni) + q] = d.a[(static_cast<std::size_t>(d.inner[r]) * d.n) +
                              static_cast<std::size_t>(d.inner[q])];
    }
  }
  d.aii_inv = DenseInverse(aii, ni);
  return d;
}

long double At(const Split& d, index_t i, index_t j) {
  return d.a[(static_cast<std::size_t>(i) * d.n) + static_cast<std::size_t>(j)];
}

// S = A_GG - A_GI A_II^{-1} A_IG.
Dense SchurOf(const Split& d) {
  const std::size_t ng = d.gamma.size();
  const std::size_t ni = d.inner.size();
  Dense s(ng * ng);
  for (std::size_t r = 0; r < ng; ++r) {
    for (std::size_t q = 0; q < ng; ++q) {
      long double v = At(d, d.gamma[r], d.gamma[q]);
      for (std::size_t k = 0; k < ni; ++k) {
        for (std::size_t l = 0; l < ni; ++l) {
          v -= At(d, d.gamma[r], d.inner[k]) * d.aii_inv[(k * ni) + l] *
               At(d, d.inner[l], d.gamma[q]);
        }
      }
      s[(r * ng) + q] = v;
    }
  }
  return s;
}

Dense AppliedOperator(const LinearOperator<double>& m, std::size_t n) {
  Dense out(n * n);
  for (std::size_t j = 0; j < n; ++j) {
    std::vector<double> e(n, 0.0);
    e[j] = 1.0;
    Array<double, 1> x = HostVector(e);
    Array<double, 1> y = HostVector(std::vector<double>(n, 0.0));
    const Status st = m.Apply(Transpose::kNo, 1.0, x.view(), 0.0, y.view());
    EXPECT_TRUE(st.ok()) << st.message();
    for (std::size_t i = 0; i < n; ++i) {
      out[(i * n) + j] = y.view()(static_cast<index_t>(i));
    }
  }
  return out;
}

long double MaxAbs(const Dense& a) {
  long double m = 0.0L;
  for (const long double v : a) {
    EXPECT_TRUE(std::isfinite(v));
    m = std::max(m, std::fabs(v));
  }
  return m;
}

long double MaxDiff(const Dense& a, const Dense& b) {
  long double m = 0.0L;
  for (std::size_t i = 0; i < a.size(); ++i) {
    m = std::max(m, std::fabs(a[i] - b[i]));
  }
  return m;
}

TEST(Substructuring, SchurComplementEqualsTheExplicitSchurMatrix) {
  for (const FeProblem& fe : Three()) {
    const Substructuring s = Make(fe);
    const Split d = SplitOf(s);
    const Dense expected = SchurOf(d);
    const std::size_t ng = d.gamma.size();
    Result<SchurComplement> op = MakeSchurComplement(s);
    ASSERT_TRUE(op.ok());
    EXPECT_EQ(op->rows(), static_cast<index_t>(ng));
    const Dense got = AppliedOperator(*op, ng);
    EXPECT_LE(MaxDiff(got, expected), kAgreement * MaxAbs(expected));
    // The transpose is itself; Diagonal() gives the diagonal of S.
    Array<double, 1> x = HostVector(RandomVector(ng, 3));
    Array<double, 1> y1 = HostVector(std::vector<double>(ng, 0.0));
    Array<double, 1> y2 = HostVector(std::vector<double>(ng, 0.0));
    ASSERT_TRUE(op->Apply(Transpose::kNo, 1.0, x.view(), 0.0, y1.view()).ok());
    ASSERT_TRUE(
        op->Apply(Transpose::kTranspose, 1.0, x.view(), 0.0, y2.view()).ok());
    EXPECT_EQ(Values(y1), Values(y2));
    Array<double, 1> diag = HostVector(std::vector<double>(ng, 0.0));
    ASSERT_TRUE(op->Diagonal(diag.view()).ok());
    for (std::size_t i = 0; i < ng; ++i) {
      EXPECT_LE(std::fabs(diag.view()(static_cast<index_t>(i)) -
                          expected[(i * ng) + i]),
                kAgreement * MaxAbs(expected));
    }
  }
}

TEST(Substructuring, RightHandSideAndRecoveryGiveTheSolution) {
  for (const FeProblem& fe : Three()) {
    const Substructuring s = Make(fe);
    const Split d = SplitOf(s);
    const std::vector<double> bv = RandomVector(d.n, 5);
    const std::vector<long double> exact =
        DenseSolve(d.a, std::vector<long double>(bv.begin(), bv.end()));
    // g = b_G - A_GI A_II^{-1} b_I, in long double.
    const std::size_t ng = d.gamma.size();
    const std::size_t ni = d.inner.size();
    std::vector<long double> g(ng);
    for (std::size_t r = 0; r < ng; ++r) {
      g[r] = bv[static_cast<std::size_t>(d.gamma[r])];
      for (std::size_t k = 0; k < ni; ++k) {
        for (std::size_t l = 0; l < ni; ++l) {
          g[r] -= At(d, d.gamma[r], d.inner[k]) * d.aii_inv[(k * ni) + l] *
                  bv[static_cast<std::size_t>(d.inner[l])];
        }
      }
    }
    Array<double, 1> b = HostVector(bv);
    Array<double, 1> ga = HostVector(std::vector<double>(ng, 0.0));
    ASSERT_TRUE(SchurRightHandSide(s, b.view(), ga.view()).ok());
    long double gmax = 0.0L;
    for (const long double v : g) {
      gmax = std::max(gmax, std::fabs(v));
    }
    for (std::size_t r = 0; r < ng; ++r) {
      EXPECT_LE(std::fabs(ga.view()(static_cast<index_t>(r)) - g[r]),
                kAgreement * gmax);
    }
    // Recovery from the exact interface values.
    std::vector<double> xg(ng);
    for (std::size_t r = 0; r < ng; ++r) {
      xg[r] = static_cast<double>(exact[static_cast<std::size_t>(d.gamma[r])]);
    }
    Array<double, 1> xga = HostVector(xg);
    Array<double, 1> x = HostVector(std::vector<double>(d.n, 0.0));
    ASSERT_TRUE(RecoverInterior(s, b.view(), xga.view(), x.view()).ok());
    long double xmax = 0.0L;
    for (const long double v : exact) {
      xmax = std::max(xmax, std::fabs(v));
    }
    for (std::size_t i = 0; i < d.n; ++i) {
      EXPECT_LE(std::fabs(x.view()(static_cast<index_t>(i)) - exact[i]),
                kAgreement * xmax);
    }
  }
}

// Whether the local matrix k (m x m) is floating by the rule of the file:
// every row has |sum_j k_ij| <= 2^-32 sum_j |k_ij|.
bool FloatingByRule(const Dense& k, std::size_t m) {
  for (std::size_t i = 0; i < m; ++i) {
    long double sum = 0.0L;
    long double size = 0.0L;
    for (std::size_t j = 0; j < m; ++j) {
      sum += k[(i * m) + j];
      size += std::fabs(k[(i * m) + j]);
    }
    if (std::fabs(sum) > std::ldexp(size, -32)) {
      return false;
    }
  }
  return true;
}

// The Neumann-Neumann part of BDD, sum_s D_s S_s^+ D_s with
// S_s^+ = (K_s^+)_{GG}, K_s^+ the inverse without the last row and column
// for a floating substructure; and the columns D_s 1 of Z, one per
// floating substructure.
struct NeumannParts {
  Dense mn;
  std::vector<std::vector<long double>> z;
};

NeumannParts NeumannReference(const FeProblem& fe, const Substructuring& s) {
  const Ints gamma(s.interface().begin(), s.interface().end());
  const std::size_t ng = gamma.size();
  const auto pos = [&](index_t g) {
    return static_cast<std::size_t>(std::find(gamma.begin(), gamma.end(), g) -
                                    gamma.begin());
  };
  NeumannParts out{Dense(ng * ng, 0.0L), {}};
  for (const Substructure& sub : fe.subs) {
    const std::size_t m = sub.unknowns.size();
    const Dense k = ToDense(sub.matrix);
    const bool floating = FloatingByRule(k, m);
    const std::size_t kept = floating ? m - 1 : m;
    Dense kk(kept * kept);
    for (std::size_t i = 0; i < kept; ++i) {
      for (std::size_t j = 0; j < kept; ++j) {
        kk[(i * kept) + j] = k[(i * m) + j];
      }
    }
    const Dense inv = DenseInverse(kk, kept);
    std::vector<long double> zcol(ng, 0.0L);
    for (std::size_t i = 0; i < m; ++i) {
      const index_t gi = sub.unknowns[i];
      const long double mi = s.multiplicity()[static_cast<std::size_t>(gi)];
      if (mi < 2) {
        continue;
      }
      zcol[pos(gi)] = 1.0L / mi;
      for (std::size_t j = 0; j < m; ++j) {
        const index_t gj = sub.unknowns[j];
        const long double mj = s.multiplicity()[static_cast<std::size_t>(gj)];
        if (mj < 2 || i >= kept || j >= kept) {
          continue;
        }
        out.mn[(pos(gi) * ng) + pos(gj)] += inv[(i * kept) + j] / (mi * mj);
      }
    }
    if (floating) {
      out.z.push_back(zcol);
    }
  }
  return out;
}

// The BDD preconditioner of the file, in long double:
// Q + (I - Q S) M_N (I - S Q) with Q = Z (Z^T S Z)^{-1} Z^T.
Dense BddReference(const FeProblem& fe, const Substructuring& s,
                   const Dense& schur) {
  const NeumannParts parts = NeumannReference(fe, s);
  const std::vector<std::vector<long double>>& z = parts.z;
  const std::size_t ng = s.interface().size();
  const std::size_t f = z.size();
  Dense s0(f * f, 0.0L);
  for (std::size_t r = 0; r < f; ++r) {
    for (std::size_t c = 0; c < f; ++c) {
      for (std::size_t i = 0; i < ng; ++i) {
        for (std::size_t j = 0; j < ng; ++j) {
          s0[(r * f) + c] += z[r][i] * schur[(i * ng) + j] * z[c][j];
        }
      }
    }
  }
  const Dense s0inv = DenseInverse(s0, f);
  Dense q(ng * ng, 0.0L);
  for (std::size_t i = 0; i < ng; ++i) {
    for (std::size_t j = 0; j < ng; ++j) {
      for (std::size_t r = 0; r < f; ++r) {
        for (std::size_t c = 0; c < f; ++c) {
          q[(i * ng) + j] += z[r][i] * s0inv[(r * f) + c] * z[c][j];
        }
      }
    }
  }
  Dense left = Multiply(q, schur, ng);
  Dense right = Multiply(schur, q, ng);
  for (std::size_t i = 0; i < ng * ng; ++i) {
    left[i] = -left[i];
    right[i] = -right[i];
  }
  for (std::size_t i = 0; i < ng; ++i) {
    left[(i * ng) + i] += 1.0L;
    right[(i * ng) + i] += 1.0L;
  }
  Dense m = Multiply(Multiply(left, parts.mn, ng), right, ng);
  for (std::size_t i = 0; i < ng * ng; ++i) {
    m[i] += q[i];
  }
  return m;
}

TEST(Substructuring, BddEqualsTheMatrixOfItsDefinitionAndIsSpd) {
  for (const FeProblem& fe : Three()) {
    const Substructuring s = Make(fe);
    const Split d = SplitOf(s);
    const Dense schur = SchurOf(d);
    const Dense expected = BddReference(fe, s, schur);
    const std::size_t ng = d.gamma.size();
    Result<BddPreconditioner> m = MakeBdd(s);
    ASSERT_TRUE(m.ok());
    const Dense got = AppliedOperator(*m, ng);
    EXPECT_LE(MaxDiff(got, expected), kAgreement * MaxAbs(expected));
    Dense sym(ng * ng);
    long double asym = 0.0L;
    for (std::size_t i = 0; i < ng; ++i) {
      for (std::size_t j = 0; j < ng; ++j) {
        sym[(i * ng) + j] = 0.5L * (got[(i * ng) + j] + got[(j * ng) + i]);
        asym = std::max(asym, std::fabs(got[(i * ng) + j] - got[(j * ng) + i]));
      }
    }
    EXPECT_LE(asym, kAgreement * MaxAbs(got));
    EXPECT_TRUE(PositiveDefinite(sym, ng));
  }
}

// x of SolveBdd() or SolveFeti() with tau_r = 1e-12.
std::vector<double> Solve(const Substructuring& s,
                          const std::vector<double>& bv, int method,
                          SubstructuringSolveReport& r) {
  Array<double, 1> b = HostVector(bv);
  Array<double, 1> x = HostVector(std::vector<double>(bv.size(), 0.0));
  SubstructuringSolveOptions o;
  o.relative_tolerance = 1e-12;
  Status st;
  if (method == 0) {
    st = SolveBdd(s, b.view(), x.view(), o, r);
  } else {
    o.preconditioner = static_cast<FetiPreconditioner>(method - 1);
    st = SolveFeti(s, b.view(), x.view(), o, r);
  }
  EXPECT_TRUE(st.ok()) << method << ": " << st.message();
  return Values(x);
}

// The solutions agree with the dense solution of the assembled system
// within 1e-9 of its largest magnitude.
constexpr long double kSolution = 1e-9L;

TEST(Substructuring, BddAndFetiSolveTheAssembledSystem) {
  std::vector<FeProblem> problems = Three();
  problems.push_back(FiniteElements<2>(4, 1));
  for (const FeProblem& fe : problems) {
    const Substructuring s = Make(fe);
    const Dense a = ToDense(s.assembled());
    const std::vector<double> bv =
        RandomVector(static_cast<std::size_t>(fe.n), 9);
    const std::vector<long double> exact =
        DenseSolve(a, std::vector<long double>(bv.begin(), bv.end()));
    long double xmax = 0.0L;
    for (const long double v : exact) {
      xmax = std::max(xmax, std::fabs(v));
    }
    for (int method = 0; method < 4; ++method) {
      SubstructuringSolveReport r;
      const std::vector<double> x = Solve(s, bv, method, r);
      EXPECT_EQ(r.krylov.outcome, KrylovOutcome::kConverged) << method;
      for (std::size_t i = 0; i < x.size(); ++i) {
        ASSERT_TRUE(std::isfinite(x[i]));
        EXPECT_LE(std::fabs(x[i] - exact[i]), kSolution * xmax)
            << "method " << method << " n=" << fe.n << " i=" << i;
      }
      // The reported residual is ||b - A x||_2 of the returned x (the
      // test's own, in long double) within 1e-12 ||b||_2.
      const long double res = Residual(fe.assembled, bv, x);
      EXPECT_LE(std::fabs(r.residual_norm - res), 1e-12L * Norm(bv));
    }
  }
}

TEST(Substructuring, SolvesAreDeterministic) {
  const FeProblem fe = Floating();
  const Substructuring s1 = Make(fe);
  const Substructuring s2 = Make(fe);
  const std::vector<double> bv = RandomVector(25, 13);
  for (int method = 0; method < 4; ++method) {
    SubstructuringSolveReport r1;
    SubstructuringSolveReport r2;
    const std::vector<double> x1 = Solve(s1, bv, method, r1);
    const std::vector<double> x2 = Solve(s2, bv, method, r2);
    for (std::size_t i = 0; i < x1.size(); ++i) {
      EXPECT_EQ(std::bit_cast<std::uint64_t>(x1[i]),
                std::bit_cast<std::uint64_t>(x2[i]));
    }
    EXPECT_EQ(r1.krylov.outcome, r2.krylov.outcome);
    EXPECT_EQ(r1.krylov.iterations, r2.krylov.iterations);
    EXPECT_EQ(r1.krylov.operator_applications, r2.krylov.operator_applications);
    EXPECT_EQ(std::bit_cast<std::uint64_t>(r1.krylov.residual_norm),
              std::bit_cast<std::uint64_t>(r2.krylov.residual_norm));
    EXPECT_EQ(std::bit_cast<std::uint64_t>(r1.residual_norm),
              std::bit_cast<std::uint64_t>(r2.residual_norm));
  }
}

Substructure Sub(const Entries& k, const Ints& unknowns) {
  Substructure s;
  s.matrix = Csr(static_cast<index_t>(unknowns.size()), k);
  s.unknowns = unknowns;
  return s;
}

template <class... S>
std::vector<Substructure> Subs(S&&... s) {
  std::vector<Substructure> out;
  (out.push_back(std::forward<S>(s)), ...);
  return out;
}

Entries FromDense(std::size_t m, const std::vector<double>& a) {
  Entries e;
  for (std::size_t i = 0; i < m; ++i) {
    for (std::size_t j = 0; j < m; ++j) {
      if (a[(i * m) + j] != 0.0) {
        e[{static_cast<index_t>(i), static_cast<index_t>(j)}] = a[(i * m) + j];
      }
    }
  }
  return e;
}

void ExpectFailure(index_t n, const std::vector<Substructure>& subs,
                   DecompositionFailure failure, index_t which) {
  SubstructuringReport r;
  const Result<Substructuring> s = MakeSubstructuring(n, subs, &r);
  ASSERT_FALSE(s.ok());
  EXPECT_EQ(s.status().code(), ErrorCode::kNumerical);
  EXPECT_EQ(r.failure, failure);
  EXPECT_EQ(r.subdomain, which);
}

TEST(Substructuring, NamedFailures) {
  const Entries one = FromDense(1, {1.0});
  const Entries neumann = FromDense(2, {1.0, -1.0, -1.0, 1.0});
  // A floating substructure {0, 1} sharing nothing with {2}.
  ExpectFailure(3, Subs(Sub(neumann, {0, 1}), Sub(one, {2})),
                DecompositionFailure::kFloatingIsolated, 0);
  // K_II = [[1, 1], [1, 1]] (interior 0, 1; interface 2).
  ExpectFailure(3,
                Subs(Sub(FromDense(3, {1, 1, 1, 1, 1, 1, 1, 1, 2}), {0, 1, 2}),
                     Sub(one, {2})),
                DecompositionFailure::kSingularInterior, 0);
  // K = [[1, 2], [2, 4]]: K_II = [1] is fine, K is singular and its rows do
  // not sum to zero (not floating).
  ExpectFailure(2, Subs(Sub(FromDense(2, {1, 2, 2, 4}), {0, 1}), Sub(one, {1})),
                DecompositionFailure::kSingularSubdomain, 0);
  // Two floating substructures sharing unknown 1: Z has two equal columns.
  ExpectFailure(3, Subs(Sub(neumann, {0, 1}), Sub(neumann, {1, 2})),
                DecompositionFailure::kSingularCoarse, -1);
}

SubstructuringReport BuiltSentinel() {
  SubstructuringReport r;
  r.failure = DecompositionFailure::kSingularCoarse;
  r.subdomain = 70;
  r.subdomains = 71;
  r.unknowns = 72;
  r.interface_unknowns = 73;
  r.floating = 74;
  r.multipliers = 75;
  return r;
}

void ExpectBuiltSentinel(const SubstructuringReport& r, std::size_t i) {
  const SubstructuringReport s = BuiltSentinel();
  EXPECT_EQ(r.failure, s.failure) << i;
  EXPECT_EQ(r.subdomain, s.subdomain) << i;
  EXPECT_EQ(r.subdomains, s.subdomains) << i;
  EXPECT_EQ(r.unknowns, s.unknowns) << i;
  EXPECT_EQ(r.interface_unknowns, s.interface_unknowns) << i;
  EXPECT_EQ(r.floating, s.floating) << i;
  EXPECT_EQ(r.multipliers, s.multipliers) << i;
}

TEST(Substructuring, MakeRefusalsWriteNothing) {
  const Entries one = FromDense(1, {2.0});
  const Entries two = FromDense(2, {2.0, -1.0, -1.0, 2.0});
  Substructure wide;
  {
    Array<index_t, 1> o = HostArrayOf(Ints{0, 1});
    Array<index_t, 1> c = HostArrayOf(Ints{1});
    Array<double, 1> v = HostArrayOf(std::vector<double>{1.0});
    wide.matrix = *MakeCsr<double>(1, 2, o, c, v);
    wide.unknowns = {0};
  }
  struct Case {
    index_t n = 0;
    std::vector<Substructure> subs;
    ErrorCode code = ErrorCode::kOk;
  };
  std::vector<Case> cases;
  const auto add = [&](index_t n, ErrorCode code,
                       std::vector<Substructure> subs) {
    Case c;
    c.n = n;
    c.code = code;
    c.subs = std::move(subs);
    cases.push_back(std::move(c));
  };
  add(0, ErrorCode::kShape, Subs(Sub(one, {0})));
  add(1, ErrorCode::kShape, {});
  add(1, ErrorCode::kShape, Subs(std::move(wide)));
  // A 2 x 2 matrix with one unknown.
  Substructure short_list = Sub(two, {0, 1});
  short_list.unknowns = {0};
  add(2, ErrorCode::kShape, Subs(std::move(short_list)));
  add(1, ErrorCode::kInvalidArgument, Subs(Sub(Entries{}, {})));
  add(2, ErrorCode::kIndex, Subs(Sub(two, {0, 2})));
  add(2, ErrorCode::kIndex, Subs(Sub(two, {-1, 1})));
  add(2, ErrorCode::kInvalidArgument, Subs(Sub(two, {1, 1})));
  add(3, ErrorCode::kInvalidArgument, Subs(Sub(two, {0, 1})));
  add(2, ErrorCode::kInvalidArgument,
      Subs(Sub(FromDense(2, {2.0, -1.0, -0.5, 2.0}), {0, 1})));
  add(2, ErrorCode::kInvalidArgument,
      Subs(Sub(FromDense(2, {2.0, 0.0, 0.0, 2.0}), {0, 1})));
  // kMaxSubdomains + 1 substructures.
  std::vector<Substructure> too_many;
  too_many.reserve(4097);
  for (index_t i = 0; i < 4097; ++i) {
    too_many.push_back(Sub(one, {i}));
  }
  add(4097, ErrorCode::kInvalidArgument, std::move(too_many));
  for (std::size_t i = 0; i < cases.size(); ++i) {
    SubstructuringReport r = BuiltSentinel();
    const Result<Substructuring> s =
        MakeSubstructuring(cases[i].n, cases[i].subs, &r);
    ASSERT_FALSE(s.ok()) << "case " << i;
    EXPECT_EQ(s.status().code(), cases[i].code) << "case " << i;
    ExpectBuiltSentinel(r, i);
  }
  // kMaxSubdomains substructures are accepted.
  std::vector<Substructure> many;
  many.reserve(4096);
  for (index_t i = 0; i < 4096; ++i) {
    many.push_back(Sub(one, {i}));
  }
  EXPECT_TRUE(MakeSubstructuring(4096, many).ok());
}

SubstructuringSolveReport SolveSentinel() {
  SubstructuringSolveReport r;
  r.krylov.outcome = KrylovOutcome::kBreakdown;
  r.krylov.iterations = 61;
  r.krylov.cycles = 62;
  r.krylov.threshold = 63.0;
  r.residual_norm = 64.0;
  return r;
}

void ExpectSolveSentinel(const SubstructuringSolveReport& r,
                         const std::string& what) {
  EXPECT_EQ(r.krylov.outcome, KrylovOutcome::kBreakdown) << what;
  EXPECT_EQ(r.krylov.iterations, 61) << what;
  EXPECT_EQ(r.krylov.cycles, 62) << what;
  EXPECT_EQ(r.krylov.threshold, 63.0) << what;
  EXPECT_EQ(r.residual_norm, 64.0) << what;
}

TEST(Substructuring, SolveRefusalsWriteNothing) {
  const Substructuring s = Make(Small());
  const double nan = std::numeric_limits<double>::quiet_NaN();
  std::vector<SubstructuringSolveOptions> bad(9);
  bad[0].relative_tolerance = nan;
  bad[1].relative_tolerance = -1e-8;
  bad[2].relative_tolerance = std::ldexp(1.0, 501);
  bad[3].relative_tolerance = std::ldexp(1.0, -501);
  bad[4].relative_tolerance = std::numeric_limits<double>::infinity();
  bad[5].max_iterations = -1;
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  bad[6].preconditioner = static_cast<FetiPreconditioner>(3);
  bad[7].preconditioner = FetiPreconditioner::kLumped;  // BDD only
  bad[8].preconditioner = FetiPreconditioner::kNone;    // BDD only
  const std::vector<double> bv = RandomVector(9, 1);
  const std::vector<double> x0(9, 0.25);
  for (int method = 0; method < 2; ++method) {
    for (std::size_t i = 0; i < bad.size(); ++i) {
      if (method == 1 && i >= 7) {
        continue;  // FETI uses the preconditioner option
      }
      Array<double, 1> b = HostVector(bv);
      Array<double, 1> x = HostVector(x0);
      SubstructuringSolveReport r = SolveSentinel();
      const Status st = method == 0
                            ? SolveBdd(s, b.view(), x.view(), bad[i], r)
                            : SolveFeti(s, b.view(), x.view(), bad[i], r);
      const std::string what =
          "method " + std::to_string(method) + " case " + std::to_string(i);
      EXPECT_EQ(st.code(), ErrorCode::kInvalidArgument) << what;
      EXPECT_EQ(Values(x), x0) << what;
      EXPECT_EQ(Values(b), bv) << what;
      ExpectSolveSentinel(r, what);
    }
    // Sizes, overlap of x with b and with the report, and an empty
    // substructuring.
    const auto solve = [&](const Substructuring& t,
                           const ReadOnlyArrayView<double, 1>& b,
                           const ArrayView<double, 1>& x,
                           SubstructuringSolveReport& r) {
      return method == 0 ? SolveBdd(t, b, x, SubstructuringSolveOptions{}, r)
                         : SolveFeti(t, b, x, SubstructuringSolveOptions{}, r);
    };
    Array<double, 1> b8 = HostVector(std::vector<double>(8, 1.0));
    Array<double, 1> b = HostVector(bv);
    Array<double, 1> x = HostVector(x0);
    SubstructuringSolveReport r = SolveSentinel();
    EXPECT_EQ(solve(s, b8.view(), x.view(), r).code(), ErrorCode::kShape);
    EXPECT_EQ(solve(s, b.view(), b8.view(), r).code(), ErrorCode::kShape);
    EXPECT_EQ(solve(s, b.view(), b.view(), r).code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(solve(Substructuring(), b.view(), x.view(), r).code(),
              ErrorCode::kInvalidState);
    EXPECT_EQ(Values(x), x0);
    ExpectSolveSentinel(r, "method " + std::to_string(method));
    // x over the storage of the report.
    std::vector<double> storage(64, 0.0);
    auto* inside = new (storage.data() + 4) SubstructuringSolveReport();
    *inside = SolveSentinel();
    Array<double, 1> unused = HostVector(std::vector<double>(9, 0.0));
    const ArrayView<double, 1> over =
        *MakeArrayView(View<double>(storage.data(), 9, MemorySpace::kHost),
                       *MakeLayout(*MakeExtents(index_t{9}), LayoutLeft{}));
    EXPECT_EQ(solve(s, b.view(), over, *inside).code(),
              ErrorCode::kInvalidArgument);
    ExpectSolveSentinel(*inside, "report overlap");
    inside->~SubstructuringSolveReport();
  }
  // The edges of the ranges are accepted.
  for (const double tol : {0.0, std::ldexp(1.0, -500), std::ldexp(1.0, 500)}) {
    SubstructuringSolveOptions o;
    o.relative_tolerance = tol;
    o.max_iterations = 200;
    Array<double, 1> b = HostVector(bv);
    Array<double, 1> x = HostVector(x0);
    SubstructuringSolveReport r;
    EXPECT_NE(SolveBdd(s, b.view(), x.view(), o, r).code(),
              ErrorCode::kInvalidArgument)
        << tol;
    EXPECT_NE(SolveFeti(s, b.view(), x.view(), o, r).code(),
              ErrorCode::kInvalidArgument)
        << tol;
  }
}

TEST(Substructuring, OtherRefusals) {
  const Substructuring s = Make(Small());
  Array<double, 1> b = HostVector(RandomVector(9, 1));
  Array<double, 1> g = HostVector(std::vector<double>(5, 0.5));
  Array<double, 1> g4 = HostVector(std::vector<double>(4, 0.5));
  Array<double, 1> x = HostVector(std::vector<double>(9, 0.5));
  EXPECT_EQ(SchurRightHandSide(s, b.view(), g4.view()).code(),
            ErrorCode::kShape);
  EXPECT_EQ(SchurRightHandSide(Substructuring(), b.view(), g.view()).code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(RecoverInterior(s, b.view(), g4.view(), x.view()).code(),
            ErrorCode::kShape);
  EXPECT_EQ(RecoverInterior(s, b.view(), g.view(), b.view()).code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(Values(g), std::vector<double>(5, 0.5));
  EXPECT_EQ(Values(x), std::vector<double>(9, 0.5));
  EXPECT_EQ(MakeSchurComplement(Substructuring()).status().code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(MakeBdd(Substructuring()).status().code(),
            ErrorCode::kInvalidState);
}

ArrayView<double, 1> Labelled(double* data, index_t n, MemorySpace space) {
  return *MakeArrayView(View<double>(data, n, space),
                        *MakeLayout(*MakeExtents(n), LayoutLeft{}));
}

TEST(Substructuring, DeviceLabelledAndOverlappingVectorsAreRefused) {
  // Each call refused with its code, every vector and the report unchanged.
  const Substructuring s = Make(Small());
  const std::vector<double> bv = RandomVector(9, 1);
  const std::vector<double> gv(5, 0.5);
  const std::vector<double> xv(9, 0.25);
  Array<double, 1> b = HostVector(bv);
  Array<double, 1> g = HostVector(gv);
  Array<double, 1> x = HostVector(xv);
  Array<double, 1> big = HostVector(std::vector<double>(20, 0.75));
  const ArrayView<double, 1> db =
      Labelled(b.view().data(), 9, MemorySpace::kDevice);
  const ArrayView<double, 1> dg =
      Labelled(g.view().data(), 5, MemorySpace::kDevice);
  const ArrayView<double, 1> dx =
      Labelled(x.view().data(), 9, MemorySpace::kDevice);
  // g (5) inside x (9) and x inside big (b, g and x of one buffer).
  const ArrayView<double, 1> b_in =
      Labelled(big.view().data(), 9, MemorySpace::kHost);
  const ArrayView<double, 1> g_in =
      Labelled(big.view().data() + 4, 5, MemorySpace::kHost);
  const ArrayView<double, 1> x_in =
      Labelled(big.view().data() + 8, 9, MemorySpace::kHost);
  const auto unchanged = [&](const std::string& what) {
    EXPECT_EQ(Values(b), bv) << what;
    EXPECT_EQ(Values(g), gv) << what;
    EXPECT_EQ(Values(x), xv) << what;
    EXPECT_EQ(Values(big), std::vector<double>(20, 0.75)) << what;
  };
  const SubstructuringSolveOptions o;
  for (int method = 0; method < 2; ++method) {
    const auto solve = [&](const ReadOnlyArrayView<double, 1>& bb,
                           const ArrayView<double, 1>& xx,
                           SubstructuringSolveReport& r) {
      return method == 0 ? SolveBdd(s, bb, xx, o, r)
                         : SolveFeti(s, bb, xx, o, r);
    };
    const std::string m = method == 0 ? "BDD " : "FETI ";
    SubstructuringSolveReport r = SolveSentinel();
    EXPECT_EQ(solve(db, x.view(), r).code(), ErrorCode::kMemoryAccess);
    unchanged(m + "device b");
    EXPECT_EQ(solve(b.view(), dx, r).code(), ErrorCode::kMemoryAccess);
    unchanged(m + "device x");
    EXPECT_EQ(solve(b_in, x_in, r).code(), ErrorCode::kInvalidArgument);
    unchanged(m + "x over b");
    ExpectSolveSentinel(r, m);
  }
  EXPECT_EQ(SchurRightHandSide(s, db, g.view()).code(),
            ErrorCode::kMemoryAccess);
  unchanged("rhs device b");
  EXPECT_EQ(SchurRightHandSide(s, b.view(), dg).code(),
            ErrorCode::kMemoryAccess);
  unchanged("rhs device g");
  EXPECT_EQ(SchurRightHandSide(s, b_in, g_in).code(),
            ErrorCode::kInvalidArgument);
  unchanged("rhs g over b");
  EXPECT_EQ(RecoverInterior(s, db, g.view(), x.view()).code(),
            ErrorCode::kMemoryAccess);
  unchanged("recover device b");
  EXPECT_EQ(RecoverInterior(s, b.view(), dg, x.view()).code(),
            ErrorCode::kMemoryAccess);
  unchanged("recover device x_interface");
  EXPECT_EQ(RecoverInterior(s, b.view(), g.view(), dx).code(),
            ErrorCode::kMemoryAccess);
  unchanged("recover device x");
  EXPECT_EQ(RecoverInterior(s, b.view(), g_in, x_in).code(),
            ErrorCode::kInvalidArgument);
  unchanged("recover x over x_interface");
}

TEST(Substructuring, MovedFromObjects) {
  Substructuring s = Make(Small());
  Result<SchurComplement> op = MakeSchurComplement(s);
  Result<BddPreconditioner> m = MakeBdd(s);
  ASSERT_TRUE(op.ok() && m.ok());
  Substructuring taken = std::move(s);
  // The moved-from state is tested.
  // NOLINTBEGIN(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_EQ(s.unknowns(), 0);
  EXPECT_EQ(s.subdomains(), 0);
  EXPECT_TRUE(s.interface().empty());
  EXPECT_EQ(s.assembled().rows(), 0);
  // NOLINTEND(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_EQ(taken.unknowns(), 9);
  // The operators share the data: still usable after the move.
  Array<double, 1> x = HostVector(std::vector<double>(5, 1.0));
  Array<double, 1> y = HostVector(std::vector<double>(5, 0.0));
  EXPECT_TRUE(op->Apply(Transpose::kNo, 1.0, x.view(), 0.0, y.view()).ok());
  SchurComplement op2 = std::move(*op);
  BddPreconditioner m2 = std::move(*m);
  EXPECT_TRUE(op2.Apply(Transpose::kNo, 1.0, x.view(), 0.0, y.view()).ok());
  EXPECT_TRUE(m2.Apply(Transpose::kNo, 1.0, x.view(), 0.0, y.view()).ok());
  // NOLINTNEXTLINE(bugprone-use-after-move): the moved-from state is tested.
  EXPECT_EQ(op->Apply(Transpose::kNo, 1.0, x.view(), 0.0, y.view()).code(),
            ErrorCode::kInvalidState);
  // NOLINTNEXTLINE(bugprone-use-after-move): the moved-from state is tested.
  EXPECT_EQ(m->Apply(Transpose::kNo, 1.0, x.view(), 0.0, y.view()).code(),
            ErrorCode::kInvalidState);
}

}  // namespace
}  // namespace imce::decomposition_test
