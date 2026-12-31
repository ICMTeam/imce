// SPDX-License-Identifier: Apache-2.0
// The `reduce` family: ParallelReduce of foundation.runtime.exec2.
#include <memory>
#include <string>
#include <string_view>

#include "cases.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/metering/profile/benchmark.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/exec2/context.h"
#include "imce/foundation/runtime/exec2/execute.h"
#include "imce/foundation/runtime/exec2/range.h"
#include "imce/foundation/runtime/exec2/reducers.h"

namespace imce {
namespace {

using internal_benchmarks_cases::AllocateHost;
using internal_benchmarks_cases::Mismatch;
using internal_benchmarks_cases::NoStorage;
using internal_benchmarks_cases::SizeFor;

// The sum of x_i = i mod 8 over a rank-1 range with a serial host
// context. Every partial sum is an integer below 2^53, so the sum is exact
// in any order and Check compares it with a naive loop for equality.
class SumCase final : public BenchmarkCase {
 public:
  [[nodiscard]] std::string_view family() const noexcept override {
    return "reduce";
  }
  [[nodiscard]] std::string_view name() const noexcept override {
    return "sum";
  }
  [[nodiscard]] Status Prepare(BenchmarkSize size) noexcept override {
    n_ = SizeFor(size, index_t{1} << 12, index_t{1} << 22);
    Status allocated = AllocateHost(x_, n_);
    if (!allocated.ok()) {
      return allocated;
    }
    double* x = x_.view().data();
    if (x == nullptr) {
      return NoStorage("x has no storage");
    }
    for (index_t i = 0; i < n_; ++i) {
      x[i] = static_cast<double>(i % 8);
    }
    return Status::Ok();
  }
  [[nodiscard]] std::string Problem() const override {
    return "n=" + std::to_string(n_);
  }
  [[nodiscard]] Status Run() noexcept override {
    const View<double> x = x_.view().elements();
    if (x.data() == nullptr) {
      return NoStorage("x has no storage");
    }
    const Result<double> sum = ParallelReduce(
        ExecutionContext::Host(HostBackend::kSerial), Range<1>(n_), {x},
        SumReducer<double>{}, [=](index_t i) { return x[i]; });
    if (!sum.ok()) {
      return sum.status();
    }
    sum_ = *sum;
    return Status::Ok();
  }
  [[nodiscard]] Status Check() noexcept override {
    double expected = 0.0;
    for (index_t i = 0; i < n_; ++i) {
      expected += static_cast<double>(i % 8);
    }
    return sum_ == expected ? Status::Ok()
                            : Mismatch("the sum differs from a naive loop");
  }

 private:
  index_t n_ = 0;
  Array<double, 1> x_;
  double sum_ = 0.0;
};

}  // namespace

void AddReduceCases(BenchmarkCases& cases) {
  cases.push_back(std::make_unique<SumCase>());
}

}  // namespace imce
