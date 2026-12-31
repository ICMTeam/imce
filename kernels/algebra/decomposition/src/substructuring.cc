// SPDX-License-Identifier: Apache-2.0
#include "imce/kernels/algebra/substructuring.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "decomposition_common.h"
#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/domain_decomposition.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/sparse_direct.h"

namespace imce {

namespace internal_substructuring {

namespace common = internal_decomposition_common;

/// One FETI multiplier entry of a substructure: B_s has `sign` in row
/// `lambda`, column `local`; `scale` is 1 / multiplicity.
struct Jump {
  index_t lambda = 0;
  index_t local = 0;
  double sign = 0.0;
  double scale = 0.0;
};

/// One substructure with its factorisations.
struct Sub {
  CsrMatrix<double> k;
  std::vector<index_t> global;
  std::vector<index_t> interior;   // local numbers, increasing
  std::vector<index_t> interface;  // local numbers, increasing
  std::vector<index_t> position;   // of each interface local in Gamma
  std::vector<double> weight;      // 1 / multiplicity of each local
  bool floating = false;
  bool ambiguous = false;  // r_s strictly between the two bounds
  SparseFactorization kii;
  SparseFactorization neumann;
  std::vector<Jump> jumps;
};

/// Everything a substructuring holds.
struct Data {
  index_t n = 0;
  std::vector<Sub> subs;
  std::vector<index_t> interface;     // global numbers
  std::vector<index_t> multiplicity;  // per global unknown
  CsrMatrix<double> assembled;
  std::vector<index_t> floating;  // the floating substructures
  common::DenseCholesky s0;       // Z^T S Z
  index_t multipliers = 0;
};

/// Grants access to the private constructors.
class Access {
 public:
  static Substructuring Make(std::shared_ptr<const Data> d) noexcept {
    return Substructuring(std::move(d));
  }
  static const std::shared_ptr<const Data>& Of(const Substructuring& s) {
    return s.data_;
  }
  static SchurComplement Schur(std::shared_ptr<const Data> d) noexcept {
    const auto order = static_cast<index_t>(d->interface.size());
    return {std::move(d), order};
  }
  static BddPreconditioner Bdd(std::shared_ptr<const Data> d,
                               index_t order) noexcept {
    return {std::move(d), order};
  }
  static FetiOperator FetiOp(std::shared_ptr<const Feti> f,
                             index_t order) noexcept {
    return {std::move(f), order};
  }
  static FetiProjectedPreconditioner FetiPc(std::shared_ptr<const Feti> f,
                                            index_t order) noexcept {
    return {std::move(f), order};
  }
};

namespace {

/// A copy of the host CSR matrix `a`.
Result<CsrMatrix<double>> CopyCsr(const CsrMatrix<double>& a) noexcept {
  const common::Csr r = common::RawCsr(a);
  const auto nnz = static_cast<std::size_t>(r.offsets[r.n]);
  return common::MakeHostCsr(
      r.n, std::vector<index_t>(r.offsets, r.offsets + r.n + 1),
      std::vector<index_t>(r.columns, r.columns + nnz),
      std::vector<double>(r.values, r.values + nnz));
}

/// The anchored bound tau_hi of the file.
constexpr double kAnchoredBound = 0x1p-26;

/// The factor c of the floating bound tau_lo = c min(m, kWidthCap) u.
constexpr double kFloatingFactor = 64.0;

/// The row width at which tau_lo stops growing: tau_lo <= 2^-31 < tau_hi.
constexpr index_t kWidthCap = index_t{1} << 16;

/// The most FETI multipliers.
constexpr index_t kMaxMultipliers = index_t{1} << 31;

Status CheckOne(index_t n, const Substructure& s) noexcept {
  if (s.matrix.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "a local matrix must be on the host");
  }
  const auto m = static_cast<index_t>(s.unknowns.size());
  if (s.matrix.rows() != s.matrix.cols() || s.matrix.rows() != m) {
    return Status(ErrorCode::kShape,
                  "a local matrix must be square, of its unknowns' size");
  }
  if (m == 0) {
    return Status(ErrorCode::kInvalidArgument, "a substructure is empty");
  }
  for (const index_t g : s.unknowns) {
    if (g < 0 || g >= n) {
      return Status(ErrorCode::kIndex, "a global number is outside [0, n)");
    }
  }
  std::vector<index_t> sorted = s.unknowns;
  std::sort(sorted.begin(), sorted.end());
  if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end()) {
    return Status(ErrorCode::kInvalidArgument,
                  "a global number is repeated in a substructure");
  }
  return Status::Ok();
}

/// Whether k_ij = k_ji exactly for every stored entry (absent = 0).
bool Symmetric(const common::Csr& a) noexcept {
  for (index_t i = 0; i < a.n; ++i) {
    for (index_t p = a.offsets[i]; p < a.offsets[i + 1]; ++p) {
      const index_t j = a.columns[p];
      const index_t* first = a.columns + a.offsets[j];
      const index_t* last = a.columns + a.offsets[j + 1];
      const index_t* q = std::lower_bound(first, last, i);
      const double other =
          (q != last && *q == i) ? a.values[a.offsets[j] + (q - first)] : 0.0;
      if (other != a.values[p]) {
        return false;
      }
    }
  }
  return true;
}

/// The checks of each substructure, its symmetry and connectivity, and the
/// covering of the global unknowns.
Status CheckSubstructures(index_t n,
                          const std::vector<Substructure>& subs) noexcept {
  if (n < 1 || subs.empty()) {
    return Status(ErrorCode::kShape, "no unknown or no substructure");
  }
  if (static_cast<index_t>(subs.size()) > kMaxSubdomains) {
    return Status(ErrorCode::kInvalidArgument, "too many substructures");
  }
  // At most sum_s n_s unknowns can be covered: refuse a larger n before
  // making storage of order n.
  std::size_t total = 0;
  for (const Substructure& s : subs) {
    total += s.unknowns.size();
  }
  if (static_cast<std::size_t>(n) > total) {
    return Status(ErrorCode::kInvalidArgument,
                  "a global unknown is in no substructure");
  }
  std::vector<char> covered(static_cast<std::size_t>(n), 0);
  for (const Substructure& s : subs) {
    Status one = CheckOne(n, s);
    if (!one.ok()) {
      return one;
    }
    for (const index_t g : s.unknowns) {
      covered[static_cast<std::size_t>(g)] = 1;
    }
  }
  for (const Substructure& s : subs) {
    const common::Csr a = common::RawCsr(s.matrix);
    if (!Symmetric(a)) {
      return Status(ErrorCode::kInvalidArgument,
                    "a local matrix is not symmetric");
    }
    std::vector<index_t> all(s.unknowns.size());
    for (std::size_t k = 0; k < all.size(); ++k) {
      all[k] = static_cast<index_t>(k);
    }
    std::vector<char> mark(all.size(), 0);
    if (!common::Connected(common::MakeGraph(a), all, mark)) {
      return Status(ErrorCode::kInvalidArgument,
                    "the graph of a local matrix is not connected");
    }
  }
  if (std::find(covered.begin(), covered.end(), 0) != covered.end()) {
    return Status(ErrorCode::kInvalidArgument,
                  "a global unknown is in no substructure");
  }
  return Status::Ok();
}

/// The anchoring of a substructure (see the file).
enum class Anchoring : std::uint8_t { kFloating, kAnchored, kAmbiguous };

/// r_s = max_i |sum_j k_ij| / max_i sum_j |k_ij| (sums in double, in
/// stored order; r_s = 0 for K_s = 0), compared with tau_lo = 64 min(m,
/// 2^16) u (m the most stored entries of a row) and tau_hi = 2^-26.
Anchoring AnchoringOf(const common::Csr& a) noexcept {
  double sums = 0.0;
  double norm = 0.0;
  index_t m = 0;
  for (index_t i = 0; i < a.n; ++i) {
    double sum = 0.0;
    double size = 0.0;
    for (index_t p = a.offsets[i]; p < a.offsets[i + 1]; ++p) {
      sum += a.values[p];
      size += std::fabs(a.values[p]);
    }
    sums = std::max(sums, std::fabs(sum));
    norm = std::max(norm, size);
    m = std::max(m, a.offsets[i + 1] - a.offsets[i]);
  }
  const double r = norm == 0.0 ? 0.0 : sums / norm;
  const double width = static_cast<double>(std::min(m, kWidthCap));
  if (r <= kFloatingFactor * width * common::kUnitRoundoff) {
    return Anchoring::kFloating;
  }
  return r >= kAnchoredBound ? Anchoring::kAnchored : Anchoring::kAmbiguous;
}

/// Multiplicities, the interface and each substructure's split.
void Classify(Data& d) {
  d.multiplicity.assign(static_cast<std::size_t>(d.n), 0);
  for (const Sub& s : d.subs) {
    for (const index_t g : s.global) {
      ++d.multiplicity[static_cast<std::size_t>(g)];
    }
  }
  std::vector<index_t> where(static_cast<std::size_t>(d.n), -1);
  for (index_t g = 0; g < d.n; ++g) {
    if (d.multiplicity[static_cast<std::size_t>(g)] > 1) {
      where[static_cast<std::size_t>(g)] =
          static_cast<index_t>(d.interface.size());
      d.interface.push_back(g);
    }
  }
  for (Sub& s : d.subs) {
    s.weight.resize(s.global.size());
    for (std::size_t k = 0; k < s.global.size(); ++k) {
      const auto g = static_cast<std::size_t>(s.global[k]);
      s.weight[k] = 1.0 / static_cast<double>(d.multiplicity[g]);
      if (where[g] >= 0) {
        s.interface.push_back(static_cast<index_t>(k));
        s.position.push_back(where[g]);
      } else {
        s.interior.push_back(static_cast<index_t>(k));
      }
    }
    const Anchoring anchoring = AnchoringOf(common::RawCsr(s.k));
    s.floating = anchoring == Anchoring::kFloating;
    s.ambiguous = anchoring == Anchoring::kAmbiguous;
  }
}

/// A = sum_s R_s^T K_s R_s, rows merged in increasing column order.
Status Assemble(Data& d) {
  using Entry = std::pair<index_t, double>;
  std::vector<std::vector<Entry>> rows(static_cast<std::size_t>(d.n));
  for (const Sub& s : d.subs) {
    const common::Csr a = common::RawCsr(s.k);
    for (index_t i = 0; i < a.n; ++i) {
      auto& row =
          rows[static_cast<std::size_t>(s.global[static_cast<std::size_t>(i)])];
      for (index_t p = a.offsets[i]; p < a.offsets[i + 1]; ++p) {
        row.emplace_back(s.global[static_cast<std::size_t>(a.columns[p])],
                         a.values[p]);
      }
    }
  }
  std::vector<index_t> offsets{0};
  std::vector<index_t> columns;
  std::vector<double> values;
  for (std::vector<Entry>& row : rows) {
    std::stable_sort(
        row.begin(), row.end(),
        [](const Entry& x, const Entry& y) { return x.first < y.first; });
    for (const Entry& e : row) {
      if (!columns.empty() &&
          static_cast<index_t>(columns.size()) > offsets.back() &&
          columns.back() == e.first) {
        values.back() += e.second;
      } else {
        columns.push_back(e.first);
        values.push_back(e.second);
      }
    }
    offsets.push_back(static_cast<index_t>(columns.size()));
  }
  Result<CsrMatrix<double>> a =
      common::MakeHostCsr(d.n, offsets, columns, values);
  if (!a.ok()) {
    return a.status();
  }
  d.assembled = std::move(a).value();
  return Status::Ok();
}

Status Fail(SubstructuringReport* report, DecompositionFailure failure,
            index_t s, Status status) noexcept {
  if (report != nullptr) {
    report->failure = failure;
    report->subdomain = s;
  }
  return status;
}

/// Factors K_II and the (pinned) Neumann matrix of every substructure.
Status Factor(Data& d, SubstructuringReport* report) {
  const SparseDirectOptions options;
  for (std::size_t i = 0; i < d.subs.size(); ++i) {
    Sub& s = d.subs[i];
    const auto si = static_cast<index_t>(i);
    if (s.ambiguous) {
      return Fail(report, DecompositionFailure::kAmbiguousAnchoring, si,
                  Status(ErrorCode::kNumerical,
                         "the anchoring of a substructure is ambiguous"));
    }
    if (s.floating && s.interface.empty()) {
      return Fail(report, DecompositionFailure::kFloatingIsolated, si,
                  Status(ErrorCode::kNumerical,
                         "a floating substructure has no interface"));
    }
    const common::Csr a = common::RawCsr(s.k);
    std::vector<index_t> position(s.global.size(), -1);
    Result<CsrMatrix<double>> kii = common::Submatrix(a, s.interior, position);
    if (!kii.ok()) {
      return kii.status();
    }
    Result<SparseFactorization> fi = FactorSparse(*kii, options);
    if (!fi.ok()) {
      return Fail(report, DecompositionFailure::kSingularInterior, si,
                  fi.status());
    }
    s.kii = std::move(fi).value();
    std::vector<index_t> keep(s.global.size() - (s.floating ? 1 : 0));
    for (std::size_t k = 0; k < keep.size(); ++k) {
      keep[k] = static_cast<index_t>(k);
    }
    Result<CsrMatrix<double>> kn = common::Submatrix(a, keep, position);
    if (!kn.ok()) {
      return kn.status();
    }
    Result<SparseFactorization> fn = FactorSparse(*kn, options);
    if (!fn.ok()) {
      return Fail(report, DecompositionFailure::kSingularSubdomain, si,
                  fn.status());
    }
    s.neumann = std::move(fn).value();
  }
  return Status::Ok();
}

/// The fully redundant multipliers, by unknown and then by pair.
Status Multipliers(Data& d) {
  std::vector<std::vector<std::pair<index_t, index_t>>> copies(
      static_cast<std::size_t>(d.n));
  for (std::size_t s = 0; s < d.subs.size(); ++s) {
    const Sub& sub = d.subs[s];
    for (std::size_t k = 0; k < sub.interface.size(); ++k) {
      const index_t local = sub.interface[k];
      copies[static_cast<std::size_t>(
                 sub.global[static_cast<std::size_t>(local)])]
          .emplace_back(static_cast<index_t>(s), local);
    }
  }
  index_t lambda = 0;
  for (const index_t g : d.interface) {
    const auto& c = copies[static_cast<std::size_t>(g)];
    const double scale =
        1.0 / static_cast<double>(d.multiplicity[static_cast<std::size_t>(g)]);
    for (std::size_t a = 0; a < c.size(); ++a) {
      for (std::size_t b = a + 1; b < c.size(); ++b) {
        if (lambda >= kMaxMultipliers) {
          return Status(ErrorCode::kInvalidArgument,
                        "more than 2^31 multipliers");
        }
        d.subs[static_cast<std::size_t>(c[a].first)].jumps.push_back(
            Jump{lambda, c[a].second, 1.0, scale});
        d.subs[static_cast<std::size_t>(c[b].first)].jumps.push_back(
            Jump{lambda, c[b].second, -1.0, scale});
        ++lambda;
      }
    }
  }
  d.multipliers = lambda;
  return Status::Ok();
}

/// u = E x: the harmonic extension of the interface values `xg` (local
/// interface order) of `s`, as a full local vector.
Status Harmonic(const Sub& s, const std::vector<double>& xg,
                std::vector<double>& u) {
  const common::Csr a = common::RawCsr(s.k);
  u.assign(s.global.size(), 0.0);
  for (std::size_t k = 0; k < s.interface.size(); ++k) {
    u[static_cast<std::size_t>(s.interface[k])] = xg[k];
  }
  std::vector<double> t(s.interior.size());
  for (std::size_t r = 0; r < s.interior.size(); ++r) {
    const index_t i = s.interior[r];
    double sum = 0.0;
    for (index_t p = a.offsets[i]; p < a.offsets[i + 1]; ++p) {
      sum += a.values[p] * u[static_cast<std::size_t>(a.columns[p])];
    }
    t[r] = -sum;  // only interface entries of u are nonzero yet
  }
  std::vector<double> w(s.interior.size());
  Status solved = common::LocalSolve(s.kii, t, w);
  if (!solved.ok()) {
    return solved;
  }
  for (std::size_t r = 0; r < s.interior.size(); ++r) {
    u[static_cast<std::size_t>(s.interior[r])] = w[r];
  }
  return Status::Ok();
}

/// y_s = S_s x_s on the local interface of `s`.
Status LocalSchur(const Sub& s, const std::vector<double>& xg,
                  std::vector<double>& yg) {
  std::vector<double> u;
  Status h = Harmonic(s, xg, u);
  if (!h.ok()) {
    return h;
  }
  const common::Csr a = common::RawCsr(s.k);
  yg.assign(s.interface.size(), 0.0);
  for (std::size_t k = 0; k < s.interface.size(); ++k) {
    const index_t i = s.interface[k];
    double sum = 0.0;
    for (index_t p = a.offsets[i]; p < a.offsets[i + 1]; ++p) {
      sum += a.values[p] * u[static_cast<std::size_t>(a.columns[p])];
    }
    yg[k] = sum;
  }
  return Status::Ok();
}

/// y = S x on the global interface.
Status ApplySchur(const Data& d, const double* x, double* y) {
  std::fill(y, y + d.interface.size(), 0.0);
  std::vector<double> xg;
  std::vector<double> yg;
  for (const Sub& s : d.subs) {
    xg.resize(s.interface.size());
    for (std::size_t k = 0; k < xg.size(); ++k) {
      xg[k] = x[s.position[k]];
    }
    Status applied = LocalSchur(s, xg, yg);
    if (!applied.ok()) {
      return applied;
    }
    for (std::size_t k = 0; k < yg.size(); ++k) {
      y[s.position[k]] += yg[k];
    }
  }
  return Status::Ok();
}

/// w = K_s^+ r (full local vectors; pinned for a floating substructure).
Status Neumann(const Sub& s, std::vector<double>& r, std::vector<double>& w) {
  w.assign(s.global.size(), 0.0);
  if (!s.floating) {
    return common::LocalSolve(s.neumann, r, w);
  }
  const std::size_t m = s.global.size() - 1;
  std::vector<double> rr(r.begin(), r.begin() + static_cast<std::ptrdiff_t>(m));
  std::vector<double> ww(m);
  Status solved = common::LocalSolve(s.neumann, rr, ww);
  std::copy(ww.begin(), ww.end(), w.begin());
  return solved;
}

/// The coarse matrix S_0 = Z^T S Z of the floating substructures.
Status CoarseBdd(Data& d, SubstructuringReport* report) {
  for (std::size_t s = 0; s < d.subs.size(); ++s) {
    if (d.subs[s].floating) {
      d.floating.push_back(static_cast<index_t>(s));
    }
  }
  const std::size_t q = d.floating.size();
  const std::size_t ng = d.interface.size();
  std::vector<std::vector<double>> z(q, std::vector<double>(ng, 0.0));
  for (std::size_t c = 0; c < q; ++c) {
    const Sub& s = d.subs[static_cast<std::size_t>(d.floating[c])];
    for (std::size_t k = 0; k < s.interface.size(); ++k) {
      z[c][static_cast<std::size_t>(s.position[k])] =
          s.weight[static_cast<std::size_t>(s.interface[k])];
    }
  }
  std::vector<double> s0(q * q, 0.0);
  std::vector<double> sz(ng);
  for (std::size_t c = 0; c < q; ++c) {
    Status applied = ApplySchur(d, z[c].data(), sz.data());
    if (!applied.ok()) {
      return applied;
    }
    for (std::size_t r = 0; r < q; ++r) {
      double sum = 0.0;
      for (std::size_t i = 0; i < ng; ++i) {
        sum += z[r][i] * sz[i];
      }
      s0[(r * q) + c] = sum;
    }
  }
  if (d.s0.Factor(static_cast<index_t>(q), std::move(s0)) >= 0) {
    return Fail(report, DecompositionFailure::kSingularCoarse, -1,
                Status(ErrorCode::kNumerical,
                       "the coarse matrix is not positive definite"));
  }
  return Status::Ok();
}

/// w = Q x = Z S_0^{-1} Z^T x on the interface.
void ApplyQ(const Data& d, const double* x, double* w) {
  const std::size_t q = d.floating.size();
  std::fill(w, w + d.interface.size(), 0.0);
  if (q == 0) {
    return;
  }
  std::vector<double> c(q, 0.0);
  for (std::size_t j = 0; j < q; ++j) {
    const Sub& s = d.subs[static_cast<std::size_t>(d.floating[j])];
    for (std::size_t k = 0; k < s.interface.size(); ++k) {
      c[j] +=
          s.weight[static_cast<std::size_t>(s.interface[k])] * x[s.position[k]];
    }
  }
  d.s0.Solve(c.data());
  for (std::size_t j = 0; j < q; ++j) {
    const Sub& s = d.subs[static_cast<std::size_t>(d.floating[j])];
    for (std::size_t k = 0; k < s.interface.size(); ++k) {
      w[s.position[k]] +=
          s.weight[static_cast<std::size_t>(s.interface[k])] * c[j];
    }
  }
}

/// z = M_N r = sum_s R^T D_s S_s^+ D_s R r.
Status ApplyNeumannNeumann(const Data& d, const double* r, double* z) {
  std::fill(z, z + d.interface.size(), 0.0);
  std::vector<double> rhs;
  std::vector<double> w;
  for (const Sub& s : d.subs) {
    rhs.assign(s.global.size(), 0.0);
    for (std::size_t k = 0; k < s.interface.size(); ++k) {
      const auto i = static_cast<std::size_t>(s.interface[k]);
      rhs[i] = s.weight[i] * r[s.position[k]];
    }
    Status solved = Neumann(s, rhs, w);
    if (!solved.ok()) {
      return solved;
    }
    for (std::size_t k = 0; k < s.interface.size(); ++k) {
      const auto i = static_cast<std::size_t>(s.interface[k]);
      z[s.position[k]] += s.weight[i] * w[i];
    }
  }
  return Status::Ok();
}

/// z = Q x + (I - Q S) M_N (I - S Q) x.
Status ApplyBdd(const Data& d, const double* x, double* z) {
  const std::size_t ng = d.interface.size();
  std::vector<double> w(ng);
  std::vector<double> r(ng);
  std::vector<double> y(ng);
  ApplyQ(d, x, w.data());
  Status s = ApplySchur(d, w.data(), r.data());
  if (!s.ok()) {
    return s;
  }
  for (std::size_t i = 0; i < ng; ++i) {
    r[i] = x[i] - r[i];
  }
  s = ApplyNeumannNeumann(d, r.data(), y.data());
  if (!s.ok()) {
    return s;
  }
  s = ApplySchur(d, y.data(), r.data());
  if (!s.ok()) {
    return s;
  }
  std::vector<double> q(ng);
  ApplyQ(d, r.data(), q.data());
  for (std::size_t i = 0; i < ng; ++i) {
    z[i] = w[i] + y[i] - q[i];
  }
  return Status::Ok();
}

/// d_j = (A e_j)_j for the operator `apply` of order n; d written only
/// when every application succeeded.
template <class Apply>
Status Probe(index_t n, const Apply& apply, const ArrayView<double, 1>& d) {
  const auto m = static_cast<std::size_t>(n);
  std::vector<double> e(m, 0.0);
  std::vector<double> c(m);
  std::vector<double> g(m);
  for (std::size_t j = 0; j < m; ++j) {
    e[j] = 1.0;
    Status s = apply(e.data(), c.data());
    if (!s.ok()) {
      return s;
    }
    g[j] = c[j];
    e[j] = 0.0;
  }
  for (std::size_t j = 0; j < m; ++j) {
    d(static_cast<index_t>(j)) = g[j];
  }
  return Status::Ok();
}

/// x as a contiguous copy (b may be strided).
std::vector<double> Gather(const ReadOnlyArrayView<double, 1>& b) {
  std::vector<double> v(static_cast<std::size_t>(b.extent(0)));
  for (std::size_t i = 0; i < v.size(); ++i) {
    v[i] = b(static_cast<index_t>(i));
  }
  return v;
}

/// g = b_Gamma - sum_s R^T K_GI K_II^{-1} b_I.
Status RightHandSide(const Data& d, const std::vector<double>& b,
                     std::vector<double>& g) {
  g.assign(d.interface.size(), 0.0);
  for (std::size_t k = 0; k < d.interface.size(); ++k) {
    g[k] = b[static_cast<std::size_t>(d.interface[k])];
  }
  std::vector<double> bi;
  std::vector<double> w;
  for (const Sub& s : d.subs) {
    bi.resize(s.interior.size());
    w.resize(s.interior.size());
    for (std::size_t r = 0; r < s.interior.size(); ++r) {
      bi[r] = b[static_cast<std::size_t>(
          s.global[static_cast<std::size_t>(s.interior[r])])];
    }
    Status solved = common::LocalSolve(s.kii, bi, w);
    if (!solved.ok()) {
      return solved;
    }
    std::vector<double> u(s.global.size(), 0.0);
    for (std::size_t r = 0; r < s.interior.size(); ++r) {
      u[static_cast<std::size_t>(s.interior[r])] = w[r];
    }
    const common::Csr a = common::RawCsr(s.k);
    for (std::size_t k = 0; k < s.interface.size(); ++k) {
      const index_t i = s.interface[k];
      double sum = 0.0;
      for (index_t p = a.offsets[i]; p < a.offsets[i + 1]; ++p) {
        sum += a.values[p] * u[static_cast<std::size_t>(a.columns[p])];
      }
      g[static_cast<std::size_t>(s.position[k])] -= sum;
    }
  }
  return Status::Ok();
}

/// x_I = K_II^{-1} (b_I - K_IG x_G) for every substructure; x_G = xg.
Status Recover(const Data& d, const std::vector<double>& b,
               const std::vector<double>& xg, std::vector<double>& x) {
  x.assign(static_cast<std::size_t>(d.n), 0.0);
  for (std::size_t k = 0; k < d.interface.size(); ++k) {
    x[static_cast<std::size_t>(d.interface[k])] = xg[k];
  }
  std::vector<double> t;
  std::vector<double> w;
  for (const Sub& s : d.subs) {
    const common::Csr a = common::RawCsr(s.k);
    t.resize(s.interior.size());
    w.resize(s.interior.size());
    for (std::size_t r = 0; r < s.interior.size(); ++r) {
      const index_t i = s.interior[r];
      double sum = 0.0;
      for (index_t p = a.offsets[i]; p < a.offsets[i + 1]; ++p) {
        const auto g = static_cast<std::size_t>(
            s.global[static_cast<std::size_t>(a.columns[p])]);
        if (d.multiplicity[g] > 1) {
          sum += a.values[p] * x[g];
        }
      }
      t[r] =
          b[static_cast<std::size_t>(s.global[static_cast<std::size_t>(i)])] -
          sum;
    }
    Status solved = common::LocalSolve(s.kii, t, w);
    if (!solved.ok()) {
      return solved;
    }
    for (std::size_t r = 0; r < s.interior.size(); ++r) {
      x[static_cast<std::size_t>(
          s.global[static_cast<std::size_t>(s.interior[r])])] = w[r];
    }
  }
  return Status::Ok();
}

/// ||b - A x||_2 in double.
double Residual(const Data& d, const std::vector<double>& b,
                const std::vector<double>& x) {
  std::vector<double> ax(b.size());
  common::Multiply(common::RawCsr(d.assembled), x.data(), ax.data());
  double sum = 0.0;
  for (std::size_t i = 0; i < b.size(); ++i) {
    const double r = b[i] - ax[i];
    sum += r * r;
  }
  return std::sqrt(sum);
}

}  // namespace

/// The FETI quantities shared by the dual operator and preconditioner.
struct Feti {
  std::shared_ptr<const Data> d;
  common::DenseCholesky gtg;  // G^T G
  FetiPreconditioner preconditioner = FetiPreconditioner::kDirichlet;

  /// x <- P x = x - G (G^T G)^{-1} G^T x.
  void Project(double* x) const {
    std::vector<double> c = GtX(x);
    gtg.Solve(c.data());
    AddG(c, -1.0, x);
  }
  /// G^T x.
  [[nodiscard]] std::vector<double> GtX(const double* x) const {
    std::vector<double> c(d->floating.size(), 0.0);
    for (std::size_t j = 0; j < c.size(); ++j) {
      for (const Jump& u :
           d->subs[static_cast<std::size_t>(d->floating[j])].jumps) {
        c[j] += u.sign * x[u.lambda];
      }
    }
    return c;
  }
  /// x += alpha G c.
  void AddG(const std::vector<double>& c, double alpha, double* x) const {
    for (std::size_t j = 0; j < c.size(); ++j) {
      for (const Jump& u :
           d->subs[static_cast<std::size_t>(d->floating[j])].jumps) {
        x[u.lambda] += alpha * u.sign * c[j];
      }
    }
  }
  /// y = F x (+ d_term when `load` is given: y = F x - d is not formed
  /// here; see Dual()).
  Status ApplyF(const double* x, double* y) const {
    std::fill(y, y + d->multipliers, 0.0);
    std::vector<double> r;
    std::vector<double> w;
    for (const Sub& s : d->subs) {
      r.assign(s.global.size(), 0.0);
      for (const Jump& u : s.jumps) {
        r[static_cast<std::size_t>(u.local)] += u.sign * x[u.lambda];
      }
      Status solved = Neumann(s, r, w);
      if (!solved.ok()) {
        return solved;
      }
      for (const Jump& u : s.jumps) {
        y[u.lambda] += u.sign * w[static_cast<std::size_t>(u.local)];
      }
    }
    return Status::Ok();
  }
  /// z = M x (the scaled Dirichlet, lumped or identity preconditioner).
  Status ApplyM(const double* x, double* z) const;
};

Status Feti::ApplyM(const double* x, double* z) const {
  const auto nl = static_cast<std::size_t>(d->multipliers);
  if (preconditioner == FetiPreconditioner::kNone) {
    std::copy(x, x + nl, z);
    return Status::Ok();
  }
  std::fill(z, z + nl, 0.0);
  std::vector<double> v;
  std::vector<double> xg;
  std::vector<double> yg;
  for (const Sub& s : d->subs) {
    v.assign(s.global.size(), 0.0);
    for (const Jump& u : s.jumps) {
      v[static_cast<std::size_t>(u.local)] += u.scale * u.sign * x[u.lambda];
    }
    xg.resize(s.interface.size());
    for (std::size_t k = 0; k < xg.size(); ++k) {
      xg[k] = v[static_cast<std::size_t>(s.interface[k])];
    }
    if (preconditioner == FetiPreconditioner::kDirichlet) {
      Status applied = LocalSchur(s, xg, yg);
      if (!applied.ok()) {
        return applied;
      }
    } else {
      const common::Csr a = common::RawCsr(s.k);
      std::vector<double> u(s.global.size(), 0.0);
      for (std::size_t k = 0; k < xg.size(); ++k) {
        u[static_cast<std::size_t>(s.interface[k])] = xg[k];
      }
      yg.assign(xg.size(), 0.0);
      for (std::size_t k = 0; k < xg.size(); ++k) {
        const index_t i = s.interface[k];
        for (index_t p = a.offsets[i]; p < a.offsets[i + 1]; ++p) {
          yg[k] += a.values[p] * u[static_cast<std::size_t>(a.columns[p])];
        }
      }
    }
    std::fill(v.begin(), v.end(), 0.0);
    for (std::size_t k = 0; k < yg.size(); ++k) {
      v[static_cast<std::size_t>(s.interface[k])] = yg[k];
    }
    for (const Jump& u : s.jumps) {
      z[u.lambda] += u.scale * u.sign * v[static_cast<std::size_t>(u.local)];
    }
  }
  return Status::Ok();
}

namespace {

/// The load split f_s = D_s R_s b of every substructure.
std::vector<std::vector<double>> Loads(const Data& d,
                                       const std::vector<double>& b) {
  std::vector<std::vector<double>> f(d.subs.size());
  for (std::size_t s = 0; s < d.subs.size(); ++s) {
    const Sub& sub = d.subs[s];
    f[s].resize(sub.global.size());
    for (std::size_t k = 0; k < f[s].size(); ++k) {
      f[s][k] = sub.weight[k] * b[static_cast<std::size_t>(sub.global[k])];
    }
  }
  return f;
}

/// acc += B_s w (sign per jump).
void AddB(const Sub& s, const std::vector<double>& w, double* acc) {
  for (const Jump& u : s.jumps) {
    acc[u.lambda] += u.sign * w[static_cast<std::size_t>(u.local)];
  }
}

/// d = sum_s B_s K_s^+ f_s.
Status DualLoad(const Data& d, std::vector<std::vector<double>>& f,
                std::vector<double>& dual) {
  dual.assign(static_cast<std::size_t>(d.multipliers), 0.0);
  std::vector<double> w;
  for (std::size_t s = 0; s < d.subs.size(); ++s) {
    std::vector<double> r = f[s];
    Status solved = Neumann(d.subs[s], r, w);
    if (!solved.ok()) {
      return solved;
    }
    AddB(d.subs[s], w, dual.data());
  }
  return Status::Ok();
}

/// G^T G for the floating substructures.
Status FactorGtG(Feti& feti) {
  const Data& d = *feti.d;
  const std::size_t q = d.floating.size();
  std::vector<double> g(q * q, 0.0);
  std::vector<double> col(static_cast<std::size_t>(d.multipliers));
  for (std::size_t c = 0; c < q; ++c) {
    std::fill(col.begin(), col.end(), 0.0);
    std::vector<double> e(q, 0.0);
    e[c] = 1.0;
    feti.AddG(e, 1.0, col.data());
    const std::vector<double> gt = feti.GtX(col.data());
    for (std::size_t r = 0; r < q; ++r) {
      g[(r * q) + c] = gt[r];
    }
  }
  if (feti.gtg.Factor(static_cast<index_t>(q), std::move(g)) >= 0) {
    return Status(ErrorCode::kNumerical, "G^T G is singular");
  }
  return Status::Ok();
}

/// u from lambda: u_s = K_s^+ (f_s - B_s^T lambda) + alpha_s 1, averaged.
Status Primal(const Feti& feti, std::vector<std::vector<double>>& f,
              const std::vector<double>& lambda,
              const std::vector<double>& alpha, std::vector<double>& x) {
  const Data& d = *feti.d;
  x.assign(static_cast<std::size_t>(d.n), 0.0);
  std::vector<double> w;
  std::vector<double> shift(d.subs.size(), 0.0);
  for (std::size_t j = 0; j < d.floating.size(); ++j) {
    shift[static_cast<std::size_t>(d.floating[j])] = alpha[j];
  }
  for (std::size_t s = 0; s < d.subs.size(); ++s) {
    const Sub& sub = d.subs[s];
    std::vector<double> r = f[s];
    for (const Jump& u : sub.jumps) {
      r[static_cast<std::size_t>(u.local)] -=
          u.sign * lambda[static_cast<std::size_t>(u.lambda)];
    }
    Status solved = Neumann(sub, r, w);
    if (!solved.ok()) {
      return solved;
    }
    for (std::size_t k = 0; k < w.size(); ++k) {
      x[static_cast<std::size_t>(sub.global[k])] +=
          sub.weight[k] * (w[k] + shift[s]);
    }
  }
  return Status::Ok();
}

}  // namespace

}  // namespace internal_substructuring

namespace isub = internal_substructuring;

Substructuring::Substructuring() noexcept = default;
Substructuring::Substructuring(Substructuring&& other) noexcept = default;
Substructuring& Substructuring::operator=(Substructuring&& other) noexcept =
    default;
Substructuring::~Substructuring() = default;
Substructuring::Substructuring(std::shared_ptr<const isub::Data> data) noexcept
    : data_(std::move(data)) {}

index_t Substructuring::unknowns() const noexcept {
  return data_ == nullptr ? 0 : data_->n;
}

index_t Substructuring::subdomains() const noexcept {
  return data_ == nullptr ? 0 : static_cast<index_t>(data_->subs.size());
}

std::span<const index_t> Substructuring::interface() const noexcept {
  if (data_ == nullptr) {
    return {};
  }
  return data_->interface;
}

std::span<const index_t> Substructuring::multiplicity() const noexcept {
  if (data_ == nullptr) {
    return {};
  }
  return data_->multiplicity;
}

bool Substructuring::floating(index_t s) const noexcept {
  return data_->subs[static_cast<std::size_t>(s)].floating;
}

Result<CsrMatrix<double>> Substructuring::assembled() const noexcept {
  if (data_ == nullptr) {
    return Status(ErrorCode::kInvalidState, "the substructuring is empty");
  }
  return isub::CopyCsr(data_->assembled);
}

Result<SubstructureAnchoring> ClassifyAnchoring(
    const CsrMatrix<double>& k) noexcept {
  if (k.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "a local matrix must be on the host");
  }
  if (k.rows() != k.cols() || k.rows() < 1) {
    return Status(ErrorCode::kShape, "a local matrix must be square");
  }
  switch (isub::AnchoringOf(isub::common::RawCsr(k))) {
    case isub::Anchoring::kFloating:
      return SubstructureAnchoring::kFloating;
    case isub::Anchoring::kAnchored:
      return SubstructureAnchoring::kAnchored;
    default:
      return SubstructureAnchoring::kAmbiguous;
  }
}

Result<Substructuring> MakeSubstructuring(
    index_t unknowns, const std::vector<Substructure>& substructures,
    SubstructuringReport* report) noexcept {
  Status checked = isub::CheckSubstructures(unknowns, substructures);
  if (!checked.ok()) {
    return checked;
  }
  auto d = std::make_shared<isub::Data>();
  d->n = unknowns;
  d->subs.resize(substructures.size());
  for (std::size_t s = 0; s < substructures.size(); ++s) {
    Result<CsrMatrix<double>> copy = isub::CopyCsr(substructures[s].matrix);
    if (!copy.ok()) {
      return copy.status();
    }
    d->subs[s].k = std::move(copy).value();
    d->subs[s].global = substructures[s].unknowns;
  }
  isub::Classify(*d);
  Status built = isub::Multipliers(*d);
  if (!built.ok()) {
    return built;
  }
  if (report != nullptr) {
    *report = SubstructuringReport{};
    report->subdomains = static_cast<index_t>(d->subs.size());
    report->unknowns = unknowns;
    report->interface_unknowns = static_cast<index_t>(d->interface.size());
    report->multipliers = d->multipliers;
    for (const isub::Sub& s : d->subs) {
      report->floating += s.floating ? 1 : 0;
    }
  }
  Status s = isub::Assemble(*d);
  if (s.ok()) {
    s = isub::Factor(*d, report);
  }
  if (s.ok()) {
    s = isub::CoarseBdd(*d, report);
  }
  if (!s.ok()) {
    return s;
  }
  return isub::Access::Make(std::move(d));
}

namespace internal_substructuring {

namespace {

/// The address range [begin, end) of a view's span, empty when it has none.
template <class View>
std::pair<std::uintptr_t, std::uintptr_t> Span(const View& v) noexcept {
  const index_t span = v.layout().required_span();
  if (span == 0) {
    return {0, 0};
  }
  const auto begin = reinterpret_cast<std::uintptr_t>(v.data());
  return {begin, begin + (static_cast<std::uintptr_t>(span) * sizeof(double))};
}

bool Intersect(std::pair<std::uintptr_t, std::uintptr_t> a,
               std::pair<std::uintptr_t, std::uintptr_t> b) noexcept {
  return a.first < a.second && b.first < b.second && a.first < b.second &&
         b.first < a.second;
}

/// The refusals of SchurRightHandSide(), RecoverInterior() and the solves
/// on the substructuring and the vectors.
Status CheckVectors(const Substructuring& s,
                    const ReadOnlyArrayView<double, 1>& b,
                    const ArrayView<double, 1>& x, index_t x_size) noexcept {
  if (Access::Of(s) == nullptr) {
    return Status(ErrorCode::kInvalidState, "the substructuring is empty");
  }
  if (b.extent(0) != s.unknowns() || x.extent(0) != x_size) {
    return Status(ErrorCode::kShape, "a vector has the wrong size");
  }
  if (b.space() != MemorySpace::kHost || x.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess, "vectors must be on the host");
  }
  if (Intersect(Span(b), Span(x))) {
    return Status(ErrorCode::kInvalidArgument, "the output overlaps an input");
  }
  return Status::Ok();
}

Status CheckOptions(const SubstructuringSolveOptions& o, bool bdd) noexcept {
  const double t = o.relative_tolerance;
  const bool in_domain =
      t == 0.0 || (t >= std::ldexp(1.0, -500) && t <= std::ldexp(1.0, 500));
  if (!in_domain || !(t >= 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "relative_tolerance must be 0 or in [2^-500, 2^500]");
  }
  if (o.max_iterations < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "max_iterations must not be negative");
  }
  if (o.preconditioner != FetiPreconditioner::kDirichlet &&
      o.preconditioner != FetiPreconditioner::kLumped &&
      o.preconditioner != FetiPreconditioner::kNone) {
    return Status(ErrorCode::kInvalidArgument,
                  "a FetiPreconditioner outside its enumerators");
  }
  if (bdd && o.preconditioner != FetiPreconditioner::kDirichlet) {
    return Status(ErrorCode::kInvalidArgument,
                  "the preconditioner option is used only by SolveFeti()");
  }
  return Status::Ok();
}

Status CheckSolve(const Substructuring& s,
                  const ReadOnlyArrayView<double, 1>& b,
                  const ArrayView<double, 1>& x,
                  const SubstructuringSolveOptions& options,
                  const SubstructuringSolveReport& report, bool bdd) noexcept {
  Status v = CheckVectors(s, b, x, s.unknowns());
  if (!v.ok()) {
    return v;
  }
  const auto r = reinterpret_cast<std::uintptr_t>(&report);
  if (Intersect(Span(x), {r, r + sizeof(report)})) {
    return Status(ErrorCode::kInvalidArgument, "x overlaps the report");
  }
  if (Intersect(Span(b), {r, r + sizeof(report)})) {
    return Status(ErrorCode::kInvalidArgument, "b overlaps the report");
  }
  return CheckOptions(options, bdd);
}

/// The FETI quantities of `s` with the preconditioner `kind`: its data and
/// the factor of G^T G.
Result<std::shared_ptr<const Feti>> MakeFeti(const Substructuring& s,
                                             FetiPreconditioner kind) noexcept {
  if (Access::Of(s) == nullptr) {
    return Status(ErrorCode::kInvalidState, "the substructuring is empty");
  }
  if (kind != FetiPreconditioner::kDirichlet &&
      kind != FetiPreconditioner::kLumped &&
      kind != FetiPreconditioner::kNone) {
    return Status(ErrorCode::kInvalidArgument,
                  "a FetiPreconditioner outside its enumerators");
  }
  auto feti = std::make_shared<Feti>();
  feti->d = Access::Of(s);
  feti->preconditioner = kind;
  Status factored = FactorGtG(*feti);
  if (!factored.ok()) {
    return factored;
  }
  return std::shared_ptr<const Feti>(std::move(feti));
}

/// A host array holding `v`.
Result<Array<double, 1>> ArrayOf(const std::vector<double>& v) noexcept {
  Result<Array<double, 1>> a = CreateArray<double, 1>(
      MemorySpace::kHost, *MakeExtents(static_cast<index_t>(v.size())));
  if (a.ok()) {
    std::copy(v.begin(), v.end(), a->view().data());
  }
  return a;
}

/// Krylov options for PCG with `left` from the solve options.
KrylovOptions<double> Pcg(const SubstructuringSolveOptions& o,
                          const LinearOperator<double>* left) noexcept {
  KrylovOptions<double> k;
  k.method = KrylovMethod::kPcg;
  k.left = left;
  k.relative_tolerance = o.relative_tolerance;
  k.max_iterations = o.max_iterations;
  return k;
}

/// Writes x and the residual of the returned x into the report.
void Finish(const Data& d, const std::vector<double>& b,
            const std::vector<double>& xs, const ArrayView<double, 1>& x,
            SubstructuringSolveReport& report) noexcept {
  report.residual_norm = Residual(d, b, xs);
  for (std::size_t i = 0; i < xs.size(); ++i) {
    x(static_cast<index_t>(i)) = xs[i];
  }
}

/// The dual solution lambda = lambda_0 + P mu and alpha of FETI, then x.
Status FetiPrimal(const Feti& feti, std::vector<std::vector<double>>& f,
                  const std::vector<double>& dual,
                  const std::vector<double>& lambda0,
                  const Array<double, 1>& mu, std::vector<double>& xs) {
  const auto nl = static_cast<std::size_t>(feti.d->multipliers);
  std::vector<double> lambda(nl);
  const double* m = mu.view().data();
  if (m != nullptr) {
    std::copy_n(m, nl, lambda.begin());
  }
  feti.Project(lambda.data());
  for (std::size_t i = 0; i < nl; ++i) {
    lambda[i] += lambda0[i];
  }
  std::vector<double> fl(nl);
  Status s = feti.ApplyF(lambda.data(), fl.data());
  if (!s.ok()) {
    return s;
  }
  for (std::size_t i = 0; i < nl; ++i) {
    fl[i] -= dual[i];
  }
  std::vector<double> alpha = feti.GtX(fl.data());
  feti.gtg.Solve(alpha.data());
  return Primal(feti, f, lambda, alpha, xs);
}

/// lambda_0 = G (G^T G)^{-1} e and the right-hand side P (d - F lambda_0).
Status FetiStart(const Feti& feti, const std::vector<std::vector<double>>& f,
                 const std::vector<double>& dual, std::vector<double>& lambda0,
                 std::vector<double>& rhs) {
  const Data& d = *feti.d;
  const auto nl = static_cast<std::size_t>(d.multipliers);
  std::vector<double> e(d.floating.size(), 0.0);
  for (std::size_t j = 0; j < e.size(); ++j) {
    for (const double v : f[static_cast<std::size_t>(d.floating[j])]) {
      e[j] += v;
    }
  }
  feti.gtg.Solve(e.data());
  lambda0.assign(nl, 0.0);
  feti.AddG(e, 1.0, lambda0.data());
  rhs.assign(nl, 0.0);
  Status s = feti.ApplyF(lambda0.data(), rhs.data());
  if (!s.ok()) {
    return s;
  }
  for (std::size_t i = 0; i < nl; ++i) {
    rhs[i] = dual[i] - rhs[i];
  }
  feti.Project(rhs.data());
  return Status::Ok();
}

}  // namespace

}  // namespace internal_substructuring

SchurComplement::SchurComplement(SchurComplement&& other) noexcept = default;
SchurComplement& SchurComplement::operator=(SchurComplement&& other) noexcept =
    default;
SchurComplement::~SchurComplement() = default;

Status SchurComplement::ApplyChecked(
    bool transpose, double alpha, const ReadOnlyArrayView<double, 1>& x,
    double beta, const ArrayView<double, 1>& y) const noexcept {
  static_cast<void>(transpose);  // S is symmetric
  if (data_ == nullptr) {
    return Status(ErrorCode::kInvalidState, "the operator was moved from");
  }
  std::vector<double> v = isub::Gather(x);
  std::vector<double> w(v.size());
  Status s = isub::ApplySchur(*data_, v.data(), w.data());
  if (!s.ok()) {
    return s;
  }
  for (std::size_t i = 0; i < w.size(); ++i) {
    const auto k = static_cast<index_t>(i);
    y(k) = (alpha * w[i]) + (beta == 0.0 ? 0.0 : beta * y(k));
  }
  return Status::Ok();
}

Status SchurComplement::DiagonalChecked(
    const ArrayView<double, 1>& d) const noexcept {
  if (data_ == nullptr) {
    return Status(ErrorCode::kInvalidState, "the operator was moved from");
  }
  const isub::Data& data = *data_;
  const auto apply = [&data](const double* x, double* y) {
    return isub::ApplySchur(data, x, y);
  };
  return isub::Probe(rows(), apply, d);
}

Result<SchurComplement> MakeSchurComplement(const Substructuring& s) noexcept {
  const std::shared_ptr<const isub::Data>& d = isub::Access::Of(s);
  if (d == nullptr) {
    return Status(ErrorCode::kInvalidState, "the substructuring is empty");
  }
  return isub::Access::Schur(d);
}

Status SchurRightHandSide(const Substructuring& s,
                          const ReadOnlyArrayView<double, 1>& b,
                          const ArrayView<double, 1>& g) noexcept {
  const index_t ng = static_cast<index_t>(s.interface().size());
  Status checked = isub::CheckVectors(s, b, g, ng);
  if (!checked.ok()) {
    return checked;
  }
  std::vector<double> out;
  Status built =
      isub::RightHandSide(*isub::Access::Of(s), isub::Gather(b), out);
  if (!built.ok()) {
    return built;
  }
  for (index_t i = 0; i < ng; ++i) {
    g(i) = out[static_cast<std::size_t>(i)];
  }
  return Status::Ok();
}

Status RecoverInterior(const Substructuring& s,
                       const ReadOnlyArrayView<double, 1>& b,
                       const ReadOnlyArrayView<double, 1>& x_interface,
                       const ArrayView<double, 1>& x) noexcept {
  Status checked = isub::CheckVectors(s, b, x, s.unknowns());
  if (!checked.ok()) {
    return checked;
  }
  if (x_interface.extent(0) != static_cast<index_t>(s.interface().size())) {
    return Status(ErrorCode::kShape, "x_interface has the wrong size");
  }
  if (x_interface.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess, "vectors must be on the host");
  }
  if (isub::Intersect(isub::Span(x_interface), isub::Span(x))) {
    return Status(ErrorCode::kInvalidArgument, "the output overlaps an input");
  }
  std::vector<double> out;
  Status built = isub::Recover(*isub::Access::Of(s), isub::Gather(b),
                               isub::Gather(x_interface), out);
  if (!built.ok()) {
    return built;
  }
  for (std::size_t i = 0; i < out.size(); ++i) {
    x(static_cast<index_t>(i)) = out[i];
  }
  return Status::Ok();
}

BddPreconditioner::BddPreconditioner(BddPreconditioner&& other) noexcept =
    default;
BddPreconditioner& BddPreconditioner::operator=(
    BddPreconditioner&& other) noexcept = default;
BddPreconditioner::~BddPreconditioner() = default;

Status BddPreconditioner::Solve(const double* x, double* z) const noexcept {
  if (data_ == nullptr) {
    return Status(ErrorCode::kInvalidState,
                  "the preconditioner was moved from");
  }
  return isub::ApplyBdd(*data_, x, z);
}

Result<BddPreconditioner> MakeBdd(const Substructuring& s) noexcept {
  const std::shared_ptr<const isub::Data>& d = isub::Access::Of(s);
  if (d == nullptr) {
    return Status(ErrorCode::kInvalidState, "the substructuring is empty");
  }
  return isub::Access::Bdd(d, static_cast<index_t>(d->interface.size()));
}

Status SolveBdd(const Substructuring& s, const ReadOnlyArrayView<double, 1>& b,
                const ArrayView<double, 1>& x,
                const SubstructuringSolveOptions& options,
                SubstructuringSolveReport& report) noexcept {
  Status checked = isub::CheckSolve(s, b, x, options, report, true);
  if (!checked.ok()) {
    return checked;
  }
  const std::shared_ptr<const isub::Data>& d = isub::Access::Of(s);
  const std::vector<double> bv = isub::Gather(b);
  report = SubstructuringSolveReport{};
  std::vector<double> g;
  Status st = isub::RightHandSide(*d, bv, g);
  if (!st.ok()) {
    return st;
  }
  Result<Array<double, 1>> ga = isub::ArrayOf(g);
  Result<Array<double, 1>> ua =
      isub::ArrayOf(std::vector<double>(g.size(), 0.0));
  if (!ga.ok() || !ua.ok()) {
    return Status(ErrorCode::kAllocation, "no memory for the interface");
  }
  const SchurComplement schur = isub::Access::Schur(d);
  const BddPreconditioner bdd =
      isub::Access::Bdd(d, static_cast<index_t>(g.size()));
  st = SolveKrylov<double>(schur, ga->view(), ua->view(),
                           isub::Pcg(options, &bdd), report.krylov);
  if (!st.ok()) {
    return st;
  }
  std::vector<double> xs;
  st = isub::Recover(*d, bv, isub::Gather(ua->view()), xs);
  if (!st.ok()) {
    return st;
  }
  isub::Finish(*d, bv, xs, x, report);
  return Status::Ok();
}

Status SolveFeti(const Substructuring& s, const ReadOnlyArrayView<double, 1>& b,
                 const ArrayView<double, 1>& x,
                 const SubstructuringSolveOptions& options,
                 SubstructuringSolveReport& report) noexcept {
  Status checked = isub::CheckSolve(s, b, x, options, report, false);
  if (!checked.ok()) {
    return checked;
  }
  const std::vector<double> bv = isub::Gather(b);
  report = SubstructuringSolveReport{};
  Result<std::shared_ptr<const isub::Feti>> made =
      isub::MakeFeti(s, options.preconditioner);
  if (!made.ok()) {
    return made.status();
  }
  const std::shared_ptr<const isub::Feti> feti = std::move(made).value();
  std::vector<std::vector<double>> f = isub::Loads(*feti->d, bv);
  std::vector<double> dual;
  std::vector<double> lambda0;
  std::vector<double> rhs;
  Status st = isub::DualLoad(*feti->d, f, dual);
  if (st.ok()) {
    st = isub::FetiStart(*feti, f, dual, lambda0, rhs);
  }
  if (!st.ok()) {
    return st;
  }
  Result<Array<double, 1>> ra = isub::ArrayOf(rhs);
  Result<Array<double, 1>> ma =
      isub::ArrayOf(std::vector<double>(rhs.size(), 0.0));
  if (!ra.ok() || !ma.ok()) {
    return Status(ErrorCode::kAllocation, "no memory for the multipliers");
  }
  const auto nl = static_cast<index_t>(rhs.size());
  const FetiOperator op = isub::Access::FetiOp(feti, nl);
  const FetiProjectedPreconditioner pc = isub::Access::FetiPc(feti, nl);
  st = SolveKrylov<double>(op, ra->view(), ma->view(), isub::Pcg(options, &pc),
                           report.krylov);
  std::vector<double> xs;
  if (st.ok()) {
    st = isub::FetiPrimal(*feti, f, dual, lambda0, *ma, xs);
  }
  if (!st.ok()) {
    return st;
  }
  isub::Finish(*feti->d, bv, xs, x, report);
  return Status::Ok();
}

FetiOperator::FetiOperator(FetiOperator&& other) noexcept = default;
FetiOperator& FetiOperator::operator=(FetiOperator&& other) noexcept = default;
FetiOperator::~FetiOperator() = default;

Status FetiOperator::ApplyChecked(
    bool transpose, double alpha, const ReadOnlyArrayView<double, 1>& x,
    double beta, const ArrayView<double, 1>& y) const noexcept {
  static_cast<void>(transpose);  // P F P is symmetric
  if (feti_ == nullptr) {
    return Status(ErrorCode::kInvalidState, "the operator was moved from");
  }
  const auto nl = static_cast<std::size_t>(rows());
  std::vector<double> v = isub::Gather(x);
  std::vector<double> w(nl);
  feti_->Project(v.data());
  Status s = feti_->ApplyF(v.data(), w.data());
  if (!s.ok()) {
    return s;
  }
  feti_->Project(w.data());
  for (std::size_t i = 0; i < nl; ++i) {
    const auto k = static_cast<index_t>(i);
    y(k) = (alpha * w[i]) + (beta == 0.0 ? 0.0 : beta * y(k));
  }
  return Status::Ok();
}

Status FetiOperator::DiagonalChecked(
    const ArrayView<double, 1>& d) const noexcept {
  if (feti_ == nullptr) {
    return Status(ErrorCode::kInvalidState, "the operator was moved from");
  }
  const isub::Feti& feti = *feti_;
  const index_t n = rows();
  const auto apply = [&feti, n](const double* x, double* y) {
    std::vector<double> v(x, x + n);
    feti.Project(v.data());
    Status s = feti.ApplyF(v.data(), y);
    if (s.ok()) {
      feti.Project(y);
    }
    return s;
  };
  return isub::Probe(n, apply, d);
}

FetiProjectedPreconditioner::FetiProjectedPreconditioner(
    FetiProjectedPreconditioner&& other) noexcept = default;
FetiProjectedPreconditioner& FetiProjectedPreconditioner::operator=(
    FetiProjectedPreconditioner&& other) noexcept = default;
FetiProjectedPreconditioner::~FetiProjectedPreconditioner() = default;

Status FetiProjectedPreconditioner::Solve(const double* x,
                                          double* z) const noexcept {
  if (feti_ == nullptr) {
    return Status(ErrorCode::kInvalidState,
                  "the preconditioner was moved from");
  }
  std::vector<double> v(x, x + rows());
  feti_->Project(v.data());
  Status s = feti_->ApplyM(v.data(), z);
  if (s.ok()) {
    feti_->Project(z);
  }
  return s;
}

Result<FetiOperator> MakeFetiOperator(const Substructuring& s) noexcept {
  Result<std::shared_ptr<const isub::Feti>> made =
      isub::MakeFeti(s, FetiPreconditioner::kNone);
  if (!made.ok()) {
    return made.status();
  }
  const index_t nl = isub::Access::Of(s)->multipliers;
  return isub::Access::FetiOp(std::move(made).value(), nl);
}

Result<FetiProjectedPreconditioner> MakeFetiPreconditioner(
    const Substructuring& s, FetiPreconditioner kind) noexcept {
  Result<std::shared_ptr<const isub::Feti>> made = isub::MakeFeti(s, kind);
  if (!made.ok()) {
    return made.status();
  }
  const index_t nl = isub::Access::Of(s)->multipliers;
  return isub::Access::FetiPc(std::move(made).value(), nl);
}

}  // namespace imce
