// SPDX-License-Identifier: Apache-2.0
// Iteration counts of the Krylov solvers with each preconditioner on two
// reference problems (CTX-K-PRECOND).
//
// Both problems live on the 16 x 16 interior grid (n = 256, unknown
// i = x + 16 y), with D = diag(4 (i mod 5)) and the exact solution
// x*_i = 1 + (i mod 3), so b = A x* is exact (small integers and halves):
// - P1 (symmetric positive definite): A = L + D, L the five-point Laplacian
//   (4 on the diagonal, -1 for each neighbour). Its eigenvalues lie in
//   [4 - 4 cos(pi / 17), 24]: lambda_min(A) >= lambda_min(L) = 4 -
//   4 cos(pi / 17) as D >= 0, and Gershgorin bounds them by 4 + 16 + 4 = 24.
//   PCG with a left preconditioner: none, Jacobi, block Jacobi (s = 16, one
//   grid line), SSOR (omega = 1 and 3/2), IC(0) and Chebyshev on that
//   interval (degree 4); all are symmetric positive definite there.
// - P2 (non-symmetric): A = L + D + C, C the centred first difference of a
//   convection, -1/2 added to the west and +1/2 to the east neighbour
//   (west -3/2, east -1/2).
//   GMRES(30) with a right preconditioner: none, Jacobi, block Jacobi
//   (s = 16), SSOR (omega = 1), ILU(0), ILUT (tau = 1e-2, p = 5) and the
//   sparse approximate inverse.
// Each solve runs in double from x = 0 to tau_r = 1e-10 and must converge,
// with a true residual R = ||b - A x||_2, evaluated by the test in long
// double, of at most theta (1 + 2^-20) + 7 u S (theta = tau_r ||b||_2,
// u = 2^-53, S = || |A| |x| + |b| ||_2), and every preconditioner must take
// fewer iterations than the solve without one. The counts are recorded:
// the test prints them and checks them against kCounts, the counts this
// test observed when it was written (a record of the measurement, not an
// independent reference; the properties above are what is checked
// independently).
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/approximate_inverse.h"
#include "imce/kernels/algebra/chebyshev.h"
#include "imce/kernels/algebra/incomplete_factorization.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/matrix_operators.h"
#include "imce/kernels/algebra/precondition.h"
#include "precondition_test_support.h"

namespace imce {
namespace {

using precondition_test::Csr;
using precondition_test::Entry;
using precondition_test::HostVector;
using precondition_test::Values;

constexpr index_t kSide = 16;
constexpr index_t kOrder = kSide * kSide;

// The entries of P1 (convection 0) or P2 (convection 1/2), rows in order.
std::vector<Entry> Problem(double convection) {
  std::vector<Entry> e;
  for (index_t y = 0; y < kSide; ++y) {
    for (index_t x = 0; x < kSide; ++x) {
      const index_t i = x + (kSide * y);
      if (y > 0) {
        e.push_back({i, i - kSide, -1.0});
      }
      if (x > 0) {
        e.push_back({i, i - 1, -1.0 - convection});
      }
      e.push_back({i, i, 4.0 + (4.0 * static_cast<double>(i % 5))});
      if (x + 1 < kSide) {
        e.push_back({i, i + 1, -1.0 + convection});
      }
      if (y + 1 < kSide) {
        e.push_back({i, i + kSide, -1.0});
      }
    }
  }
  return e;
}

std::vector<double> Solution() {
  std::vector<double> x(static_cast<std::size_t>(kOrder));
  for (index_t i = 0; i < kOrder; ++i) {
    x[static_cast<std::size_t>(i)] = 1.0 + static_cast<double>(i % 3);
  }
  return x;
}

std::vector<long double> Multiply(const std::vector<Entry>& a,
                                  const std::vector<double>& x, bool absolute) {
  std::vector<long double> y(x.size(), 0.0L);
  for (const Entry& e : a) {
    const long double v = absolute ? std::fabs(e.value) : e.value;
    const long double xv = x[static_cast<std::size_t>(e.col)];
    y[static_cast<std::size_t>(e.row)] += v * (absolute ? std::fabs(xv) : xv);
  }
  return y;
}

struct Measured {
  std::string name;
  std::int64_t iterations = 0;
};

// Solves with one preconditioner (null: none) and checks the solution.
Measured Solve(const std::string& name, const std::vector<Entry>& entries,
               const LinearOperator<double>& a, KrylovMethod method,
               const LinearOperator<double>* m, bool left) {
  const std::vector<long double> exact = Multiply(entries, Solution(), false);
  std::vector<double> bv(exact.size());
  long double bb = 0.0L;
  for (std::size_t i = 0; i < exact.size(); ++i) {
    bv[i] = static_cast<double>(exact[i]);
    bb += exact[i] * exact[i];
  }
  Array<double, 1> b = HostVector<double>(bv);
  Array<double, 1> x = HostVector<double>(std::vector<double>(bv.size(), 0.0));
  KrylovOptions<double> options;
  options.method = method;
  options.relative_tolerance = 1e-10;
  options.max_iterations = 2000;
  options.restart = 30;
  (left ? options.left : options.right) = m;
  KrylovReport report;
  const Status solved =
      SolveKrylov<double>(a, b.view(), x.view(), options, report);
  EXPECT_TRUE(solved.ok()) << name << ": " << solved.message();
  EXPECT_EQ(report.outcome, KrylovOutcome::kConverged) << name;
  const std::vector<double> xs = Values(x);
  const std::vector<long double> ax = Multiply(entries, xs, false);
  const std::vector<long double> s1 = Multiply(entries, xs, true);
  long double rr = 0.0L;
  long double ss = 0.0L;
  for (std::size_t i = 0; i < xs.size(); ++i) {
    EXPECT_TRUE(std::isfinite(xs[i])) << name;
    const long double r = exact[i] - ax[i];
    rr += r * r;
    const long double s = s1[i] + std::fabs(exact[i]);
    ss += s * s;
  }
  const long double theta = 1e-10L * std::sqrt(bb);
  EXPECT_LE(std::sqrt(rr),
            (theta * (1.0L + 0x1p-20L)) + (7.0L * 0x1p-53L * std::sqrt(ss)))
      << name;
  std::printf("ITERATIONS %s %lld\n", name.c_str(),
              static_cast<long long>(report.iterations));
  return {name, report.iterations};
}

// The counts recorded when the test was written (see the file).
struct Count {
  const char* name;
  std::int64_t iterations;
};
constexpr Count kCounts[] = {
    {"P1 PCG none", 25},         {"P1 PCG jacobi", 17},
    {"P1 PCG block_jacobi", 13}, {"P1 PCG ssor 1", 7},
    {"P1 PCG ssor 1.5", 11},     {"P1 PCG ic0", 7},
    {"P1 PCG chebyshev 4", 23},  {"P2 GMRES(30) none", 26},
    {"P2 GMRES(30) jacobi", 18}, {"P2 GMRES(30) block_jacobi", 13},
    {"P2 GMRES(30) ssor 1", 8},  {"P2 GMRES(30) ilu0", 8},
    {"P2 GMRES(30) ilut", 8},    {"P2 GMRES(30) spai", 10},
};

void ExpectRecorded(const std::vector<Measured>& runs) {
  for (const Measured& r : runs) {
    bool found = false;
    for (const Count& c : kCounts) {
      if (r.name == c.name) {
        found = true;
        EXPECT_EQ(r.iterations, c.iterations) << r.name;
      }
    }
    EXPECT_TRUE(found) << r.name;
  }
}

void ExpectFewer(const std::vector<Measured>& runs) {
  ASSERT_FALSE(runs.empty());
  for (std::size_t k = 1; k < runs.size(); ++k) {
    EXPECT_LT(runs[k].iterations, runs[0].iterations) << runs[k].name;
  }
}

template <class P>
P Made(Result<P>&& r, const char* what) {
  EXPECT_TRUE(r.ok()) << what << ": " << r.status().message();
  return std::move(r).value();
}

TEST(Iterations, SymmetricPositiveDefinite) {
  const std::vector<Entry> entries = Problem(0.0);
  const CsrMatrix<double> a = Csr<double>(kOrder, kOrder, entries);
  const SparseOperator<double> op =
      Made(MakeSparseOperator<double>(a), "operator");
  const auto jacobi = Made(MakeJacobi<double>(a), "jacobi");
  const auto block =
      Made(MakeBlockJacobi<double>(a, BlockJacobiOptions{kSide}), "block");
  const auto ssor1 = Made(MakeSsor<double>(a, SsorOptions<double>{1.0}), "1");
  const auto ssor15 =
      Made(MakeSsor<double>(a, SsorOptions<double>{1.5}), "1.5");
  const auto ic0 = Made(MakeIc0<double>(a), "ic0");
  const double lambda_min =
      4.0 - (4.0 * std::cos(std::numbers::pi / (kSide + 1)));
  const auto chebyshev = Made(
      MakeChebyshev<double>(op, ChebyshevOptions<double>{lambda_min, 24.0, 4}),
      "chebyshev");
  const KrylovMethod pcg = KrylovMethod::kPcg;
  std::vector<Measured> runs;
  runs.push_back(Solve("P1 PCG none", entries, op, pcg, nullptr, true));
  runs.push_back(Solve("P1 PCG jacobi", entries, op, pcg, &jacobi, true));
  runs.push_back(Solve("P1 PCG block_jacobi", entries, op, pcg, &block, true));
  runs.push_back(Solve("P1 PCG ssor 1", entries, op, pcg, &ssor1, true));
  runs.push_back(Solve("P1 PCG ssor 1.5", entries, op, pcg, &ssor15, true));
  runs.push_back(Solve("P1 PCG ic0", entries, op, pcg, &ic0, true));
  runs.push_back(
      Solve("P1 PCG chebyshev 4", entries, op, pcg, &chebyshev, true));
  ExpectFewer(runs);
  ExpectRecorded(runs);
}

TEST(Iterations, NonSymmetric) {
  const std::vector<Entry> entries = Problem(0.5);
  const CsrMatrix<double> a = Csr<double>(kOrder, kOrder, entries);
  const SparseOperator<double> op =
      Made(MakeSparseOperator<double>(a), "operator");
  const auto jacobi = Made(MakeJacobi<double>(a), "jacobi");
  const auto block =
      Made(MakeBlockJacobi<double>(a, BlockJacobiOptions{kSide}), "block");
  const auto ssor1 = Made(MakeSsor<double>(a, SsorOptions<double>{1.0}), "1");
  const auto ilu0 = Made(MakeIlu0<double>(a), "ilu0");
  const auto ilut =
      Made(MakeIlut<double>(a, IlutOptions<double>{1e-2, 5}), "ilut");
  const auto spai = Made(MakeSparseApproximateInverse<double>(a), "spai");
  const KrylovMethod gmres = KrylovMethod::kGmres;
  std::vector<Measured> runs;
  runs.push_back(
      Solve("P2 GMRES(30) none", entries, op, gmres, nullptr, false));
  runs.push_back(
      Solve("P2 GMRES(30) jacobi", entries, op, gmres, &jacobi, false));
  runs.push_back(
      Solve("P2 GMRES(30) block_jacobi", entries, op, gmres, &block, false));
  runs.push_back(
      Solve("P2 GMRES(30) ssor 1", entries, op, gmres, &ssor1, false));
  runs.push_back(Solve("P2 GMRES(30) ilu0", entries, op, gmres, &ilu0, false));
  runs.push_back(Solve("P2 GMRES(30) ilut", entries, op, gmres, &ilut, false));
  runs.push_back(Solve("P2 GMRES(30) spai", entries, op, gmres, &spai, false));
  ExpectFewer(runs);
  ExpectRecorded(runs);
}

}  // namespace
}  // namespace imce
