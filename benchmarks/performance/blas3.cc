// SPDX-License-Identifier: Apache-2.0
// The `blas3` family: Gemm of foundation.linalg.blas23.
#include "imce/foundation/linalg/blas3.h"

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

// The elements of A and B: small integers, so every product and partial
// sum of A B is an integer below 2^53 and exact in any order.
[[nodiscard]] double LeftAt(index_t i, index_t j) noexcept {
  return static_cast<double>(((i + (2 * j)) % 5) - 2);
}
[[nodiscard]] double RightAt(index_t i, index_t j) noexcept {
  return static_cast<double>((((2 * i) + j) % 3) - 1);
}

// C <- A B (beta = 0) for square matrices; Check compares with a naive
// triple loop for equality (exact, see above).
class GemmCase final : public BenchmarkCase {
 public:
  [[nodiscard]] std::string_view family() const noexcept override {
    return "blas3";
  }
  [[nodiscard]] std::string_view name() const noexcept override {
    return "gemm";
  }
  [[nodiscard]] Status Prepare(BenchmarkSize size) noexcept override {
    n_ = SizeFor(size, 32, 256);
    Status allocated = AllocateHost(a_, n_, n_);
    if (allocated.ok()) {
      allocated = AllocateHost(b_, n_, n_);
    }
    if (allocated.ok()) {
      allocated = AllocateHost(c_, n_, n_);
    }
    if (!allocated.ok()) {
      return allocated;
    }
    const ArrayView<double, 2> a = a_.view();
    const ArrayView<double, 2> b = b_.view();
    const ArrayView<double, 2> c = c_.view();
    if (a.data() == nullptr || b.data() == nullptr || c.data() == nullptr) {
      return NoStorage("A, B or C has no storage");
    }
    for (index_t j = 0; j < n_; ++j) {
      for (index_t i = 0; i < n_; ++i) {
        a(i, j) = LeftAt(i, j);
        b(i, j) = RightAt(i, j);
        c(i, j) = 0.0;
      }
    }
    return Status::Ok();
  }
  [[nodiscard]] std::string Problem() const override {
    return "n=" + std::to_string(n_);
  }
  [[nodiscard]] Status Run() noexcept override {
    const Launched launched = Gemm(Transpose::kNo, Transpose::kNo, 1.0,
                                   a_.view(), b_.view(), 0.0, c_.view());
    return launched.status();
  }
  [[nodiscard]] Status Check() noexcept override {
    const ArrayView<double, 2> c = c_.view();
    if (c.data() == nullptr) {
      return Mismatch("C has no storage");
    }
    for (index_t j = 0; j < n_; ++j) {
      for (index_t i = 0; i < n_; ++i) {
        double expected = 0.0;
        for (index_t l = 0; l < n_; ++l) {
          expected += LeftAt(i, l) * RightAt(l, j);
        }
        if (c(i, j) != expected) {
          return Mismatch("an element of A B differs from a naive loop");
        }
      }
    }
    return Status::Ok();
  }

 private:
  index_t n_ = 0;
  Array<double, 2> a_;
  Array<double, 2> b_;
  Array<double, 2> c_;
};

}  // namespace

void AddBlas3Cases(BenchmarkCases& cases) {
  cases.push_back(std::make_unique<GemmCase>());
}

}  // namespace imce
