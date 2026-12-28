// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.algebra.direct.no_exceptions:
// the public headers of the direct solves, through the layer's umbrella
// header, must compile without exceptions (CODING_STANDARD 3.8). The
// foundation umbrella provides the foundation types the calls use.
#include <vector>

#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(const ArrayView<double, 2>& a,
                                          const ArrayView<double, 2>& x,
                                          const CsrMatrix<double>& s,
                                          const ArrayView<double, 1>& v,
                                          const ArrayView<double, 1>& w) {
  Result<MatrixStructure> structure = AnalyzeStructure(a);
  if (!structure.ok()) {
    return structure.status();
  }
  if (!DirectMethodAdmissible(ChooseDirectMethod(*structure), *structure) ||
      DirectMethodCost(DirectMethod::kLu, *structure) < 0.0) {
    return Status(ErrorCode::kInternal, "choice");
  }
  Result<DirectFactorization> dense = FactorDirect(a, DirectChoice::kLu);
  if (!dense.ok()) {
    return dense.status();
  }
  if (Status solved = dense->Solve(a, x); !solved.ok()) {
    return solved;
  }
  Result<std::vector<index_t>> order =
      FillReducingOrdering(s, FillOrdering::kMinimumDegree);
  if (!order.ok()) {
    return order.status();
  }
  Result<SparseFactorization> sparse = FactorSparse(s, SparseDirectOptions());
  if (!sparse.ok()) {
    return sparse.status();
  }
  if (sparse->factor_entries() < 0 || sparse->pivot_rows().size() > 1 ||
      sparse->permutation().empty() || sparse->rows() < 0 ||
      sparse->method() == DirectMethod::kQr || dense->structure().rows < 0) {
    return Status(ErrorCode::kInternal, "accessors");
  }
  return sparse->Solve(v, w);
}

}  // namespace
}  // namespace imce
