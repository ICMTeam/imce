// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.algebra.operator.
// no_exceptions: the public headers of the operator interface, through the
// layer's umbrella header, must compile without exceptions
// (CODING_STANDARD 3.8), with each factory and member instantiated.
#include <span>
#include <utility>

#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(const ReadOnlyArrayView<double, 2>& a,
                                          const ReadOnlyArrayView<double, 1>& x,
                                          const ArrayView<double, 1>& y,
                                          CsrMatrix<double>&& csr) {
  Result<DenseOperator<double>> dense = MakeDenseOperator<double>(a);
  Result<BandedOperator<double>> banded =
      MakeBandedOperator<double>(2, 0, 0, a);
  Result<SparseOperator<double>> sparse =
      MakeSparseOperator<double>(std::move(csr));
  auto apply = [](Transpose, const ReadOnlyArrayView<double, 1>&,
                  const ArrayView<double, 1>&) { return Status::Ok(); };
  auto diagonal = [](const ArrayView<double, 1>&) { return Status::Ok(); };
  auto probed = MakeCallbackOperator<double>(2, 2, MemorySpace::kHost, apply);
  auto given =
      MakeCallbackOperator<double>(2, 2, MemorySpace::kHost, apply, diagonal);
  if (!dense.ok() || !banded.ok() || !sparse.ok() || !probed.ok() ||
      !given.ok()) {
    return Status(ErrorCode::kInternal, "factory");
  }
  Result<SumOperator<double>> sum =
      MakeSumOperator<double>(1.0, *dense, 2.0, *banded);
  Result<ProductOperator<double>> product =
      MakeProductOperator<double>(*dense, *sparse);
  Result<ShiftOperator<double>> shift = MakeShiftOperator<double>(*probed, 1.0);
  const LinearOperator<double>* blocks[] = {&*given};
  const index_t extents[] = {2};
  Result<BlockOperator<double>> block = MakeBlockOperator<double>(
      MemorySpace::kHost, std::span<const index_t>(extents),
      std::span<const index_t>(extents),
      std::span<const LinearOperator<double>* const>(blocks));
  if (!sum.ok() || !product.ok() || !shift.ok() || !block.ok() ||
      !InOperatorDomain(1.0F)) {
    return Status(ErrorCode::kInternal, "composite");
  }
  const LinearOperator<double>& any = *block;
  Status applied = any.Apply(Transpose::kNo, 1.0, x, 0.0, y);
  if (!applied.ok()) {
    return applied;
  }
  return any.Diagonal(y);
}

}  // namespace
}  // namespace imce
