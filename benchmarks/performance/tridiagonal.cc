// SPDX-License-Identifier: Apache-2.0
// The `tridiagonal` family: SolveTridiagonal of foundation.linalg.
#include "imce/foundation/linalg/tridiagonal.h"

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
#include "imce/foundation/metering/profile/benchmark.h"

namespace imce {
namespace {

using internal_benchmarks_cases::AllocateHost;
using internal_benchmarks_cases::Mismatch;
using internal_benchmarks_cases::NoStorage;
using internal_benchmarks_cases::SizeFor;

// The exact solution: integers in [-3, 3].
[[nodiscard]] double SolutionAt(index_t i) noexcept {
  return static_cast<double>((i % 7) - 3);
}
constexpr double kLargestSolution = 3.0;

// Bound on max_i |x_i - x_exact_i| for A = tridiag(-1, 4, -1). The
// right-hand side b = A x_exact is formed exactly (integers). A is
// strictly diagonally dominant by rows with margin 2, so the Thomas
// algorithm is backward stable with a backward error of a few u |A| per
// row, and cond_inf(A) <= ||A||_inf ||A^-1||_inf <= 6 * (1/2) = 3: the
// forward error is of order 3 * 4 u * max|x| = 6 eps max|x|. 64 eps
// max|x| leaves a factor of 10 for the constants of the backward error.
constexpr double kTolerance =
    64.0 * std::numeric_limits<double>::epsilon() * kLargestSolution;

// Solves A x = b; Run copies b into the solution vector first (the solve
// overwrites its right-hand side), so the copy is part of the timed work.
class TridiagonalCase final : public BenchmarkCase {
 public:
  [[nodiscard]] std::string_view family() const noexcept override {
    return "tridiagonal";
  }
  [[nodiscard]] std::string_view name() const noexcept override {
    return "solve";
  }
  [[nodiscard]] Status Prepare(BenchmarkSize size) noexcept override {
    n_ = SizeFor(size, index_t{1} << 12, index_t{1} << 20);
    Status allocated = AllocateHost(lower_, n_ - 1);
    if (allocated.ok()) {
      allocated = AllocateHost(diagonal_, n_);
    }
    if (allocated.ok()) {
      allocated = AllocateHost(rhs_, n_);
    }
    if (allocated.ok()) {
      allocated = AllocateHost(x_, n_);
    }
    if (allocated.ok()) {
      allocated = AllocateHost(work_, n_ - 1);
    }
    if (!allocated.ok()) {
      return allocated;
    }
    const ArrayView<double, 1> lower = lower_.view();
    const ArrayView<double, 1> diagonal = diagonal_.view();
    const ArrayView<double, 1> rhs = rhs_.view();
    if (lower.data() == nullptr || diagonal.data() == nullptr ||
        rhs.data() == nullptr) {
      return NoStorage("the coefficients or b have no storage");
    }
    for (index_t i = 0; i < n_; ++i) {
      diagonal(i) = 4.0;
      double b = 4.0 * SolutionAt(i);
      if (i > 0) {
        lower(i - 1) = -1.0;
        b -= SolutionAt(i - 1);
      }
      if (i + 1 < n_) {
        b -= SolutionAt(i + 1);
      }
      rhs(i) = b;
    }
    return Status::Ok();
  }
  [[nodiscard]] std::string Problem() const override {
    return "n=" + std::to_string(n_);
  }
  [[nodiscard]] Status Run() noexcept override {
    const double* rhs = rhs_.view().data();
    double* x = x_.view().data();
    if (rhs == nullptr || x == nullptr) {
      return NoStorage("b or x has no storage");
    }
    std::copy(rhs, rhs + n_, x);
    // The matrix is symmetric: the sub- and superdiagonal are one vector.
    return SolveTridiagonal(lower_.view(), diagonal_.view(), lower_.view(),
                            x_.view(), work_.view());
  }
  [[nodiscard]] Status Check() noexcept override {
    const ArrayView<double, 1> x = x_.view();
    if (x.data() == nullptr) {
      return Mismatch("x has no storage");
    }
    for (index_t i = 0; i < n_; ++i) {
      // Negated so that NaN fails.
      if (!(std::abs(x(i) - SolutionAt(i)) <= kTolerance)) {
        return Mismatch(
            "the solution differs from x_exact by more than "
            "64 eps max|x_exact|");
      }
    }
    return Status::Ok();
  }

 private:
  index_t n_ = 0;
  Array<double, 1> lower_;
  Array<double, 1> diagonal_;
  Array<double, 1> rhs_;
  Array<double, 1> x_;
  Array<double, 1> work_;
};

}  // namespace

void AddTridiagonalCases(BenchmarkCases& cases) {
  cases.push_back(std::make_unique<TridiagonalCase>());
}

}  // namespace imce
