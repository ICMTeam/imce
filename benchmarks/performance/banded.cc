// SPDX-License-Identifier: Apache-2.0
// The `banded` family: SolveBanded of foundation.linalg.banded.
#include "imce/foundation/linalg/banded.h"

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

// The bandwidths: kl = ku = 4.
constexpr index_t kLower = 4;
constexpr index_t kUpper = 4;
// Rows of the band storage per column.
constexpr index_t kBandRows = kLower + kUpper + 1;

// a_ij inside the band: 20 on the diagonal, integers in [-2, 2] off it, so
// the 8 off-diagonal entries of a row or a column sum to at most 16 in
// magnitude: strictly diagonally dominant by rows and columns, margin 4.
[[nodiscard]] double MatrixAt(index_t i, index_t j) noexcept {
  if (i == j) {
    return 20.0;
  }
  return static_cast<double>((((7 * i) + (3 * j)) % 5) - 2);
}
// The exact solution: integers in [-3, 3], so b = A x_exact is exact.
[[nodiscard]] double SolutionAt(index_t i) noexcept {
  return static_cast<double>((i % 7) - 3);
}
constexpr double kLargestSolution = 3.0;

// Bound on max_i |x_i - x_exact_i|. Diagonal dominance by columns means
// partial pivoting interchanges no rows and the growth is at most 2, so
// banded LU has a backward error |dA| <= gamma_{3(kl+ku+1)} |L||U| with
// || |L||U| ||_inf <= about 2 ||A||_inf = 72 (Higham, chapter 9: the
// constants depend on the bandwidth, not on n). With
// ||A^-1||_inf <= 1/4 (margin 4) the forward error is at most about
// (1/4) * 27 u * 72 * max|x| = 486 u max|x| = 243 eps max|x|; 1024 eps
// max|x| leaves a factor of 4.
constexpr double kTolerance =
    1024.0 * std::numeric_limits<double>::epsilon() * kLargestSolution;

// Factors and solves A x = b; Run copies b into the solution vector first
// (the solve overwrites its right-hand side), so the copy is part of the
// timed work. The band is only read; the factor goes to the workspace.
class BandedCase final : public BenchmarkCase {
 public:
  [[nodiscard]] std::string_view family() const noexcept override {
    return "banded";
  }
  [[nodiscard]] std::string_view name() const noexcept override {
    return "solve";
  }
  [[nodiscard]] Status Prepare(BenchmarkSize size) noexcept override {
    n_ = SizeFor(size, index_t{1} << 10, index_t{1} << 18);
    Status allocated = AllocateHost(band_, kBandRows * n_);
    if (allocated.ok()) {
      allocated = AllocateHost(rhs_, n_);
    }
    if (allocated.ok()) {
      allocated = AllocateHost(x_, n_);
    }
    if (allocated.ok()) {
      allocated = AllocateHost(work_, ((2 * kLower) + kUpper + 1) * n_);
    }
    if (!allocated.ok()) {
      return allocated;
    }
    // Band storage: a_ij is element (ku + i - j) + j (kl + ku + 1); the
    // positions outside the matrix are set to 0 and not read.
    const ArrayView<double, 1> band = band_.view();
    const ArrayView<double, 1> rhs = rhs_.view();
    if (band.data() == nullptr || rhs.data() == nullptr) {
      return NoStorage("the band or b has no storage");
    }
    for (index_t j = 0; j < n_; ++j) {
      for (index_t r = 0; r < kBandRows; ++r) {
        const index_t i = j + r - kUpper;
        band((j * kBandRows) + r) = i >= 0 && i < n_ ? MatrixAt(i, j) : 0.0;
      }
    }
    for (index_t i = 0; i < n_; ++i) {
      double b = 0.0;
      const index_t first = std::max(index_t{0}, i - kLower);
      const index_t last = std::min(n_ - 1, i + kUpper);
      for (index_t j = first; j <= last; ++j) {
        b += MatrixAt(i, j) * SolutionAt(j);
      }
      rhs(i) = b;
    }
    return Status::Ok();
  }
  [[nodiscard]] std::string Problem() const override {
    return "n=" + std::to_string(n_) + ",kl=4,ku=4";
  }
  [[nodiscard]] Status Run() noexcept override {
    const double* rhs = rhs_.view().data();
    double* x = x_.view().data();
    if (rhs == nullptr || x == nullptr) {
      return NoStorage("b or x has no storage");
    }
    std::copy(rhs, rhs + n_, x);
    return SolveBanded(kLower, kUpper, band_.view(), x_.view(), work_.view());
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
            "1024 eps max|x_exact|");
      }
    }
    return Status::Ok();
  }

 private:
  index_t n_ = 0;
  Array<double, 1> band_;
  Array<double, 1> rhs_;
  Array<double, 1> x_;
  Array<double, 1> work_;
};

}  // namespace

void AddBandedCases(BenchmarkCases& cases) {
  cases.push_back(std::make_unique<BandedCase>());
}

}  // namespace imce
