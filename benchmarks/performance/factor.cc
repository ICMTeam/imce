// SPDX-License-Identifier: Apache-2.0
// The `factor` family: LuFactor and LuSolve of foundation.linalg.factor.
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <string_view>

#include "cases.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/dense_factor.h"
#include "imce/foundation/metering/profile/benchmark.h"

namespace imce {
namespace {

using internal_benchmarks_cases::AllocateHost;
using internal_benchmarks_cases::Mismatch;
using internal_benchmarks_cases::NoStorage;
using internal_benchmarks_cases::SizeFor;

// A = D + E with off-diagonal integers e_ij in [-2, 2] and d_ii = 4 n:
// strictly diagonally dominant by rows and by columns with margin >= 2 n.
[[nodiscard]] double MatrixAt(index_t i, index_t j, index_t n) noexcept {
  if (i == j) {
    return 4.0 * static_cast<double>(n);
  }
  return static_cast<double>((((7 * i) + (3 * j)) % 5) - 2);
}
// The exact solution: integers in [-3, 3], so b = A x_exact is exact.
[[nodiscard]] double SolutionAt(index_t i) noexcept {
  return static_cast<double>((i % 7) - 3);
}
constexpr double kLargestSolution = 3.0;

// Bound on max_i |x_i - x_exact_i| divided by n^2 eps max|x_exact|. LuSolve
// satisfies ||b - A x||_F <= 2 gamma_{3n} || |L||U| ||_F ||x||_F
// (dense_factor.h). Diagonal dominance by columns means no interchanges
// and growth <= 2, so || |L||U| ||_F is at most a few ||A||_F ~ 4 n^1.5;
// ||x||_F <= 3 n^0.5; sigma_min(A) >= min_i(a_ii - (R_i + C_i) / 2) >= 2 n
// (Johnson's bound, R_i and C_i the off-diagonal row and column sums). Together
// the error is at most about 2 * 3 n u * 4 n^1.5 * 3 n^0.5 / (2 n) / 3 = 12 n^2
// u = 6 n^2 eps relative to max|x_exact|; 32 leaves a factor of 5 for "a few".
constexpr double kToleranceFactor = 32.0;

// Factors a copy of A and solves with a copy of b: Run copies the pristine
// A and b into the work arrays first (LU is in place), so the copies are
// part of the timed work.
class LuCase final : public BenchmarkCase {
 public:
  [[nodiscard]] std::string_view family() const noexcept override {
    return "factor";
  }
  [[nodiscard]] std::string_view name() const noexcept override { return "lu"; }
  [[nodiscard]] Status Prepare(BenchmarkSize size) noexcept override {
    n_ = SizeFor(size, 32, 256);
    Status allocated = AllocateHost(a_, n_, n_);
    if (allocated.ok()) {
      allocated = AllocateHost(lu_, n_, n_);
    }
    if (allocated.ok()) {
      allocated = AllocateHost(b_, n_, index_t{1});
    }
    if (allocated.ok()) {
      allocated = AllocateHost(x_, n_, index_t{1});
    }
    if (allocated.ok()) {
      allocated = AllocateHost(pivots_, n_);
    }
    if (!allocated.ok()) {
      return allocated;
    }
    const ArrayView<double, 2> a = a_.view();
    const ArrayView<double, 2> rhs = b_.view();
    if (a.data() == nullptr || rhs.data() == nullptr) {
      return NoStorage("A or b has no storage");
    }
    for (index_t i = 0; i < n_; ++i) {
      double b = 0.0;
      for (index_t j = 0; j < n_; ++j) {
        a(i, j) = MatrixAt(i, j, n_);
        b += MatrixAt(i, j, n_) * SolutionAt(j);
      }
      rhs(i, 0) = b;
    }
    return Status::Ok();
  }
  [[nodiscard]] std::string Problem() const override {
    return "n=" + std::to_string(n_);
  }
  [[nodiscard]] Status Run() noexcept override {
    const double* a = a_.view().data();
    double* lu = lu_.view().data();
    const double* b = b_.view().data();
    double* x = x_.view().data();
    if (a == nullptr || lu == nullptr || b == nullptr || x == nullptr) {
      return NoStorage("A, LU, b or x has no storage");
    }
    std::copy(a, a + (n_ * n_), lu);
    std::copy(b, b + n_, x);
    Status status = LuFactor<double>(lu_.view(), pivots_.view());
    if (!status.ok()) {
      return status;
    }
    return LuSolve<double>(lu_.view(), pivots_.view(), x_.view());
  }
  [[nodiscard]] Status Check() noexcept override {
    const double n = static_cast<double>(n_);
    const double tolerance = kToleranceFactor * n * n *
                             std::numeric_limits<double>::epsilon() *
                             kLargestSolution;
    const ArrayView<double, 2> x = x_.view();
    if (x.data() == nullptr) {
      return Mismatch("x has no storage");
    }
    for (index_t i = 0; i < n_; ++i) {
      // Negated so that NaN fails.
      if (!(std::abs(x(i, 0) - SolutionAt(i)) <= tolerance)) {
        return Mismatch(
            "the solution differs from x_exact by more than "
            "32 n^2 eps max|x_exact|");
      }
    }
    return Status::Ok();
  }

 private:
  index_t n_ = 0;
  Array<double, 2> a_;
  Array<double, 2> lu_;
  Array<double, 2> b_;
  Array<double, 2> x_;
  Array<index_t, 1> pivots_;
};

}  // namespace

void AddFactorCases(BenchmarkCases& cases) {
  cases.push_back(std::make_unique<LuCase>());
}

}  // namespace imce
