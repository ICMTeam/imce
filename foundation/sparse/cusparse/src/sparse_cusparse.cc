// SPDX-License-Identifier: Apache-2.0
// The cuSPARSE provider of foundation.sparse (CTX-F-FACTOR A3, ADR 0016;
// sparse_cusparse.h). The checks of sparse_blas.h and the layout checks
// are made in every build. In a build with IMCE_WITH_CUSPARSE each routine
// then calls the generic API of cuSPARSE (cusparseSpMV with
// CUSPARSE_SPMV_CSR_ALG2, cusparseSpMM with CUSPARSE_SPMM_ALG_DEFAULT,
// cusparseSpSV) on 64-bit indices, on the default stream, with its
// workspace allocated on the device through foundation.runtime, and waits
// for the device (Fence) before it returns. The cases sparse_blas.h
// computes without reading the matrix (alpha = 0, no stored entry, no
// column) scale the output on the host through a copy, element by
// element, and a zero beta clears the output with cudaMemset2D before
// cuSPARSE runs, so that cuSPARSE never reads it. Each host thread creates
// its own handle on first use and keeps it for the life of the thread
// (never destroyed, as in foundation/linalg/factor). Without the provider
// every routine that passes the checks returns ErrorCode::kUnavailable.
#include "imce/foundation/sparse/sparse_cusparse.h"

#include <algorithm>
#include <cstdint>
#include <type_traits>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_blas.h"
#include "imce/foundation/sparse/sparse_formats.h"

#ifdef IMCE_WITH_CUSPARSE
#include <cuda_runtime_api.h>
#include <cusparse.h>
#include <driver_types.h>
#include <library_types.h>

#include <cstddef>
#include <utility>

#include "imce/foundation/array/scalars/complex.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/device.h"
#endif

namespace imce {

namespace {

// The orders of a dense matrix cuSPARSE can describe: column-major (stride
// 1 down a column, a leading dimension of at least the rows) and
// row-major (stride 1 along a row, a leading dimension of at least the
// columns). A stride of a dimension of extent 1 is never used, and a
// matrix without elements admits both orders.
struct Orders {
  bool column = false;
  bool row = false;
};

template <class View>
Orders OrdersOf(const View& v) noexcept {
  const index_t rows = v.extent(0);
  const index_t cols = v.extent(1);
  if (rows == 0 || cols == 0) {
    return {true, true};
  }
  const index_t s0 = v.layout().stride(0);
  const index_t s1 = v.layout().stride(1);
  return {(rows == 1 || s0 == 1) && (cols == 1 || s1 >= rows),
          (cols == 1 || s1 == 1) && (rows == 1 || s0 >= cols)};
}

// The order both B and C admit (column-major when both orders do), or
// none.
enum class Order : std::uint8_t { kColumn, kRow, kNone };

template <class B, class C>
Order CommonOrder(const B& b, const C& c) noexcept {
  const Orders ob = OrdersOf(b);
  const Orders oc = OrdersOf(c);
  if (ob.column && oc.column) {
    return Order::kColumn;
  }
  if (ob.row && oc.row) {
    return Order::kRow;
  }
  return Order::kNone;
}

// The leading dimension of v in `order`: its stride, or, where that
// stride is never used (one column, or one row), the least valid one.
template <class View>
index_t LeadingDimension(const View& v, Order order) noexcept {
  if (order == Order::kColumn) {
    return v.extent(1) > 1 ? v.layout().stride(1)
                           : std::max<index_t>(v.extent(0), 1);
  }
  return v.extent(0) > 1 ? v.layout().stride(0)
                         : std::max<index_t>(v.extent(1), 1);
}

template <class View>
bool Contiguous(const View& v) noexcept {
  return v.extent(0) <= 1 || v.layout().stride(0) == 1;
}

Status BadLayout() noexcept {
  return Status(ErrorCode::kInvalidArgument,
                "an operand has a layout the cuSPARSE provider cannot "
                "describe");
}

// The checks after those of sparse_blas.h that every build makes: the
// provider, then the space.
Status Available(MemorySpace space) noexcept {
  if (!CusparseProviderBuilt()) {
    return Status(ErrorCode::kUnavailable,
                  "the cuSPARSE provider was not built (IMCE_WITH_CUSPARSE)");
  }
  if (space != MemorySpace::kDevice) {
    return Status(ErrorCode::kMemoryAccess,
                  "the cuSPARSE provider takes device operands only");
  }
  return Status::Ok();
}

// The output of a product as segments of contiguous elements: `count`
// segments of `length` elements, `step` elements apart.
template <class T>
struct Segments {
  T* data = nullptr;
  index_t count = 0;
  index_t length = 0;
  index_t step = 0;
};

template <class T>
Segments<T> SegmentsOf(const ArrayView<T, 1>& y) noexcept {
  return {y.data(), 1, y.extent(0), y.extent(0)};
}

template <class T>
Segments<T> SegmentsOf(const ArrayView<T, 2>& c, Order order) noexcept {
  const index_t ld = LeadingDimension(c, order);
  if (order == Order::kColumn) {
    return {c.data(), c.extent(1), c.extent(0), ld};
  }
  return {c.data(), c.extent(0), c.extent(1), ld};
}

}  // namespace

#ifdef IMCE_WITH_CUSPARSE

bool CusparseProviderBuilt() noexcept { return true; }

namespace {

Status FromCusparse(cusparseStatus_t status, const char* routine) noexcept {
  if (status == CUSPARSE_STATUS_SUCCESS) {
    return Status::Ok();
  }
  const ErrorCode code = status == CUSPARSE_STATUS_ALLOC_FAILED
                             ? ErrorCode::kAllocation
                             : ErrorCode::kProvider;
  return Status(code, routine, "cusparse", static_cast<std::int64_t>(status));
}

Status FromCuda(cudaError_t error, const char* routine) noexcept {
  if (error == cudaSuccess) {
    return Status::Ok();
  }
  const ErrorCode code = error == cudaErrorMemoryAllocation
                             ? ErrorCode::kAllocation
                             : ErrorCode::kProvider;
  return Status(code, routine, "cuda", static_cast<std::int64_t>(error));
}

// The handle of the calling thread, created on first use.
Result<cusparseHandle_t> Handle() noexcept {
  thread_local cusparseHandle_t handle = nullptr;
  if (handle == nullptr) {
    const Status created =
        FromCusparse(cusparseCreate(&handle), "cusparseCreate");
    if (!created.ok()) {
      handle = nullptr;
      return created;
    }
  }
  return handle;
}

template <class T>
constexpr cudaDataType kType = std::is_same_v<T, float>            ? CUDA_R_32F
                               : std::is_same_v<T, double>         ? CUDA_R_64F
                               : std::is_same_v<T, Complex<float>> ? CUDA_C_32F
                                                                   : CUDA_C_64F;

// Owns a descriptor and destroys it with `Destroy`.
template <class D, auto Destroy>
class Owned {
 public:
  Owned() noexcept = default;
  Owned(const Owned&) = delete;
  Owned& operator=(const Owned&) = delete;
  Owned(Owned&&) = delete;
  Owned& operator=(Owned&&) = delete;
  ~Owned() {
    if (d_ != nullptr) {
      static_cast<void>(Destroy(d_));
    }
  }
  D* out() noexcept { return &d_; }
  [[nodiscard]] D get() const noexcept { return d_; }

 private:
  D d_ = nullptr;
};

using SpMat = Owned<cusparseSpMatDescr_t, cusparseDestroySpMat>;
using ConstVec = Owned<cusparseConstDnVecDescr_t, cusparseDestroyDnVec>;
using Vec = Owned<cusparseDnVecDescr_t, cusparseDestroyDnVec>;
using ConstMat = Owned<cusparseConstDnMatDescr_t, cusparseDestroyDnMat>;
using Mat = Owned<cusparseDnMatDescr_t, cusparseDestroyDnMat>;
using SpSv = Owned<cusparseSpSVDescr_t, cusparseSpSV_destroyDescr>;

// Describes A, with 64-bit indices.
template <class T>
Status DescribeCsr(const CsrMatrix<T>& a, SpMat* out) noexcept {
  const internal_sparse::CsrArrays<T> m = internal_sparse::ArraysOf(a);
  // cuSPARSE takes non-const pointers for a descriptor it may modify; this
  // file only passes the descriptor to routines that read A.
  return FromCusparse(
      cusparseCreateCsr(
          out->out(), a.rows(), a.cols(), a.entries(),
          const_cast<index_t*>(m.offsets),  // NOLINT(*-const-cast)
          const_cast<index_t*>(m.indices),  // NOLINT(*-const-cast)
          const_cast<T*>(m.values),         // NOLINT(*-const-cast)
          CUSPARSE_INDEX_64I, CUSPARSE_INDEX_64I, CUSPARSE_INDEX_BASE_ZERO,
          kType<T>),
      "cusparseCreateCsr");
}

// A device workspace of at least `bytes` bytes (at least 1).
Result<Buffer<unsigned char>> Workspace(std::size_t bytes) noexcept {
  return CreateBuffer<unsigned char>(
      MemorySpace::kDevice,
      static_cast<index_t>(std::max<std::size_t>(bytes, 1)));
}

// Waits for the device after `called`, reporting the first failure.
Status Finish(Status called) noexcept {
  const Status waited = Fence(MemorySpace::kDevice);
  return called.ok() ? waited : called;
}

// Sets the output to beta y without reading A: to zero without reading it
// when beta = 0, otherwise through a host copy, segment by segment.
template <class T>
Status ScaleOutput(const Segments<T>& y, T beta) noexcept {
  const auto bytes = static_cast<std::size_t>(y.length) * sizeof(T);
  if (beta == T{}) {
    const auto pitch = static_cast<std::size_t>(y.step) * sizeof(T);
    return Finish(FromCuda(cudaMemset2D(y.data, pitch, 0, bytes,
                                        static_cast<std::size_t>(y.count)),
                           "cudaMemset2D"));
  }
  // The host copy of one segment, allocated with a reported failure.
  Result<Buffer<T>> buffer = CreateBuffer<T>(MemorySpace::kHost, y.length);
  if (!buffer.ok()) {
    return buffer.status();
  }
  T* host = buffer->view().data();
  for (index_t s = 0; s < y.count; ++s) {
    T* segment = y.data + (s * y.step);
    Status copied = internal_buffer::CopyBytes(
        host, MemorySpace::kHost, segment, MemorySpace::kDevice, bytes);
    if (!copied.ok()) {
      return copied;
    }
    for (index_t i = 0; i < y.length; ++i) {
      host[i] = beta * host[i];
    }
    copied = internal_buffer::CopyBytes(segment, MemorySpace::kDevice, host,
                                        MemorySpace::kHost, bytes);
    if (!copied.ok()) {
      return copied;
    }
  }
  return Status::Ok();
}

// Clears the output when beta = 0, so that cuSPARSE does not read it.
template <class T>
Status ClearForZeroBeta(const Segments<T>& y, T beta) noexcept {
  return beta == T{} ? ScaleOutput(y, beta) : Status::Ok();
}

template <class T>
Status SpMv(T alpha, const CsrMatrix<T>& a, const ReadOnlyArrayView<T, 1>& x,
            T beta, const ArrayView<T, 1>& y) noexcept {
  Result<cusparseHandle_t> handle = Handle();
  if (!handle.ok()) {
    return handle.status();
  }
  SpMat ad;
  ConstVec xd;
  Vec yd;
  Status s = DescribeCsr(a, &ad);
  if (s.ok()) {
    s = FromCusparse(
        cusparseCreateConstDnVec(xd.out(), x.extent(0), x.data(), kType<T>),
        "cusparseCreateConstDnVec");
  }
  if (s.ok()) {
    s = FromCusparse(
        cusparseCreateDnVec(yd.out(), y.extent(0), y.data(), kType<T>),
        "cusparseCreateDnVec");
  }
  std::size_t bytes = 0;
  if (s.ok()) {
    s = FromCusparse(
        cusparseSpMV_bufferSize(*handle, CUSPARSE_OPERATION_NON_TRANSPOSE,
                                &alpha, ad.get(), xd.get(), &beta, yd.get(),
                                kType<T>, CUSPARSE_SPMV_CSR_ALG2, &bytes),
        "cusparseSpMV_bufferSize");
  }
  if (!s.ok()) {
    return s;
  }
  Result<Buffer<unsigned char>> work = Workspace(bytes);
  if (!work.ok()) {
    return work.status();
  }
  return Finish(FromCusparse(
      cusparseSpMV(*handle, CUSPARSE_OPERATION_NON_TRANSPOSE, &alpha, ad.get(),
                   xd.get(), &beta, yd.get(), kType<T>, CUSPARSE_SPMV_CSR_ALG2,
                   work->view().data()),
      "cusparseSpMV"));
}

template <class T>
Status DescribeDense(const ReadOnlyArrayView<T, 2>& v, cusparseOrder_t order,
                     ConstMat* out) noexcept {
  const index_t ld =
      order == CUSPARSE_ORDER_COL ? v.layout().stride(1) : v.layout().stride(0);
  return FromCusparse(
      cusparseCreateConstDnMat(out->out(), v.extent(0), v.extent(1), ld,
                               v.data(), kType<T>, order),
      "cusparseCreateConstDnMat");
}

template <class T>
Status SpMm(T alpha, const CsrMatrix<T>& a, const ReadOnlyArrayView<T, 2>& b,
            T beta, const ArrayView<T, 2>& c) noexcept {
  Result<cusparseHandle_t> handle = Handle();
  if (!handle.ok()) {
    return handle.status();
  }
  const Order common = CommonOrder(b, c);
  const cusparseOrder_t order =
      common == Order::kColumn ? CUSPARSE_ORDER_COL : CUSPARSE_ORDER_ROW;
  const index_t ldc = LeadingDimension(c, common);
  SpMat ad;
  ConstMat bd;
  Mat cd;
  Status s = DescribeCsr(a, &ad);
  if (s.ok()) {
    s = DescribeDense(b, order, &bd);
  }
  if (s.ok()) {
    s = FromCusparse(cusparseCreateDnMat(cd.out(), c.extent(0), c.extent(1),
                                         ldc, c.data(), kType<T>, order),
                     "cusparseCreateDnMat");
  }
  std::size_t bytes = 0;
  const cusparseOperation_t op = CUSPARSE_OPERATION_NON_TRANSPOSE;
  if (s.ok()) {
    s = FromCusparse(cusparseSpMM_bufferSize(
                         *handle, op, op, &alpha, ad.get(), bd.get(), &beta,
                         cd.get(), kType<T>, CUSPARSE_SPMM_ALG_DEFAULT, &bytes),
                     "cusparseSpMM_bufferSize");
  }
  if (!s.ok()) {
    return s;
  }
  Result<Buffer<unsigned char>> work = Workspace(bytes);
  if (!work.ok()) {
    return work.status();
  }
  return Finish(FromCusparse(
      cusparseSpMM(*handle, op, op, &alpha, ad.get(), bd.get(), &beta, cd.get(),
                   kType<T>, CUSPARSE_SPMM_ALG_DEFAULT, work->view().data()),
      "cusparseSpMM"));
}

// Describes the triangle and diagonal of A for cusparseSpSV.
template <class T>
Status DescribeTriangle(const CsrMatrix<T>& a, bool lower, bool unit,
                        SpMat* out) noexcept {
  Status s = DescribeCsr(a, out);
  cusparseFillMode_t fill =
      lower ? CUSPARSE_FILL_MODE_LOWER : CUSPARSE_FILL_MODE_UPPER;
  cusparseDiagType_t diag =
      unit ? CUSPARSE_DIAG_TYPE_UNIT : CUSPARSE_DIAG_TYPE_NON_UNIT;
  if (s.ok()) {
    s = FromCusparse(
        cusparseSpMatSetAttribute(out->get(), CUSPARSE_SPMAT_FILL_MODE, &fill,
                                  sizeof(fill)),
        "cusparseSpMatSetAttribute");
  }
  if (s.ok()) {
    s = FromCusparse(
        cusparseSpMatSetAttribute(out->get(), CUSPARSE_SPMAT_DIAG_TYPE, &diag,
                                  sizeof(diag)),
        "cusparseSpMatSetAttribute");
  }
  return s;
}

template <class T>
Status SpSvSolve(bool lower, bool unit, T alpha, const CsrMatrix<T>& a,
                 const ReadOnlyArrayView<T, 1>& b,
                 const ArrayView<T, 1>& x) noexcept {
  Result<cusparseHandle_t> handle = Handle();
  if (!handle.ok()) {
    return handle.status();
  }
  SpMat ad;
  ConstVec bd;
  Vec xd;
  SpSv sv;
  Status s = DescribeTriangle(a, lower, unit, &ad);
  if (s.ok()) {
    s = FromCusparse(
        cusparseCreateConstDnVec(bd.out(), b.extent(0), b.data(), kType<T>),
        "cusparseCreateConstDnVec");
  }
  if (s.ok()) {
    s = FromCusparse(
        cusparseCreateDnVec(xd.out(), x.extent(0), x.data(), kType<T>),
        "cusparseCreateDnVec");
  }
  if (s.ok()) {
    s = FromCusparse(cusparseSpSV_createDescr(sv.out()),
                     "cusparseSpSV_createDescr");
  }
  const cusparseOperation_t op = CUSPARSE_OPERATION_NON_TRANSPOSE;
  std::size_t bytes = 0;
  if (s.ok()) {
    s = FromCusparse(cusparseSpSV_bufferSize(
                         *handle, op, &alpha, ad.get(), bd.get(), xd.get(),
                         kType<T>, CUSPARSE_SPSV_ALG_DEFAULT, sv.get(), &bytes),
                     "cusparseSpSV_bufferSize");
  }
  if (!s.ok()) {
    return s;
  }
  Result<Buffer<unsigned char>> work = Workspace(bytes);
  if (!work.ok()) {
    return work.status();
  }
  s = FromCusparse(
      cusparseSpSV_analysis(*handle, op, &alpha, ad.get(), bd.get(), xd.get(),
                            kType<T>, CUSPARSE_SPSV_ALG_DEFAULT, sv.get(),
                            work->view().data()),
      "cusparseSpSV_analysis");
  if (s.ok()) {
    s = FromCusparse(
        cusparseSpSV_solve(*handle, op, &alpha, ad.get(), bd.get(), xd.get(),
                           kType<T>, CUSPARSE_SPSV_ALG_DEFAULT, sv.get()),
        "cusparseSpSV_solve");
  }
  return Finish(std::move(s));
}

}  // namespace

#else  // IMCE_WITH_CUSPARSE

bool CusparseProviderBuilt() noexcept { return false; }

namespace {

// Never called: Available() refuses every call first.
template <class T>
Status Unbuilt() noexcept {
  return Status(ErrorCode::kInternal, "the cuSPARSE provider was not built");
}

template <class T>
Status ScaleOutput(const Segments<T>& /*y*/, T /*beta*/) noexcept {
  return Unbuilt<T>();
}
template <class T>
Status ClearForZeroBeta(const Segments<T>& /*y*/, T /*beta*/) noexcept {
  return Unbuilt<T>();
}
template <class T>
Status SpMv(T /*alpha*/, const CsrMatrix<T>& /*a*/,
            const ReadOnlyArrayView<T, 1>& /*x*/, T /*beta*/,
            const ArrayView<T, 1>& /*y*/) noexcept {
  return Unbuilt<T>();
}
template <class T>
Status SpMm(T /*alpha*/, const CsrMatrix<T>& /*a*/,
            const ReadOnlyArrayView<T, 2>& /*b*/, T /*beta*/,
            const ArrayView<T, 2>& /*c*/) noexcept {
  return Unbuilt<T>();
}
template <class T>
Status SpSvSolve(bool /*lower*/, bool /*unit*/, T /*alpha*/,
                 const CsrMatrix<T>& /*a*/,
                 const ReadOnlyArrayView<T, 1>& /*b*/,
                 const ArrayView<T, 1>& /*x*/) noexcept {
  return Unbuilt<T>();
}

}  // namespace

#endif  // IMCE_WITH_CUSPARSE

template <SparseScalar T>
Status CusparseMv(std::type_identity_t<T> alpha, const CsrMatrix<T>& a,
                  const std::type_identity_t<ReadOnlyArrayView<T, 1>>& x,
                  std::type_identity_t<T> beta,
                  const ArrayView<T, 1>& y) noexcept {
  Status checked = internal_sparse::CheckProduct(a, x, y, 0, 0);
  if (checked.ok() && (!Contiguous(x) || !Contiguous(y))) {
    checked = BadLayout();
  }
  if (checked.ok()) {
    checked = Available(a.space());
  }
  if (!checked.ok()) {
    return checked;
  }
  if (a.rows() == 0 || (alpha == T{} && beta == T{1})) {
    return Status::Ok();
  }
  if (alpha == T{} || a.entries() == 0 || a.cols() == 0) {
    return ScaleOutput(SegmentsOf(y), beta);
  }
  Status cleared = ClearForZeroBeta(SegmentsOf(y), beta);
  return cleared.ok() ? SpMv<T>(alpha, a, x, beta, y) : cleared;
}

template <SparseScalar T>
Status CusparseMm(std::type_identity_t<T> alpha, const CsrMatrix<T>& a,
                  const std::type_identity_t<ReadOnlyArrayView<T, 2>>& b,
                  std::type_identity_t<T> beta,
                  const ArrayView<T, 2>& c) noexcept {
  Status checked =
      internal_sparse::CheckProduct(a, b, c, b.extent(1), c.extent(1));
  const Order common = CommonOrder(b, c);
  if (checked.ok() && common == Order::kNone) {
    checked = BadLayout();
  }
  if (checked.ok()) {
    checked = Available(a.space());
  }
  if (!checked.ok()) {
    return checked;
  }
  if (a.rows() == 0 || c.extent(1) == 0 || (alpha == T{} && beta == T{1})) {
    return Status::Ok();
  }
  if (alpha == T{} || a.entries() == 0 || a.cols() == 0) {
    return ScaleOutput(SegmentsOf(c, common), beta);
  }
  Status cleared = ClearForZeroBeta(SegmentsOf(c, common), beta);
  return cleared.ok() ? SpMm<T>(alpha, a, b, beta, c) : cleared;
}

template <SparseScalar T>
Status CusparseTriangularSolve(
    SparseTriangle triangle, SparseDiagonal diagonal,
    std::type_identity_t<T> alpha, const CsrMatrix<T>& a,
    const std::type_identity_t<ReadOnlyArrayView<T, 1>>& b,
    const ArrayView<T, 1>& x) noexcept {
  Status checked =
      internal_sparse::CheckTriangular(triangle, diagonal, a, b, x);
  if (!checked.ok()) {
    return checked;
  }
  const bool lower = triangle == SparseTriangle::kLower;
  const bool unit = diagonal == SparseDiagonal::kUnit;
  // The refusal of a row without a stored diagonal entry, the last check of
  // sparse_blas.h (the levels themselves are not used).
  const Result<internal_sparse::Levels> levels =
      internal_sparse::LevelsOf(a, lower, unit);
  if (!levels.ok()) {
    return levels.status();
  }
  if (!Contiguous(b) || !Contiguous(x)) {
    return BadLayout();
  }
  checked = Available(a.space());
  if (!checked.ok()) {
    return checked;
  }
  if (a.rows() == 0) {
    return Status::Ok();
  }
  return SpSvSolve<T>(lower, unit, alpha, a, b, x);
}

#define IMCE_CUSPARSE_INSTANTIATE(T)                             \
  template Status CusparseMv<T>(                                 \
      std::type_identity_t<T>, const CsrMatrix<T>&,              \
      const std::type_identity_t<ReadOnlyArrayView<T, 1>>&,      \
      std::type_identity_t<T>, const ArrayView<T, 1>&) noexcept; \
  template Status CusparseMm<T>(                                 \
      std::type_identity_t<T>, const CsrMatrix<T>&,              \
      const std::type_identity_t<ReadOnlyArrayView<T, 2>>&,      \
      std::type_identity_t<T>, const ArrayView<T, 2>&) noexcept; \
  template Status CusparseTriangularSolve<T>(                    \
      SparseTriangle, SparseDiagonal, std::type_identity_t<T>,   \
      const CsrMatrix<T>&,                                       \
      const std::type_identity_t<ReadOnlyArrayView<T, 1>>&,      \
      const ArrayView<T, 1>&) noexcept;

IMCE_CUSPARSE_INSTANTIATE(float)
IMCE_CUSPARSE_INSTANTIATE(double)
IMCE_CUSPARSE_INSTANTIATE(Complex<float>)
IMCE_CUSPARSE_INSTANTIATE(Complex<double>)

#undef IMCE_CUSPARSE_INSTANTIATE

}  // namespace imce
