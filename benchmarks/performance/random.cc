// SPDX-License-Identifier: Apache-2.0
// The `random` family: FillUniform of foundation.random.
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "cases.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/metering/profile/benchmark.h"
#include "imce/foundation/random/engines.h"
#include "imce/foundation/random/fill.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce {
namespace {

using internal_benchmarks_cases::AllocateHost;
using internal_benchmarks_cases::Mismatch;
using internal_benchmarks_cases::SizeFor;

// The bound on |mean - 1/2| in standard deviations of the mean of n
// independent uniforms on [0, 1), sqrt(1 / (12 n)): a correct generator
// exceeds 6 with probability below 2e-9 (normal approximation).
constexpr double kDeviations = 6.0;

// Fills an array with uniform doubles from Philox4x32 with a fixed seed.
// Check tests properties that do not come from the generator: every value
// is in [0, 1) and the sample mean is within kDeviations standard
// deviations of 1/2.
class UniformCase final : public BenchmarkCase {
 public:
  [[nodiscard]] std::string_view family() const noexcept override {
    return "random";
  }
  [[nodiscard]] std::string_view name() const noexcept override {
    return "uniform";
  }
  [[nodiscard]] Status Prepare(BenchmarkSize size) noexcept override {
    n_ = SizeFor(size, index_t{1} << 12, index_t{1} << 22);
    return AllocateHost(out_, n_);
  }
  [[nodiscard]] std::string Problem() const override {
    return "n=" + std::to_string(n_);
  }
  [[nodiscard]] Status Run() noexcept override {
    const Philox4x32 engine(kSeed);
    const Launched launched = FillUniform<double>(engine, out_.view());
    return launched.status();
  }
  [[nodiscard]] Status Check() noexcept override {
    const ArrayView<double, 1> out = out_.view();
    if (out.data() == nullptr) {
      return Mismatch("the output has no storage");
    }
    double sum = 0.0;
    for (index_t i = 0; i < n_; ++i) {
      const double u = out(i);
      // Written so that NaN fails.
      const bool inside = u >= 0.0 && u < 1.0;
      if (!inside) {
        return Mismatch("a value is outside [0, 1)");
      }
      sum += u;
    }
    const double n = static_cast<double>(n_);
    const double bound = kDeviations * std::sqrt(1.0 / (12.0 * n));
    if (!(std::abs((sum / n) - 0.5) <= bound)) {
      return Mismatch(
          "the sample mean is more than 6 standard deviations "
          "from 1/2");
    }
    return Status::Ok();
  }

 private:
  static constexpr std::uint64_t kSeed = 20261231;
  index_t n_ = 0;
  Array<double, 1> out_;
};

}  // namespace

void AddRandomCases(BenchmarkCases& cases) {
  cases.push_back(std::make_unique<UniformCase>());
}

}  // namespace imce
