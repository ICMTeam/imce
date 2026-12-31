// SPDX-License-Identifier: Apache-2.0
// The `sparse` family: SparseMv of foundation.sparse.
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "cases.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/metering/profile/benchmark.h"
#include "imce/foundation/runtime/parallel.h"
#include "imce/foundation/sparse/sparse_blas.h"
#include "imce/foundation/sparse/sparse_formats.h"

namespace imce {
namespace {

using internal_benchmarks_cases::AllocateHost;
using internal_benchmarks_cases::Mismatch;
using internal_benchmarks_cases::NoStorage;
using internal_benchmarks_cases::SizeFor;

// The vector x on the g x g grid, row-major (k = r g + c): small integers,
// so every product and partial sum of A x is an integer below 2^53 and
// exact in any order.
[[nodiscard]] double VectorAt(index_t k) noexcept {
  return static_cast<double>((k % 9) - 4);
}

// The 5-point Laplacian with Dirichlet boundary on a g x g grid as CSR:
// 4 on the diagonal, -1 for each grid neighbour, columns increasing.
[[nodiscard]] Result<CsrMatrix<double>> Laplacian(index_t g) noexcept {
  const index_t n = g * g;
  const index_t entries = (5 * n) - (4 * g);
  Array<index_t, 1> offsets;
  Array<index_t, 1> columns;
  Array<double, 1> values;
  Status allocated = AllocateHost(offsets, n + 1);
  if (allocated.ok()) {
    allocated = AllocateHost(columns, entries);
  }
  if (allocated.ok()) {
    allocated = AllocateHost(values, entries);
  }
  if (!allocated.ok()) {
    return allocated;
  }
  const ArrayView<index_t, 1> offset = offsets.view();
  const ArrayView<index_t, 1> column_of = columns.view();
  const ArrayView<double, 1> value_of = values.view();
  if (offset.data() == nullptr || column_of.data() == nullptr ||
      value_of.data() == nullptr) {
    return NoStorage("the CSR arrays have no storage");
  }
  index_t next = 0;
  auto add = [&](index_t column, double value) {
    column_of(next) = column;
    value_of(next) = value;
    ++next;
  };
  for (index_t k = 0; k < n; ++k) {
    offset(k) = next;
    const index_t r = k / g;
    const index_t c = k % g;
    if (r > 0) {
      add(k - g, -1.0);
    }
    if (c > 0) {
      add(k - 1, -1.0);
    }
    add(k, 4.0);
    if (c + 1 < g) {
      add(k + 1, -1.0);
    }
    if (r + 1 < g) {
      add(k + g, -1.0);
    }
  }
  offset(n) = next;
  return MakeCsr<double>(n, n, offsets, columns, values);
}

// y <- A x (beta = 0) for the 5-point Laplacian; Check applies the stencil
// on the grid with a naive loop (not through the CSR arrays) and compares
// for equality (exact, see above).
class SpmvCase final : public BenchmarkCase {
 public:
  [[nodiscard]] std::string_view family() const noexcept override {
    return "sparse";
  }
  [[nodiscard]] std::string_view name() const noexcept override {
    return "csr_mv";
  }
  [[nodiscard]] Status Prepare(BenchmarkSize size) noexcept override {
    g_ = SizeFor(size, 32, 512);
    const index_t n = g_ * g_;
    Result<CsrMatrix<double>> matrix = Laplacian(g_);
    if (!matrix.ok()) {
      return matrix.status();
    }
    a_ = std::move(matrix).value();
    Status allocated = AllocateHost(x_, n);
    if (allocated.ok()) {
      allocated = AllocateHost(y_, n);
    }
    if (!allocated.ok()) {
      return allocated;
    }
    const ArrayView<double, 1> x = x_.view();
    const ArrayView<double, 1> y = y_.view();
    if (x.data() == nullptr || y.data() == nullptr) {
      return NoStorage("x or y has no storage");
    }
    for (index_t k = 0; k < n; ++k) {
      x(k) = VectorAt(k);
      y(k) = 0.0;
    }
    return Status::Ok();
  }
  [[nodiscard]] std::string Problem() const override {
    return "grid=" + std::to_string(g_) + "x" + std::to_string(g_);
  }
  [[nodiscard]] Status Run() noexcept override {
    const Launched launched =
        SparseMv<double>(1.0, a_, x_.view(), 0.0, y_.view());
    return launched.status();
  }
  [[nodiscard]] Status Check() noexcept override {
    const ArrayView<double, 1> y = y_.view();
    if (y.data() == nullptr) {
      return Mismatch("y has no storage");
    }
    for (index_t r = 0; r < g_; ++r) {
      for (index_t c = 0; c < g_; ++c) {
        const index_t k = (r * g_) + c;
        double expected = 4.0 * VectorAt(k);
        expected -= r > 0 ? VectorAt(k - g_) : 0.0;
        expected -= c > 0 ? VectorAt(k - 1) : 0.0;
        expected -= c + 1 < g_ ? VectorAt(k + 1) : 0.0;
        expected -= r + 1 < g_ ? VectorAt(k + g_) : 0.0;
        if (y(k) != expected) {
          return Mismatch("an element of A x differs from the stencil");
        }
      }
    }
    return Status::Ok();
  }

 private:
  index_t g_ = 0;
  CsrMatrix<double> a_;
  Array<double, 1> x_;
  Array<double, 1> y_;
};

}  // namespace

void AddSparseCases(BenchmarkCases& cases) {
  cases.push_back(std::make_unique<SpmvCase>());
}

}  // namespace imce
