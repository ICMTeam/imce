// SPDX-License-Identifier: Apache-2.0
// The `fft` family: Fft of foundation.fft.
#include "imce/foundation/fft/fft.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <numbers>
#include <string>
#include <string_view>

#include "cases.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/metering/profile/benchmark.h"

namespace imce {
namespace {

using internal_benchmarks_cases::AllocateHost;
using internal_benchmarks_cases::Mismatch;
using internal_benchmarks_cases::NoStorage;
using internal_benchmarks_cases::SizeFor;

// The frequency of the input x_j = exp(2 pi i k0 j / n), whose exact
// forward transform is n at bin k0 and 0 elsewhere.
constexpr index_t kFrequency = 5;

// The bound on |X_k - X_exact_k| divided by n eps. The input is rounded:
// cos and sin of the reduced angle 2 pi m / n, m = k0 j mod n < n, are
// within a few eps of exact, so each bin moves by at most about 4 n eps.
// The FFT is backward stable with an error of order log2(n) u ||X||_2
// (Higham, section 24.1), and ||X||_2 = n. Together about
// n eps (4 + log2 n); the bound below doubles both terms.
[[nodiscard]] double Tolerance(index_t n) noexcept {
  const double log2n =
      static_cast<double>(std::bit_width(static_cast<std::uint64_t>(n)) - 1);
  return static_cast<double>(n) * (8.0 + (2.0 * log2n)) *
         std::numeric_limits<double>::epsilon();
}

// The forward transform of a single complex exponential; Check compares
// every bin with the exact transform.
class ComplexForwardCase final : public BenchmarkCase {
 public:
  [[nodiscard]] std::string_view family() const noexcept override {
    return "fft";
  }
  [[nodiscard]] std::string_view name() const noexcept override {
    return "complex_forward";
  }
  [[nodiscard]] Status Prepare(BenchmarkSize size) noexcept override {
    n_ = SizeFor(size, index_t{1} << 8, index_t{1} << 16);
    Status allocated = AllocateHost(in_, n_);
    if (allocated.ok()) {
      allocated = AllocateHost(out_, n_);
    }
    if (!allocated.ok()) {
      return allocated;
    }
    const ArrayView<Complex<double>, 1> in = in_.view();
    if (in.data() == nullptr) {
      return NoStorage("the input has no storage");
    }
    const double n = static_cast<double>(n_);
    for (index_t j = 0; j < n_; ++j) {
      const double m = static_cast<double>((kFrequency * j) % n_);
      const double angle = 2.0 * std::numbers::pi * m / n;
      in(j) = Complex<double>(std::cos(angle), std::sin(angle));
    }
    return Status::Ok();
  }
  [[nodiscard]] std::string Problem() const override {
    return "n=" + std::to_string(n_);
  }
  [[nodiscard]] Status Run() noexcept override {
    return Fft<double, 1>(FftDirection::kForward, in_.view(), out_.view());
  }
  [[nodiscard]] Status Check() noexcept override {
    const double tolerance = Tolerance(n_);
    const ArrayView<Complex<double>, 1> out = out_.view();
    if (out.data() == nullptr) {
      return Mismatch("the output has no storage");
    }
    for (index_t k = 0; k < n_; ++k) {
      const double exact = k == kFrequency ? static_cast<double>(n_) : 0.0;
      const Complex<double> got = out(k);
      const double error = std::hypot(got.real() - exact, got.imag());
      // Negated so that NaN fails.
      if (!(error <= tolerance)) {
        return Mismatch(
            "a bin differs from the exact transform by more "
            "than n eps (8 + 2 log2 n)");
      }
    }
    return Status::Ok();
  }

 private:
  index_t n_ = 0;
  Array<Complex<double>, 1> in_;
  Array<Complex<double>, 1> out_;
};

}  // namespace

void AddFftCases(BenchmarkCases& cases) {
  cases.push_back(std::make_unique<ComplexForwardCase>());
}

}  // namespace imce
