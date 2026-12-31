// SPDX-License-Identifier: Apache-2.0
// The `blas2` family: Gemv of foundation.linalg.blas23.
#include "imce/foundation/linalg/blas2.h"

#include <memory>
#include <string>
#include <string_view>

#include "cases.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/metering/profile/benchmark.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce {
namespace {

using internal_benchmarks_cases::AllocateHost;
using internal_benchmarks_cases::Mismatch;
using internal_benchmarks_cases::NoStorage;
using internal_benchmarks_cases::SizeFor;

// The elements of A and x: small integers, so every product and partial
// sum of A x is an integer below 2^53 and exact in any order.
[[nodiscard]] double MatrixAt(index_t i, index_t j) noexcept {
  return static_cast<double>(((i + (2 * j)) % 7) - 3);
}
[[nodiscard]] double VectorAt(index_t j) noexcept {
  return static_cast<double>((j % 5) - 2);
}

// y <- A x (beta = 0) for a square A; Check compares with a naive loop for
// equality (exact, see above).
class GemvCase final : public BenchmarkCase {
 public:
  [[nodiscard]] std::string_view family() const noexcept override {
    return "blas2";
  }
  [[nodiscard]] std::string_view name() const noexcept override {
    return "gemv";
  }
  [[nodiscard]] Status Prepare(BenchmarkSize size) noexcept override {
    n_ = SizeFor(size, 64, 2048);
    Status allocated = AllocateHost(a_, n_, n_);
    if (allocated.ok()) {
      allocated = AllocateHost(x_, n_);
    }
    if (allocated.ok()) {
      allocated = AllocateHost(y_, n_);
    }
    if (!allocated.ok()) {
      return allocated;
    }
    const ArrayView<double, 2> a = a_.view();
    const ArrayView<double, 1> x = x_.view();
    const ArrayView<double, 1> y = y_.view();
    if (a.data() == nullptr || x.data() == nullptr || y.data() == nullptr) {
      return NoStorage("A, x or y has no storage");
    }
    for (index_t j = 0; j < n_; ++j) {
      x(j) = VectorAt(j);
      y(j) = 0.0;
      for (index_t i = 0; i < n_; ++i) {
        a(i, j) = MatrixAt(i, j);
      }
    }
    return Status::Ok();
  }
  [[nodiscard]] std::string Problem() const override {
    return "n=" + std::to_string(n_);
  }
  [[nodiscard]] Status Run() noexcept override {
    const Launched launched =
        Gemv(Transpose::kNo, 1.0, a_.view(), x_.view(), 0.0, y_.view());
    return launched.status();
  }
  [[nodiscard]] Status Check() noexcept override {
    const ArrayView<double, 1> y = y_.view();
    if (y.data() == nullptr) {
      return Mismatch("y has no storage");
    }
    for (index_t i = 0; i < n_; ++i) {
      double expected = 0.0;
      for (index_t j = 0; j < n_; ++j) {
        expected += MatrixAt(i, j) * VectorAt(j);
      }
      if (y(i) != expected) {
        return Mismatch("an element of A x differs from a naive loop");
      }
    }
    return Status::Ok();
  }

 private:
  index_t n_ = 0;
  Array<double, 2> a_;
  Array<double, 1> x_;
  Array<double, 1> y_;
};

}  // namespace

void AddBlas2Cases(BenchmarkCases& cases) {
  cases.push_back(std::make_unique<GemvCase>());
}

}  // namespace imce
