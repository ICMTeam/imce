// SPDX-License-Identifier: Apache-2.0
// The `blas1` family: Dot and Axpy of foundation.linalg.
#include "imce/foundation/linalg/blas1.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "cases.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/metering/profile/benchmark.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce {
namespace {

using internal_benchmarks_cases::AllocateHost;
using internal_benchmarks_cases::Mismatch;
using internal_benchmarks_cases::NoStorage;
using internal_benchmarks_cases::SizeFor;

constexpr index_t kSmallLength = index_t{1} << 12;
constexpr index_t kDefaultLength = index_t{1} << 22;

// The elements of the inputs: small integers, so every product and partial
// sum below is an integer below 2^53 and exact.
[[nodiscard]] double FirstAt(index_t i) noexcept {
  return static_cast<double>((i % 5) - 2);
}
[[nodiscard]] double SecondAt(index_t i) noexcept {
  return static_cast<double>((i % 3) - 1);
}

// x^T y; Check compares with a naive loop for equality (exact, see above).
class DotCase final : public BenchmarkCase {
 public:
  [[nodiscard]] std::string_view family() const noexcept override {
    return "blas1";
  }
  [[nodiscard]] std::string_view name() const noexcept override {
    return "dot";
  }
  [[nodiscard]] Status Prepare(BenchmarkSize size) noexcept override {
    n_ = SizeFor(size, kSmallLength, kDefaultLength);
    Status allocated = AllocateHost(x_, n_);
    if (allocated.ok()) {
      allocated = AllocateHost(y_, n_);
    }
    if (!allocated.ok()) {
      return allocated;
    }
    const ArrayView<double, 1> x = x_.view();
    const ArrayView<double, 1> y = y_.view();
    if (x.data() == nullptr || y.data() == nullptr) {
      return NoStorage("x or y has no storage");
    }
    for (index_t i = 0; i < n_; ++i) {
      x(i) = FirstAt(i);
      y(i) = SecondAt(i);
    }
    return Status::Ok();
  }
  [[nodiscard]] std::string Problem() const override {
    return "n=" + std::to_string(n_);
  }
  [[nodiscard]] Status Run() noexcept override {
    const Result<double> dot = Dot(x_.view(), y_.view());
    if (!dot.ok()) {
      return dot.status();
    }
    dot_ = *dot;
    return Status::Ok();
  }
  [[nodiscard]] Status Check() noexcept override {
    double expected = 0.0;
    for (index_t i = 0; i < n_; ++i) {
      expected += FirstAt(i) * SecondAt(i);
    }
    return dot_ == expected ? Status::Ok()
                            : Mismatch(
                                  "the dot product differs from a naive "
                                  "loop");
  }

 private:
  index_t n_ = 0;
  Array<double, 1> x_;
  Array<double, 1> y_;
  double dot_ = 0.0;
};

// y <- 2 x + y, accumulating in y: after r runs y_i = y0_i + 2 r x_i. The
// case counts its runs, so Check is right after any number of them; with
// |x_i|, |y0_i| <= 2 and r below 2^40 every value is an integer below 2^53
// and exact, and Check compares for equality.
class AxpyCase final : public BenchmarkCase {
 public:
  [[nodiscard]] std::string_view family() const noexcept override {
    return "blas1";
  }
  [[nodiscard]] std::string_view name() const noexcept override {
    return "axpy";
  }
  [[nodiscard]] Status Prepare(BenchmarkSize size) noexcept override {
    n_ = SizeFor(size, kSmallLength, kDefaultLength);
    runs_ = 0;
    Status allocated = AllocateHost(x_, n_);
    if (allocated.ok()) {
      allocated = AllocateHost(y_, n_);
    }
    if (!allocated.ok()) {
      return allocated;
    }
    const ArrayView<double, 1> x = x_.view();
    const ArrayView<double, 1> y = y_.view();
    if (x.data() == nullptr || y.data() == nullptr) {
      return NoStorage("x or y has no storage");
    }
    for (index_t i = 0; i < n_; ++i) {
      x(i) = FirstAt(i);
      y(i) = SecondAt(i);
    }
    return Status::Ok();
  }
  [[nodiscard]] std::string Problem() const override {
    return "n=" + std::to_string(n_);
  }
  [[nodiscard]] Status Run() noexcept override {
    const Launched launched = Axpy(kAlpha, x_.view(), y_.view());
    if (!launched.ok()) {
      return launched.status();
    }
    ++runs_;
    return Status::Ok();
  }
  [[nodiscard]] Status Check() noexcept override {
    const double scale = kAlpha * static_cast<double>(runs_);
    const ArrayView<double, 1> y = y_.view();
    if (y.data() == nullptr) {
      return Mismatch("y has no storage");
    }
    for (index_t i = 0; i < n_; ++i) {
      if (y(i) != SecondAt(i) + (scale * FirstAt(i))) {
        return Mismatch("y differs from y0 + 2 r x");
      }
    }
    return Status::Ok();
  }

 private:
  static constexpr double kAlpha = 2.0;
  index_t n_ = 0;
  std::int64_t runs_ = 0;
  Array<double, 1> x_;
  Array<double, 1> y_;
};

}  // namespace

void AddBlas1Cases(BenchmarkCases& cases) {
  cases.push_back(std::make_unique<DotCase>());
  cases.push_back(std::make_unique<AxpyCase>());
}

}  // namespace imce
