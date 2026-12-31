// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.algebra.decomposition.
// no_exceptions: the public headers of the decomposition module, through
// the layer's umbrella header, must compile without exceptions
// (CODING_STANDARD 3.8), with every public function called.
#include <span>
#include <vector>

#include "imce/foundation.h"
#include "imce/kernels.h"

// A named namespace: the functions below then have external linkage, which
// no compiler reports as unused.
namespace imce::internal_decomposition_no_exceptions {

Status UseSchwarz(const CsrMatrix<double>& a, std::span<const index_t> owner,
                  std::span<const double> points) {
  const std::vector<index_t> n{a.rows()};
  const std::vector<index_t> p{1};
  Result<std::vector<index_t>> grid = GridPartition(n, p);
  Result<std::vector<index_t>> rcb = CoordinateBisection(points, 1, 1);
  if (!grid.ok() || !rcb.ok()) {
    return Status(ErrorCode::kInvalidArgument, "no owners");
  }
  Result<SubdomainPartition> partition = MakeSubdomainPartition(a, owner, 1, 1);
  if (!partition.ok()) {
    return partition.status();
  }
  SchwarzReport report;
  Result<SchwarzPreconditioner> m =
      MakeSchwarz(a, *partition, SchwarzOptions{}, &report);
  return m.ok() ? Status::Ok() : m.status();
}

Status UseSubstructuring(const std::vector<Substructure>& subs,
                         const ReadOnlyArrayView<double, 1>& b,
                         const ArrayView<double, 1>& x,
                         const ArrayView<double, 1>& g) {
  SubstructuringReport built;
  Result<Substructuring> s = MakeSubstructuring(b.extent(0), subs, &built);
  if (!s.ok()) {
    return s.status();
  }
  Result<SchurComplement> schur = MakeSchurComplement(*s);
  Result<BddPreconditioner> bdd = MakeBdd(*s);
  Result<FetiOperator> feti = MakeFetiOperator(*s);
  Result<FetiProjectedPreconditioner> dirichlet =
      MakeFetiPreconditioner(*s, FetiPreconditioner::kDirichlet);
  Result<CsrMatrix<double>> a = s->assembled();
  Result<SubstructureAnchoring> c = ClassifyAnchoring(subs[0].matrix);
  if (!schur.ok() || !bdd.ok() || !feti.ok() || !dirichlet.ok() || !a.ok() ||
      !c.ok()) {
    return Status(ErrorCode::kInvalidState, "no operator");
  }
  Status st = SchurRightHandSide(*s, b, g);
  if (st.ok()) {
    st = RecoverInterior(*s, b, g, x);
  }
  SubstructuringSolveReport report;
  if (st.ok()) {
    st = SolveBdd(*s, b, x, SubstructuringSolveOptions{}, report);
  }
  if (st.ok()) {
    st = SolveFeti(*s, b, x, SubstructuringSolveOptions{}, report);
  }
  return st;
}

}  // namespace imce::internal_decomposition_no_exceptions
