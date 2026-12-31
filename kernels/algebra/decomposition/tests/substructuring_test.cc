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
FeProblem ManyFloating() { return FiniteElements<2>(8, 4, Varying); }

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
    const Result<CsrMatrix<double>> copy = s.assembled();
    ASSERT_TRUE(copy.ok());
    const Entries got = EntriesOf(*copy);
    ASSERT_EQ(got.size(), sum.size());
    for (const auto& [rc, v] : sum) {
      EXPECT_EQ(std::bit_cast<std::uint64_t>(got.at(rc)),
                std::bit_cast<std::uint64_t>(v));
    }
  }
}

TEST(Substructuring, AnchoringByTheDecisionMargin) {
  // Row 0 of the centre substructure of Floating() perturbed on the
  // diagonal by 2^e times the sum of its magnitudes. r_s, evaluated by the
  // test in long double, lands in one region with a factor 16 to spare:
  // e = -50 floating (r_s <= tau_lo = 64 * 7 * 2^-53), e = -36 in the band
  // (kAmbiguousAnchoring, substructure 4, kNumerical), e = -18 anchored
  // (r_s >= 2^-26).
  for (const int e : {-50, -36, -18}) {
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
    const Anchoring a = AnchoringOf(centre.matrix);
    SubstructuringReport r;
    const Result<Substructuring> s = MakeSubstructuring(fe.n, fe.subs, &r);
    if (e == -50) {
      EXPECT_LE(a.r, a.tau_lo / 16.0L);
      ASSERT_TRUE(s.ok()) << s.status().message();
      EXPECT_TRUE(s->floating(4));
      EXPECT_EQ(r.floating, 1);
    } else if (e == -36) {
      EXPECT_GE(a.r, 16.0L * a.tau_lo);
      EXPECT_LE(a.r, kAnchoredBound / 16.0L);
      ASSERT_FALSE(s.ok());
      EXPECT_EQ(s.status().code(), ErrorCode::kNumerical);
      EXPECT_EQ(r.failure, DecompositionFailure::kAmbiguousAnchoring);
      EXPECT_EQ(r.subdomain, 4);
    } else {
      EXPECT_GE(a.r, 16.0L * kAnchoredBound);
      ASSERT_TRUE(s.ok()) << s.status().message();
      EXPECT_FALSE(s->floating(4));
      EXPECT_EQ(r.floating, 0);
    }
  }
}

TEST(Substructuring, FixturesAreClearlyAnchored) {
  // Every substructure of every finite-element fixture of these tests is
  // floating or anchored with a factor 16 to spare (r_s from its input CSR
  // in long double), and each one's class equals s.floating(i) and
  // ClassifyAnchoring(). Excluded: the matrices perturbed into or towards
  // the band on purpose (AnchoringByTheDecisionMargin, WeakAnchorIsAmbiguous,
  // SingularGtGIsANamedFailure, FloatingIsolatedPositiveDefinite) and the
  // hand-made refusal and failure inputs.
  std::vector<FeProblem> problems = Three();
  problems.push_back(ManyFloating());
  problems.push_back(FiniteElements<2>(4, 1));
  for (const FeProblem& fe : problems) {
    const std::vector<int> classes = ClassesOf(fe.subs);
    SubstructuringReport r;
    const Substructuring s = Make(fe, &r);
    EXPECT_EQ(FloatingOf(s), classes) << fe.n;
    index_t floating = 0;
    for (std::size_t i = 0; i < classes.size(); ++i) {
      floating += classes[i] == 1 ? 1 : 0;
      const Result<SubstructureAnchoring> c =
          ClassifyAnchoring(fe.subs[i].matrix);
      ASSERT_TRUE(c.ok());
      EXPECT_EQ(*c, classes[i] == 1 ? SubstructureAnchoring::kFloating
                                    : SubstructureAnchoring::kAnchored)
          << fe.n << " " << i;
    }
    EXPECT_EQ(r.floating, floating) << fe.n;
  }
}

TEST(Substructuring, ClassifyAnchoringAtTheWidthCap) {
  // A star with 2^21 leaves (the graph Laplacian, centre 0 with 2^21 + 1
  // stored entries, so tau_lo = min(64 m u, 2^-31) = 2^-31), leaf 1's
  // diagonal raised by delta: r = delta / 2^22 exactly. delta = 2^-10:
  // r = 2^-32, floating; delta = 2^-8: r = 2^-30, in the band (without the
  // cap 64 m u > 2^-26 would make it floating); delta = 2^-4: r = 2^-26 =
  // tau_hi, anchored.
  constexpr index_t kLeaves = index_t{1} << 21;
  const index_t n = kLeaves + 1;
  std::vector<index_t> offsets = {0, n};
  std::vector<index_t> columns;
  std::vector<double> values;
  columns.reserve(static_cast<std::size_t>((3 * kLeaves) + 1));
  values.reserve(static_cast<std::size_t>((3 * kLeaves) + 1));
  for (index_t j = 0; j < n; ++j) {
    columns.push_back(j);
    values.push_back(j == 0 ? static_cast<double>(kLeaves) : -1.0);
  }
  for (index_t i = 1; i < n; ++i) {
    columns.push_back(0);
    values.push_back(-1.0);
    columns.push_back(i);
    values.push_back(1.0);
    offsets.push_back(offsets.back() + 2);
  }
  Array<index_t, 1> o = HostArrayOf(offsets);
  Array<index_t, 1> c = HostArrayOf(columns);
  Array<double, 1> v = HostArrayOf(values);
  Result<CsrMatrix<double>> star = MakeCsr<double>(n, n, o, c, v);
  ASSERT_TRUE(star.ok()) << star.status().message();
  const std::size_t leaf_diagonal = static_cast<std::size_t>(n) + 1;
  struct Case {
    int delta;
    SubstructureAnchoring expected;
  };
  for (const Case& k : {Case{-10, SubstructureAnchoring::kFloating},
                        Case{-8, SubstructureAnchoring::kAmbiguous},
                        Case{-4, SubstructureAnchoring::kAnchored}}) {
    star->values()(static_cast<index_t>(leaf_diagonal)) =
        1.0 + std::ldexp(1.0, k.delta);
    const Anchoring a = AnchoringOf(*star);
    EXPECT_EQ(a.r, std::ldexp(1.0L, k.delta - 22)) << k.delta;
    EXPECT_EQ(a.tau_lo, std::ldexp(1.0L, -31)) << k.delta;
    const Result<SubstructureAnchoring> got = ClassifyAnchoring(*star);
    ASSERT_TRUE(got.ok());
    EXPECT_EQ(*got, k.expected) << k.delta;
  }
  // Refusals: not square, no row.
  Array<index_t, 1> wo = HostArrayOf(Ints{0, 1});
  Array<index_t, 1> wc = HostArrayOf(Ints{1});
  Array<double, 1> wv = HostArrayOf(std::vector<double>{1.0});
  const Result<CsrMatrix<double>> wide = MakeCsr<double>(1, 2, wo, wc, wv);
  ASSERT_TRUE(wide.ok());
  const std::vector<std::uint64_t> wide_bits = CsrBits(*wide);
  EXPECT_EQ(ClassifyAnchoring(*wide).status().code(), ErrorCode::kShape);
  EXPECT_EQ(CsrBits(*wide), wide_bits);
  const CsrMatrix<double> empty;
  const std::vector<std::uint64_t> empty_bits = CsrBits(empty);
  EXPECT_EQ(ClassifyAnchoring(empty).status().code(), ErrorCode::kShape);
  EXPECT_EQ(CsrBits(empty), empty_bits);
  // Zero rows with one stored offset.
  const CsrMatrix<double> zero_rows = Csr(0, Entries{});
  const std::vector<std::uint64_t> zero_bits = CsrBits(zero_rows);
  ASSERT_EQ(zero_rows.row_offsets().extent(0), 1);
  EXPECT_EQ(ClassifyAnchoring(zero_rows).status().code(), ErrorCode::kShape);
  EXPECT_EQ(CsrBits(zero_rows), zero_bits);
}

// The dense quantities of the test's own assembled matrix (fe.assembled)
// on interior (I) and interface (G) unknowns, with the multiplicities and
// the interface derived by the test from the substructures' unknown lists.
struct Split {
  std::size_t n = 0;
  Ints multiplicity;
  Ints gamma;
  Ints inner;
  Dense a;
  Dense aii_inv;
};

Split SplitOf(const FeProblem& fe) {
  Split d;
  d.n = static_cast<std::size_t>(fe.n);
  d.multiplicity.assign(d.n, 0);
  for (const Substructure& sub : fe.subs) {
    for (const index_t g : sub.unknowns) {
      ++d.multiplicity[static_cast<std::size_t>(g)];
    }
  }
  for (index_t i = 0; i < fe.n; ++i) {
    (d.multiplicity[static_cast<std::size_t>(i)] >= 2 ? d.gamma : d.inner)
        .push_back(i);
  }
  d.a.assign(d.n * d.n, 0.0L);
  for (const auto& [rc, v] : fe.assembled) {
    d.a[(static_cast<std::size_t>(rc.first) * d.n) +
        static_cast<std::size_t>(rc.second)] = v;
  }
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

TEST(Substructuring, SchurComplementEqualsTheExplicitSchurMatrix) {
  for (const FeProblem& fe : Three()) {
    const Substructuring s = Make(fe);
    const Split d = SplitOf(fe);
    // The interface and multiplicities equal the test's own.
    EXPECT_EQ(Ints(s.interface().begin(), s.interface().end()), d.gamma);
    EXPECT_EQ(Ints(s.multiplicity().begin(), s.multiplicity().end()),
              d.multiplicity);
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
    for (std::size_t i = 0; i < ng; ++i) {
      const auto k = static_cast<index_t>(i);
      EXPECT_EQ(std::bit_cast<std::uint64_t>(y1.view()(k)),
                std::bit_cast<std::uint64_t>(y2.view()(k)))
          << i;
    }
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
    const Split d = SplitOf(fe);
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

// The floating rule of the file (r_s <= tau_lo) on the stored CSR
// entries, in long double; the fixtures stay clear of the band
// (FixturesAreClearlyAnchored).
bool FloatingByRule(const CsrMatrix<double>& k) {
  const Anchoring a = AnchoringOf(k);
  return a.r <= a.tau_lo;
}

// The Neumann-Neumann part of BDD, sum_s D_s S_s^+ D_s with
// S_s^+ = (K_s^+)_{GG}, K_s^+ the inverse without the last row and column
// for a floating substructure; and the columns D_s 1 of Z, one per
// floating substructure.
struct NeumannParts {
  Dense mn;
  std::vector<std::vector<long double>> z;
};

NeumannParts NeumannReference(const FeProblem& fe, const Split& d) {
  const Ints& gamma = d.gamma;
  const std::size_t ng = gamma.size();
  const auto pos = [&](index_t g) {
    return static_cast<std::size_t>(std::find(gamma.begin(), gamma.end(), g) -
                                    gamma.begin());
  };
  NeumannParts out{Dense(ng * ng, 0.0L), {}};
  for (const Substructure& sub : fe.subs) {
    const std::size_t m = sub.unknowns.size();
    const Dense k = ToDense(sub.matrix);
    const bool floating = FloatingByRule(sub.matrix);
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
      const long double mi = d.multiplicity[static_cast<std::size_t>(gi)];
      if (mi < 2) {
        continue;
      }
      zcol[pos(gi)] = 1.0L / mi;
      for (std::size_t j = 0; j < m; ++j) {
        const index_t gj = sub.unknowns[j];
        const long double mj = d.multiplicity[static_cast<std::size_t>(gj)];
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
Dense BddReference(const FeProblem& fe, const Split& d, const Dense& schur) {
  const NeumannParts parts = NeumannReference(fe, d);
  const std::vector<std::vector<long double>>& z = parts.z;
  const std::size_t ng = d.gamma.size();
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
    const Split d = SplitOf(fe);
    const Dense schur = SchurOf(d);
    const Dense expected = BddReference(fe, d, schur);
    const std::size_t ng = d.gamma.size();
    Result<BddPreconditioner> m = MakeBdd(s);
    ASSERT_TRUE(m.ok());
    const Dense got = AppliedOperator(*m, ng);
    EXPECT_LE(MaxDiff(got, expected), kAgreement * MaxAbs(expected));
    Dense sym(ng * ng);
    for (std::size_t i = 0; i < ng; ++i) {
      for (std::size_t j = 0; j < ng; ++j) {
        sym[(i * ng) + j] = 0.5L * (got[(i * ng) + j] + got[(j * ng) + i]);
      }
    }
    EXPECT_LE(Asymmetry(got, ng), kAgreement * MaxAbs(got));
    EXPECT_TRUE(PositiveDefinite(sym, ng));
  }
}

// The rectangular product a (r x k) b (k x c), long double.
Dense Product(const Dense& a, const Dense& b, std::size_t r, std::size_t k,
              std::size_t c) {
  Dense out(r * c, 0.0L);
  for (std::size_t i = 0; i < r; ++i) {
    for (std::size_t l = 0; l < k; ++l) {
      const long double v = a[(i * k) + l];
      for (std::size_t j = 0; j < c; ++j) {
        out[(i * c) + j] += v * b[(l * c) + j];
      }
    }
  }
  return out;
}

// The transpose of the r x c matrix a.
Dense Transposed(const Dense& a, std::size_t r, std::size_t c) {
  Dense out(r * c);
  for (std::size_t i = 0; i < r; ++i) {
    for (std::size_t j = 0; j < c; ++j) {
      out[(j * r) + i] = a[(i * c) + j];
    }
  }
  return out;
}

// The FETI-1 quantities of the file formed by the test from fe.subs: one
// multiplier per pair s < t of substructures sharing an interface unknown,
// ordered by the unknown and then by (s, t); B_s (l x n_s) with +1 at s's
// copy and -1 at t's; K_s^+ (the inverse, or for a substructure floating by
// the rule the inverse without the last row and column, padded with
// zeros); F = sum_s B_s K_s^+ B_s^T; G = [B_s 1] over the floating
// substructures; P = I - G (G^T G)^{-1} G^T; and M of each preconditioner,
// sum_s B_Ds X_s B_Ds^T with B_Ds = B_s divided by the multiplicity of each
// multiplier's unknown, X_s the local Schur complement (Dirichlet) or
// K_GG (lumped) on the local interface and 0 on the interior, or M = I.
struct FetiRef {
  std::size_t l = 0;
  Dense f;
  Dense p;
  std::array<Dense, 3> m;                       // Dirichlet, lumped, none
  std::vector<Dense> b;                         // B_s, l x n_s
  std::vector<Dense> kplus;                     // K_s^+, n_s x n_s
  std::vector<std::vector<long double>> gcols;  // G, by floating s
};

// X_s of the Dirichlet (schur) or lumped preconditioner: n_s x n_s.
Dense LocalX(const Dense& k, std::size_t m, const std::vector<bool>& shared,
             bool schur) {
  Ints gi;
  Ints ii;
  for (std::size_t i = 0; i < m; ++i) {
    (shared[i] ? gi : ii).push_back(static_cast<index_t>(i));
  }
  const std::size_t ng = gi.size();
  const std::size_t ni = ii.size();
  const auto at = [&](index_t r, index_t c) {
    return k[(static_cast<std::size_t>(r) * m) + static_cast<std::size_t>(c)];
  };
  Dense kii(ni * ni);
  for (std::size_t r = 0; r < ni; ++r) {
    for (std::size_t c = 0; c < ni; ++c) {
      kii[(r * ni) + c] = at(ii[r], ii[c]);
    }
  }
  const Dense inv = schur ? DenseInverse(kii, ni) : Dense();
  Dense x(m * m, 0.0L);
  for (std::size_t r = 0; r < ng; ++r) {
    for (std::size_t c = 0; c < ng; ++c) {
      long double v = at(gi[r], gi[c]);
      for (std::size_t a = 0; schur && a < ni; ++a) {
        for (std::size_t b = 0; b < ni; ++b) {
          v -= at(gi[r], ii[a]) * inv[(a * ni) + b] * at(ii[b], gi[c]);
        }
      }
      x[(static_cast<std::size_t>(gi[r]) * m) +
        static_cast<std::size_t>(gi[c])] = v;
    }
  }
  return x;
}

using Pairs = std::vector<std::array<std::size_t, 3>>;

// The position of global unknown g in substructure q (its size if absent).
std::size_t LocalOf(const FeProblem& fe, std::size_t q, index_t g) {
  const Ints& u = fe.subs[q].unknowns;
  return static_cast<std::size_t>(std::find(u.begin(), u.end(), g) - u.begin());
}

// (unknown, s, t) of each multiplier: by unknown, then the pairs s < t.
Pairs Multipliers(const FeProblem& fe, const Split& d) {
  Pairs pairs;
  for (const index_t g : d.gamma) {
    std::vector<std::size_t> owners;
    for (std::size_t q = 0; q < fe.subs.size(); ++q) {
      if (LocalOf(fe, q, g) < fe.subs[q].unknowns.size()) {
        owners.push_back(q);
      }
    }
    for (std::size_t i = 0; i < owners.size(); ++i) {
      for (std::size_t j = i + 1; j < owners.size(); ++j) {
        pairs.push_back({static_cast<std::size_t>(g), owners[i], owners[j]});
      }
    }
  }
  return pairs;
}

// K_s^+ of the definition: the inverse of K_s, or for a floating K_s the
// inverse of K_s without its last row and column, bordered by zeros.
Dense PseudoInverse(const Dense& k, std::size_t m, bool floating) {
  const std::size_t kept = floating ? m - 1 : m;
  Dense kk(kept * kept);
  for (std::size_t i = 0; i < kept; ++i) {
    for (std::size_t j = 0; j < kept; ++j) {
      kk[(i * kept) + j] = k[(i * m) + j];
    }
  }
  const Dense inv = DenseInverse(kk, kept);
  Dense kplus(m * m, 0.0L);
  for (std::size_t i = 0; i < kept; ++i) {
    for (std::size_t j = 0; j < kept; ++j) {
      kplus[(i * m) + j] = inv[(i * kept) + j];
    }
  }
  return kplus;
}

// Adds substructure q to F and the Dirichlet and lumped M; returns its
// column of G = B Z (empty when it is not floating).
std::vector<long double> AddSubstructure(const FeProblem& fe, const Split& d,
                                         const Pairs& pairs, std::size_t q,
                                         FetiRef& r) {
  const std::size_t l = r.l;
  const Substructure& sub = fe.subs[q];
  const std::size_t m = sub.unknowns.size();
  const Dense k = ToDense(sub.matrix);
  const bool floating = FloatingByRule(sub.matrix);
  const Dense kplus = PseudoInverse(k, m, floating);
  Dense b(l * m, 0.0L);
  Dense bd(l * m, 0.0L);
  for (std::size_t row = 0; row < l; ++row) {
    const auto& [g, s0, t0] = pairs[row];
    if (s0 != q && t0 != q) {
      continue;
    }
    const std::size_t c = LocalOf(fe, q, static_cast<index_t>(g));
    b[(row * m) + c] = s0 == q ? 1.0L : -1.0L;
    bd[(row * m) + c] = b[(row * m) + c] / d.multiplicity[g];
  }
  const Dense fq =
      Product(Product(b, kplus, l, m, m), Transposed(b, l, m), l, m, l);
  r.b.push_back(b);
  r.kplus.push_back(kplus);
  for (std::size_t i = 0; i < l * l; ++i) {
    r.f[i] += fq[i];
  }
  std::vector<bool> shared(m);
  for (std::size_t i = 0; i < m; ++i) {
    shared[i] = d.multiplicity[static_cast<std::size_t>(sub.unknowns[i])] >= 2;
  }
  const Dense bdt = Transposed(bd, l, m);
  for (int kind = 0; kind < 2; ++kind) {
    const Dense x = LocalX(k, m, shared, kind == 0);
    const Dense mq = Product(Product(bd, x, l, m, m), bdt, l, m, l);
    for (std::size_t i = 0; i < l * l; ++i) {
      r.m[static_cast<std::size_t>(kind)][i] += mq[i];
    }
  }
  std::vector<long double> col;
  if (floating) {
    col.assign(l, 0.0L);
    for (std::size_t row = 0; row < l; ++row) {
      for (std::size_t c = 0; c < m; ++c) {
        col[row] += b[(row * m) + c];
      }
    }
  }
  return col;
}

// P = I - G (G^T G)^{-1} G^T from the columns of G.
Dense Projector(const std::vector<std::vector<long double>>& gcols,
                std::size_t l) {
  const std::size_t q = gcols.size();
  Dense gtg(q * q, 0.0L);
  for (std::size_t a = 0; a < q; ++a) {
    for (std::size_t c = 0; c < q; ++c) {
      for (std::size_t i = 0; i < l; ++i) {
        gtg[(a * q) + c] += gcols[a][i] * gcols[c][i];
      }
    }
  }
  const Dense ginv = DenseInverse(gtg, q);
  Dense p(l * l, 0.0L);
  for (std::size_t i = 0; i < l; ++i) {
    p[(i * l) + i] = 1.0L;
    for (std::size_t j = 0; j < l; ++j) {
      for (std::size_t a = 0; a < q; ++a) {
        for (std::size_t c = 0; c < q; ++c) {
          p[(i * l) + j] -= gcols[a][i] * ginv[(a * q) + c] * gcols[c][j];
        }
      }
    }
  }
  return p;
}

FetiRef FetiReference(const FeProblem& fe) {
  const Split d = SplitOf(fe);
  const Pairs pairs = Multipliers(fe, d);
  FetiRef r;
  r.l = pairs.size();
  const std::size_t l = r.l;
  r.f.assign(l * l, 0.0L);
  for (Dense& m : r.m) {
    m.assign(l * l, 0.0L);
  }
  std::vector<std::vector<long double>> gcols;
  for (std::size_t q = 0; q < fe.subs.size(); ++q) {
    std::vector<long double> col = AddSubstructure(fe, d, pairs, q, r);
    if (!col.empty()) {
      gcols.push_back(std::move(col));
    }
  }
  for (std::size_t i = 0; i < l; ++i) {
    r.m[2][(i * l) + i] = 1.0L;
  }
  r.p = Projector(gcols, l);
  r.gcols = gcols;
  return r;
}

// The right-hand side P (d - F lambda_0) of the dual system for b, from
// the definitions: f_s = D_s R_s b, d = sum_s B_s K_s^+ f_s, e the sums of
// f_s of the floating substructures, lambda_0 = G (G^T G)^-1 e.
std::vector<long double> DualRhs(const FeProblem& fe, const FetiRef& ref,
                                 const std::vector<double>& bv) {
  const Split d = SplitOf(fe);
  const std::size_t l = ref.l;
  std::vector<long double> dv(l, 0.0L);
  std::vector<long double> e;
  for (std::size_t q = 0; q < fe.subs.size(); ++q) {
    const Ints& u = fe.subs[q].unknowns;
    const std::size_t m = u.size();
    std::vector<long double> f(m);
    for (std::size_t k = 0; k < m; ++k) {
      const auto g = static_cast<std::size_t>(u[k]);
      f[k] = static_cast<long double>(bv[g]) / d.multiplicity[g];
    }
    std::vector<long double> kf(m, 0.0L);
    for (std::size_t i = 0; i < m; ++i) {
      for (std::size_t j = 0; j < m; ++j) {
        kf[i] += ref.kplus[q][(i * m) + j] * f[j];
      }
    }
    for (std::size_t row = 0; row < l; ++row) {
      for (std::size_t k = 0; k < m; ++k) {
        dv[row] += ref.b[q][(row * m) + k] * kf[k];
      }
    }
    if (FloatingByRule(fe.subs[q].matrix)) {
      long double sum = 0.0L;
      for (const long double v : f) {
        sum += v;
      }
      e.push_back(sum);
    }
  }
  const std::size_t nq = ref.gcols.size();
  Dense gtg(nq * nq, 0.0L);
  for (std::size_t a = 0; a < nq; ++a) {
    for (std::size_t c = 0; c < nq; ++c) {
      for (std::size_t i = 0; i < l; ++i) {
        gtg[(a * nq) + c] += ref.gcols[a][i] * ref.gcols[c][i];
      }
    }
  }
  const Dense ginv = DenseInverse(gtg, nq);
  std::vector<long double> lambda0(l, 0.0L);
  for (std::size_t a = 0; a < nq; ++a) {
    long double coef = 0.0L;
    for (std::size_t c = 0; c < nq; ++c) {
      coef += ginv[(a * nq) + c] * e[c];
    }
    for (std::size_t i = 0; i < l; ++i) {
      lambda0[i] += ref.gcols[a][i] * coef;
    }
  }
  std::vector<long double> w(l);
  for (std::size_t i = 0; i < l; ++i) {
    w[i] = dv[i];
    for (std::size_t j = 0; j < l; ++j) {
      w[i] -= ref.f[(i * l) + j] * lambda0[j];
    }
  }
  std::vector<long double> rhs(l, 0.0L);
  for (std::size_t i = 0; i < l; ++i) {
    for (std::size_t j = 0; j < l; ++j) {
      rhs[i] += ref.p[(i * l) + j] * w[j];
    }
  }
  return rhs;
}

long double Norm2(const std::vector<long double>& v) {
  long double s = 0.0L;
  for (const long double e : v) {
    s += e * e;
  }
  return std::sqrt(s);
}

std::vector<long double> Times(const Dense& a,
                               const std::vector<long double>& x) {
  const std::size_t l = x.size();
  std::vector<long double> y(l, 0.0L);
  for (std::size_t i = 0; i < l; ++i) {
    for (std::size_t j = 0; j < l; ++j) {
      y[i] += a[(i * l) + j] * x[j];
    }
  }
  return y;
}

long double Dot(const std::vector<long double>& x,
                const std::vector<long double>& y) {
  long double s = 0.0L;
  for (std::size_t i = 0; i < x.size(); ++i) {
    s += x[i] * y[i];
  }
  return s;
}

// ||r_1|| after one step of preconditioned conjugate gradients on
// A mu = rhs with the preconditioner M, from mu = 0.
long double FirstStepResidual(const Dense& a, const Dense& m,
                              const std::vector<long double>& rhs) {
  const std::vector<long double> z = Times(m, rhs);
  const std::vector<long double> q = Times(a, z);
  const long double alpha = Dot(rhs, z) / Dot(z, q);
  std::vector<long double> r1(rhs.size());
  for (std::size_t i = 0; i < rhs.size(); ++i) {
    r1[i] = rhs[i] - (alpha * q[i]);
  }
  return Norm2(r1);
}

// Positive semi-definite on the range of P within 2^-30 of the largest
// entry: sym(a) + (I - P) + 2^-30 max|a| I has a Cholesky factorisation.
bool SemiDefiniteOnRange(const Dense& a, const Dense& p, std::size_t l) {
  const long double shift = std::ldexp(MaxAbs(a), -30);
  Dense c(l * l);
  for (std::size_t i = 0; i < l; ++i) {
    for (std::size_t j = 0; j < l; ++j) {
      c[(i * l) + j] = (0.5L * (a[(i * l) + j] + a[(j * l) + i])) -
                       p[(i * l) + j] + (i == j ? 1.0L + shift : 0.0L);
    }
  }
  return PositiveDefinite(c, l);
}

// 8 x 8 cells in 4 x 4 boxes: the four inner boxes are floating.

TEST(Substructuring, FetiOperatorsEqualTheMatricesOfTheirDefinitions) {
  std::vector<FeProblem> problems = Three();
  problems.push_back(ManyFloating());
  for (const FeProblem& fe : problems) {
    SubstructuringReport built;
    const Substructuring s = Make(fe, &built);
    const FetiRef ref = FetiReference(fe);
    const std::size_t l = ref.l;
    ASSERT_EQ(built.multipliers, static_cast<index_t>(l));
    const Dense pfp = Product(Product(ref.p, ref.f, l, l, l), ref.p, l, l, l);
    Result<FetiOperator> op = MakeFetiOperator(s);
    ASSERT_TRUE(op.ok());
    const Dense got = AppliedOperator(*op, l);
    EXPECT_LE(MaxDiff(got, pfp), kAgreement * MaxAbs(pfp)) << fe.n;
    EXPECT_LE(Asymmetry(got, l), kAgreement * MaxAbs(got)) << fe.n;
    EXPECT_TRUE(SemiDefiniteOnRange(got, ref.p, l)) << fe.n;
    Array<double, 1> diag = HostVector(std::vector<double>(l, 0.0));
    ASSERT_TRUE(op->Diagonal(diag.view()).ok());
    for (std::size_t i = 0; i < l; ++i) {
      EXPECT_LE(
          std::fabs(diag.view()(static_cast<index_t>(i)) - pfp[(i * l) + i]),
          kAgreement * MaxAbs(pfp));
    }
    constexpr std::array<FetiPreconditioner, 3> kKinds = {
        FetiPreconditioner::kDirichlet, FetiPreconditioner::kLumped,
        FetiPreconditioner::kNone};
    for (std::size_t k = 0; k < 3; ++k) {
      const Dense pmp =
          Product(Product(ref.p, ref.m[k], l, l, l), ref.p, l, l, l);
      Result<FetiProjectedPreconditioner> m =
          MakeFetiPreconditioner(s, kKinds[k]);
      ASSERT_TRUE(m.ok());
      const Dense gm = AppliedOperator(*m, l);
      EXPECT_LE(MaxDiff(gm, pmp), kAgreement * MaxAbs(pmp))
          << fe.n << " kind " << k;
      EXPECT_LE(Asymmetry(gm, l), kAgreement * MaxAbs(gm))
          << fe.n << " kind " << k;
      EXPECT_TRUE(SemiDefiniteOnRange(gm, ref.p, l)) << fe.n << " kind " << k;
    }
    // The Dirichlet and lumped preconditioners differ on these problems.
    EXPECT_GT(MaxDiff(ref.m[0], ref.m[1]), 1e-3L * MaxAbs(ref.m[0])) << fe.n;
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

TEST(Substructuring, SolveFetiUsesTheChosenPreconditioner) {
  // SolveFeti() with one iteration allowed stops at the limit; its report
  // holds ||P (d - F lambda_0)|| and the true residual after one PCG step,
  // which the test forms from the definitions for each preconditioner.
  // The three first-step residuals differ, so a solve that used another
  // preconditioner than the one chosen would fail.
  for (const FeProblem& fe : {Floating(), ManyFloating()}) {
    const Substructuring s = Make(fe);
    const FetiRef ref = FetiReference(fe);
    const std::size_t l = ref.l;
    const std::vector<double> bv =
        RandomVector(static_cast<std::size_t>(fe.n), 7);
    const std::vector<long double> rhs = DualRhs(fe, ref, bv);
    const Dense pfp = Product(Product(ref.p, ref.f, l, l, l), ref.p, l, l, l);
    std::array<long double, 3> step{};
    constexpr std::array<FetiPreconditioner, 3> kKinds = {
        FetiPreconditioner::kDirichlet, FetiPreconditioner::kLumped,
        FetiPreconditioner::kNone};
    for (std::size_t k = 0; k < 3; ++k) {
      const Dense pmp =
          Product(Product(ref.p, ref.m[k], l, l, l), ref.p, l, l, l);
      step[k] = FirstStepResidual(pfp, pmp, rhs);
      SubstructuringSolveOptions o;
      o.preconditioner = kKinds[k];
      o.relative_tolerance = 0.0;
      o.max_iterations = 1;
      Array<double, 1> b = HostVector(bv);
      Array<double, 1> x =
          HostVector(std::vector<double>(static_cast<std::size_t>(fe.n), 0.0));
      SubstructuringSolveReport r;
      EXPECT_EQ(SolveFeti(s, b.view(), x.view(), o, r).code(),
                ErrorCode::kNumerical);
      EXPECT_EQ(r.krylov.outcome, KrylovOutcome::kIterationLimit);
      EXPECT_EQ(r.krylov.iterations, 1);
      const long double size = Norm2(rhs);
      EXPECT_LE(std::fabs(r.krylov.initial_residual_norm - size), 1e-9L * size)
          << fe.n << " kind " << k;
      EXPECT_LE(std::fabs(r.krylov.residual_norm - step[k]), 1e-9L * size)
          << fe.n << " kind " << k << ": " << r.krylov.residual_norm << " vs "
          << static_cast<double>(step[k]);
    }
    const long double size = Norm2(rhs);
    EXPECT_GE(std::fabs(step[0] - step[1]), 1e-6L * size) << fe.n;
    EXPECT_GE(std::fabs(step[0] - step[2]), 1e-6L * size) << fe.n;
    EXPECT_GE(std::fabs(step[1] - step[2]), 1e-6L * size) << fe.n;
  }
}

TEST(Substructuring, BddAndFetiSolveTheAssembledSystem) {
  std::vector<FeProblem> problems = Three();
  problems.push_back(FiniteElements<2>(4, 1));
  for (const FeProblem& fe : problems) {
    const Substructuring s = Make(fe);
    const Dense a = SplitOf(fe).a;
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

using SolveCall = Status (*)(const Substructuring&,
                             const ReadOnlyArrayView<double, 1>&,
                             const ArrayView<double, 1>&,
                             const SubstructuringSolveOptions&,
                             SubstructuringSolveReport&);

TEST(Substructuring, WeakAnchorIsAmbiguous) {
  // Review 1's counterexample: K0 = [[1 + 2^-32, -1], [-1, 1]] on {0, 1}
  // (r_0 = 2^-32 / (2 + 2^-32), in the band) and K1 = [2^-32] on {1}
  // (r_1 = 1, anchored): kAmbiguousAnchoring for substructure 0.
  const double e = std::ldexp(1.0, -32);
  const std::vector<Substructure> subs =
      Subs(Sub(FromDense(2, {1.0 + e, -1.0, -1.0, 1.0}), {0, 1}),
           Sub(FromDense(1, {e}), {1}));
  const Anchoring a0 = AnchoringOf(subs[0].matrix);
  EXPECT_GE(a0.r, 16.0L * a0.tau_lo);
  EXPECT_LE(a0.r, kAnchoredBound / 16.0L);
  ExpectFailure(2, subs, DecompositionFailure::kAmbiguousAnchoring, 0);
}

TEST(Substructuring, FloatingIsolatedPositiveDefinite) {
  // The classification is numerical: K = [[1 + 2^-52, -1], [-1, 1 + 2^-52]]
  // is positive definite (eigenvalues 2^-52 and 2 + 2^-52) but r_s =
  // 2^-52 / (2 + 2^-52) <= tau_lo, so as the only substructure it is
  // classified floating and has no interface: kFloatingIsolated.
  const double e = std::ldexp(1.0, -52);
  const std::vector<Substructure> subs =
      Subs(Sub(FromDense(2, {1.0 + e, -1.0, -1.0, 1.0 + e}), {0, 1}));
  const Anchoring a = AnchoringOf(subs[0].matrix);
  EXPECT_LE(a.r, a.tau_lo);
  ExpectFailure(2, subs, DecompositionFailure::kFloatingIsolated, 0);
}

TEST(Substructuring, SingularGtGIsANamedFailure) {
  // Three substructures on the cycle {0, 1}, {1, 2}, {2, 0}, each
  // [[1 + e, -1], [-1, 1 + e]]. With e = 2^-52 (r_s = 2^-52 / (2 + 2^-52)
  // <= tau_lo) all three are floating; the columns of G = B Z sum to zero,
  // so G^T G is singular: MakeFetiOperator(), MakeFetiPreconditioner() and
  // SolveFeti() fail with kNumerical, b and x unchanged. With e = 2^-33
  // (r_s in the band) the setup already fails with kAmbiguousAnchoring.
  for (const int p : {-52, -33}) {
    const double e = std::ldexp(1.0, p);
    const Entries k = FromDense(2, {1.0 + e, -1.0, -1.0, 1.0 + e});
    const std::vector<Substructure> subs =
        Subs(Sub(k, {0, 1}), Sub(k, {1, 2}), Sub(k, {2, 0}));
    if (p == -33) {
      ExpectFailure(3, subs, DecompositionFailure::kAmbiguousAnchoring, 0);
      continue;
    }
    SubstructuringReport built;
    Result<Substructuring> s = MakeSubstructuring(3, subs, &built);
    ASSERT_TRUE(s.ok()) << s.status().message();
    EXPECT_EQ(built.floating, 3);
    EXPECT_EQ(MakeFetiOperator(*s).status().code(), ErrorCode::kNumerical);
    for (const FetiPreconditioner kind :
         {FetiPreconditioner::kDirichlet, FetiPreconditioner::kLumped,
          FetiPreconditioner::kNone}) {
      EXPECT_EQ(MakeFetiPreconditioner(*s, kind).status().code(),
                ErrorCode::kNumerical);
      SubstructuringSolveOptions o;
      o.preconditioner = kind;
      Array<double, 1> b = HostVector({1.0, 2.0, 3.0});
      Array<double, 1> x = HostVector({7.0, 8.0, 9.0});
      SubstructuringSolveReport r;
      EXPECT_EQ(SolveFeti(*s, b.view(), x.view(), o, r).code(),
                ErrorCode::kNumerical);
      EXPECT_EQ(Values(x), (std::vector<double>{7.0, 8.0, 9.0}));
      EXPECT_EQ(Values(b), (std::vector<double>{1.0, 2.0, 3.0}));
    }
  }
}

TEST(Substructuring, AssembledIsACopy) {
  // Two substructures [1] sharing unknown 0: A = [2]. The copy's values
  // used as the output x of both solves (b = [6], x = 3) leave the object's
  // matrix [2]: a second assembled() is [2] and the residuals are 0.
  const Entries one = FromDense(1, {1.0});
  Result<Substructuring> s =
      MakeSubstructuring(1, Subs(Sub(one, {0}), Sub(one, {0})));
  ASSERT_TRUE(s.ok()) << s.status().message();
  for (int method = 0; method < 2; ++method) {
    const SolveCall solve = method == 0 ? &SolveBdd : &SolveFeti;
    Result<CsrMatrix<double>> copy = s->assembled();
    ASSERT_TRUE(copy.ok());
    const ArrayView<double, 1> x = copy->values();
    Array<double, 1> b = HostVector({6.0});
    SubstructuringSolveReport r;
    ASSERT_TRUE(solve(*s, b.view(), x, {}, r).ok()) << method;
    EXPECT_EQ(x(0), 3.0) << method;
    EXPECT_EQ(r.residual_norm, 0.0) << method;
    const Result<CsrMatrix<double>> again = s->assembled();
    ASSERT_TRUE(again.ok());
    EXPECT_EQ(EntriesOf(*again), FromDense(1, {2.0})) << method;
  }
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
  // Table R5, one refusal per case: every other condition that can be
  // isolated holds (coverage included); n = 0 and no substructure are
  // validation-precedence cases (a later condition also fails).
  struct Case {
    index_t n = 0;
    std::vector<Substructure> subs;
    ErrorCode code = ErrorCode::kOk;
    std::string message;
  };
  std::vector<Case> cases;
  const auto add = [&](index_t n, ErrorCode code, const std::string& message,
                       std::vector<Substructure> subs) {
    Case c;
    c.n = n;
    c.code = code;
    c.message = message;
    c.subs = std::move(subs);
    cases.push_back(std::move(c));
  };
  const std::string no_unknown = "no unknown or no substructure";
  const std::string uncovered = "a global unknown is in no substructure";
  add(0, ErrorCode::kShape, no_unknown, Subs(Sub(one, {0})));
  add(1, ErrorCode::kShape, no_unknown, {});
  add(1, ErrorCode::kShape,
      "a local matrix must be square, of its unknowns' size",
      Subs(std::move(wide)));
  // A 2 x 2 matrix with one unknown; unknown 1 covered by a second one.
  Substructure short_list = Sub(two, {0, 1});
  short_list.unknowns = {0};
  add(2, ErrorCode::kShape,
      "a local matrix must be square, of its unknowns' size",
      Subs(std::move(short_list), Sub(one, {1})));
  // An empty substructure beside one that covers everything.
  add(1, ErrorCode::kInvalidArgument, "a substructure is empty",
      Subs(Sub(one, {0}), Sub(Entries{}, {})));
  add(2, ErrorCode::kIndex, "a global number is outside [0, n)",
      Subs(Sub(two, {0, 2}), Sub(one, {1})));
  add(2, ErrorCode::kIndex, "a global number is outside [0, n)",
      Subs(Sub(two, {-1, 1}), Sub(one, {0})));
  add(2, ErrorCode::kInvalidArgument,
      "a global number is repeated in a substructure",
      Subs(Sub(two, {1, 1}), Sub(one, {0})));
  // Non-covering: n > sum n_s (refused before storage of order n, also
  // for n = 2^62), and n <= sum n_s with unknown 2 in no substructure.
  add(3, ErrorCode::kInvalidArgument, uncovered, Subs(Sub(two, {0, 1})));
  add(index_t{1} << 62, ErrorCode::kInvalidArgument, uncovered,
      Subs(Sub(one, {0})));
  add(3, ErrorCode::kInvalidArgument, uncovered,
      Subs(Sub(two, {0, 1}), Sub(two, {0, 1})));
  add(2, ErrorCode::kInvalidArgument, "a local matrix is not symmetric",
      Subs(Sub(FromDense(2, {2.0, -1.0, -0.5, 2.0}), {0, 1})));
  // Disconnected: the graph of diag(2, 2) has no edge.
  add(2, ErrorCode::kInvalidArgument,
      "the graph of a local matrix is not connected",
      Subs(Sub(FromDense(2, {2.0, 0.0, 0.0, 2.0}), {0, 1})));
  // kMaxSubdomains + 1 substructures.
  std::vector<Substructure> too_many;
  too_many.reserve(4097);
  for (index_t i = 0; i < 4097; ++i) {
    too_many.push_back(Sub(one, {i}));
  }
  add(4097, ErrorCode::kInvalidArgument, "too many substructures",
      std::move(too_many));
  for (std::size_t i = 0; i < cases.size(); ++i) {
    std::vector<std::vector<std::uint64_t>> before;
    std::vector<Ints> lists;
    for (const Substructure& sub : cases[i].subs) {
      before.push_back(CsrBits(sub.matrix));
      lists.push_back(sub.unknowns);
    }
    SubstructuringReport r = BuiltSentinel();
    const Result<Substructuring> s =
        MakeSubstructuring(cases[i].n, cases[i].subs, &r);
    ASSERT_FALSE(s.ok()) << "case " << i;
    EXPECT_EQ(s.status().code(), cases[i].code) << "case " << i;
    EXPECT_EQ(s.status().message(), cases[i].message) << "case " << i;
    ExpectBuiltSentinel(r, i);
    for (std::size_t k = 0; k < before.size(); ++k) {
      EXPECT_EQ(CsrBits(cases[i].subs[k].matrix), before[k])
          << "case " << i << " substructure " << k;
      EXPECT_EQ(cases[i].subs[k].unknowns, lists[k])
          << "case " << i << " substructure " << k;
    }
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
  r.krylov.breakdown = KrylovBreakdown::kBiorthogonality;
  r.krylov.iterations = 61;
  r.krylov.cycles = 62;
  r.krylov.operator_applications = 63;
  r.krylov.preconditioner_applications = 64;
  r.krylov.threshold = 65.0;
  r.krylov.initial_residual_norm = 66.0;
  r.krylov.residual_norm = 67.0;
  r.residual_norm = 68.0;
  return r;
}

// Every field of the report equals the sentinel's.
void ExpectSolveSentinel(const SubstructuringSolveReport& r,
                         const std::string& what) {
  EXPECT_EQ(r.krylov.outcome, KrylovOutcome::kBreakdown) << what;
  EXPECT_EQ(r.krylov.breakdown, KrylovBreakdown::kBiorthogonality) << what;
  EXPECT_EQ(r.krylov.iterations, 61) << what;
  EXPECT_EQ(r.krylov.cycles, 62) << what;
  EXPECT_EQ(r.krylov.operator_applications, 63) << what;
  EXPECT_EQ(r.krylov.preconditioner_applications, 64) << what;
  EXPECT_EQ(r.krylov.threshold, 65.0) << what;
  EXPECT_EQ(r.krylov.initial_residual_norm, 66.0) << what;
  EXPECT_EQ(r.krylov.residual_norm, 67.0) << what;
  EXPECT_EQ(r.residual_norm, 68.0) << what;
}

ArrayView<double, 1> Labelled(double* data, index_t n, MemorySpace space) {
  return *MakeArrayView(View<double>(data, n, space),
                        *MakeLayout(*MakeExtents(n), LayoutLeft{}));
}

// The bits of every element.
std::vector<std::uint64_t> Bits(const std::vector<double>& v) {
  std::vector<std::uint64_t> out(v.size());
  for (std::size_t i = 0; i < v.size(); ++i) {
    out[i] = std::bit_cast<std::uint64_t>(v[i]);
  }
  return out;
}

// A buffer of 40 doubles (each 0.75 + i) holding the vectors of a refused
// solve and a separate report set to the sentinel: after the call the
// buffer is compared bit for bit and every report field with the
// sentinel. The vectors over the report are views of its double members.
class SolveFixture {
 public:
  SolveFixture() : buffer_(40), report_(SolveSentinel()) {
    for (std::size_t i = 0; i < buffer_.size(); ++i) {
      buffer_[i] = 0.75 + static_cast<double>(i);
    }
    before_ = Bits(buffer_);
  }

  ArrayView<double, 1> At(std::size_t first, index_t n,
                          MemorySpace space = MemorySpace::kHost) {
    return Labelled(buffer_.data() + first, n, space);
  }
  SubstructuringSolveReport& report() { return report_; }
  void ExpectUnchanged(const std::string& what) const {
    ExpectSolveSentinel(report_, what);
    EXPECT_EQ(Bits(buffer_), before_) << what;
  }

 private:
  std::vector<double> buffer_;
  SubstructuringSolveReport report_;
  std::vector<std::uint64_t> before_;
};

TEST(Substructuring, SolveRefusalsWriteNothing) {
  // Table R6, one call each. Small() has n = 9: b is elements [0, 9) and
  // x elements [9, 18) of the fixture's buffer; the report is separate.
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
  const SubstructuringSolveOptions ok;
  for (int method = 0; method < 2; ++method) {
    const SolveCall solve = method == 0 ? &SolveBdd : &SolveFeti;
    const std::string m = method == 0 ? "BDD " : "FETI ";
    for (std::size_t i = 0; i < bad.size(); ++i) {
      if (method == 1 && i >= 7) {
        continue;  // FETI uses the preconditioner option
      }
      SolveFixture f;
      EXPECT_EQ(solve(s, f.At(0, 9), f.At(9, 9), bad[i], f.report()).code(),
                ErrorCode::kInvalidArgument)
          << m << i;
      f.ExpectUnchanged(m + "option " + std::to_string(i));
    }
    struct Case {
      const char* what;
      std::size_t b_at;
      index_t b_n;
      MemorySpace b_space;
      std::size_t x_at;
      index_t x_n;
      MemorySpace x_space;
      ErrorCode code;
    };
    constexpr MemorySpace kHost = MemorySpace::kHost;
    constexpr MemorySpace kDevice = MemorySpace::kDevice;
    const std::vector<Case> cases = {
        {"b of 8", 0, 8, kHost, 9, 9, kHost, ErrorCode::kShape},
        {"x of 8", 0, 9, kHost, 9, 8, kHost, ErrorCode::kShape},
        {"device b", 0, 9, kDevice, 9, 9, kHost, ErrorCode::kMemoryAccess},
        {"device x", 0, 9, kHost, 9, 9, kDevice, ErrorCode::kMemoryAccess},
        {"x is b", 0, 9, kHost, 0, 9, kHost, ErrorCode::kInvalidArgument},
        {"x over b", 0, 9, kHost, 8, 9, kHost, ErrorCode::kInvalidArgument},
    };
    for (const Case& c : cases) {
      SolveFixture f;
      EXPECT_EQ(solve(s, f.At(c.b_at, c.b_n, c.b_space),
                      f.At(c.x_at, c.x_n, c.x_space), ok, f.report())
                    .code(),
                c.code)
          << m << c.what;
      f.ExpectUnchanged(m + c.what);
    }
    SolveFixture f;
    EXPECT_EQ(
        solve(Substructuring(), f.At(0, 9), f.At(9, 9), ok, f.report()).code(),
        ErrorCode::kInvalidState)
        << m;
    f.ExpectUnchanged(m + "empty");
    // Over the report, on the order-one problem [2]: x or b is a view of
    // one double member of the report, the other vector in the buffer.
    const Substructuring one =
        Make(FeProblem{1, Subs(Sub(FromDense(1, {2.0}), {0})), {}, {}});
    for (int member = 0; member < 2; ++member) {
      for (int over_b = 0; over_b < 2; ++over_b) {
        SolveFixture g;
        double* const field = member == 0 ? &g.report().residual_norm
                                          : &g.report().krylov.threshold;
        const ArrayView<double, 1> in_report =
            Labelled(field, 1, MemorySpace::kHost);
        const ArrayView<double, 1> other = g.At(0, 1);
        const std::string what = m + (over_b != 0 ? "b" : "x") +
                                 " over report member " +
                                 std::to_string(member);
        EXPECT_EQ(solve(one, over_b != 0 ? in_report : other,
                        over_b != 0 ? other : in_report, ok, g.report())
                      .code(),
                  ErrorCode::kInvalidArgument)
            << what;
        g.ExpectUnchanged(what);
      }
    }
  }
}

TEST(Substructuring, ToleranceEdgesAreAccepted) {
  // On Small(), with at most 1 iteration: 2^500 converges at once; 0 and
  // 2^-500 run one iteration and stop at the limit (the Krylov solve's own
  // outcome, x unwritten).
  const Substructuring s = Make(Small());
  const std::vector<double> bv = RandomVector(9, 1);
  for (int method = 0; method < 2; ++method) {
    const SolveCall solve = method == 0 ? &SolveBdd : &SolveFeti;
    for (const double tol :
         {0.0, std::ldexp(1.0, -500), std::ldexp(1.0, 500)}) {
      SubstructuringSolveOptions o;
      o.relative_tolerance = tol;
      o.max_iterations = 1;
      Array<double, 1> b = HostVector(bv);
      Array<double, 1> x = HostVector(std::vector<double>(9, 0.0));
      SubstructuringSolveReport r;
      const Status st = solve(s, b.view(), x.view(), o, r);
      const std::string what =
          std::to_string(method) + " " + std::to_string(tol);
      if (tol > 1.0) {
        EXPECT_TRUE(st.ok()) << what;
        EXPECT_EQ(r.krylov.outcome, KrylovOutcome::kConverged) << what;
        EXPECT_EQ(r.krylov.iterations, 0) << what;
      } else {
        EXPECT_EQ(st.code(), ErrorCode::kNumerical) << what;
        EXPECT_EQ(r.krylov.outcome, KrylovOutcome::kIterationLimit) << what;
        EXPECT_EQ(r.krylov.iterations, 1) << what;
        EXPECT_EQ(Values(x), std::vector<double>(9, 0.0)) << what;
      }
    }
  }
}

TEST(Substructuring, OtherRefusals) {
  // Table R7, one call each on a 40-element buffer (b at [0, 9) and, unless
  // the case moves them, g at [9, 14) and x at [14, 23); each case violates
  // one condition) compared bit for bit after each.
  const Substructuring s = Make(Small());
  struct Case {
    const char* what;
    int call;  // 0 SchurRightHandSide(b, g), 1 RecoverInterior(b, g, x)
    std::size_t b_at;
    MemorySpace b_space;
    std::size_t g_at;
    index_t g_n;
    MemorySpace g_space;
    std::size_t x_at;
    MemorySpace x_space;
    ErrorCode code;
  };
  constexpr MemorySpace kHost = MemorySpace::kHost;
  constexpr MemorySpace kDevice = MemorySpace::kDevice;
  const std::vector<Case> cases = {
      {"rhs g of 4", 0, 0, kHost, 9, 4, kHost, 14, kHost, ErrorCode::kShape},
      {"rhs device b", 0, 0, kDevice, 9, 5, kHost, 14, kHost,
       ErrorCode::kMemoryAccess},
      {"rhs device g", 0, 0, kHost, 9, 5, kDevice, 14, kHost,
       ErrorCode::kMemoryAccess},
      {"rhs g is b", 0, 0, kHost, 0, 5, kHost, 14, kHost,
       ErrorCode::kInvalidArgument},
      {"rhs g over b", 0, 0, kHost, 6, 5, kHost, 14, kHost,
       ErrorCode::kInvalidArgument},
      {"recover x_interface of 4", 1, 0, kHost, 9, 4, kHost, 14, kHost,
       ErrorCode::kShape},
      {"recover device b", 1, 0, kDevice, 9, 5, kHost, 14, kHost,
       ErrorCode::kMemoryAccess},
      {"recover device x_interface", 1, 0, kHost, 9, 5, kDevice, 14, kHost,
       ErrorCode::kMemoryAccess},
      {"recover device x", 1, 0, kHost, 9, 5, kHost, 14, kDevice,
       ErrorCode::kMemoryAccess},
      {"recover x is b", 1, 0, kHost, 20, 5, kHost, 0, kHost,
       ErrorCode::kInvalidArgument},
      {"recover x over b", 1, 0, kHost, 20, 5, kHost, 5, kHost,
       ErrorCode::kInvalidArgument},
      {"recover x over x_interface", 1, 0, kHost, 9, 5, kHost, 12, kHost,
       ErrorCode::kInvalidArgument},
  };
  for (const Case& c : cases) {
    std::vector<double> buffer(40);
    for (std::size_t i = 0; i < buffer.size(); ++i) {
      buffer[i] = 0.5 + static_cast<double>(i);
    }
    const std::vector<std::uint64_t> before = Bits(buffer);
    const ArrayView<double, 1> b =
        Labelled(buffer.data() + c.b_at, 9, c.b_space);
    const ArrayView<double, 1> g =
        Labelled(buffer.data() + c.g_at, c.g_n, c.g_space);
    const ArrayView<double, 1> x =
        Labelled(buffer.data() + c.x_at, 9, c.x_space);
    const Status st =
        c.call == 0 ? SchurRightHandSide(s, b, g) : RecoverInterior(s, b, g, x);
    EXPECT_EQ(st.code(), c.code) << c.what;
    EXPECT_EQ(Bits(buffer), before) << c.what;
  }
  // An empty substructuring.
  std::vector<double> buffer(40, 0.5);
  const std::vector<std::uint64_t> before = Bits(buffer);
  const ArrayView<double, 1> b = Labelled(buffer.data(), 9, MemorySpace::kHost);
  const ArrayView<double, 1> g =
      Labelled(buffer.data() + 9, 5, MemorySpace::kHost);
  const ArrayView<double, 1> x =
      Labelled(buffer.data() + 14, 9, MemorySpace::kHost);
  EXPECT_EQ(SchurRightHandSide(Substructuring(), b, g).code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(Bits(buffer), before);
  EXPECT_EQ(RecoverInterior(Substructuring(), b, g, x).code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(Bits(buffer), before);
  EXPECT_EQ(MakeSchurComplement(Substructuring()).status().code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(MakeBdd(Substructuring()).status().code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(MakeFetiOperator(Substructuring()).status().code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(
      MakeFetiPreconditioner(Substructuring(), FetiPreconditioner::kDirichlet)
          .status()
          .code(),
      ErrorCode::kInvalidState);
  EXPECT_EQ(
      // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
      MakeFetiPreconditioner(s, static_cast<FetiPreconditioner>(3))
          .status()
          .code(),
      ErrorCode::kInvalidArgument);
  EXPECT_EQ(Substructuring().assembled().status().code(),
            ErrorCode::kInvalidState);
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
  EXPECT_EQ(s.assembled().status().code(), ErrorCode::kInvalidState);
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

TEST(Substructuring, MovedFromFetiObjects) {
  // Small() has 10 multipliers; the FETI operators keep their data after
  // the substructuring is moved from, and a moved-from operator refuses.
  Substructuring s = Make(Small());
  Result<FetiOperator> op = MakeFetiOperator(s);
  Result<FetiProjectedPreconditioner> m =
      MakeFetiPreconditioner(s, FetiPreconditioner::kDirichlet);
  ASSERT_TRUE(op.ok() && m.ok());
  const Substructuring taken = std::move(s);
  EXPECT_EQ(taken.unknowns(), 9);
  Array<double, 1> x = HostVector(std::vector<double>(10, 1.0));
  Array<double, 1> y = HostVector(std::vector<double>(10, 0.0));
  FetiOperator op2 = std::move(*op);
  FetiProjectedPreconditioner m2 = std::move(*m);
  EXPECT_TRUE(op2.Apply(Transpose::kNo, 1.0, x.view(), 0.0, y.view()).ok());
  EXPECT_TRUE(op2.Diagonal(y.view()).ok());
  EXPECT_TRUE(m2.Apply(Transpose::kNo, 1.0, x.view(), 0.0, y.view()).ok());
  const std::vector<double> kept = Values(y);
  // NOLINTBEGIN(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_EQ(op->Apply(Transpose::kNo, 1.0, x.view(), 0.0, y.view()).code(),
            ErrorCode::kInvalidState);
  EXPECT_EQ(op->Diagonal(y.view()).code(), ErrorCode::kInvalidState);
  EXPECT_EQ(m->Apply(Transpose::kNo, 1.0, x.view(), 0.0, y.view()).code(),
            ErrorCode::kInvalidState);
  // With alpha = 0 Apply() needs no data: it scales y by beta and returns
  // OK, as for every LinearOperator.
  Array<double, 1> z = HostVector(std::vector<double>(10, 3.0));
  EXPECT_TRUE(op->Apply(Transpose::kNo, 0.0, x.view(), 0.5, z.view()).ok());
  EXPECT_EQ(Values(z), std::vector<double>(10, 1.5));
  EXPECT_TRUE(m->Apply(Transpose::kNo, 0.0, x.view(), 0.0, z.view()).ok());
  EXPECT_EQ(Values(z), std::vector<double>(10, 0.0));
  // NOLINTEND(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_EQ(Values(y), kept);
}

}  // namespace
}  // namespace imce::decomposition_test
