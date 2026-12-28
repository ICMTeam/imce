// SPDX-License-Identifier: Apache-2.0
// Helpers shared by direct_solve.cc and sparse_direct.cc (not installed):
// views over std::vector storage, the singular threshold, and the memory
// overlap test of two views.
#ifndef IMCE_KERNELS_ALGEBRA_DIRECT_SRC_DIRECT_COMMON_H_
#define IMCE_KERNELS_ALGEBRA_DIRECT_SRC_DIRECT_COMMON_H_

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce::internal_direct {

/// The unit roundoff u of double (epsilon / 2).
inline constexpr double kUnitRoundoff =
    std::numeric_limits<double>::epsilon() / 2.0;

/// The singular threshold n u s of dense_factor.h.
[[nodiscard]] inline double SingularThreshold(index_t n,
                                              double largest) noexcept {
  return static_cast<double>(n) * kUnitRoundoff * largest;
}

/// A column-major rows x cols view of `data` (at least rows * cols
/// elements), in host memory. The storage is the caller's.
template <class T>
[[nodiscard]] ArrayView<T, 2> HostMatrix(T* data, index_t rows,
                                         index_t cols) noexcept {
  // Extents of an allocated vector always fit; the layout is left.
  const Extents<2> extents = *MakeExtents(rows, cols);
  const Layout<2> layout = *MakeLayout(extents, LayoutLeft{});
  return *MakeArrayView(View<T>(data, rows * cols, MemorySpace::kHost), layout);
}

/// A contiguous view of `size` elements of `data`, in host memory.
template <class T>
[[nodiscard]] ArrayView<T, 1> HostVector(T* data, index_t size) noexcept {
  const Extents<1> extents = *MakeExtents(size);
  const Layout<1> layout = *MakeLayout(extents, LayoutLeft{});
  return *MakeArrayView(View<T>(data, size, MemorySpace::kHost), layout);
}

/// The lowest and one past the highest address a view of doubles touches,
/// as integers; equal for a view without elements.
struct AddressRange {
  std::uintptr_t begin = 0;
  std::uintptr_t end = 0;
};

[[nodiscard]] inline AddressRange RangeOf(const double* first,
                                          const double* last) noexcept {
  const auto a = reinterpret_cast<std::uintptr_t>(first);
  const auto b = reinterpret_cast<std::uintptr_t>(last);
  return {std::min(a, b), std::max(a, b) + sizeof(double)};
}

/// The address range of a rank-2 view (its four corners bound it).
[[nodiscard]] inline AddressRange RangeOf(
    const ReadOnlyArrayView<double, 2>& v) noexcept {
  const index_t m = v.extent(0);
  const index_t n = v.extent(1);
  if (m == 0 || n == 0) {
    return {};
  }
  const AddressRange a = RangeOf(&v(0, 0), &v(m - 1, n - 1));
  const AddressRange b = RangeOf(&v(m - 1, 0), &v(0, n - 1));
  return {std::min(a.begin, b.begin), std::max(a.end, b.end)};
}

/// The address range of a rank-1 view.
[[nodiscard]] inline AddressRange RangeOf(
    const ReadOnlyArrayView<double, 1>& v) noexcept {
  const index_t n = v.extent(0);
  if (n == 0) {
    return {};
  }
  return RangeOf(&v(0), &v(n - 1));
}

/// Whether two address ranges share an address.
[[nodiscard]] inline bool Intersect(const AddressRange& a,
                                    const AddressRange& b) noexcept {
  return a.begin < a.end && b.begin < b.end && a.begin < b.end &&
         b.begin < a.end;
}

/// The steps of iterative refinement after the first solve.
inline constexpr int kRefinementSteps = 3;

/// The accepted normwise backward error 8 (n + 1) u of a square solve.
[[nodiscard]] inline double BackwardErrorTolerance(index_t n) noexcept {
  return 8.0 * static_cast<double>(n + 1) * kUnitRoundoff;
}

/// The outcome of SolveRefined().
struct Refined {
  Status status;         // a failure of the solver itself
  bool finite = true;    // every element of the solution is finite
  bool accepted = true;  // the backward error is at most the tolerance
};

/// ||b - A x||_inf / (||A||_inf ||x||_inf + ||b||_inf) with r = b - A x
/// (0 when r = 0), all evaluated in double.
[[nodiscard]] inline double BackwardError(const std::vector<double>& b,
                                          const std::vector<double>& ax,
                                          const std::vector<double>& x,
                                          double norm,
                                          std::vector<double>& r) noexcept {
  double rn = 0.0;
  double xn = 0.0;
  double bn = 0.0;
  for (std::size_t i = 0; i < b.size(); ++i) {
    r[i] = b[i] - ax[i];
    rn = std::max(rn, std::fabs(r[i]));
    bn = std::max(bn, std::fabs(b[i]));
  }
  for (const double v : x) {
    xn = std::max(xn, std::fabs(v));
  }
  return rn == 0.0 ? 0.0 : rn / ((norm * xn) + bn);
}

/// Solves A x = b for a square A of order n with `solve` (in place on a
/// vector of at least n elements), then, while the backward error of the
/// file exceeds BackwardErrorTolerance(n), refines up to kRefinementSteps
/// times: x <- x + d with A d = b - A x. `product` sets ax = A x.
template <class Solve, class Product>
Refined SolveRefined(const std::vector<double>& b, std::vector<double>& x,
                     std::vector<double>& work, double norm, Solve solve,
                     Product product) {
  Refined out;
  const std::size_t n = b.size();
  std::copy(b.begin(), b.end(), work.begin());
  out.status = solve(work);
  std::copy(work.begin(), work.begin() + static_cast<std::ptrdiff_t>(n),
            x.begin());
  std::vector<double> ax(n, 0.0);
  std::vector<double> r(n, 0.0);
  const double tolerance = BackwardErrorTolerance(static_cast<index_t>(n));
  for (int step = 0; out.status.ok(); ++step) {
    out.finite = std::all_of(x.begin(), x.end(),
                             [](double v) { return std::isfinite(v); });
    if (!out.finite) {
      return out;
    }
    product(x, ax);
    if (BackwardError(b, ax, x, norm, r) <= tolerance) {
      out.accepted = true;
      return out;
    }
    out.accepted = false;
    if (step == kRefinementSteps) {
      return out;
    }
    std::copy(r.begin(), r.end(), work.begin());
    out.status = solve(work);
    for (std::size_t i = 0; i < n; ++i) {
      x[i] += work[i];
    }
  }
  return out;
}

}  // namespace imce::internal_direct

#endif  // IMCE_KERNELS_ALGEBRA_DIRECT_SRC_DIRECT_COMMON_H_
