// SPDX-License-Identifier: Apache-2.0
// The dense factorisations of foundation/linalg/factor (CTX-F-FACTOR,
// dense_factor.h): the provider selection, the checks of every routine,
// the dispatch to the IMCE implementation (factor_kernels.h), LAPACK or
// cuSOLVER (factor_providers.h), and the tests of the input and of the
// singular threshold, which are applied here to the factors of every
// provider. Vectors are moved through contiguous host arrays; a device
// matrix is copied to the host where its elements must be read.
#include "imce/foundation/linalg/dense_factor.h"

#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <string>
#include <type_traits>
#include <utility>

#include "factor_kernels.h"
#include "factor_providers.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas23_internal.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {
namespace {

std::atomic<FactorProvider> host_selected{internal_factor::LapackBuilt()
                                              ? FactorProvider::kLapack
                                              : FactorProvider::kImce};
std::atomic<FactorProvider> device_selected{internal_factor::CusolverBuilt()
                                                ? FactorProvider::kCusolver
                                                : FactorProvider::kImce};

}  // namespace

bool FactorProviderBuilt(FactorProvider provider) noexcept {
  switch (provider) {
    case FactorProvider::kImce:
      return true;
    case FactorProvider::kLapack:
      return internal_factor::LapackBuilt();
    case FactorProvider::kCusolver:
      return internal_factor::CusolverBuilt();
  }
  return false;
}

Status SelectFactorProvider(MemorySpace space,
                            FactorProvider provider) noexcept {
  const bool known = provider == FactorProvider::kImce ||
                     provider == FactorProvider::kLapack ||
                     provider == FactorProvider::kCusolver;
  const bool host = space == MemorySpace::kHost;
  const bool device = space == MemorySpace::kDevice;
  if (!known || (!host && !device) ||
      (host && provider == FactorProvider::kCusolver) ||
      (device && provider == FactorProvider::kLapack)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a factorisation provider or space outside the "
                  "enumerators, or a provider that does not serve the space");
  }
  if (!FactorProviderBuilt(provider)) {
    return Status(ErrorCode::kUnavailable,
                  "the factorisation provider is not built in "
                  "(IMCE_WITH_LAPACK, IMCE_WITH_CUSOLVER)");
  }
  (host ? host_selected : device_selected).store(provider);
  return Status::Ok();
}

FactorProvider SelectedFactorProvider(MemorySpace space) noexcept {
  return space == MemorySpace::kDevice ? device_selected.load()
                                       : host_selected.load();
}

}  // namespace imce

namespace imce::internal_factor {
namespace {

using internal_blas::CheckWritten;
using internal_blas::MatrixOf;
using internal_blas::SpanOf;

// The implementation a call runs.
enum class Path : std::uint8_t { kImce, kLapack, kCusolver };

// The path of a call whose operands are in `space`; `cusolver_serves`
// tells whether cuSOLVER implements the routine.
Status TooLarge() noexcept {
  return Status(ErrorCode::kOverflow,
                "an extent or leading dimension is above the 32-bit integers "
                "of the provider");
}

Result<Path> Route(MemorySpace space, bool cusolver_serves,
                   std::initializer_list<index_t> extents) noexcept {
  // LAPACK and cuSOLVER take 32-bit integers: every extent and leading
  // dimension of the operands is checked before any work.
  const auto fits = [&] {
    return std::all_of(extents.begin(), extents.end(),
                       [](index_t e) { return e <= INT_MAX; });
  };
  if (space == MemorySpace::kHost) {
    if (SelectedFactorProvider(space) != FactorProvider::kLapack) {
      return Path::kImce;
    }
    if (!fits()) {
      return TooLarge();
    }
    return Path::kLapack;
  }
  if (SelectedFactorProvider(MemorySpace::kDevice) !=
      FactorProvider::kCusolver) {
    return Status(ErrorCode::kUnavailable,
                  "device operands of a factorisation need the cuSOLVER "
                  "provider (IMCE_WITH_CUSOLVER); the IMCE implementation "
                  "runs on the host");
  }
  if (!cusolver_serves) {
    return Status(ErrorCode::kUnsupported,
                  "this factorisation has no device implementation");
  }
  if (!fits()) {
    return TooLarge();
  }
  return Path::kCusolver;
}

// Refuses operands in different spaces.
Status SameSpace(MemorySpace space,
                 std::initializer_list<MemorySpace> others) noexcept {
  for (const MemorySpace other : others) {
    if (other != space) {
      return Status(ErrorCode::kMemoryAccess,
                    "the operands of a factorisation are in different "
                    "spaces");
    }
  }
  return Status::Ok();
}

Status BadShape() noexcept {
  return Status(ErrorCode::kShape, "the extents of the operands do not agree");
}

Status NotFinite() noexcept {
  return Status(ErrorCode::kInvalidArgument,
                "an element of the input matrix is not finite");
}

Status Reported(const char* what, index_t k) noexcept {
  return Status(ErrorCode::kNumerical,
                std::string(what) + " at index " + std::to_string(k));
}

Status NotConverged(const char* what) noexcept {
  return Status(ErrorCode::kNumerical, std::string(what) + " did not converge");
}

// A host scratch array of at least one element.
template <class T>
Result<Buffer<T>> Scratch(index_t n) noexcept {
  return CreateBuffer<T>(MemorySpace::kHost, std::max<index_t>(n, 1));
}

template <class T>
T* Data(Buffer<T>& buffer) noexcept {
  return buffer.view().data();
}

// The elements a matrix spans, from its first element.
template <class T>
index_t MatrixSpan(Matrix<T> a) noexcept {
  if (a.rows == 0 || a.cols == 0) {
    return 0;
  }
  return ((a.cols - 1) * a.ld) + a.rows;
}

// A host copy of a matrix (any space), with the same leading dimension.
template <class T>
struct HostCopy {
  Buffer<T> buffer;
  Matrix<T> matrix;
};

template <class T>
Result<HostCopy<T>> CopyToHost(Matrix<const T> a, MemorySpace space) noexcept {
  const index_t span = MatrixSpan(a);
  Result<Buffer<T>> buffer = Scratch<T>(span);
  if (!buffer.ok()) {
    return buffer.status();
  }
  T* data = Data(*buffer);
  if (span > 0) {
    const Status copied =
        internal_buffer::CopyBytes(data, MemorySpace::kHost, a.data, space,
                                   static_cast<std::size_t>(span) * sizeof(T));
    if (!copied.ok()) {
      return copied;
    }
  }
  return HostCopy<T>{std::move(*buffer), Matrix<T>{data, a.rows, a.cols, a.ld}};
}

// Scans a matrix in any space; refuses an element that is not finite.
template <class T>
Result<T> Largest(Matrix<const T> a, MemorySpace space, bool lower) noexcept {
  Scan<T> scan;
  if (space == MemorySpace::kHost) {
    scan = ScanMatrix(a, lower);
  } else {
    Result<HostCopy<T>> copy = CopyToHost(a, space);
    if (!copy.ok()) {
      return copy.status();
    }
    const Matrix<T>& h = copy->matrix;
    scan = ScanMatrix(Matrix<const T>{h.data, h.rows, h.cols, h.ld}, lower);
  }
  if (!scan.finite) {
    return NotFinite();
  }
  return scan.largest;
}

template <class T>
T Threshold(index_t n, T largest) noexcept {
  return static_cast<T>(n) * kUnitRoundoff<T> * largest;
}

template <class T>
Matrix<const T> Const(Matrix<T> a) noexcept {
  return {a.data, a.rows, a.cols, a.ld};
}

// The increment of a rank-1 view.
template <class View>
index_t Increment(const View& v) noexcept {
  return v.size() > 1 ? v.layout().stride(0) : 1;
}

// Copies the elements of a rank-1 view (any space) to `out`.
template <class T, class View>
Status Gather(const View& v, T* out) noexcept {
  const index_t n = v.size();
  const index_t inc = Increment(v);
  if (n == 0) {
    return Status::Ok();
  }
  if (v.space() == MemorySpace::kHost) {
    for (index_t i = 0; i < n; ++i) {
      out[i] = v.data()[i * inc];
    }
    return Status::Ok();
  }
  const index_t span = ((n - 1) * inc) + 1;
  Result<HostCopy<T>> copy =
      CopyToHost(Matrix<const T>{v.data(), span, 1, span}, v.space());
  if (!copy.ok()) {
    return copy.status();
  }
  for (index_t i = 0; i < n; ++i) {
    out[i] = copy->matrix.data[i * inc];
  }
  return Status::Ok();
}

// Writes `in` into a rank-1 view (any space), leaving the elements between
// strided ones unchanged.
template <class T>
Status Scatter(const T* in, const ArrayView<T, 1>& v) noexcept {
  const index_t n = v.size();
  const index_t inc = Increment(v);
  if (n == 0) {
    return Status::Ok();
  }
  if (v.space() == MemorySpace::kHost) {
    for (index_t i = 0; i < n; ++i) {
      v.data()[i * inc] = in[i];
    }
    return Status::Ok();
  }
  const index_t span = ((n - 1) * inc) + 1;
  Result<HostCopy<T>> copy =
      CopyToHost(Matrix<const T>{v.data(), span, 1, span}, v.space());
  if (!copy.ok()) {
    return copy.status();
  }
  for (index_t i = 0; i < n; ++i) {
    copy->matrix.data[i * inc] = in[i];
  }
  return internal_buffer::CopyBytes(v.data(), v.space(), copy->matrix.data,
                                    MemorySpace::kHost,
                                    static_cast<std::size_t>(span) * sizeof(T));
}

// A host view of a matrix in any space (a copy for the device).
template <class T>
struct HostView {
  Buffer<T> keep;
  Matrix<const T> matrix;
};

template <class T>
Result<HostView<T>> OnHost(Matrix<const T> a, MemorySpace space) noexcept {
  if (space == MemorySpace::kHost) {
    return HostView<T>{Buffer<T>{}, a};
  }
  Result<HostCopy<T>> copy = CopyToHost(a, space);
  if (!copy.ok()) {
    return copy.status();
  }
  const Matrix<T> m = copy->matrix;
  return HostView<T>{std::move(copy->buffer), Const(m)};
}

// The first k < min(rows, cols) with |a_kk| <= threshold, or -1 (squared
// when `square`, for the Cholesky factor).
template <class T>
Result<index_t> SmallDiagonal(Matrix<const T> a, MemorySpace space, T threshold,
                              bool square) noexcept {
  Result<HostView<T>> h = OnHost(a, space);
  if (!h.ok()) {
    return h.status();
  }
  const Matrix<const T>& m = h->matrix;
  for (index_t k = 0; k < std::min(m.rows, m.cols); ++k) {
    const T d = square ? m(k, k) * m(k, k) : std::abs(m(k, k));
    if (!(d > threshold)) {
      return k;
    }
  }
  return index_t{-1};
}

// The checks shared by LuFactor(), LdltFactor(), Determinant() and
// Inverse(): a square matrix stored by columns and n pivots.
template <class T>
Result<Matrix<T>> SquareWithPivots(
    const ArrayView<T, 2>& a, const ArrayView<index_t, 1>& pivots) noexcept {
  Result<Matrix<T>> m = MatrixOf(a);
  if (!m.ok()) {
    return m.status();
  }
  if (m->cols != m->rows || pivots.size() != m->rows) {
    return BadShape();
  }
  Status status = SameSpace(a.space(), {pivots.space()});
  if (status.ok()) {
    status = CheckWritten(SpanOf(pivots), {SpanOf(a)});
  }
  if (!status.ok()) {
    return status;
  }
  return m;
}

// The 1-norm (largest column sum of magnitudes) of a host matrix.
template <class T>
T Norm1(Matrix<const T> a) noexcept {
  T norm = 0;
  for (index_t j = 0; j < a.cols; ++j) {
    T sum = 0;
    for (index_t i = 0; i < a.rows; ++i) {
      sum += std::abs(a(i, j));
    }
    norm = std::max(norm, sum);
  }
  return norm;
}

// The singular report of an LU factor f (host) of a matrix with largest
// magnitude s and 1-norm `norm1` (dense_factor.h): an element of the factor
// that is not finite; g the largest magnitude in U and rho = max(1, g / s)
// the growth; a pivot |u_kk| <= n u max(s, g); or a reciprocal condition
// 1 / (norm1 ||X||_1) <= n u rho, X the inverse computed from the factor.
template <class T>
Status LuReport(Matrix<const T> f, const index_t* pivots, T s,
                T norm1) noexcept {
  const index_t n = f.rows;
  T g = 0;
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = 0; i < n; ++i) {
      if (!std::isfinite(f(i, j))) {
        return Reported("LU: the factor is not finite", j);
      }
      if (i <= j) {
        g = std::max(g, std::abs(f(i, j)));
      }
    }
  }
  const T scale = std::max(s, g);
  for (index_t k = 0; k < n; ++k) {
    if (!(std::abs(f(k, k)) > Threshold(n, scale))) {
      return Reported("LU: a pivot is at most the singular threshold", k);
    }
  }
  if (n == 0) {
    return Status::Ok();
  }
  Result<Buffer<T>> column = Scratch<T>(n);
  if (!column.ok()) {
    return column.status();
  }
  const T inverse_norm = LuInverseNorm1(f, pivots, Data(*column));
  const T rho = std::max(T{1}, g / s);
  const T rcond = (1 / norm1) / inverse_norm;
  if (!(rcond > Threshold(n, rho))) {
    return Reported(
        "LU: the reciprocal condition number is at most the singular "
        "threshold, at the last row",
        n - 1);
  }
  return Status::Ok();
}

// LU of a checked square matrix: the input test, the factor (pivots to the
// host array `pivots`), the singular report (LuReport). `*factored` tells
// whether the factor was written.
template <class T>
Status FactorLu(Path path, MemorySpace space, Matrix<T> m, index_t* pivots,
                bool* factored) noexcept {
  *factored = false;
  Result<T> largest = Largest(Const(m), space, false);
  if (!largest.ok()) {
    return largest.status();
  }
  T norm1 = 0;
  {
    Result<HostView<T>> before = OnHost(Const(m), space);
    if (!before.ok()) {
      return before.status();
    }
    norm1 = Norm1(before->matrix);
  }
  Status run = Status::Ok();
  switch (path) {
    case Path::kImce:
      Lu(m, pivots);
      break;
    case Path::kLapack:
      run = LapackGetrf(m, pivots);
      break;
    case Path::kCusolver:
      run = CusolverGetrf(m, pivots);
      break;
  }
  if (!run.ok()) {
    return run;
  }
  *factored = true;
  Result<HostView<T>> after = OnHost(Const(m), space);
  if (!after.ok()) {
    return after.status();
  }
  return LuReport(after->matrix, static_cast<const index_t*>(pivots), *largest,
                  norm1);
}

// The report of a solution (or inverse) b in any space that is not finite
// (an overflow of an accepted factor's solve).
template <class T>
Status FiniteSolution(Matrix<const T> b, MemorySpace space) noexcept {
  Result<HostView<T>> h = OnHost(b, space);
  if (!h.ok()) {
    return h.status();
  }
  if (!ScanMatrix(h->matrix, false).finite) {
    return Status(ErrorCode::kNumerical,
                  "the solution is not finite (it overflows)");
  }
  return Status::Ok();
}

// The pivots d_k = a_kk - sum_{j<k} l_kj^2 (j from left to right, as
// Cholesky() forms them) of a provider's Cholesky factor l (host), from the
// diagonal `diagonal` of A saved before the factorisation, for k < upto:
// the first k with d_k <= threshold, or -1. So the report of a provider
// is judged on the same quantity as that of the IMCE implementation, not
// on l_kk^2, whose square root may round across the threshold.
template <class T>
index_t SmallCholeskyPivot(Matrix<const T> l, const T* diagonal, index_t upto,
                           T threshold) noexcept {
  for (index_t k = 0; k < upto; ++k) {
    T d = diagonal[k];
    for (index_t j = 0; j < k; ++j) {
      d -= l(k, j) * l(k, j);
    }
    if (!(d > threshold)) {
      return k;
    }
  }
  return -1;
}

// Validates the pivots of an LU factor: pivots[k] in [k, n).
Status CheckLuPivots(const index_t* pivots, index_t n) noexcept {
  for (index_t k = 0; k < n; ++k) {
    if (pivots[k] < k || pivots[k] >= n) {
      return Status(ErrorCode::kInvalidArgument,
                    "an LU pivot is outside its range");
    }
  }
  return Status::Ok();
}

// Validates the pivots of an LDLT factor (dense_factor.h).
Status CheckLdltPivots(const index_t* pivots, index_t n) noexcept {
  index_t k = 0;
  while (k < n) {
    const index_t p = pivots[k];
    if (p >= 0) {
      if (p < k || p >= n) {
        break;
      }
      ++k;
      continue;
    }
    const index_t q = -(p + 1);
    if (k + 1 >= n || pivots[k + 1] != p || q < k + 1 || q >= n) {
      break;
    }
    k += 2;
  }
  if (k < n) {
    return Status(ErrorCode::kInvalidArgument,
                  "the LDLT pivots do not describe 1 x 1 and 2 x 2 blocks");
  }
  return Status::Ok();
}

// The checks of a solve: a square factor of n rows, n pivots (when
// `pivots` is not null) and a right-hand side of n rows, one space, the
// right-hand side sharing memory with no other operand.
template <class T>
Status CheckSolve(Matrix<const T> f, MemorySpace f_space, Matrix<T> b,
                  const ArrayView<T, 2>& b_view,
                  const ReadOnlyArrayView<index_t, 1>* pivots,
                  internal_blas::Span f_span) noexcept {
  const index_t n = f.rows;
  if (f.cols != n || b.rows != n ||
      (pivots != nullptr && pivots->size() != n)) {
    return BadShape();
  }
  Status status = SameSpace(
      b_view.space(),
      {f_space, pivots != nullptr ? pivots->space() : b_view.space()});
  if (status.ok()) {
    status = CheckWritten(
        SpanOf(b_view),
        {f_span, pivots != nullptr ? SpanOf(*pivots) : internal_blas::Span{}});
  }
  return status;
}

// R x = b for the upper triangle of the first n rows of r (in place, the
// first n rows of b).
template <class T>
void UpperSolve(Matrix<const T> r, index_t n, Matrix<T> b) noexcept {
  for (index_t c = 0; c < b.cols; ++c) {
    for (index_t k = n - 1; k >= 0; --k) {
      b(k, c) /= r(k, k);
      const T bk = b(k, c);
      for (index_t i = 0; i < k; ++i) {
        b(i, c) -= r(i, k) * bk;
      }
    }
  }
}

// R^T y = b for the upper triangle R of the first n rows of r.
template <class T>
void UpperTransposeSolve(Matrix<const T> r, index_t n, Matrix<T> b) noexcept {
  for (index_t c = 0; c < b.cols; ++c) {
    for (index_t k = 0; k < n; ++k) {
      T v = b(k, c);
      for (index_t i = 0; i < k; ++i) {
        v -= r(i, k) * b(i, c);
      }
      b(k, c) = v / r(k, k);
    }
  }
}

// The order of `values` (decreasing or increasing), ties by index.
template <class T>
void Order(const T* values, index_t n, bool decreasing,
           index_t* order) noexcept {
  for (index_t i = 0; i < n; ++i) {
    order[i] = i;
  }
  std::sort(order, order + n, [&](index_t x, index_t y) {
    if (values[x] != values[y]) {
      return decreasing ? values[x] > values[y] : values[x] < values[y];
    }
    return x < y;
  });
}

// Projects v (m values) onto the orthogonal complement of the columns c
// of q that are already orthonormal (unmarked, or marked and before j),
// with two passes of Gram–Schmidt.
template <class T>
void ProjectOut(Matrix<T> q, const bool* zero, index_t j, T* v) noexcept {
  const index_t m = q.rows;
  for (int pass = 0; pass < 2; ++pass) {
    for (index_t c = 0; c < q.cols; ++c) {
      if (c == j || (zero[c] && c > j)) {
        continue;
      }
      T dot = 0;
      for (index_t i = 0; i < m; ++i) {
        dot += q(i, c) * v[i];
      }
      for (index_t i = 0; i < m; ++i) {
        v[i] -= dot * q(i, c);
      }
    }
  }
}

// Makes the columns of q marked in `zero` orthonormal to the others and to
// each other: each from the unit vector e_t whose projection onto the
// orthogonal complement of the columns already orthonormal has the largest
// norm (at least sqrt((m - r) / m) >= 1 / sqrt(m) in exact arithmetic, r
// the number of those columns, as the squared norms of the projections of
// e_0, ..., e_{m-1} sum to m - r). Returns false when that largest norm is
// below 1 / (2 sqrt(m)), which the columns being orthonormal to working
// precision excludes; v and best hold m values each.
template <class T>
bool Complete(Matrix<T> q, const bool* zero, T* v, T* best) noexcept {
  const index_t m = q.rows;
  const T floor = 1 / (2 * std::sqrt(static_cast<T>(m)));
  for (index_t j = 0; j < q.cols; ++j) {
    if (!zero[j]) {
      continue;
    }
    T best_norm = 0;
    for (index_t t = 0; t < m; ++t) {
      for (index_t i = 0; i < m; ++i) {
        v[i] = i == t ? T{1} : T{0};
      }
      ProjectOut(q, zero, j, v);
      const T norm = Norm2(v, m, 1);
      if (norm > best_norm) {
        best_norm = norm;
        std::copy(v, v + m, best);
      }
    }
    if (!(best_norm >= floor)) {
      return false;
    }
    for (index_t i = 0; i < m; ++i) {
      q(i, j) = best[i] / best_norm;
    }
  }
  return true;
}

// The scratch of the IMCE singular value decomposition.
template <class T>
struct SvdWork {
  Buffer<T> w;      // rows x cols, rows >= cols
  Buffer<T> v;      // cols x cols
  Buffer<T> sigma;  // cols
  Buffer<index_t> order;
  Buffer<bool> zero;
  Buffer<T> column;  // rows
  Buffer<T> best;    // rows
};

template <class T>
Result<SvdWork<T>> MakeSvdWork(index_t rows, index_t cols) noexcept {
  SvdWork<T> work;
  Result<Buffer<T>> w = Scratch<T>(rows * cols);
  Result<Buffer<T>> v = Scratch<T>(cols * cols);
  Result<Buffer<T>> sigma = Scratch<T>(cols);
  Result<Buffer<index_t>> order = Scratch<index_t>(cols);
  Result<Buffer<bool>> zero = Scratch<bool>(cols);
  Result<Buffer<T>> column = Scratch<T>(rows);
  Result<Buffer<T>> best = Scratch<T>(rows);
  if (!w.ok() || !v.ok() || !sigma.ok() || !order.ok() || !zero.ok() ||
      !column.ok() || !best.ok()) {
    return Status(ErrorCode::kAllocation,
                  "the scratch of the singular value decomposition");
  }
  work.w = std::move(*w);
  work.v = std::move(*v);
  work.sigma = std::move(*sigma);
  work.order = std::move(*order);
  work.zero = std::move(*zero);
  work.column = std::move(*column);
  work.best = std::move(*best);
  return work;
}

// Writes U and V^T from the converged columns w (rows >= cols) and the
// rotations v, in the order `order`; `tall` tells whether w holds A (else
// A^T, whose U and V exchange roles). Returns false when the columns of a
// zero singular value cannot be completed (Complete()).
template <class T>
bool SvdVectors(Matrix<T> w, Matrix<T> v, const T* sigma, const index_t* order,
                SvdWork<T>& work, bool tall, Matrix<T> u,
                Matrix<T> vt) noexcept {
  bool* zero = Data(work.zero);
  for (index_t j = 0; j < w.cols; ++j) {
    // The singular vector is the column divided by its largest magnitude
    // and then by the norm of that scaled column, not by sigma: a column
    // of subnormal elements has a norm rounded far beyond epsilon, which
    // would leave the vector off unit length.
    const T largest = ColumnLargest(w, j);
    zero[j] = !(sigma[j] > 0) || !(largest > 0);
    if (zero[j]) {
      continue;
    }
    T sum = 0;
    for (index_t i = 0; i < w.rows; ++i) {
      const T x = w(i, j) / largest;
      sum += x * x;
    }
    const T norm = std::sqrt(sum);
    for (index_t i = 0; i < w.rows; ++i) {
      w(i, j) = (w(i, j) / largest) / norm;
    }
  }
  if (!Complete(w, zero, Data(work.column), Data(work.best))) {
    return false;
  }
  for (index_t c = 0; c < w.cols; ++c) {
    const index_t j = order[c];
    if (tall) {
      for (index_t i = 0; i < w.rows; ++i) {
        u(i, c) = w(i, j);
      }
      for (index_t i = 0; i < v.rows; ++i) {
        vt(c, i) = v(i, j);
      }
    } else {
      for (index_t i = 0; i < v.rows; ++i) {
        u(i, c) = v(i, j);
      }
      for (index_t i = 0; i < w.rows; ++i) {
        vt(c, i) = w(i, j);
      }
    }
  }
  return true;
}

// The IMCE singular value decomposition of a (any shape, host): values to
// s (min(m, n)), and U, V^T when u.data is not null. Returns false when
// the iteration does not converge.
template <class T>
Result<bool> SvdImce(Matrix<const T> a, T largest, T* s, Matrix<T> u,
                     Matrix<T> vt) noexcept {
  const bool tall = a.rows >= a.cols;
  const index_t rows = tall ? a.rows : a.cols;
  const index_t cols = tall ? a.cols : a.rows;
  const bool vectors = u.data != nullptr;
  Result<SvdWork<T>> work = MakeSvdWork<T>(rows, cols);
  if (!work.ok()) {
    return work.status();
  }
  const int e = ScaleExponent(largest);
  Matrix<T> w{Data(work->w), rows, cols, std::max<index_t>(rows, 1)};
  for (index_t j = 0; j < cols; ++j) {
    for (index_t i = 0; i < rows; ++i) {
      w(i, j) = std::ldexp(tall ? a(i, j) : a(j, i), -e);
    }
  }
  Matrix<T> v{};
  if (vectors) {
    v = Matrix<T>{Data(work->v), cols, cols, std::max<index_t>(cols, 1)};
    for (index_t j = 0; j < cols; ++j) {
      for (index_t i = 0; i < cols; ++i) {
        v(i, j) = i == j ? T{1} : T{0};
      }
    }
  }
  if (!OneSidedJacobi(w, v)) {
    return false;
  }
  T* sigma = Data(work->sigma);
  for (index_t j = 0; j < cols; ++j) {
    sigma[j] = Norm2(&w(0, j), rows, 1);
  }
  index_t* order = Data(work->order);
  Order(sigma, cols, true, order);
  for (index_t i = 0; i < cols; ++i) {
    s[i] = std::ldexp(sigma[order[i]], e);
  }
  return !vectors || SvdVectors(w, v, sigma, order, *work, tall, u, vt);
}

}  // namespace
}  // namespace imce::internal_factor

namespace imce {

using internal_blas::CheckWritten;
using internal_blas::Matrix;
using internal_blas::MatrixOf;
using internal_blas::SpanOf;
using internal_factor::BadShape;
using internal_factor::Const;
using internal_factor::Data;
using internal_factor::Largest;
using internal_factor::Path;
using internal_factor::Reported;
using internal_factor::Route;
using internal_factor::SameSpace;
using internal_factor::Scatter;
using internal_factor::Scratch;
using internal_factor::Threshold;

template <FactorScalar T>
Status LuFactor(const ArrayView<T, 2>& a,
                const ArrayView<index_t, 1>& pivots) noexcept {
  Result<Matrix<T>> m = internal_factor::SquareWithPivots(a, pivots);
  if (!m.ok()) {
    return m.status();
  }
  Result<Path> path = Route(a.space(), true, {m->rows, m->ld});
  if (!path.ok()) {
    return path.status();
  }
  Result<Buffer<index_t>> piv = Scratch<index_t>(m->rows);
  if (!piv.ok()) {
    return piv.status();
  }
  bool factored = false;
  Status status =
      internal_factor::FactorLu(*path, a.space(), *m, Data(*piv), &factored);
  if (factored) {
    Status written = Scatter(static_cast<const index_t*>(Data(*piv)), pivots);
    if (!written.ok()) {
      return written;
    }
  }
  return status;
}

template <FactorScalar T>
Status LuSolve(const std::type_identity_t<ReadOnlyArrayView<T, 2>>& lu,
               const ReadOnlyArrayView<index_t, 1>& pivots,
               const ArrayView<T, 2>& b) noexcept {
  Result<Matrix<const T>> f = MatrixOf(lu);
  Result<Matrix<T>> mb = MatrixOf(b);
  if (!f.ok() || !mb.ok()) {
    return !f.ok() ? f.status() : mb.status();
  }
  Status status =
      internal_factor::CheckSolve(*f, lu.space(), *mb, b, &pivots, SpanOf(lu));
  if (!status.ok()) {
    return status;
  }
  Result<Path> path = Route(
      b.space(), true, {f->rows, f->cols, f->ld, mb->rows, mb->cols, mb->ld});
  Result<Buffer<index_t>> piv = Scratch<index_t>(f->rows);
  if (!path.ok() || !piv.ok()) {
    return !path.ok() ? path.status() : piv.status();
  }
  status = internal_factor::Gather(pivots, Data(*piv));
  if (status.ok()) {
    status = internal_factor::CheckLuPivots(Data(*piv), f->rows);
  }
  if (!status.ok()) {
    return status;
  }
  switch (*path) {
    case Path::kImce:
      internal_factor::LuSolveKernel(*f, Data(*piv), *mb);
      break;
    case Path::kLapack:
      status = internal_factor::LapackGetrs(*f, Data(*piv), *mb);
      break;
    case Path::kCusolver:
      status = internal_factor::CusolverGetrs(*f, Data(*piv), *mb);
      break;
  }
  return status.ok() ? internal_factor::FiniteSolution(Const(*mb), b.space())
                     : status;
}

template <FactorScalar T>
Status CholeskyFactor(const ArrayView<T, 2>& a) noexcept {
  Result<Matrix<T>> m = MatrixOf(a);
  if (!m.ok()) {
    return m.status();
  }
  if (m->cols != m->rows) {
    return BadShape();
  }
  Result<Path> path = Route(a.space(), true, {m->rows, m->ld});
  if (!path.ok()) {
    return path.status();
  }
  Result<T> largest = Largest(Const(*m), a.space(), true);
  if (!largest.ok()) {
    return largest.status();
  }
  const T threshold = Threshold(m->rows, *largest);
  // The diagonal of A, for the provider report (SmallCholeskyPivot).
  Result<Buffer<T>> diagonal = Scratch<T>(m->rows);
  if (!diagonal.ok()) {
    return diagonal.status();
  }
  if (*path != Path::kImce) {
    Result<internal_factor::HostView<T>> before =
        internal_factor::OnHost(Const(*m), a.space());
    if (!before.ok()) {
      return before.status();
    }
    for (index_t k = 0; k < m->rows; ++k) {
      Data(*diagonal)[k] = before->matrix(k, k);
    }
  }
  index_t failed = -1;
  Status run = Status::Ok();
  switch (*path) {
    case Path::kImce:
      failed = internal_factor::Cholesky(*m, threshold);
      break;
    case Path::kLapack:
      run = internal_factor::LapackPotrf(*m, &failed);
      break;
    case Path::kCusolver:
      run = internal_factor::CusolverPotrf(*m, &failed);
      break;
  }
  if (!run.ok()) {
    return run;
  }
  if (*path != Path::kImce) {  // the provider stops only at d_k <= 0
    const index_t upto = failed >= 0 ? failed : m->rows;
    Result<internal_factor::HostView<T>> after =
        internal_factor::OnHost(Const(*m), a.space());
    if (!after.ok()) {
      return after.status();
    }
    const index_t small = internal_factor::SmallCholeskyPivot(
        after->matrix, static_cast<const T*>(Data(*diagonal)), upto, threshold);
    failed = small >= 0 ? small : failed;
  }
  if (failed >= 0) {
    return Reported(
        "Cholesky: not positive definite (a pivot is at most the threshold)",
        failed);
  }
  return Status::Ok();
}

template <FactorScalar T>
Status CholeskySolve(const std::type_identity_t<ReadOnlyArrayView<T, 2>>& l,
                     const ArrayView<T, 2>& b) noexcept {
  Result<Matrix<const T>> f = MatrixOf(l);
  Result<Matrix<T>> mb = MatrixOf(b);
  if (!f.ok() || !mb.ok()) {
    return !f.ok() ? f.status() : mb.status();
  }
  Status status = internal_factor::CheckSolve(
      *f, l.space(), *mb, b,
      static_cast<const ReadOnlyArrayView<index_t, 1>*>(nullptr), SpanOf(l));
  if (!status.ok()) {
    return status;
  }
  Result<Path> path =
      Route(b.space(), true, {f->rows, f->ld, mb->cols, mb->ld});
  if (!path.ok()) {
    return path.status();
  }
  switch (*path) {
    case Path::kImce:
      internal_factor::CholeskySolveKernel(*f, *mb);
      break;
    case Path::kLapack:
      status = internal_factor::LapackPotrs(*f, *mb);
      break;
    case Path::kCusolver:
      status = internal_factor::CusolverPotrs(*f, *mb);
      break;
  }
  return status.ok() ? internal_factor::FiniteSolution(Const(*mb), b.space())
                     : status;
}

template <FactorScalar T>
Status LdltFactor(const ArrayView<T, 2>& a,
                  const ArrayView<index_t, 1>& pivots) noexcept {
  Result<Matrix<T>> m = internal_factor::SquareWithPivots(a, pivots);
  if (!m.ok()) {
    return m.status();
  }
  Result<Path> path = Route(a.space(), false, {m->rows, m->ld});
  if (!path.ok()) {
    return path.status();
  }
  Result<T> largest = Largest(Const(*m), a.space(), true);
  if (!largest.ok()) {
    return largest.status();
  }
  Result<Buffer<index_t>> piv = Scratch<index_t>(m->rows);
  if (!piv.ok()) {
    return piv.status();
  }
  if (*path == Path::kLapack) {
    const Status run = internal_factor::LapackSytrf(*m, Data(*piv));
    if (!run.ok()) {
      return run;
    }
  } else {
    internal_factor::Ldlt(*m, Data(*piv));
  }
  Status written = Scatter(static_cast<const index_t*>(Data(*piv)), pivots);
  if (!written.ok()) {
    return written;
  }
  const index_t block = internal_factor::LdltSingularBlock(
      Const(*m), Data(*piv), Threshold(m->rows, *largest));
  if (block >= 0) {
    return Reported("LDLT: a block of D is at most the singular threshold",
                    block);
  }
  return Status::Ok();
}

template <FactorScalar T>
Status LdltSolve(const std::type_identity_t<ReadOnlyArrayView<T, 2>>& ldl,
                 const ReadOnlyArrayView<index_t, 1>& pivots,
                 const ArrayView<T, 2>& b) noexcept {
  Result<Matrix<const T>> f = MatrixOf(ldl);
  Result<Matrix<T>> mb = MatrixOf(b);
  if (!f.ok() || !mb.ok()) {
    return !f.ok() ? f.status() : mb.status();
  }
  Status status = internal_factor::CheckSolve(*f, ldl.space(), *mb, b, &pivots,
                                              SpanOf(ldl));
  if (!status.ok()) {
    return status;
  }
  Result<Path> path =
      Route(b.space(), false, {f->rows, f->ld, mb->cols, mb->ld});
  Result<Buffer<index_t>> piv = Scratch<index_t>(f->rows);
  if (!path.ok() || !piv.ok()) {
    return !path.ok() ? path.status() : piv.status();
  }
  status = internal_factor::Gather(pivots, Data(*piv));
  if (status.ok()) {
    status = internal_factor::CheckLdltPivots(Data(*piv), f->rows);
  }
  if (!status.ok()) {
    return status;
  }
  if (*path == Path::kLapack) {
    status = internal_factor::LapackSytrs(*f, Data(*piv), *mb);
  } else {
    internal_factor::LdltForward(*f, Data(*piv), *mb);
    internal_factor::LdltBackward(*f, Data(*piv), *mb);
  }
  return status.ok() ? internal_factor::FiniteSolution(Const(*mb), b.space())
                     : status;
}

}  // namespace imce

namespace imce::internal_factor {
namespace {

// QR of a checked host or device matrix into the host array tau.
template <class T>
Status FactorQr(Path path, Matrix<T> m, T* tau) noexcept {
  switch (path) {
    case Path::kImce:
      Qr(m, tau, 1);
      return Status::Ok();
    case Path::kLapack:
      return LapackGeqrf(m, tau);
    case Path::kCusolver:
      return CusolverGeqrf(m, tau);
  }
  return Status(ErrorCode::kInternal, "unknown path");
}

// C <- Q C or Q^T C.
template <class T>
Status ApplyQPath(Path path, bool transpose, Matrix<const T> qr, const T* tau,
                  Matrix<T> c) noexcept {
  switch (path) {
    case Path::kImce:
      ApplyQ(transpose, qr, tau, 1, c);
      return Status::Ok();
    case Path::kLapack:
      return LapackOrmqr(transpose, qr, tau, c);
    case Path::kCusolver:
      return CusolverOrmqr(transpose, qr, tau, c);
  }
  return Status(ErrorCode::kInternal, "unknown path");
}

// Least squares (m >= n) on host operands, a factored in place.
template <class T>
Status TallLeastSquares(Path path, Matrix<T> a, Matrix<T> b,
                        T threshold) noexcept {
  const index_t n = a.cols;
  Result<Buffer<T>> tau = Scratch<T>(n);
  if (!tau.ok()) {
    return tau.status();
  }
  Status status = FactorQr(path, a, Data(*tau));
  if (!status.ok()) {
    return status;
  }
  Result<index_t> small =
      SmallDiagonal(Const(a), MemorySpace::kHost, threshold, false);
  if (!small.ok()) {
    return small.status();
  }
  if (*small >= 0) {
    return Reported("least squares: A does not have full rank", *small);
  }
  status = ApplyQPath(path, true, Const(a), static_cast<const T*>(Data(*tau)),
                      Matrix<T>{b.data, a.rows, b.cols, b.ld});
  if (!status.ok()) {
    return status;
  }
  UpperSolve(Const(a), n, b);
  return Status::Ok();
}

// The solution of least norm (m < n) on host operands, through the QR of
// A^T in scratch.
template <class T>
Status WideLeastSquares(Path path, Matrix<const T> a, Matrix<T> b,
                        T threshold) noexcept {
  const index_t m = a.rows;
  const index_t n = a.cols;
  Result<Buffer<T>> at_buffer = Scratch<T>(n * m);
  Result<Buffer<T>> tau = Scratch<T>(m);
  if (!at_buffer.ok() || !tau.ok()) {
    return Status(ErrorCode::kAllocation, "the scratch of least squares");
  }
  Matrix<T> at{Data(*at_buffer), n, m, std::max<index_t>(n, 1)};
  for (index_t j = 0; j < m; ++j) {
    for (index_t i = 0; i < n; ++i) {
      at(i, j) = a(j, i);
    }
  }
  Status status = FactorQr(path, at, Data(*tau));
  if (!status.ok()) {
    return status;
  }
  Result<index_t> small =
      SmallDiagonal(Const(at), MemorySpace::kHost, threshold, false);
  if (!small.ok()) {
    return small.status();
  }
  if (*small >= 0) {
    return Reported("least squares: A does not have full rank", *small);
  }
  UpperTransposeSolve(Const(at), m, b);
  for (index_t c = 0; c < b.cols; ++c) {
    for (index_t i = m; i < n; ++i) {
      b(i, c) = 0;
    }
  }
  return ApplyQPath(path, false, Const(at), static_cast<const T*>(Data(*tau)),
                    b);
}

// The checks and scratch of SingularValues() and Svd().
template <class T>
Status SvdRun(Path path, MemorySpace space, Matrix<T> a, T* s, Matrix<T> u,
              Matrix<T> vt) noexcept {
  Result<T> largest = Largest(Const(a), space, false);
  if (!largest.ok()) {
    return largest.status();
  }
  bool converged = true;
  Status run = Status::Ok();
  switch (path) {
    case Path::kImce: {
      Result<bool> done = SvdImce(Const(a), *largest, s, u, vt);
      if (!done.ok()) {
        return done.status();
      }
      converged = *done;
      break;
    }
    case Path::kLapack:
      run = LapackGesvd(a, s, u, vt, &converged);
      break;
    case Path::kCusolver:
      run = CusolverGesvd(a, s, u, vt, &converged);
      break;
  }
  if (!run.ok()) {
    return run;
  }
  if (!converged) {
    return NotConverged("the singular value decomposition");
  }
  return Status::Ok();
}

// The IMCE symmetric eigenproblem on host a (lower triangle read).
template <class T>
Result<bool> SymmetricEigenImce(bool vectors, Matrix<T> a, T largest,
                                T* w) noexcept {
  const index_t n = a.rows;
  Result<Buffer<T>> s_buffer = Scratch<T>(n * n);
  Result<Buffer<T>> v_buffer = Scratch<T>(vectors ? n * n : 1);
  Result<Buffer<T>> d_buffer = Scratch<T>(n);
  Result<Buffer<index_t>> o_buffer = Scratch<index_t>(n);
  if (!s_buffer.ok() || !v_buffer.ok() || !d_buffer.ok() || !o_buffer.ok()) {
    return Status(ErrorCode::kAllocation, "the scratch of the eigenproblem");
  }
  const index_t ld = std::max<index_t>(n, 1);
  const int e = ScaleExponent(largest);
  Matrix<T> s{Data(*s_buffer), n, n, ld};
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = j; i < n; ++i) {
      s(i, j) = std::ldexp(a(i, j), -e);
      s(j, i) = s(i, j);
    }
  }
  Matrix<T> v{};
  if (vectors) {
    v = Matrix<T>{Data(*v_buffer), n, n, ld};
    for (index_t j = 0; j < n; ++j) {
      for (index_t i = 0; i < n; ++i) {
        v(i, j) = i == j ? T{1} : T{0};
      }
    }
  }
  if (!SymmetricJacobi(s, v)) {
    return false;
  }
  T* d = Data(*d_buffer);
  for (index_t i = 0; i < n; ++i) {
    d[i] = s(i, i);
  }
  index_t* order = Data(*o_buffer);
  Order(static_cast<const T*>(d), n, false, order);
  for (index_t c = 0; c < n; ++c) {
    w[c] = std::ldexp(d[order[c]], e);
    if (vectors) {
      for (index_t i = 0; i < n; ++i) {
        a(i, c) = v(i, order[c]);
      }
    }
  }
  return true;
}

// The IMCE general eigenvalues of host a (destroyed).
template <class T>
bool GeneralEigenImce(Matrix<T> a, T largest, T* wr, T* wi) noexcept {
  const int e = ScaleExponent(largest);
  ScaleMatrix(a, -e, false);
  Hessenberg(a);
  Francis<T> f{a, wr, wi, 1, 1, 0};
  if (!HessenbergEigenvalues(f)) {
    return false;
  }
  for (index_t i = 0; i < a.rows; ++i) {
    wr[i] = std::ldexp(wr[i], e);
    wi[i] = std::ldexp(wi[i], e);
  }
  return true;
}

// The determinant from the diagonal of a host LU factor and its pivots.
template <class T>
Result<T> DeterminantOf(Matrix<const T> lu, const index_t* pivots) noexcept {
  T mantissa = 1;
  int exponent = 0;
  for (index_t k = 0; k < lu.rows; ++k) {
    int e = 0;
    mantissa *= std::frexp(lu(k, k), &e);
    exponent += e;
    if (pivots[k] != k) {
      mantissa = -mantissa;
    }
    mantissa = std::frexp(mantissa, &e);
    exponent += e;
  }
  if (exponent > std::numeric_limits<T>::max_exponent ||
      exponent < std::numeric_limits<T>::min_exponent) {
    return Status(ErrorCode::kNumerical,
                  "the determinant is outside the normal range of the type");
  }
  return std::ldexp(mantissa, exponent);
}

}  // namespace
}  // namespace imce::internal_factor

namespace imce {

template <FactorScalar T>
Status QrFactor(const ArrayView<T, 2>& a, const ArrayView<T, 1>& tau) noexcept {
  Result<Matrix<T>> m = MatrixOf(a);
  if (!m.ok()) {
    return m.status();
  }
  if (tau.size() != std::min(m->rows, m->cols)) {
    return BadShape();
  }
  Status status = SameSpace(a.space(), {tau.space()});
  if (status.ok()) {
    status = CheckWritten(SpanOf(tau), {SpanOf(a)});
  }
  if (!status.ok()) {
    return status;
  }
  Result<Path> path = Route(a.space(), true, {m->rows, m->cols, m->ld});
  if (!path.ok()) {
    return path.status();
  }
  Result<T> largest = Largest(Const(*m), a.space(), false);
  Result<Buffer<T>> t = Scratch<T>(tau.size());
  if (!largest.ok() || !t.ok()) {
    return !largest.ok() ? largest.status() : t.status();
  }
  status = internal_factor::FactorQr(*path, *m, Data(*t));
  if (!status.ok()) {
    return status;
  }
  return Scatter(static_cast<const T*>(Data(*t)), tau);
}

template <FactorScalar T>
Status QrPivotedFactor(const ArrayView<T, 2>& a,
                       const ArrayView<index_t, 1>& permutation,
                       const ArrayView<T, 1>& tau) noexcept {
  Result<Matrix<T>> m = MatrixOf(a);
  if (!m.ok()) {
    return m.status();
  }
  if (tau.size() != std::min(m->rows, m->cols) ||
      permutation.size() != m->cols) {
    return BadShape();
  }
  Status status = SameSpace(a.space(), {tau.space(), permutation.space()});
  if (status.ok()) {
    status = CheckWritten(SpanOf(tau), {SpanOf(a), SpanOf(permutation)});
  }
  if (status.ok()) {
    status = CheckWritten(SpanOf(permutation), {SpanOf(a), SpanOf(tau)});
  }
  if (!status.ok()) {
    return status;
  }
  Result<Path> path = Route(a.space(), false, {m->rows, m->cols, m->ld});
  if (!path.ok()) {
    return path.status();
  }
  Result<T> largest = Largest(Const(*m), a.space(), false);
  Result<Buffer<T>> t = Scratch<T>(tau.size());
  Result<Buffer<index_t>> p = Scratch<index_t>(m->cols);
  Result<Buffer<T>> norms = Scratch<T>(2 * m->cols);
  if (!largest.ok()) {
    return largest.status();
  }
  if (!t.ok() || !p.ok() || !norms.ok()) {
    return Status(ErrorCode::kAllocation, "the scratch of pivoted QR");
  }
  if (*path == Path::kLapack) {
    status = internal_factor::LapackGeqp3(*m, Data(*p), Data(*t));
    if (!status.ok()) {
      return status;
    }
  } else {
    internal_factor::QrPivoted(*m, Data(*p), 1, Data(*t), 1, Data(*norms));
  }
  status = Scatter(static_cast<const index_t*>(Data(*p)), permutation);
  if (!status.ok()) {
    return status;
  }
  return Scatter(static_cast<const T*>(Data(*t)), tau);
}

template <FactorScalar T>
Status QrApplyQ(QrOperation operation,
                const std::type_identity_t<ReadOnlyArrayView<T, 2>>& qr,
                const std::type_identity_t<ReadOnlyArrayView<T, 1>>& tau,
                const ArrayView<T, 2>& c) noexcept {
  if (operation != QrOperation::kQ && operation != QrOperation::kQTranspose) {
    return Status(ErrorCode::kInvalidArgument,
                  "a QR operation outside the enumerators");
  }
  Result<Matrix<const T>> f = MatrixOf(qr);
  Result<Matrix<T>> mc = MatrixOf(c);
  if (!f.ok() || !mc.ok()) {
    return !f.ok() ? f.status() : mc.status();
  }
  if (tau.size() != std::min(f->rows, f->cols) || mc->rows != f->rows) {
    return BadShape();
  }
  Status status = SameSpace(c.space(), {qr.space(), tau.space()});
  if (status.ok()) {
    status = CheckWritten(SpanOf(c), {SpanOf(qr), SpanOf(tau)});
  }
  if (!status.ok()) {
    return status;
  }
  Result<Path> path = Route(
      c.space(), true, {f->rows, f->cols, f->ld, mc->rows, mc->cols, mc->ld});
  Result<Buffer<T>> t = Scratch<T>(tau.size());
  if (!path.ok() || !t.ok()) {
    return !path.ok() ? path.status() : t.status();
  }
  status = internal_factor::Gather(tau, Data(*t));
  if (!status.ok()) {
    return status;
  }
  return internal_factor::ApplyQPath(*path,
                                     operation == QrOperation::kQTranspose, *f,
                                     static_cast<const T*>(Data(*t)), *mc);
}

template <FactorScalar T>
Status LeastSquares(const ArrayView<T, 2>& a,
                    const ArrayView<T, 2>& b) noexcept {
  Result<Matrix<T>> ma = MatrixOf(a);
  Result<Matrix<T>> mb = MatrixOf(b);
  if (!ma.ok() || !mb.ok()) {
    return !ma.ok() ? ma.status() : mb.status();
  }
  const index_t rows = std::max(ma->rows, ma->cols);
  if (mb->rows != rows) {
    return BadShape();
  }
  Status status = SameSpace(a.space(), {b.space()});
  if (status.ok()) {
    status = CheckWritten(SpanOf(b), {SpanOf(a)});
  }
  if (!status.ok()) {
    return status;
  }
  Result<Path> path =
      Route(a.space(), false,
            {ma->rows, ma->cols, ma->ld, mb->rows, mb->cols, mb->ld});
  if (!path.ok()) {
    return path.status();
  }
  Result<T> largest = Largest(Const(*ma), a.space(), false);
  if (!largest.ok()) {
    return largest.status();
  }
  const T threshold = Threshold(rows, *largest);
  status = ma->rows >= ma->cols
               ? internal_factor::TallLeastSquares(*path, *ma, *mb, threshold)
               : internal_factor::WideLeastSquares(*path, Const(*ma), *mb,
                                                   threshold);
  return status.ok() ? internal_factor::FiniteSolution(Const(*mb), b.space())
                     : status;
}

template <FactorScalar T>
Status SingularValues(const ArrayView<T, 2>& a,
                      const ArrayView<T, 1>& s) noexcept {
  Result<Matrix<T>> m = MatrixOf(a);
  if (!m.ok()) {
    return m.status();
  }
  if (s.size() != std::min(m->rows, m->cols)) {
    return BadShape();
  }
  Status status = SameSpace(a.space(), {s.space()});
  if (status.ok()) {
    status = CheckWritten(SpanOf(s), {SpanOf(a)});
  }
  if (!status.ok()) {
    return status;
  }
  Result<Path> path =
      Route(a.space(), m->rows >= m->cols, {m->rows, m->cols, m->ld});
  Result<Buffer<T>> sv = Scratch<T>(s.size());
  if (!path.ok() || !sv.ok()) {
    return !path.ok() ? path.status() : sv.status();
  }
  status = internal_factor::SvdRun(*path, a.space(), *m, Data(*sv), Matrix<T>{},
                                   Matrix<T>{});
  if (!status.ok()) {
    return status;
  }
  return Scatter(static_cast<const T*>(Data(*sv)), s);
}

template <FactorScalar T>
Status Svd(const ArrayView<T, 2>& a, const ArrayView<T, 1>& s,
           const ArrayView<T, 2>& u, const ArrayView<T, 2>& vt) noexcept {
  Result<Matrix<T>> m = MatrixOf(a);
  Result<Matrix<T>> mu = MatrixOf(u);
  Result<Matrix<T>> mvt = MatrixOf(vt);
  if (!m.ok() || !mu.ok() || !mvt.ok()) {
    if (!m.ok()) {
      return m.status();
    }
    return !mu.ok() ? mu.status() : mvt.status();
  }
  const index_t k = std::min(m->rows, m->cols);
  if (s.size() != k || mu->rows != m->rows || mu->cols != k || mvt->rows != k ||
      mvt->cols != m->cols) {
    return BadShape();
  }
  Status status = SameSpace(a.space(), {s.space(), u.space(), vt.space()});
  if (status.ok()) {
    status = CheckWritten(SpanOf(s), {SpanOf(a), SpanOf(u), SpanOf(vt)});
  }
  if (status.ok()) {
    status = CheckWritten(SpanOf(u), {SpanOf(a), SpanOf(s), SpanOf(vt)});
  }
  if (status.ok()) {
    status = CheckWritten(SpanOf(vt), {SpanOf(a), SpanOf(s), SpanOf(u)});
  }
  if (!status.ok()) {
    return status;
  }
  Result<Path> path =
      Route(a.space(), m->rows >= m->cols,
            {m->rows, m->cols, m->ld, mu->cols, mu->ld, mvt->ld});
  Result<Buffer<T>> sv = Scratch<T>(k);
  if (!path.ok() || !sv.ok()) {
    return !path.ok() ? path.status() : sv.status();
  }
  // A null-data matrix means "no vectors" to the paths: give k = 0 a
  // non-null pointer.
  T dummy = 0;
  Matrix<T> pu = *mu;
  Matrix<T> pvt = *mvt;
  if (pu.data == nullptr) {
    pu.data = &dummy;
  }
  if (pvt.data == nullptr) {
    pvt.data = &dummy;
  }
  status = internal_factor::SvdRun(*path, a.space(), *m, Data(*sv), pu, pvt);
  if (!status.ok()) {
    return status;
  }
  return Scatter(static_cast<const T*>(Data(*sv)), s);
}

template <FactorScalar T>
Status SymmetricEigen(EigenVectors vectors, const ArrayView<T, 2>& a,
                      const ArrayView<T, 1>& w) noexcept {
  if (vectors != EigenVectors::kNo && vectors != EigenVectors::kYes) {
    return Status(ErrorCode::kInvalidArgument,
                  "an eigenvector option outside the enumerators");
  }
  Result<Matrix<T>> m = MatrixOf(a);
  if (!m.ok()) {
    return m.status();
  }
  if (m->cols != m->rows || w.size() != m->rows) {
    return BadShape();
  }
  Status status = SameSpace(a.space(), {w.space()});
  if (status.ok()) {
    status = CheckWritten(SpanOf(w), {SpanOf(a)});
  }
  if (!status.ok()) {
    return status;
  }
  Result<Path> path = Route(a.space(), true, {m->rows, m->ld});
  Result<Buffer<T>> wv = Scratch<T>(m->rows);
  if (!path.ok() || !wv.ok()) {
    return !path.ok() ? path.status() : wv.status();
  }
  Result<T> largest = Largest(Const(*m), a.space(), true);
  if (!largest.ok()) {
    return largest.status();
  }
  const bool want = vectors == EigenVectors::kYes;
  bool converged = true;
  if (*path == Path::kImce) {
    Result<bool> done =
        internal_factor::SymmetricEigenImce(want, *m, *largest, Data(*wv));
    if (!done.ok()) {
      return done.status();
    }
    converged = *done;
  } else {
    status =
        *path == Path::kLapack
            ? internal_factor::LapackSyev(want, *m, Data(*wv), &converged)
            : internal_factor::CusolverSyevd(want, *m, Data(*wv), &converged);
    if (!status.ok()) {
      return status;
    }
  }
  if (!converged) {
    return internal_factor::NotConverged("the symmetric eigenproblem");
  }
  return Scatter(static_cast<const T*>(Data(*wv)), w);
}

template <FactorScalar T>
Status GeneralEigenvalues(const ArrayView<T, 2>& a, const ArrayView<T, 1>& wr,
                          const ArrayView<T, 1>& wi) noexcept {
  Result<Matrix<T>> m = MatrixOf(a);
  if (!m.ok()) {
    return m.status();
  }
  const index_t n = m->rows;
  if (m->cols != n || wr.size() != n || wi.size() != n) {
    return BadShape();
  }
  Status status = SameSpace(a.space(), {wr.space(), wi.space()});
  if (status.ok()) {
    status = CheckWritten(SpanOf(wr), {SpanOf(a), SpanOf(wi)});
  }
  if (status.ok()) {
    status = CheckWritten(SpanOf(wi), {SpanOf(a), SpanOf(wr)});
  }
  if (!status.ok()) {
    return status;
  }
  Result<Path> path = Route(a.space(), false, {m->rows, m->ld});
  Result<Buffer<T>> re = Scratch<T>(n);
  Result<Buffer<T>> im = Scratch<T>(n);
  if (!path.ok()) {
    return path.status();
  }
  if (!re.ok() || !im.ok()) {
    return Status(ErrorCode::kAllocation, "the scratch of the eigenvalues");
  }
  Result<T> largest = Largest(Const(*m), a.space(), false);
  if (!largest.ok()) {
    return largest.status();
  }
  bool converged = true;
  if (*path == Path::kLapack) {
    status = internal_factor::LapackGeev(*m, Data(*re), Data(*im), &converged);
    if (!status.ok()) {
      return status;
    }
  } else {
    converged =
        internal_factor::GeneralEigenImce(*m, *largest, Data(*re), Data(*im));
  }
  if (!converged) {
    return internal_factor::NotConverged("the general eigenvalue iteration");
  }
  status = Scatter(static_cast<const T*>(Data(*re)), wr);
  if (!status.ok()) {
    return status;
  }
  return Scatter(static_cast<const T*>(Data(*im)), wi);
}

template <FactorScalar T>
Result<T> Determinant(const ArrayView<T, 2>& a,
                      const ArrayView<index_t, 1>& pivots) noexcept {
  Result<Matrix<T>> m = internal_factor::SquareWithPivots(a, pivots);
  if (!m.ok()) {
    return m.status();
  }
  Result<Path> path = Route(a.space(), false, {m->rows, m->ld});
  Result<Buffer<index_t>> piv = Scratch<index_t>(m->rows);
  if (!path.ok() || !piv.ok()) {
    return !path.ok() ? path.status() : piv.status();
  }
  bool factored = false;
  Status status =
      internal_factor::FactorLu(*path, a.space(), *m, Data(*piv), &factored);
  if (factored) {
    Status written = Scatter(static_cast<const index_t*>(Data(*piv)), pivots);
    if (!written.ok()) {
      return written;
    }
  }
  if (!status.ok()) {
    return status;
  }
  return internal_factor::DeterminantOf(Const(*m), Data(*piv));
}

template <FactorScalar T>
Status Inverse(const ArrayView<T, 2>& a, const ArrayView<index_t, 1>& pivots,
               const ArrayView<T, 2>& inverse) noexcept {
  Result<Matrix<T>> m = internal_factor::SquareWithPivots(a, pivots);
  Result<Matrix<T>> mi = MatrixOf(inverse);
  if (!m.ok() || !mi.ok()) {
    return !m.ok() ? m.status() : mi.status();
  }
  if (mi->rows != m->rows || mi->cols != m->rows) {
    return BadShape();
  }
  Status status = SameSpace(a.space(), {inverse.space()});
  if (status.ok()) {
    status = CheckWritten(SpanOf(inverse), {SpanOf(a), SpanOf(pivots)});
  }
  if (!status.ok()) {
    return status;
  }
  Result<Path> path = Route(a.space(), false, {m->rows, m->ld, mi->ld});
  Result<Buffer<index_t>> piv = Scratch<index_t>(m->rows);
  if (!path.ok() || !piv.ok()) {
    return !path.ok() ? path.status() : piv.status();
  }
  bool factored = false;
  status =
      internal_factor::FactorLu(*path, a.space(), *m, Data(*piv), &factored);
  if (factored) {
    Status written = Scatter(static_cast<const index_t*>(Data(*piv)), pivots);
    if (!written.ok()) {
      return written;
    }
  }
  if (!status.ok()) {
    return status;
  }
  for (index_t j = 0; j < mi->cols; ++j) {
    for (index_t i = 0; i < mi->rows; ++i) {
      (*mi)(i, j) = i == j ? T{1} : T{0};
    }
  }
  if (*path == Path::kLapack) {
    status = internal_factor::LapackGetrs(Const(*m), Data(*piv), *mi);
  } else {
    internal_factor::LuSolveKernel(Const(*m), Data(*piv), *mi);
  }
  return status.ok() ? internal_factor::FiniteSolution(Const(*mi), a.space())
                     : status;
}

// NOLINTBEGIN(bugprone-macro-parentheses)
#define IMCE_FACTOR_INSTANTIATE(T)                                            \
  template Status LuFactor<T>(const ArrayView<T, 2>&,                         \
                              const ArrayView<index_t, 1>&) noexcept;         \
  template Status LuSolve<T>(                                                 \
      const std::type_identity_t<ReadOnlyArrayView<T, 2>>&,                   \
      const ReadOnlyArrayView<index_t, 1>&, const ArrayView<T, 2>&) noexcept; \
  template Status CholeskyFactor<T>(const ArrayView<T, 2>&) noexcept;         \
  template Status CholeskySolve<T>(                                           \
      const std::type_identity_t<ReadOnlyArrayView<T, 2>>&,                   \
      const ArrayView<T, 2>&) noexcept;                                       \
  template Status LdltFactor<T>(const ArrayView<T, 2>&,                       \
                                const ArrayView<index_t, 1>&) noexcept;       \
  template Status LdltSolve<T>(                                               \
      const std::type_identity_t<ReadOnlyArrayView<T, 2>>&,                   \
      const ReadOnlyArrayView<index_t, 1>&, const ArrayView<T, 2>&) noexcept; \
  template Status QrFactor<T>(const ArrayView<T, 2>&,                         \
                              const ArrayView<T, 1>&) noexcept;               \
  template Status QrPivotedFactor<T>(const ArrayView<T, 2>&,                  \
                                     const ArrayView<index_t, 1>&,            \
                                     const ArrayView<T, 1>&) noexcept;        \
  template Status QrApplyQ<T>(                                                \
      QrOperation, const std::type_identity_t<ReadOnlyArrayView<T, 2>>&,      \
      const std::type_identity_t<ReadOnlyArrayView<T, 1>>&,                   \
      const ArrayView<T, 2>&) noexcept;                                       \
  template Status LeastSquares<T>(const ArrayView<T, 2>&,                     \
                                  const ArrayView<T, 2>&) noexcept;           \
  template Status SingularValues<T>(const ArrayView<T, 2>&,                   \
                                    const ArrayView<T, 1>&) noexcept;         \
  template Status Svd<T>(const ArrayView<T, 2>&, const ArrayView<T, 1>&,      \
                         const ArrayView<T, 2>&,                              \
                         const ArrayView<T, 2>&) noexcept;                    \
  template Status SymmetricEigen<T>(EigenVectors, const ArrayView<T, 2>&,     \
                                    const ArrayView<T, 1>&) noexcept;         \
  template Status GeneralEigenvalues<T>(const ArrayView<T, 2>&,               \
                                        const ArrayView<T, 1>&,               \
                                        const ArrayView<T, 1>&) noexcept;     \
  template Result<T> Determinant<T>(const ArrayView<T, 2>&,                   \
                                    const ArrayView<index_t, 1>&) noexcept;   \
  template Status Inverse<T>(const ArrayView<T, 2>&,                          \
                             const ArrayView<index_t, 1>&,                    \
                             const ArrayView<T, 2>&) noexcept;
// NOLINTEND(bugprone-macro-parentheses)

IMCE_FACTOR_INSTANTIATE(float)
IMCE_FACTOR_INSTANTIATE(double)

#undef IMCE_FACTOR_INSTANTIATE

}  // namespace imce
