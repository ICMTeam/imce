// SPDX-License-Identifier: Apache-2.0
#include "imce/kernels/algebra/domain_decomposition.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <numeric>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "decomposition_common.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/sparse_direct.h"

namespace imce {

namespace internal_domain_decomposition {

namespace common = internal_decomposition_common;

/// One subdomain of a Schwarz preconditioner.
struct Local {
  std::vector<index_t> members;  // the unknowns of Omega_s, increasing
  std::vector<char> owned;       // whether s owns each member
  SparseFactorization factor;    // of A_s or B_s
};

/// Everything a Schwarz preconditioner applies.
struct SchwarzData {
  index_t n = 0;
  SchwarzMethod method = SchwarzMethod::kAdditive;
  SchwarzCoarse coarse = SchwarzCoarse::kNone;
  std::vector<index_t> offsets;  // a copy of A
  std::vector<index_t> columns;
  std::vector<double> values;
  std::vector<index_t> owner;
  std::vector<Local> locals;
  common::DenseCholesky coarse_factor;

  [[nodiscard]] common::Csr matrix() const noexcept {
    return common::Csr{n, offsets.data(), columns.data(), values.data()};
  }
};

/// Grants access to the private members.
class Access {
 public:
  static std::vector<index_t>& Owner(SubdomainPartition& p) { return p.owner_; }
  static std::vector<index_t>& Offsets(SubdomainPartition& p) {
    return p.offsets_;
  }
  static std::vector<index_t>& Members(SubdomainPartition& p) {
    return p.members_;
  }
  static std::vector<index_t>& Multiplicity(SubdomainPartition& p) {
    return p.multiplicity_;
  }
  static void SetOverlap(SubdomainPartition& p, index_t overlap) {
    p.overlap_ = overlap;
  }
  static SchwarzPreconditioner Make(std::shared_ptr<const SchwarzData> data) {
    const index_t order = data->n;
    return {std::move(data), order};
  }
};

namespace {

/// The largest count of grid points or of points (2^31).
constexpr index_t kMaxPoints = index_t{1} << 31;

/// Whether `v` is zero or of magnitude in [2^-500, 2^500].
bool InDomain(double v) noexcept {
  if (v == 0.0) {
    return true;
  }
  const double a = std::fabs(v);
  return a >= std::ldexp(1.0, -500) && a <= std::ldexp(1.0, 500);
}

/// The recursive bisection of CoordinateBisection() on `points[first,
/// last)`, giving parts [label, label + parts).
void Bisect(std::span<const double> coordinates, int dimension,
            std::vector<index_t>& points, std::size_t first, std::size_t last,
            index_t label, index_t parts, std::vector<index_t>& owner) {
  if (parts == 1) {
    for (std::size_t k = first; k < last; ++k) {
      owner[static_cast<std::size_t>(points[k])] = label;
    }
    return;
  }
  const auto d = static_cast<std::size_t>(dimension);
  int axis = 0;
  double widest = -1.0;
  for (std::size_t c = 0; c < d; ++c) {
    double lo = coordinates[(static_cast<std::size_t>(points[first]) * d) + c];
    double hi = lo;
    for (std::size_t k = first; k < last; ++k) {
      const double v =
          coordinates[(static_cast<std::size_t>(points[k]) * d) + c];
      lo = std::min(lo, v);
      hi = std::max(hi, v);
    }
    if (hi - lo > widest) {
      widest = hi - lo;
      axis = static_cast<int>(c);
    }
  }
  const auto a = static_cast<std::size_t>(axis);
  const auto begin = points.begin() + static_cast<std::ptrdiff_t>(first);
  const auto end = points.begin() + static_cast<std::ptrdiff_t>(last);
  std::sort(begin, end, [&](index_t p, index_t q) {
    const double x = coordinates[(static_cast<std::size_t>(p) * d) + a];
    const double y = coordinates[(static_cast<std::size_t>(q) * d) + a];
    return x < y || (x == y && p < q);
  });
  const index_t left_parts = parts / 2;
  const auto m = static_cast<index_t>(last - first);
  const auto split = first + static_cast<std::size_t>((m * left_parts) / parts);
  Bisect(coordinates, dimension, points, first, split, label, left_parts,
         owner);
  Bisect(coordinates, dimension, points, split, last, label + left_parts,
         parts - left_parts, owner);
}

/// The refusals of MakeSubdomainPartition() on the arguments themselves.
Status CheckPartitionArguments(const CsrMatrix<double>& a,
                               std::span<const index_t> owner,
                               index_t subdomains, index_t overlap) noexcept {
  if (a.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess, "the matrix must be on the host");
  }
  if (a.rows() != a.cols()) {
    return Status(ErrorCode::kShape, "the matrix must be square");
  }
  if (static_cast<index_t>(owner.size()) != a.rows()) {
    return Status(ErrorCode::kShape, "one owner per unknown is required");
  }
  if (subdomains < 1 || subdomains > kMaxSubdomains) {
    return Status(ErrorCode::kInvalidArgument,
                  "the subdomains must be in [1, kMaxSubdomains]");
  }
  if (overlap < 0 || overlap > kMaxOverlap) {
    return Status(ErrorCode::kInvalidArgument,
                  "the overlap must be in [0, kMaxOverlap]");
  }
  for (const index_t s : owner) {
    if (s < 0 || s >= subdomains) {
      return Status(ErrorCode::kIndex, "an owner is outside [0, subdomains)");
    }
  }
  return Status::Ok();
}

/// The cores: the unknowns owned by each subdomain, increasing.
std::vector<std::vector<index_t>> Cores(std::span<const index_t> owner,
                                        index_t subdomains) {
  std::vector<std::vector<index_t>> cores(static_cast<std::size_t>(subdomains));
  for (std::size_t i = 0; i < owner.size(); ++i) {
    cores[static_cast<std::size_t>(owner[i])].push_back(
        static_cast<index_t>(i));
  }
  return cores;
}

/// Grows `members` (sorted) by `overlap` graph layers; `mark` has n
/// elements, all 0, and is left so.
void Grow(const common::Graph& graph, index_t overlap,
          std::vector<index_t>& members, std::vector<char>& mark) {
  for (const index_t v : members) {
    mark[static_cast<std::size_t>(v)] = 1;
  }
  std::vector<index_t> front = members;
  for (index_t layer = 0; layer < overlap && !front.empty(); ++layer) {
    std::vector<index_t> next;
    for (const index_t v : front) {
      const auto i = static_cast<std::size_t>(v);
      for (index_t k = graph.offsets[i]; k < graph.offsets[i + 1]; ++k) {
        const index_t w = graph.neighbours[static_cast<std::size_t>(k)];
        if (mark[static_cast<std::size_t>(w)] == 0) {
          mark[static_cast<std::size_t>(w)] = 1;
          next.push_back(w);
        }
      }
    }
    members.insert(members.end(), next.begin(), next.end());
    front = std::move(next);
  }
  for (const index_t v : members) {
    mark[static_cast<std::size_t>(v)] = 0;
  }
  std::sort(members.begin(), members.end());
}

Status CheckSchwarzArguments(const CsrMatrix<double>& a,
                             const SubdomainPartition& partition,
                             const SchwarzOptions& options) noexcept {
  if (a.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess, "the matrix must be on the host");
  }
  if (a.rows() != a.cols() || partition.unknowns() != a.rows()) {
    return Status(ErrorCode::kShape,
                  "the matrix must be square and of the partition's order");
  }
  if (partition.subdomains() < 1) {
    return Status(ErrorCode::kInvalidArgument, "the partition is empty");
  }
  if (options.method != SchwarzMethod::kAdditive &&
      options.method != SchwarzMethod::kRestricted &&
      options.method != SchwarzMethod::kOptimizedRestricted) {
    return Status(ErrorCode::kInvalidArgument,
                  "a SchwarzMethod outside its enumerators");
  }
  if (options.coarse != SchwarzCoarse::kNone &&
      options.coarse != SchwarzCoarse::kAdditive &&
      options.coarse != SchwarzCoarse::kBalanced) {
    return Status(ErrorCode::kInvalidArgument,
                  "a SchwarzCoarse outside its enumerators");
  }
  const double theta = options.robin_weight;
  if (options.method == SchwarzMethod::kOptimizedRestricted) {
    if (theta < std::ldexp(1.0, -500) || theta > 1.0 || std::isnan(theta)) {
      return Status(ErrorCode::kInvalidArgument,
                    "robin_weight must be in [2^-500, 1]");
    }
  } else if (theta != 1.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "robin_weight is used only by kOptimizedRestricted and "
                  "must be 1 otherwise");
  }
  return Status::Ok();
}

/// The local matrix of `local` (A_s, or B_s with weight theta < 1), as a
/// CSR matrix; `position` has n elements, all -1, and is left so.
Result<CsrMatrix<double>> LocalMatrix(const common::Csr& a, const Local& local,
                                      double theta,
                                      std::vector<index_t>& position) {
  const std::vector<index_t>& m = local.members;
  for (std::size_t k = 0; k < m.size(); ++k) {
    position[static_cast<std::size_t>(m[k])] = static_cast<index_t>(k);
  }
  std::vector<index_t> offsets{0};
  std::vector<index_t> columns;
  std::vector<double> values;
  for (const index_t i : m) {
    double dropped = 0.0;
    for (index_t k = a.offsets[i]; k < a.offsets[i + 1]; ++k) {
      if (position[static_cast<std::size_t>(a.columns[k])] < 0) {
        dropped += std::fabs(a.values[k]);
      }
    }
    const double shift = theta == 1.0 ? 0.0 : (1.0 - theta) * dropped;
    for (index_t k = a.offsets[i]; k < a.offsets[i + 1]; ++k) {
      const index_t p = position[static_cast<std::size_t>(a.columns[k])];
      if (p >= 0) {
        columns.push_back(p);
        values.push_back(a.columns[k] == i ? a.values[k] - shift : a.values[k]);
      }
    }
    offsets.push_back(static_cast<index_t>(columns.size()));
  }
  for (const index_t i : m) {
    position[static_cast<std::size_t>(i)] = -1;
  }
  return common::MakeHostCsr(static_cast<index_t>(m.size()), offsets, columns,
                             values);
}

/// The coarse matrix Z^T A Z of the cores, row-major.
std::vector<double> CoarseMatrix(const SchwarzData& d) {
  const auto p = d.locals.size();
  std::vector<double> a0(p * p, 0.0);
  const common::Csr a = d.matrix();
  for (index_t i = 0; i < a.n; ++i) {
    const auto s =
        static_cast<std::size_t>(d.owner[static_cast<std::size_t>(i)]);
    for (index_t k = a.offsets[i]; k < a.offsets[i + 1]; ++k) {
      const auto t = static_cast<std::size_t>(
          d.owner[static_cast<std::size_t>(a.columns[k])]);
      a0[(s * p) + t] += a.values[k];
    }
  }
  return a0;
}

/// Fills the report of a failure and returns `status`.
Status Fail(SchwarzReport* report, DecompositionFailure failure, index_t s,
            Status status) noexcept {
  if (report != nullptr) {
    report->failure = failure;
    report->subdomain = s;
  }
  return status;
}

/// Builds and factors the local matrices.
Status FactorLocals(SchwarzData& d, double theta, SchwarzReport* report) {
  std::vector<index_t> position(static_cast<std::size_t>(d.n), -1);
  const common::Csr a = d.matrix();
  SparseDirectOptions options;
  for (std::size_t s = 0; s < d.locals.size(); ++s) {
    Local& local = d.locals[s];
    Result<CsrMatrix<double>> m = LocalMatrix(a, local, theta, position);
    if (!m.ok()) {
      return m.status();
    }
    Result<SparseFactorization> f = FactorSparse(*m, options);
    if (!f.ok()) {
      return Fail(report, DecompositionFailure::kSingularSubdomain,
                  static_cast<index_t>(s), f.status());
    }
    local.factor = std::move(f).value();
    if (report != nullptr) {
      report->factor_entries += local.factor.factor_entries();
    }
  }
  return Status::Ok();
}

/// Copies A and the subdomains of `partition` into `d`.
void CopyProblem(const CsrMatrix<double>& a,
                 const SubdomainPartition& partition, SchwarzData& d) {
  const common::Csr raw = common::RawCsr(a);
  d.n = a.rows();
  d.offsets.assign(raw.offsets, raw.offsets + d.n + 1);
  d.columns.assign(raw.columns, raw.columns + d.offsets.back());
  d.values.assign(raw.values, raw.values + d.offsets.back());
  d.owner.assign(partition.owner().begin(), partition.owner().end());
  d.locals.resize(static_cast<std::size_t>(partition.subdomains()));
  for (std::size_t s = 0; s < d.locals.size(); ++s) {
    const std::span<const index_t> m =
        partition.subdomain(static_cast<index_t>(s));
    Local& local = d.locals[s];
    local.members.assign(m.begin(), m.end());
    local.owned.resize(m.size());
    for (std::size_t k = 0; k < m.size(); ++k) {
      local.owned[k] = static_cast<char>(
          d.owner[static_cast<std::size_t>(m[k])] == static_cast<index_t>(s));
    }
  }
}

/// z = M_1 r (the one-level sum).
Status OneLevel(const SchwarzData& d, const double* r, double* z) {
  std::fill(z, z + d.n, 0.0);
  const bool restricted = d.method != SchwarzMethod::kAdditive;
  std::vector<double> rs;
  std::vector<double> ws;
  for (const Local& local : d.locals) {
    const std::vector<index_t>& m = local.members;
    rs.resize(m.size());
    ws.resize(m.size());
    for (std::size_t k = 0; k < m.size(); ++k) {
      rs[k] = r[m[k]];
    }
    Status solved = common::LocalSolve(local.factor, rs, ws);
    if (!solved.ok()) {
      return solved;
    }
    for (std::size_t k = 0; k < m.size(); ++k) {
      if (!restricted || local.owned[k] != 0) {
        z[m[k]] += ws[k];
      }
    }
  }
  return Status::Ok();
}

/// w = Q r = Z A_0^{-1} Z^T r.
void CoarseCorrection(const SchwarzData& d, const double* r, double* w) {
  std::vector<double> c(d.locals.size(), 0.0);
  for (index_t i = 0; i < d.n; ++i) {
    c[static_cast<std::size_t>(d.owner[static_cast<std::size_t>(i)])] += r[i];
  }
  d.coarse_factor.Solve(c.data());
  for (index_t i = 0; i < d.n; ++i) {
    w[i] = c[static_cast<std::size_t>(d.owner[static_cast<std::size_t>(i)])];
  }
}

/// z = Q x + (I - Q A) M_1 (I - A Q) x.
Status Balanced(const SchwarzData& d, const double* x, double* z) {
  const auto n = static_cast<std::size_t>(d.n);
  std::vector<double> w(n);
  std::vector<double> r(n);
  std::vector<double> y(n);
  CoarseCorrection(d, x, w.data());
  common::Multiply(d.matrix(), w.data(), r.data());
  for (std::size_t i = 0; i < n; ++i) {
    r[i] = x[i] - r[i];
  }
  Status s = OneLevel(d, r.data(), y.data());
  if (!s.ok()) {
    return s;
  }
  common::Multiply(d.matrix(), y.data(), r.data());
  std::vector<double> q(n);
  CoarseCorrection(d, r.data(), q.data());
  for (std::size_t i = 0; i < n; ++i) {
    z[i] = w[i] + y[i] - q[i];
  }
  return Status::Ok();
}

}  // namespace

}  // namespace internal_domain_decomposition

namespace idd = internal_domain_decomposition;

Result<std::vector<index_t>> GridPartition(
    std::span<const index_t> points, std::span<const index_t> parts) noexcept {
  const std::size_t d = points.size();
  if (d < 1 || d > 3 || parts.size() != d) {
    return Status(ErrorCode::kShape,
                  "points and parts need the same 1 to 3 directions");
  }
  index_t total = 1;
  index_t boxes = 1;
  for (std::size_t k = 0; k < d; ++k) {
    if (points[k] < 1 || parts[k] < 1 || parts[k] > points[k] ||
        points[k] > idd::kMaxPoints) {
      return Status(ErrorCode::kInvalidArgument,
                    "each direction needs 1 <= parts <= points");
    }
    total *= points[k];
    boxes *= parts[k];
    if (total > idd::kMaxPoints || boxes > kMaxSubdomains) {
      return Status(ErrorCode::kInvalidArgument, "too many points or boxes");
    }
  }
  std::vector<index_t> owner(static_cast<std::size_t>(total));
  for (index_t i = 0; i < total; ++i) {
    index_t rest = i;
    index_t box = 0;
    index_t stride = 1;
    for (std::size_t k = 0; k < d; ++k) {
      const index_t c = rest % points[k];
      rest /= points[k];
      box += stride * ((c * parts[k]) / points[k]);
      stride *= parts[k];
    }
    owner[static_cast<std::size_t>(i)] = box;
  }
  return owner;
}

Result<std::vector<index_t>> CoordinateBisection(
    std::span<const double> coordinates, int dimension,
    index_t parts) noexcept {
  if (dimension < 1 || dimension > 3) {
    return Status(ErrorCode::kInvalidArgument, "the dimension must be 1 to 3");
  }
  const auto d = static_cast<std::size_t>(dimension);
  if (coordinates.size() % d != 0 ||
      coordinates.size() / d > static_cast<std::size_t>(idd::kMaxPoints)) {
    return Status(ErrorCode::kShape,
                  "the coordinates must be whole points, at most 2^31");
  }
  const auto n = static_cast<index_t>(coordinates.size() / d);
  if (parts < 1 || parts > n || parts > kMaxSubdomains) {
    return Status(ErrorCode::kInvalidArgument,
                  "parts must be in [1, min(points, kMaxSubdomains)]");
  }
  for (const double v : coordinates) {
    if (!std::isfinite(v) || !idd::InDomain(v)) {
      return Status(ErrorCode::kInvalidArgument,
                    "a coordinate is outside the numeric domain");
    }
  }
  std::vector<index_t> points(static_cast<std::size_t>(n));
  std::iota(points.begin(), points.end(), index_t{0});
  std::vector<index_t> owner(static_cast<std::size_t>(n), 0);
  idd::Bisect(coordinates, dimension, points, 0, points.size(), 0, parts,
              owner);
  return owner;
}

Result<SubdomainPartition> MakeSubdomainPartition(
    const CsrMatrix<double>& a, std::span<const index_t> owner,
    index_t subdomains, index_t overlap) noexcept {
  Status checked = idd::CheckPartitionArguments(a, owner, subdomains, overlap);
  if (!checked.ok()) {
    return checked;
  }
  std::vector<std::vector<index_t>> cores = idd::Cores(owner, subdomains);
  const internal_decomposition_common::Graph graph =
      internal_decomposition_common::MakeGraph(
          internal_decomposition_common::RawCsr(a));
  std::vector<char> mark(owner.size(), 0);
  for (std::size_t s = 0; s < cores.size(); ++s) {
    if (cores[s].empty()) {
      return Status(ErrorCode::kInvalidArgument,
                    "subdomain " + std::to_string(s) + " is empty");
    }
    if (!internal_decomposition_common::Connected(graph, cores[s], mark)) {
      return Status(ErrorCode::kInvalidArgument,
                    "subdomain " + std::to_string(s) + " is not connected");
    }
  }
  SubdomainPartition p;
  idd::Access::Owner(p).assign(owner.begin(), owner.end());
  idd::Access::SetOverlap(p, overlap);
  std::vector<index_t>& multiplicity = idd::Access::Multiplicity(p);
  std::vector<index_t>& offsets = idd::Access::Offsets(p);
  std::vector<index_t>& all = idd::Access::Members(p);
  multiplicity.assign(owner.size(), 0);
  offsets.push_back(0);
  for (std::vector<index_t>& members : cores) {
    idd::Grow(graph, overlap, members, mark);
    for (const index_t v : members) {
      ++multiplicity[static_cast<std::size_t>(v)];
    }
    all.insert(all.end(), members.begin(), members.end());
    offsets.push_back(static_cast<index_t>(all.size()));
  }
  return p;
}

SchwarzPreconditioner::SchwarzPreconditioner(
    SchwarzPreconditioner&& other) noexcept = default;

SchwarzPreconditioner& SchwarzPreconditioner::operator=(
    SchwarzPreconditioner&& other) noexcept = default;

SchwarzPreconditioner::~SchwarzPreconditioner() = default;

Status SchwarzPreconditioner::Solve(const double* x, double* z) const noexcept {
  if (data_ == nullptr) {
    return Status(ErrorCode::kInvalidState,
                  "the preconditioner was moved from");
  }
  const idd::SchwarzData& d = *data_;
  if (d.coarse == SchwarzCoarse::kBalanced) {
    return idd::Balanced(d, x, z);
  }
  Status s = idd::OneLevel(d, x, z);
  if (!s.ok() || d.coarse == SchwarzCoarse::kNone) {
    return s;
  }
  std::vector<double> w(static_cast<std::size_t>(d.n));
  idd::CoarseCorrection(d, x, w.data());
  for (index_t i = 0; i < d.n; ++i) {
    z[i] += w[static_cast<std::size_t>(i)];
  }
  return Status::Ok();
}

Result<SchwarzPreconditioner> MakeSchwarz(const CsrMatrix<double>& a,
                                          const SubdomainPartition& partition,
                                          const SchwarzOptions& options,
                                          SchwarzReport* report) noexcept {
  Status checked = idd::CheckSchwarzArguments(a, partition, options);
  if (!checked.ok()) {
    return checked;
  }
  auto data = std::make_unique<idd::SchwarzData>();
  data->method = options.method;
  data->coarse = options.coarse;
  idd::CopyProblem(a, partition, *data);
  if (report != nullptr) {
    *report = SchwarzReport{};
    report->subdomains = partition.subdomains();
    report->unknowns = partition.unknowns();
    for (const idd::Local& local : data->locals) {
      report->subdomain_unknowns += static_cast<index_t>(local.members.size());
    }
  }
  Status factored = idd::FactorLocals(*data, options.robin_weight, report);
  if (!factored.ok()) {
    return factored;
  }
  if (options.coarse != SchwarzCoarse::kNone) {
    const index_t q = partition.subdomains();
    const index_t bad = data->coarse_factor.Factor(q, idd::CoarseMatrix(*data));
    if (report != nullptr) {
      report->coarse_order = q;
    }
    if (bad >= 0) {
      return idd::Fail(report, DecompositionFailure::kSingularCoarse, -1,
                       Status(ErrorCode::kNumerical,
                              "the coarse matrix is not positive definite"));
    }
  }
  return idd::Access::Make(std::move(data));
}

}  // namespace imce
