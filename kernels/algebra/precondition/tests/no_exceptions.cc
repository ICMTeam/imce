// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.algebra.precondition.
// no_exceptions: the public headers of the preconditioners, through the
// layer's umbrella header, must compile without exceptions
// (CODING_STANDARD 3.8), with every factory and every preconditioner's
// Apply() and Diagonal() instantiated for float and double.
#include "imce/foundation.h"
#include "imce/kernels.h"

// A named namespace: the functions below then have external linkage, which
// no compiler reports as unused.
namespace imce::internal_precondition_no_exceptions {

template <class T>
Status Use(const LinearOperator<T>& m) {
  Result<Array<T, 1>> x =
      CreateArray<T, 1>(MemorySpace::kHost, *MakeExtents(m.rows()));
  Result<Array<T, 1>> y =
      CreateArray<T, 1>(MemorySpace::kHost, *MakeExtents(m.rows()));
  if (!x.ok() || !y.ok()) {
    return Status(ErrorCode::kAllocation, "no memory");
  }
  Status applied = m.Apply(Transpose::kNo, T{1}, x->view(), T{0}, y->view());
  if (!applied.ok()) {
    return applied;
  }
  return m.Diagonal(y->view());
}

template <class T>
Status Instantiate(const CsrMatrix<T>& a, const LinearOperator<T>& op) {
  PreconditionerReport report;
  Result<JacobiPreconditioner<T>> jacobi = MakeJacobi<T>(a, &report);
  Result<BlockJacobiPreconditioner<T>> block =
      MakeBlockJacobi<T>(a, BlockJacobiOptions{}, &report);
  Result<SsorPreconditioner<T>> ssor = MakeSsor<T>(a, SsorOptions<T>{});
  Result<IncompleteLuPreconditioner<T>> ilu0 = MakeIlu0<T>(a, &report);
  Result<IncompleteLuPreconditioner<T>> ilut =
      MakeIlut<T>(a, IlutOptions<T>{}, &report);
  Result<IncompleteCholeskyPreconditioner<T>> ic0 = MakeIc0<T>(a, &report);
  Result<ChebyshevPreconditioner<T>> chebyshev =
      MakeChebyshev<T>(op, ChebyshevOptions<T>{});
  Result<SparseApproximateInverse<T>> spai =
      MakeSparseApproximateInverse<T>(a, &report);
  if (!jacobi.ok() || !block.ok() || !ssor.ok() || !ilu0.ok() || !ilut.ok() ||
      !ic0.ok() || !chebyshev.ok() || !spai.ok()) {
    return Status(ErrorCode::kNumerical, "not made");
  }
  for (const LinearOperator<T>* m :
       {static_cast<const LinearOperator<T>*>(&*jacobi),
        static_cast<const LinearOperator<T>*>(&*block),
        static_cast<const LinearOperator<T>*>(&*ssor),
        static_cast<const LinearOperator<T>*>(&*ilu0),
        static_cast<const LinearOperator<T>*>(&*ilut),
        static_cast<const LinearOperator<T>*>(&*ic0),
        static_cast<const LinearOperator<T>*>(&*chebyshev),
        static_cast<const LinearOperator<T>*>(&*spai)}) {
    Status used = Use<T>(*m);
    if (!used.ok()) {
      return used;
    }
  }
  return Status::Ok();
}

template Status Instantiate<float>(const CsrMatrix<float>&,
                                   const LinearOperator<float>&);
template Status Instantiate<double>(const CsrMatrix<double>&,
                                    const LinearOperator<double>&);

}  // namespace imce::internal_precondition_no_exceptions
