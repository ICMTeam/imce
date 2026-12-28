// SPDX-License-Identifier: Apache-2.0
// The sparse direct solves of sparse_direct.h: the elimination graph
// (minimum degree and the symbolic Cholesky factorisation), left-looking
// sparse Cholesky and sparse LU with threshold partial pivoting, and the
// diagonal and triangular solves. Written from the mathematics.
#include "imce/kernels/algebra/sparse_direct.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <utility>
#include <vector>

#include "direct_common.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/direct_solve.h"

namespace imce {
namespace {

using Graph = std::vector<std::vector<index_t>>;

std::size_t At(index_t i) noexcept { return static_cast<std::size_t>(i); }

// One entry of the pattern.
struct Entry {
  index_t index = 0;
  double value = 0.0;
};
using Lines = std::vector<std::vector<Entry>>;

// The rows of the pattern of a (entries whose value is not zero), columns
// increasing, and its columns (the rows of A^T), rows increasing.
void PatternLines(const CsrMatrix<double>& a, Lines& rows, Lines& cols) {
  const index_t n = a.rows();
  rows.assign(At(n), {});
  cols.assign(At(n), {});
  const ReadOnlyArrayView<index_t, 1> offsets = a.row_offsets();
  const ReadOnlyArrayView<index_t, 1> indices = a.col_indices();
  const ReadOnlyArrayView<double, 1> values = AsReadOnly(a.values());
  // A matrix of rows has offsets; one without entries has nothing more.
  if (n == 0 || offsets.data() == nullptr || a.entries() == 0 ||
      indices.data() == nullptr || values.data() == nullptr) {
    return;
  }
  for (index_t i = 0; i < n; ++i) {
    for (index_t p = offsets(i); p < offsets(i + 1); ++p) {
      if (values(p) != 0.0) {
        rows[At(i)].push_back({indices(p), values(p)});
        cols[At(indices(p))].push_back({i, values(p)});
      }
    }
  }
}

// Whether a_ij == a_ji for every pair (row i of A equal to row i of A^T).
bool Symmetric(const Lines& rows, const Lines& cols) noexcept {
  for (std::size_t i = 0; i < rows.size(); ++i) {
    if (rows[i].size() != cols[i].size()) {
      return false;
    }
    for (std::size_t p = 0; p < rows[i].size(); ++p) {
      if (rows[i][p].index != cols[i][p].index ||
          rows[i][p].value != cols[i][p].value) {
        return false;
      }
    }
  }
  return true;
}

// The graph of A + A^T without the diagonal, neighbours increasing.
Graph GraphOf(const Lines& rows, const Lines& cols) {
  Graph graph(rows.size());
  for (std::size_t i = 0; i < rows.size(); ++i) {
    std::vector<index_t>& adjacent = graph[i];
    for (const Entry& e : rows[i]) {
      adjacent.push_back(e.index);
    }
    for (const Entry& e : cols[i]) {
      adjacent.push_back(e.index);
    }
    std::sort(adjacent.begin(), adjacent.end());
    adjacent.erase(std::unique(adjacent.begin(), adjacent.end()),
                   adjacent.end());
    std::erase(adjacent, static_cast<index_t>(i));
  }
  return graph;
}

// The uneliminated vertex of least degree, the smallest of equal ones.
index_t LeastDegree(const Graph& graph,
                    const std::vector<bool>& eliminated) noexcept {
  index_t best = -1;
  for (std::size_t v = 0; v < graph.size(); ++v) {
    if (!eliminated[v] &&
        (best < 0 || graph[v].size() < graph[At(best)].size())) {
      best = static_cast<index_t>(v);
    }
  }
  return best;
}

// Eliminates the vertices of `graph` in the natural order or by minimum
// degree; `order[k]` is the vertex eliminated at step k and, when
// `patterns` is given, (*patterns)[k] its remaining neighbours then.
void Eliminate(Graph graph, FillOrdering ordering, std::vector<index_t>& order,
               Graph* patterns) {
  const std::size_t n = graph.size();
  std::vector<bool> eliminated(n, false);
  order.assign(n, 0);
  if (patterns != nullptr) {
    patterns->assign(n, {});
  }
  for (std::size_t k = 0; k < n; ++k) {
    const index_t v = ordering == FillOrdering::kNatural
                          ? static_cast<index_t>(k)
                          : LeastDegree(graph, eliminated);
    order[k] = v;
    eliminated[At(v)] = true;
    const std::vector<index_t> neighbours = std::move(graph[At(v)]);
    graph[At(v)].clear();
    for (const index_t u : neighbours) {
      std::vector<index_t> joined;
      std::set_union(graph[At(u)].begin(), graph[At(u)].end(),
                     neighbours.begin(), neighbours.end(),
                     std::back_inserter(joined));
      std::erase_if(joined, [&](index_t w) { return w == u || w == v; });
      graph[At(u)] = std::move(joined);
    }
    if (patterns != nullptr) {
      (*patterns)[k] = neighbours;
    }
  }
}

// The checks of the file on the matrix, and its largest magnitude.
Status CheckSparse(const CsrMatrix<double>& a, double& largest) noexcept {
  if (a.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "the sparse direct solves work in host memory");
  }
  if (a.rows() != a.cols()) {
    return Status(ErrorCode::kShape, "the matrix must be square");
  }
  largest = 0.0;
  const ReadOnlyArrayView<double, 1> values = AsReadOnly(a.values());
  if (values.data() == nullptr) {
    return Status::Ok();  // a matrix without entries
  }
  for (index_t p = 0; p < a.entries(); ++p) {
    if (!std::isfinite(values(p))) {
      return Status(ErrorCode::kInvalidArgument,
                    "the matrix has a value that is not finite");
    }
    largest = std::max(largest, std::fabs(values(p)));
  }
  return Status::Ok();
}

Status SingularStatus() noexcept {
  return Status(ErrorCode::kNumerical,
                "a pivot is at most n u s in magnitude: the matrix is "
                "reported singular (or, for Cholesky, not positive definite)");
}

// The inverse of a permutation.
std::vector<index_t> Inverse(const std::vector<index_t>& perm) {
  std::vector<index_t> inverse(perm.size(), 0);
  for (std::size_t k = 0; k < perm.size(); ++k) {
    inverse[At(perm[k])] = static_cast<index_t>(k);
  }
  return inverse;
}

// The kind of the pattern: diagonal, lower, upper or none of them.
DirectMethod TriangleOf(const Lines& rows, bool& triangular) noexcept {
  bool lower = true;
  bool upper = true;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    for (const Entry& e : rows[i]) {
      lower = lower && e.index <= static_cast<index_t>(i);
      upper = upper && e.index >= static_cast<index_t>(i);
    }
  }
  triangular = lower || upper;
  if (lower && upper) {
    return DirectMethod::kDiagonal;
  }
  return lower ? DirectMethod::kLowerTriangular
               : DirectMethod::kUpperTriangular;
}

}  // namespace

Result<std::vector<index_t>> FillReducingOrdering(
    const CsrMatrix<double>& a, FillOrdering ordering) noexcept {
  if (ordering != FillOrdering::kNatural &&
      ordering != FillOrdering::kMinimumDegree) {
    return Status(ErrorCode::kInvalidArgument,
                  "the ordering is outside the enumerators of FillOrdering");
  }
  if (a.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "the sparse direct solves work in host memory");
  }
  if (a.rows() != a.cols()) {
    return Status(ErrorCode::kShape, "the matrix must be square");
  }
  Lines rows;
  Lines cols;
  PatternLines(a, rows, cols);
  std::vector<index_t> order;
  Eliminate(GraphOf(rows, cols), ordering, order, nullptr);
  return order;
}

SparseFactorization::SparseFactorization(SparseFactorization&& other) noexcept
    : method_(std::exchange(other.method_, DirectMethod::kDiagonal)),
      n_(std::exchange(other.n_, 0)),
      perm_(std::exchange(other.perm_, {})),
      l_offsets_(std::exchange(other.l_offsets_, {})),
      l_indices_(std::exchange(other.l_indices_, {})),
      l_values_(std::exchange(other.l_values_, {})),
      u_offsets_(std::exchange(other.u_offsets_, {})),
      u_indices_(std::exchange(other.u_indices_, {})),
      u_values_(std::exchange(other.u_values_, {})),
      pivot_rows_(std::exchange(other.pivot_rows_, {})),
      a_offsets_(std::exchange(other.a_offsets_, {})),
      a_indices_(std::exchange(other.a_indices_, {})),
      a_values_(std::exchange(other.a_values_, {})),
      norm_(std::exchange(other.norm_, 0.0)) {}

SparseFactorization& SparseFactorization::operator=(
    SparseFactorization&& other) noexcept {
  if (this != &other) {
    method_ = std::exchange(other.method_, DirectMethod::kDiagonal);
    n_ = std::exchange(other.n_, 0);
    perm_ = std::exchange(other.perm_, {});
    l_offsets_ = std::exchange(other.l_offsets_, {});
    l_indices_ = std::exchange(other.l_indices_, {});
    l_values_ = std::exchange(other.l_values_, {});
    u_offsets_ = std::exchange(other.u_offsets_, {});
    u_indices_ = std::exchange(other.u_indices_, {});
    u_values_ = std::exchange(other.u_values_, {});
    pivot_rows_ = std::exchange(other.pivot_rows_, {});
    a_offsets_ = std::exchange(other.a_offsets_, {});
    a_indices_ = std::exchange(other.a_indices_, {});
    a_values_ = std::exchange(other.a_values_, {});
    norm_ = std::exchange(other.norm_, 0.0);
  }
  return *this;
}

index_t SparseFactorization::factor_entries() const noexcept {
  return static_cast<index_t>(l_values_.size() + u_values_.size());
}

// The rows of the triangle as CSR (pattern only), with the diagonal
// checked against the singular threshold.
Status SparseFactorization::FactorTriangle(const CsrMatrix<double>& a,
                                           DirectMethod method,
                                           double threshold) noexcept {
  Lines rows;
  Lines cols;
  PatternLines(a, rows, cols);
  method_ = method;
  l_offsets_.assign(1, 0);
  for (std::size_t i = 0; i < rows.size(); ++i) {
    double diagonal = 0.0;
    for (const Entry& e : rows[i]) {
      l_indices_.push_back(e.index);
      l_values_.push_back(e.value);
      if (e.index == static_cast<index_t>(i)) {
        diagonal = e.value;
      }
    }
    l_offsets_.push_back(static_cast<index_t>(l_values_.size()));
    if (!(std::fabs(diagonal) > threshold)) {
      return SingularStatus();
    }
  }
  return Status::Ok();
}

namespace {

// The graph of B = P A P^T: vertex inverse[v] for vertex v of `graph`.
Graph PermutedGraph(const Graph& graph, const std::vector<index_t>& inverse) {
  Graph permuted(graph.size());
  for (std::size_t v = 0; v < graph.size(); ++v) {
    std::vector<index_t>& adjacent = permuted[At(inverse[v])];
    for (const index_t u : graph[v]) {
      adjacent.push_back(inverse[At(u)]);
    }
    std::sort(adjacent.begin(), adjacent.end());
  }
  return permuted;
}

}  // namespace

// Left-looking Cholesky of B = P A P^T on the pattern of the elimination
// graphs of B in the natural order (column k: row k, then the neighbours
// of k when it is eliminated). Column j gathers b_ij (i >= j), subtracts
// l_jk times column k for each earlier k whose pattern holds j, and is
// scaled by sqrt(d_j). cursor[k] is the entry of column k at row j when
// column j is formed: the rows of column k before j were consumed by the
// columns before j, in increasing order.
Status SparseFactorization::FactorCholesky(const CsrMatrix<double>& a,
                                           double threshold) noexcept {
  Lines rows;
  Lines cols;
  PatternLines(a, rows, cols);
  const std::vector<index_t> inverse = Inverse(perm_);
  std::vector<index_t> order;
  Graph patterns;
  Eliminate(PermutedGraph(GraphOf(rows, cols), inverse), FillOrdering::kNatural,
            order, &patterns);
  method_ = DirectMethod::kSparseCholesky;
  l_offsets_.assign(1, 0);
  Graph row_lists(rows.size());
  for (std::size_t k = 0; k < patterns.size(); ++k) {
    l_indices_.push_back(static_cast<index_t>(k));
    for (const index_t i : patterns[k]) {
      l_indices_.push_back(i);
      row_lists[At(i)].push_back(static_cast<index_t>(k));
    }
    l_offsets_.push_back(static_cast<index_t>(l_indices_.size()));
  }
  l_values_.assign(l_indices_.size(), 0.0);
  std::vector<index_t> cursor(rows.size(), 0);
  for (std::size_t k = 0; k < rows.size(); ++k) {
    cursor[k] = l_offsets_[k] + 1;
  }
  std::vector<double> work(rows.size(), 0.0);
  for (std::size_t j = 0; j < rows.size(); ++j) {
    for (const Entry& e : rows[At(perm_[j])]) {
      const index_t i = inverse[At(e.index)];
      if (i >= static_cast<index_t>(j)) {
        work[At(i)] = e.value;
      }
    }
    for (const index_t k : row_lists[j]) {
      const index_t first = cursor[At(k)]++;
      const double ljk = l_values_[At(first)];
      for (index_t p = first; p < l_offsets_[At(k) + 1]; ++p) {
        work[At(l_indices_[At(p)])] -= l_values_[At(p)] * ljk;
      }
    }
    const double d = work[j];
    if (!(d > threshold)) {
      return SingularStatus();
    }
    const double ljj = std::sqrt(d);
    l_values_[At(l_offsets_[j])] = ljj;
    work[j] = 0.0;
    for (index_t p = l_offsets_[j] + 1; p < l_offsets_[j + 1]; ++p) {
      l_values_[At(p)] = work[At(l_indices_[At(p)])] / ljj;
      work[At(l_indices_[At(p)])] = 0.0;
    }
  }
  return Status::Ok();
}

namespace {

// The state of the left-looking LU: the dense column being formed and the
// rows it touched.
struct LuColumn {
  std::vector<double> work;
  std::vector<bool> touched;
  std::vector<index_t> rows;

  void Add(index_t i, double v) {
    if (!touched[At(i)]) {
      touched[At(i)] = true;
      rows.push_back(i);
    }
    work[At(i)] += v;
  }
  void Clear() {
    for (const index_t i : rows) {
      work[At(i)] = 0.0;
      touched[At(i)] = false;
    }
    rows.clear();
  }
};

// The pivot of column j among the rows not yet pivotal (step_of_row < 0):
// the diagonal row j when |b_jj| > threshold and >= t mu, otherwise the
// row of largest magnitude (smallest row of equal ones); -1 when every
// candidate is at most the threshold in magnitude.
index_t ChoosePivot(const LuColumn& column,
                    const std::vector<index_t>& step_of_row, index_t j,
                    double threshold, double pivot_threshold) noexcept {
  index_t best = -1;
  double mu = 0.0;
  for (const index_t i : column.rows) {
    const double magnitude = std::fabs(column.work[At(i)]);
    if (step_of_row[At(i)] < 0 &&
        (best < 0 || magnitude > mu || (magnitude == mu && i < best))) {
      best = i;
      mu = magnitude;
    }
  }
  if (!(mu > threshold)) {
    return -1;
  }
  const bool diagonal_candidate =
      column.touched[At(j)] && step_of_row[At(j)] < 0;
  const double diagonal =
      diagonal_candidate ? std::fabs(column.work[At(j)]) : 0.0;
  if (diagonal_candidate && diagonal > threshold &&
      diagonal >= pivot_threshold * mu) {
    return j;
  }
  return best;
}

}  // namespace

// Left-looking LU of B = P A P^T with threshold partial pivoting by rows.
// Column j: gathers B(:, j), then for each earlier step k (in order) whose
// pivotal row r holds u_kj = work[r] != 0, records u_kj and subtracts
// u_kj times the multipliers of step k; then chooses the pivot and stores
// the multipliers of the remaining rows.
Status SparseFactorization::FactorLu(const CsrMatrix<double>& a,
                                     double threshold,
                                     double pivot_threshold) noexcept {
  Lines rows;
  Lines cols;
  PatternLines(a, rows, cols);
  const std::size_t n = rows.size();
  const std::vector<index_t> inverse = Inverse(perm_);
  method_ = DirectMethod::kSparseLu;
  l_offsets_.assign(1, 0);
  u_offsets_.assign(1, 0);
  pivot_rows_.assign(n, -1);
  std::vector<index_t> step_of_row(n, -1);
  LuColumn column{std::vector<double>(n, 0.0), std::vector<bool>(n, false), {}};
  for (std::size_t j = 0; j < n; ++j) {
    for (const Entry& e : cols[At(perm_[j])]) {
      column.Add(inverse[At(e.index)], e.value);
    }
    for (std::size_t k = 0; k < j; ++k) {
      const index_t r = pivot_rows_[k];
      const double ukj = column.work[At(r)];
      if (ukj == 0.0) {
        continue;
      }
      u_indices_.push_back(static_cast<index_t>(k));
      u_values_.push_back(ukj);
      for (index_t p = l_offsets_[k]; p < l_offsets_[k + 1]; ++p) {
        column.Add(l_indices_[At(p)], -l_values_[At(p)] * ukj);
      }
    }
    const index_t pivot =
        ChoosePivot(column, step_of_row, static_cast<index_t>(j), threshold,
                    pivot_threshold);
    if (pivot < 0) {
      return SingularStatus();
    }
    const double ujj = column.work[At(pivot)];
    u_indices_.push_back(static_cast<index_t>(j));
    u_values_.push_back(ujj);
    u_offsets_.push_back(static_cast<index_t>(u_values_.size()));
    pivot_rows_[j] = pivot;
    step_of_row[At(pivot)] = static_cast<index_t>(j);
    for (const index_t i : column.rows) {
      if (step_of_row[At(i)] < 0 && column.work[At(i)] != 0.0) {
        l_indices_.push_back(i);
        l_values_.push_back(column.work[At(i)] / ujj);
      }
    }
    l_offsets_.push_back(static_cast<index_t>(l_values_.size()));
    column.Clear();
  }
  return Status::Ok();
}

// The access of FactorSparse() to the members of SparseFactorization.
class internal_direct::SparseAccess {
 public:
  static Result<SparseFactorization> Factor(
      const CsrMatrix<double>& a, const SparseDirectOptions& options) noexcept;
};

Result<SparseFactorization> internal_direct::SparseAccess::Factor(
    const CsrMatrix<double>& a, const SparseDirectOptions& options) noexcept {
  if ((options.ordering != FillOrdering::kNatural &&
       options.ordering != FillOrdering::kMinimumDegree) ||
      options.choice > SparseChoice::kLu) {
    return Status(ErrorCode::kInvalidArgument,
                  "an option is outside the enumerators of its type");
  }
  if (std::isnan(options.pivot_threshold) ||
      options.pivot_threshold < 0x1p-500 || options.pivot_threshold > 1.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the pivot threshold must lie in [2^-500, 1]");
  }
  double largest = 0.0;
  const Status checked = CheckSparse(a, largest);
  if (!checked.ok()) {
    return checked;
  }
  Lines rows;
  Lines cols;
  PatternLines(a, rows, cols);
  const bool symmetric = Symmetric(rows, cols);
  if (options.choice == SparseChoice::kCholesky && !symmetric) {
    return Status(ErrorCode::kInvalidArgument,
                  "sparse Cholesky needs a symmetric matrix");
  }
  SparseFactorization f;
  f.n_ = a.rows();
  const double threshold = SingularThreshold(f.n_, largest);
  bool triangular = false;
  const DirectMethod triangle = TriangleOf(rows, triangular);
  f.perm_.resize(At(f.n_));
  for (index_t k = 0; k < f.n_; ++k) {
    f.perm_[At(k)] = k;
  }
  if (options.choice == SparseChoice::kAutomatic && triangular) {
    const Status factored = f.FactorTriangle(a, triangle, threshold);
    if (!factored.ok()) {
      return factored;
    }
    f.KeepMatrix(a);
    return f;
  }
  Eliminate(GraphOf(rows, cols), options.ordering, f.perm_, nullptr);
  bool positive_diagonal = true;
  for (index_t i = 0; i < f.n_; ++i) {
    double diagonal = 0.0;
    for (const Entry& e : rows[At(i)]) {
      diagonal = e.index == i ? e.value : diagonal;
    }
    positive_diagonal = positive_diagonal && diagonal > 0.0;
  }
  const bool cholesky = options.choice == SparseChoice::kCholesky ||
                        (options.choice == SparseChoice::kAutomatic &&
                         symmetric && positive_diagonal);
  Status factored = cholesky
                        ? f.FactorCholesky(a, threshold)
                        : f.FactorLu(a, threshold, options.pivot_threshold);
  if (cholesky && options.choice == SparseChoice::kAutomatic &&
      factored.code() == ErrorCode::kNumerical) {
    SparseFactorization lu;
    lu.n_ = f.n_;
    lu.perm_ = f.perm_;
    factored = lu.FactorLu(a, threshold, options.pivot_threshold);
    f = std::move(lu);
  }
  if (!factored.ok()) {
    return factored;
  }
  f.KeepMatrix(a);
  return f;
}

Result<SparseFactorization> FactorSparse(
    const CsrMatrix<double>& a, const SparseDirectOptions& options) noexcept {
  return internal_direct::SparseAccess::Factor(a, options);
}

// Division or substitution over the rows of the triangle.
void SparseFactorization::SolveTriangle(std::vector<double>& x) const noexcept {
  const auto solve_row = [&](index_t i) {
    double sum = x[At(i)];
    double diagonal = 0.0;
    for (index_t p = l_offsets_[At(i)]; p < l_offsets_[At(i) + 1]; ++p) {
      if (l_indices_[At(p)] == i) {
        diagonal = l_values_[At(p)];
      } else {
        sum -= l_values_[At(p)] * x[At(l_indices_[At(p)])];
      }
    }
    x[At(i)] = sum / diagonal;
  };
  if (method_ == DirectMethod::kUpperTriangular) {
    for (index_t i = n_ - 1; i >= 0; --i) {
      solve_row(i);
    }
    return;
  }
  for (index_t i = 0; i < n_; ++i) {
    solve_row(i);
  }
}

// L y = c, then L^T z = y, in place.
void SparseFactorization::SolveCholesky(std::vector<double>& c) const noexcept {
  for (index_t j = 0; j < n_; ++j) {
    const index_t d = l_offsets_[At(j)];
    c[At(j)] /= l_values_[At(d)];
    for (index_t p = d + 1; p < l_offsets_[At(j) + 1]; ++p) {
      c[At(l_indices_[At(p)])] -= l_values_[At(p)] * c[At(j)];
    }
  }
  for (index_t j = n_ - 1; j >= 0; --j) {
    const index_t d = l_offsets_[At(j)];
    double sum = c[At(j)];
    for (index_t p = d + 1; p < l_offsets_[At(j) + 1]; ++p) {
      sum -= l_values_[At(p)] * c[At(l_indices_[At(p)])];
    }
    c[At(j)] = sum / l_values_[At(d)];
  }
}

// Forward over the steps (y_k from the pivotal row of step k, then its
// multipliers), back with U by columns; `c` is indexed by the rows of B on
// entry and by the columns of B on return.
void SparseFactorization::SolveLu(std::vector<double>& c) const noexcept {
  std::vector<double> y(At(n_), 0.0);
  for (index_t k = 0; k < n_; ++k) {
    y[At(k)] = c[At(pivot_rows_[At(k)])];
    for (index_t p = l_offsets_[At(k)]; p < l_offsets_[At(k) + 1]; ++p) {
      c[At(l_indices_[At(p)])] -= l_values_[At(p)] * y[At(k)];
    }
  }
  for (index_t j = n_ - 1; j >= 0; --j) {
    const index_t d = u_offsets_[At(j) + 1] - 1;  // the diagonal is last
    y[At(j)] /= u_values_[At(d)];
    for (index_t p = u_offsets_[At(j)]; p < d; ++p) {
      y[At(u_indices_[At(p)])] -= u_values_[At(p)] * y[At(j)];
    }
  }
  c = std::move(y);
}

Status SparseFactorization::Solve(
    const ReadOnlyArrayView<double, 1>& b,
    const ArrayView<double, 1>& x) const noexcept {
  if (b.space() != MemorySpace::kHost || x.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "the sparse direct solves work in host memory");
  }
  if (b.extent(0) != n_ || x.extent(0) != n_) {
    return Status(ErrorCode::kShape, "b and x must have n elements");
  }
  if (internal_direct::Intersect(internal_direct::RangeOf(b),
                                 internal_direct::RangeOf(AsReadOnly(x)))) {
    return Status(ErrorCode::kInvalidArgument,
                  "x must not share memory with b");
  }
  std::vector<double> rhs(At(n_), 0.0);
  for (index_t i = 0; i < n_; ++i) {
    rhs[At(i)] = b(i);
  }
  std::vector<double> sol(At(n_), 0.0);
  std::vector<double> work(At(n_), 0.0);
  const internal_direct::Refined out = internal_direct::SolveRefined(
      rhs, sol, work, norm_,
      [this](std::vector<double>& w) {
        SolveOnce(w);
        return Status::Ok();
      },
      [this](const std::vector<double>& v, std::vector<double>& av) {
        Product(v, av);
      });
  for (index_t i = 0; i < n_; ++i) {
    x(i) = sol[At(i)];
  }
  if (!out.finite) {
    return Status(ErrorCode::kNumerical,
                  "the solution has an element that is not finite");
  }
  if (!out.accepted) {
    return Status(ErrorCode::kNumerical,
                  "the backward error of the solution exceeds 8 (n + 1) u "
                  "after iterative refinement");
  }
  return Status::Ok();
}

// Solves A x = b in place: b permuted into B's rows, the factors, then x
// back in A's order.
void SparseFactorization::SolveOnce(std::vector<double>& work) const noexcept {
  std::vector<double> c(At(n_), 0.0);
  for (index_t i = 0; i < n_; ++i) {
    c[At(i)] = work[At(perm_[At(i)])];
  }
  if (method_ == DirectMethod::kSparseCholesky) {
    SolveCholesky(c);
  } else if (method_ == DirectMethod::kSparseLu) {
    SolveLu(c);
  } else {
    SolveTriangle(c);
  }
  for (index_t j = 0; j < n_; ++j) {
    work[At(perm_[At(j)])] = c[At(j)];
  }
}

// The pattern of A by rows, for the residual, and ||A||_inf.
void SparseFactorization::KeepMatrix(const CsrMatrix<double>& a) noexcept {
  Lines rows;
  Lines cols;
  PatternLines(a, rows, cols);
  a_offsets_.assign(1, 0);
  a_indices_.clear();
  a_values_.clear();
  norm_ = 0.0;
  for (const std::vector<Entry>& row : rows) {
    double sum = 0.0;
    for (const Entry& e : row) {
      a_indices_.push_back(e.index);
      a_values_.push_back(e.value);
      sum += std::fabs(e.value);
    }
    a_offsets_.push_back(static_cast<index_t>(a_values_.size()));
    norm_ = std::max(norm_, sum);
  }
}

void SparseFactorization::Product(const std::vector<double>& x,
                                  std::vector<double>& ax) const noexcept {
  for (index_t i = 0; i < n_; ++i) {
    double sum = 0.0;
    for (index_t p = a_offsets_[At(i)]; p < a_offsets_[At(i) + 1]; ++p) {
      sum += a_values_[At(p)] * x[At(a_indices_[At(p)])];
    }
    ax[At(i)] = sum;
  }
}

}  // namespace imce
