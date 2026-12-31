// SPDX-License-Identifier: Apache-2.0
// The cases of the performance benchmark suite (CTX-F-PERF): one function
// per kernel family of the foundation layer appends that family's cases,
// all on the host in double precision. Each case allocates in Prepare(),
// runs the kernel in Run() and compares the result of the last Run with a
// value computed independently of the kernel in Check().
#ifndef IMCE_BENCHMARKS_PERFORMANCE_CASES_H_
#define IMCE_BENCHMARKS_PERFORMANCE_CASES_H_

#include <concepts>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/metering/profile/benchmark.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {

/// The cases of a suite, in the order they run.
using BenchmarkCases = std::vector<std::unique_ptr<BenchmarkCase>>;

// Each function appends the cases of its family; they throw only
// std::bad_alloc, which main() turns into a failure.

/// `reduce`: ParallelReduce sum over a rank-1 range, serial host context
/// (foundation/runtime/exec2, node CTX-F-EXEC-2).
void AddReduceCases(BenchmarkCases& cases);
/// `blas1`: Dot and Axpy (foundation/linalg blas1.h, node CTX-F-LINALG).
void AddBlas1Cases(BenchmarkCases& cases);
/// `blas2`: Gemv (foundation/linalg/blas23, node CTX-F-BLAS23).
void AddBlas2Cases(BenchmarkCases& cases);
/// `blas3`: Gemm (foundation/linalg/blas23, node CTX-F-BLAS23).
void AddBlas3Cases(BenchmarkCases& cases);
/// `tridiagonal`: SolveTridiagonal (foundation/linalg tridiagonal.h, node
/// CTX-F-LINALG).
void AddTridiagonalCases(BenchmarkCases& cases);
/// `banded`: SolveBanded, banded LU with partial pivoting
/// (foundation/linalg/banded, node CTX-F-BANDED).
void AddBandedCases(BenchmarkCases& cases);
/// `factor`: dense LU factorisation and solve (foundation/linalg/factor,
/// node CTX-F-FACTOR).
void AddFactorCases(BenchmarkCases& cases);
/// `sparse`: CSR matrix-vector product (foundation/sparse, node
/// CTX-F-SPARSE).
void AddSparseCases(BenchmarkCases& cases);
/// `random`: uniform doubles from a seeded engine (foundation/random, node
/// CTX-F-RANDOM).
void AddRandomCases(BenchmarkCases& cases);
/// `fft`: complex forward FFT (foundation/fft, node CTX-F-FFT).
void AddFftCases(BenchmarkCases& cases);

namespace internal_benchmarks_cases {

/// The problem size of `size`: `small` for kSmall, `full` otherwise.
[[nodiscard]] constexpr index_t SizeFor(BenchmarkSize size, index_t small,
                                        index_t full) noexcept {
  return size == BenchmarkSize::kSmall ? small : full;
}

/// Allocates `array` on the host with `extents` (left layout).
template <BufferElement T, std::integral... Extent>
[[nodiscard]] Status AllocateHost(Array<T, sizeof...(Extent)>& array,
                                  Extent... extents) noexcept {
  Result<Extents<sizeof...(Extent)>> shape = MakeExtents(extents...);
  if (!shape.ok()) {
    return shape.status();
  }
  Result<Array<T, sizeof...(Extent)>> made =
      CreateArray<T>(MemorySpace::kHost, *shape);
  if (!made.ok()) {
    return made.status();
  }
  array = std::move(made).value();
  return Status::Ok();
}

/// The failure of a Prepare whose array has no storage (an empty array
/// gives a null view; the case never makes one): kInternal with `what`.
[[nodiscard]] inline Status NoStorage(std::string_view what) noexcept {
  return Status(ErrorCode::kInternal, what);
}

/// The failure of a Check: kNumerical with `what`.
[[nodiscard]] inline Status Mismatch(std::string_view what) noexcept {
  return Status(ErrorCode::kNumerical, what);
}

}  // namespace internal_benchmarks_cases

}  // namespace imce

#endif  // IMCE_BENCHMARKS_PERFORMANCE_CASES_H_
