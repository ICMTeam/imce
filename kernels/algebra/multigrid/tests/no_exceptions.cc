// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.algebra.multigrid.
// no_exceptions: the public headers of multigrid, through the layer's
// umbrella header, must compile without exceptions (CODING_STANDARD 3.8),
// with every setup, solve and the preconditioner instantiated for float
// and double.
#include "imce/foundation.h"
#include "imce/kernels.h"

// A named namespace: the functions below then have external linkage, which
// no compiler reports as unused.
namespace imce::internal_multigrid_no_exceptions {

template <class T>
Status Instantiate(const CsrMatrix<T>& a) {
  MultigridReport report;
  Result<Multigrid<T>> geometric = MakeGeometricMultigrid<T>(
      a, MultigridGrid{1, {a.rows(), 1, 1}}, MultigridOptions{}, &report);
  Result<Multigrid<T>> algebraic = MakeAlgebraicMultigrid<T>(
      a, AlgebraicMultigridOptions{}, MultigridOptions{}, &report);
  if (!geometric.ok() || !algebraic.ok()) {
    return Status(ErrorCode::kNumerical, "no hierarchy");
  }
  Result<Array<T, 1>> b =
      CreateArray<T, 1>(MemorySpace::kHost, *MakeExtents(a.rows()));
  Result<Array<T, 1>> x =
      CreateArray<T, 1>(MemorySpace::kHost, *MakeExtents(a.rows()));
  if (!b.ok() || !x.ok()) {
    return Status(ErrorCode::kAllocation, "no memory");
  }
  MultigridSolveReport solved;
  Status s = SolveMultigrid<T>(*geometric, b->view(), x->view(),
                               MultigridSolveOptions{}, solved);
  if (!s.ok()) {
    return s;
  }
  s = SolveFullMultigrid<T>(*algebraic, b->view(), x->view(),
                            FullMultigridOptions{}, solved);
  if (!s.ok()) {
    return s;
  }
  Result<MultigridPreconditioner<T>> pc =
      MakeMultigridPreconditioner<T>(*geometric, MultigridCycle::kV);
  if (!pc.ok()) {
    return pc.status();
  }
  return pc->Apply(Transpose::kNo, T{1}, b->view(), T{0}, x->view());
}

Status UseFloat(const CsrMatrix<float>& a) { return Instantiate<float>(a); }
Status UseDouble(const CsrMatrix<double>& a) { return Instantiate<double>(a); }

}  // namespace imce::internal_multigrid_no_exceptions
