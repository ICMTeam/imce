// SPDX-License-Identifier: Apache-2.0
// imce.kernels.algebra.decomposition.substructuring_iterations: iteration
// counts of the BDD and FETI-1 solves on P1 finite elements in 2D and 3D,
// over three subdomain counts and three mesh sizes (the claim's tables).
// Every solve starts from x = 0 with a pseudo-random b and the relative
// tolerance 1e-8, and its returned x is checked by the test's own residual.
// The bounds are recorded measurements (set above the values measured when
// the test was written), not an independent reference; the ratios compare
// counts of the same test.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "decomposition_test_support.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/substructuring.h"

namespace imce::decomposition_test {
namespace {

// The relative tolerance of every solve.
constexpr double kTolerance = 1e-8;
// The subdomains per direction of the 2D tables: p x p = 16, 64 and 256
// subdomains; the comparison uses the last.
constexpr std::array<index_t, 3> kSides = {4, 8, 16};
constexpr index_t kMany = kSides.back();
// The unit roundoff of double.
constexpr long double kU = 0x1p-53L;

// The true residual of x (long double) is at most the threshold plus the
// rounding of its evaluation in double, 7 u || |b| + |A| |x| ||_2.
void ExpectSolved(const Entries& a, const std::vector<double>& b,
                  const std::vector<double>& x, double threshold,
                  const std::string& what) {
  for (const double v : x) {
    ASSERT_TRUE(std::isfinite(v)) << what;
  }
  std::vector<long double> size(b.size());
  for (std::size_t i = 0; i < b.size(); ++i) {
    size[i] = std::fabs(static_cast<long double>(b[i]));
  }
  for (const auto& [rc, v] : a) {
    size[static_cast<std::size_t>(rc.first)] += std::fabs(
        static_cast<long double>(v) * x[static_cast<std::size_t>(rc.second)]);
  }
  long double s = 0.0L;
  for (const long double e : size) {
    s += e * e;
  }
  const long double bound = threshold + (7.0L * kU * std::sqrt(s));
  EXPECT_LE(Residual(a, b, x), bound) << what;
}

// The substructuring solves of the claim's table.
enum class Solver : std::uint8_t { kBdd, kFetiDirichlet, kFetiLumped, kFeti };

const char* Name(Solver s) {
  constexpr std::array<const char*, 4> kNames = {"BDD", "FETI-Dirichlet",
                                                 "FETI-lumped", "FETI-none"};
  return kNames[static_cast<std::size_t>(s)];
}

// The primal relative residual every solve reaches, ||b - A x|| / ||b||.
constexpr double kPrimal = 1e-6;

int SubstructuringIterations(const FeProblem& fe, Solver solver,
                             const std::string& what) {
  // Every substructure is floating or anchored by the decision margin
  // with a factor 16 to spare (r_s from its input CSR in long double), and
  // each one's class is the one the substructuring found.
  const std::vector<int> classes = ClassesOf(fe.subs);
  SubstructuringReport built;
  const Result<Substructuring> s = MakeSubstructuring(fe.n, fe.subs, &built);
  EXPECT_TRUE(s.ok()) << what << ": " << s.status().message();
  if (!s.ok()) {
    return -1;
  }
  EXPECT_EQ(FloatingOf(*s), classes) << what;
  EXPECT_EQ(built.floating,
            static_cast<index_t>(std::count(classes.begin(), classes.end(), 1)))
      << what;
  const std::vector<double> bv =
      RandomVector(static_cast<std::size_t>(fe.n), 11);
  Array<double, 1> b = HostVector(bv);
  Array<double, 1> x = HostVector(std::vector<double>(bv.size(), 0.0));
  SubstructuringSolveOptions o;
  o.relative_tolerance = kTolerance;
  SubstructuringSolveReport r;
  Status st;
  if (solver == Solver::kBdd) {
    st = SolveBdd(*s, b.view(), x.view(), o, r);
  } else {
    constexpr std::array<FetiPreconditioner, 4> kOf = {
        FetiPreconditioner::kDirichlet, FetiPreconditioner::kDirichlet,
        FetiPreconditioner::kLumped, FetiPreconditioner::kNone};
    o.preconditioner = kOf[static_cast<std::size_t>(solver)];
    st = SolveFeti(*s, b.view(), x.view(), o, r);
  }
  EXPECT_TRUE(st.ok()) << what << ": " << st.message();
  EXPECT_EQ(r.krylov.outcome, KrylovOutcome::kConverged) << what;
  const std::vector<double> xv = Values(x);
  ExpectSolved(fe.assembled, bv, xv, kPrimal * static_cast<double>(Norm(bv)),
               what);
  return static_cast<int>(r.krylov.iterations);
}

using SKey = std::tuple<Solver, index_t, index_t>;  // solver, H/h, p

int SolverBound(Solver s, std::size_t dim) {
  if (dim == 3) {
    return std::array<int, 4>{20, 20, 26, 85}[static_cast<std::size_t>(s)];
  }
  return std::array<int, 4>{20, 22, 46, 80}[static_cast<std::size_t>(s)];
}

TEST(SubstructuringIterations, P1TrianglesThreeSubdomainCountsThreeMeshSizes) {
  std::map<SKey, int> c;
  for (const index_t hh : {4, 8, 16}) {
    std::vector<FeProblem> problems;
    problems.reserve(kSides.size());
    for (const index_t p : kSides) {
      problems.push_back(FiniteElements<2>(hh * p, p));
    }
    for (const Solver solver : {Solver::kBdd, Solver::kFetiDirichlet,
                                Solver::kFetiLumped, Solver::kFeti}) {
      std::printf("P1 2D H/h=%2lld %-15s:", static_cast<long long>(hh),
                  Name(solver));
      for (std::size_t q = 0; q < problems.size(); ++q) {
        const index_t p = kSides[q];
        const std::string what = std::string(Name(solver)) +
                                 " H/h=" + std::to_string(hh) +
                                 " p=" + std::to_string(p);
        const int it = SubstructuringIterations(problems[q], solver, what);
        c[SKey(solver, hh, p)] = it;
        std::printf(" p=%-2lld %3d", static_cast<long long>(p), it);
        std::fflush(stdout);
        EXPECT_LE(it, SolverBound(solver, 2)) << what;
      }
      std::printf("\n");
    }
  }
  // The preconditioner pays: without it FETI needs at least twice the
  // iterations of the Dirichlet preconditioner at 16 x 16.
  for (const index_t hh : {4, 8, 16}) {
    EXPECT_GE(c.at(SKey(Solver::kFeti, hh, kMany)),
              2 * c.at(SKey(Solver::kFetiDirichlet, hh, kMany)))
        << "H/h=" << hh;
  }
}

TEST(SubstructuringIterations, P1TetrahedraThreeSubdomainCounts) {
  for (const Solver solver : {Solver::kBdd, Solver::kFetiDirichlet,
                              Solver::kFetiLumped, Solver::kFeti}) {
    std::printf("P1 3D H/h=4 %-15s:", Name(solver));
    for (const index_t p : {2, 3, 4}) {
      const FeProblem fe = FiniteElements<3>(4 * p, p);
      const std::string what =
          std::string(Name(solver)) + " 3D p=" + std::to_string(p);
      const int it = SubstructuringIterations(fe, solver, what);
      std::printf(" p=%lld %d", static_cast<long long>(p), it);
      std::fflush(stdout);
      EXPECT_LE(it, SolverBound(solver, 3)) << what;
    }
    std::printf("\n");
  }
}

}  // namespace
}  // namespace imce::decomposition_test
