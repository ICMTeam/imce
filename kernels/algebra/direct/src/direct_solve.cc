// SPDX-License-Identifier: Apache-2.0
// The dense direct solves of direct_solve.h: structure analysis, the cost
// model, the choice, and the factorisations with their solves. Written
// from the mathematics; the band LU follows the description of banded.h
// (foundation.linalg) with the multipliers and pivots kept for reuse.
#include "imce/kernels/algebra/direct_solve.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include "direct_common.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/dense_factor.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {
namespace {

using internal_direct::HostMatrix;
using internal_direct::HostVector;
using internal_direct::SingularThreshold;

constexpr DirectMethod kDenseMethods[] = {DirectMethod::kDiagonal,
                                          DirectMethod::kLowerTriangular,
                                          DirectMethod::kUpperTriangular,
                                          DirectMethod::kBanded,
                                          DirectMethod::kCholesky,
                                          DirectMethod::kLdlt,
                                          DirectMethod::kLu,
                                          DirectMethod::kQr};

// Whether `a` is square and a_ij == a_ji for i > j, and whether every
// diagonal element is positive.
void SquareProperties(const ReadOnlyArrayView<double, 2>& a,
                      MatrixStructure& s) noexcept {
  if (s.rows != s.cols) {
    return;
  }
  s.symmetric = true;
  s.positive_diagonal = true;
  for (index_t j = 0; j < s.cols; ++j) {
    s.positive_diagonal = s.positive_diagonal && a(j, j) > 0.0;
    for (index_t i = j + 1; i < s.rows; ++i) {
      s.symmetric = s.symmetric && a(i, j) == a(j, i);
    }
  }
}

// The largest magnitude of an element.
double LargestMagnitude(const ReadOnlyArrayView<double, 2>& a) noexcept {
  double largest = 0.0;
  for (index_t j = 0; j < a.extent(1); ++j) {
    for (index_t i = 0; i < a.extent(0); ++i) {
      largest = std::max(largest, std::fabs(a(i, j)));
    }
  }
  return largest;
}

// Whether every element of the first `n` of `work` is finite.
bool AllFinite(const std::vector<double>& work, index_t n) noexcept {
  for (index_t i = 0; i < n; ++i) {
    if (!std::isfinite(work[static_cast<std::size_t>(i)])) {
      return false;
    }
  }
  return true;
}

Status SingularStatus() noexcept {
  return Status(ErrorCode::kNumerical,
                "a diagonal element or pivot is at most n u s in magnitude: "
                "the matrix is reported singular");
}

}  // namespace

Result<MatrixStructure> AnalyzeStructure(
    const ReadOnlyArrayView<double, 2>& a) noexcept {
  if (a.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "the direct solves work in host memory");
  }
  MatrixStructure s;
  s.rows = a.extent(0);
  s.cols = a.extent(1);
  for (index_t j = 0; j < s.cols; ++j) {
    for (index_t i = 0; i < s.rows; ++i) {
      const double v = a(i, j);
      if (!std::isfinite(v)) {
        return Status(ErrorCode::kInvalidArgument,
                      "the matrix has an element that is not finite");
      }
      if (v != 0.0 && i > j) {
        s.lower_bandwidth = std::max(s.lower_bandwidth, i - j);
      } else if (v != 0.0 && j > i) {
        s.upper_bandwidth = std::max(s.upper_bandwidth, j - i);
      }
    }
  }
  SquareProperties(a, s);
  return s;
}

bool DirectMethodAdmissible(DirectMethod method,
                            const MatrixStructure& s) noexcept {
  const bool square = s.rows == s.cols;
  switch (method) {
    case DirectMethod::kDiagonal:
      return square && s.lower_bandwidth == 0 && s.upper_bandwidth == 0;
    case DirectMethod::kLowerTriangular:
      return square && s.upper_bandwidth == 0;
    case DirectMethod::kUpperTriangular:
      return square && s.lower_bandwidth == 0;
    case DirectMethod::kBanded:
    case DirectMethod::kLu:
      return square;
    case DirectMethod::kCholesky:
      return square && s.symmetric && s.positive_diagonal;
    case DirectMethod::kLdlt:
      return square && s.symmetric;
    case DirectMethod::kQr:
      return true;
    case DirectMethod::kSparseCholesky:
    case DirectMethod::kSparseLu:
      return false;
  }
  return false;
}

double DirectMethodCost(DirectMethod method,
                        const MatrixStructure& s) noexcept {
  const auto n = static_cast<double>(s.cols);
  const auto kl = static_cast<double>(s.lower_bandwidth);
  const auto ku = static_cast<double>(s.upper_bandwidth);
  const double p = static_cast<double>(std::max(s.rows, s.cols));
  const double q = static_cast<double>(std::min(s.rows, s.cols));
  switch (method) {
    case DirectMethod::kDiagonal:
      return n;
    case DirectMethod::kLowerTriangular:
      return n * ((2.0 * kl) + 1.0);
    case DirectMethod::kUpperTriangular:
      return n * ((2.0 * ku) + 1.0);
    case DirectMethod::kBanded:
      return n * ((2.0 * kl * (kl + ku + 1.0)) + (4.0 * kl) + (2.0 * ku) + 1.0);
    case DirectMethod::kCholesky:
    case DirectMethod::kLdlt:
      return (n * n * n / 3.0) + (2.0 * n * n);
    case DirectMethod::kLu:
      return (2.0 * n * n * n / 3.0) + (2.0 * n * n);
    case DirectMethod::kQr:
      return (2.0 * p * q * q) - (2.0 * q * q * q / 3.0) + (4.0 * p * q);
    case DirectMethod::kSparseCholesky:
    case DirectMethod::kSparseLu:
      return 0.0;
  }
  return 0.0;
}

DirectMethod ChooseDirectMethod(const MatrixStructure& s) noexcept {
  DirectMethod best = DirectMethod::kQr;
  double best_cost = 0.0;
  bool found = false;
  for (const DirectMethod method : kDenseMethods) {
    if (!DirectMethodAdmissible(method, s)) {
      continue;
    }
    const double cost = DirectMethodCost(method, s);
    if (!found || cost < best_cost) {
      best = method;
      best_cost = cost;
      found = true;
    }
  }
  return best;
}

DirectFactorization::DirectFactorization(DirectFactorization&& other) noexcept
    : method_(std::exchange(other.method_, DirectMethod::kDiagonal)),
      structure_(std::exchange(other.structure_, MatrixStructure())),
      ld_(std::exchange(other.ld_, 0)),
      factors_(std::move(other.factors_)),
      pivots_(std::move(other.pivots_)),
      tau_(std::move(other.tau_)),
      matrix_(std::move(other.matrix_)),
      norm_(std::exchange(other.norm_, 0.0)) {
  other.factors_.clear();
  other.pivots_.clear();
  other.tau_.clear();
  other.matrix_.clear();
}

DirectFactorization& DirectFactorization::operator=(
    DirectFactorization&& other) noexcept {
  if (this != &other) {
    method_ = std::exchange(other.method_, DirectMethod::kDiagonal);
    structure_ = std::exchange(other.structure_, MatrixStructure());
    ld_ = std::exchange(other.ld_, 0);
    factors_ = std::move(other.factors_);
    pivots_ = std::move(other.pivots_);
    tau_ = std::move(other.tau_);
    matrix_ = std::move(other.matrix_);
    norm_ = std::exchange(other.norm_, 0.0);
    other.factors_.clear();
    other.pivots_.clear();
    other.tau_.clear();
    other.matrix_.clear();
  }
  return *this;
}

// The copy of a square A the residual reads: its band (a_ij at
// ku + i - j + j (kl + ku + 1)) for the banded method, otherwise all of it
// by columns; and ||A||_inf.
void DirectFactorization::KeepMatrix(const ReadOnlyArrayView<double, 2>& a,
                                     bool band) noexcept {
  matrix_.clear();
  norm_ = 0.0;
  const index_t n = structure_.cols;
  if (structure_.rows != n) {
    return;
  }
  const index_t kl = structure_.lower_bandwidth;
  const index_t ku = structure_.upper_bandwidth;
  const index_t ld = band ? kl + ku + 1 : n;
  matrix_.assign(static_cast<std::size_t>(ld * n), 0.0);
  std::vector<double> row_sums(static_cast<std::size_t>(n), 0.0);
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = std::max<index_t>(0, j - ku); i <= std::min(n - 1, j + kl);
         ++i) {
      const index_t at = band ? ku + i - j + (j * ld) : i + (j * ld);
      matrix_[static_cast<std::size_t>(at)] = a(i, j);
      row_sums[static_cast<std::size_t>(i)] += std::fabs(a(i, j));
    }
  }
  for (const double sum : row_sums) {
    norm_ = std::max(norm_, sum);
  }
}

// ax = A x over the band of the copy.
void DirectFactorization::Product(const std::vector<double>& x,
                                  std::vector<double>& ax) const noexcept {
  const index_t n = structure_.cols;
  const index_t kl = structure_.lower_bandwidth;
  const index_t ku = structure_.upper_bandwidth;
  const bool band = method_ == DirectMethod::kBanded;
  const index_t ld = band ? kl + ku + 1 : n;
  std::fill(ax.begin(), ax.end(), 0.0);
  for (index_t j = 0; j < n; ++j) {
    const double xj = x[static_cast<std::size_t>(j)];
    for (index_t i = std::max<index_t>(0, j - ku); i <= std::min(n - 1, j + kl);
         ++i) {
      const index_t at = band ? ku + i - j + (j * ld) : i + (j * ld);
      ax[static_cast<std::size_t>(i)] +=
          matrix_[static_cast<std::size_t>(at)] * xj;
    }
  }
}

// Band LU with partial pivoting in 2 kl + ku + 1 rows per column: a_ij at
// kv + i - j + j ldw, kv = kl + ku, for j - kv <= i <= j + kl; the
// multipliers replace the eliminated elements and pivots_[j] is the row
// interchanged with row j.
Status DirectFactorization::FactorBanded(const ReadOnlyArrayView<double, 2>& a,
                                         double threshold) noexcept {
  const index_t n = structure_.rows;
  const index_t kl = structure_.lower_bandwidth;
  const index_t kv = kl + structure_.upper_bandwidth;
  ld_ = kv + kl + 1;
  factors_.assign(static_cast<std::size_t>(ld_ * n), 0.0);
  pivots_.assign(static_cast<std::size_t>(n), 0);
  const auto at = [&](index_t i, index_t j) -> double& {
    return factors_[static_cast<std::size_t>(kv + i - j + (j * ld_))];
  };
  for (index_t j = 0; j < n; ++j) {
    const index_t first = std::max<index_t>(0, j - structure_.upper_bandwidth);
    for (index_t i = first; i <= std::min(n - 1, j + kl); ++i) {
      at(i, j) = a(i, j);
    }
  }
  for (index_t j = 0; j < n; ++j) {
    const index_t last = std::min(n - 1, j + kl);
    const index_t end = std::min(n - 1, j + kv);
    index_t p = j;
    for (index_t i = j + 1; i <= last; ++i) {
      if (std::fabs(at(i, j)) > std::fabs(at(p, j))) {
        p = i;
      }
    }
    pivots_[static_cast<std::size_t>(j)] = p;
    if (!(std::fabs(at(p, j)) > threshold)) {
      return SingularStatus();
    }
    for (index_t k = j; k <= end && p != j; ++k) {
      std::swap(at(j, k), at(p, k));
    }
    for (index_t i = j + 1; i <= last; ++i) {
      const double multiplier = at(i, j) / at(j, j);
      at(i, j) = multiplier;
      for (index_t k = j + 1; k <= end; ++k) {
        at(i, k) -= multiplier * at(j, k);
      }
    }
  }
  return Status::Ok();
}

// QR of A (m >= n) or of A^T (m < n), with the singular threshold of
// LeastSquares() on the diagonal of R.
Status DirectFactorization::FactorQr(const ReadOnlyArrayView<double, 2>& a,
                                     double largest) noexcept {
  const index_t m = structure_.rows;
  const index_t n = structure_.cols;
  const bool tall = m >= n;
  const index_t rows = tall ? m : n;
  const index_t cols = tall ? n : m;
  ld_ = rows;
  factors_.assign(static_cast<std::size_t>(rows * cols), 0.0);
  for (index_t j = 0; j < cols; ++j) {
    for (index_t i = 0; i < rows; ++i) {
      factors_[static_cast<std::size_t>(i + (j * rows))] =
          tall ? a(i, j) : a(j, i);
    }
  }
  tau_.assign(static_cast<std::size_t>(cols), 0.0);
  Status factored = QrFactor<double>(HostMatrix(factors_.data(), rows, cols),
                                     HostVector(tau_.data(), cols));
  if (!factored.ok()) {
    return factored;
  }
  const double threshold = SingularThreshold(rows, largest);
  for (index_t k = 0; k < cols; ++k) {
    if (!(std::fabs(factors_[static_cast<std::size_t>(k + (k * rows))]) >
          threshold)) {
      return SingularStatus();
    }
  }
  return Status::Ok();
}

Status DirectFactorization::FactorWith(const ReadOnlyArrayView<double, 2>& a,
                                       DirectMethod method) noexcept {
  method_ = method;
  factors_.clear();
  pivots_.clear();
  tau_.clear();
  const index_t n = structure_.cols;
  const double largest = LargestMagnitude(a);
  KeepMatrix(a, method == DirectMethod::kBanded);
  if (method == DirectMethod::kBanded) {
    return FactorBanded(a, SingularThreshold(n, largest));
  }
  if (method == DirectMethod::kQr) {
    return FactorQr(a, largest);
  }
  ld_ = n;
  factors_.assign(static_cast<std::size_t>(n * n), 0.0);
  for (index_t j = 0; j < n; ++j) {
    for (index_t i = 0; i < n; ++i) {
      factors_[static_cast<std::size_t>(i + (j * n))] = a(i, j);
    }
  }
  const ArrayView<double, 2> f = HostMatrix(factors_.data(), n, n);
  pivots_.assign(static_cast<std::size_t>(n), 0);
  const ArrayView<index_t, 1> pivots = HostVector(pivots_.data(), n);
  switch (method) {
    case DirectMethod::kCholesky:
      return CholeskyFactor<double>(f);
    case DirectMethod::kLdlt:
      return LdltFactor<double>(f, pivots);
    case DirectMethod::kLu:
      return LuFactor<double>(f, pivots);
    default:
      break;
  }
  // Diagonal and triangular: the copy is the factor.
  const double threshold = SingularThreshold(n, largest);
  for (index_t k = 0; k < n; ++k) {
    if (!(std::fabs(f(k, k)) > threshold)) {
      return SingularStatus();
    }
  }
  return Status::Ok();
}

// The access of FactorDirect() to the members of DirectFactorization.
class internal_direct::DenseAccess {
 public:
  static Result<DirectFactorization> Factor(
      const ReadOnlyArrayView<double, 2>& a, DirectChoice choice) noexcept;
};

Result<DirectFactorization> internal_direct::DenseAccess::Factor(
    const ReadOnlyArrayView<double, 2>& a, DirectChoice choice) noexcept {
  if (choice > DirectChoice::kQr) {
    return Status(ErrorCode::kInvalidArgument,
                  "the choice is outside the enumerators of DirectChoice");
  }
  Result<MatrixStructure> structure = AnalyzeStructure(a);
  if (!structure.ok()) {
    return structure.status();
  }
  const bool automatic = choice == DirectChoice::kAutomatic;
  const DirectMethod method =
      automatic ? ChooseDirectMethod(*structure)
                : static_cast<DirectMethod>(static_cast<int>(choice) - 1);
  if (!DirectMethodAdmissible(method, *structure)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the chosen method is not admissible for the structure of "
                  "the matrix");
  }
  DirectFactorization f;
  f.structure_ = *structure;
  Status factored = f.FactorWith(a, method);
  if (automatic && method == DirectMethod::kCholesky &&
      factored.code() == ErrorCode::kNumerical) {
    factored = f.FactorWith(a, DirectMethod::kLdlt);
  }
  if (!factored.ok()) {
    return factored;
  }
  return f;
}

Result<DirectFactorization> FactorDirect(const ReadOnlyArrayView<double, 2>& a,
                                         DirectChoice choice) noexcept {
  return internal_direct::DenseAccess::Factor(a, choice);
}

// Division and substitution over the band of the stored copy.
void DirectFactorization::SolveSubstitution(
    std::vector<double>& work) const noexcept {
  const index_t n = structure_.cols;
  const auto f = [&](index_t i, index_t j) {
    return factors_[static_cast<std::size_t>(i + (j * n))];
  };
  const auto x = [&](index_t i) -> double& {
    return work[static_cast<std::size_t>(i)];
  };
  if (method_ == DirectMethod::kUpperTriangular) {
    for (index_t i = n - 1; i >= 0; --i) {
      double sum = x(i);
      const index_t end = std::min(n - 1, i + structure_.upper_bandwidth);
      for (index_t k = i + 1; k <= end; ++k) {
        sum -= f(i, k) * x(k);
      }
      x(i) = sum / f(i, i);
    }
    return;
  }
  // kDiagonal has no band below the diagonal, so this divides.
  for (index_t i = 0; i < n; ++i) {
    double sum = x(i);
    for (index_t k = std::max<index_t>(0, i - structure_.lower_bandwidth);
         k < i; ++k) {
      sum -= f(i, k) * x(k);
    }
    x(i) = sum / f(i, i);
  }
}

void DirectFactorization::SolveBandedColumn(
    std::vector<double>& work) const noexcept {
  const index_t n = structure_.cols;
  const index_t kl = structure_.lower_bandwidth;
  const index_t kv = kl + structure_.upper_bandwidth;
  const auto at = [&](index_t i, index_t j) {
    return factors_[static_cast<std::size_t>(kv + i - j + (j * ld_))];
  };
  const auto x = [&](index_t i) -> double& {
    return work[static_cast<std::size_t>(i)];
  };
  for (index_t j = 0; j < n; ++j) {
    std::swap(x(j), x(pivots_[static_cast<std::size_t>(j)]));
    for (index_t i = j + 1; i <= std::min(n - 1, j + kl); ++i) {
      x(i) -= at(i, j) * x(j);
    }
  }
  for (index_t i = n - 1; i >= 0; --i) {
    double sum = x(i);
    for (index_t k = i + 1; k <= std::min(n - 1, i + kv); ++k) {
      sum -= at(i, k) * x(k);
    }
    x(i) = sum / at(i, i);
  }
}

// m >= n: x = R^-1 (Q^T b)[0, n). m < n (factors of A^T = Q R): R^T y = b,
// then x = Q [y; 0].
Status DirectFactorization::SolveQrColumn(
    std::vector<double>& work) const noexcept {
  const index_t m = structure_.rows;
  const index_t n = structure_.cols;
  const bool tall = m >= n;
  const index_t rows = tall ? m : n;
  const index_t cols = tall ? n : m;
  auto* data = const_cast<double*>(factors_.data());
  auto* tau = const_cast<double*>(tau_.data());
  const ReadOnlyArrayView<double, 2> qr = HostMatrix(data, rows, cols);
  const ReadOnlyArrayView<double, 1> t = HostVector(tau, cols);
  const ArrayView<double, 2> c = HostMatrix(work.data(), rows, 1);
  const auto r = [&](index_t i, index_t j) { return qr(i, j); };
  const auto x = [&](index_t i) -> double& {
    return work[static_cast<std::size_t>(i)];
  };
  if (tall) {
    Status applied = QrApplyQ<double>(QrOperation::kQTranspose, qr, t, c);
    if (!applied.ok()) {
      return applied;
    }
    for (index_t i = n - 1; i >= 0; --i) {
      double sum = x(i);
      for (index_t k = i + 1; k < n; ++k) {
        sum -= r(i, k) * x(k);
      }
      x(i) = sum / r(i, i);
    }
    return Status::Ok();
  }
  for (index_t i = 0; i < m; ++i) {
    double sum = x(i);
    for (index_t k = 0; k < i; ++k) {
      sum -= r(k, i) * x(k);
    }
    x(i) = sum / r(i, i);
  }
  for (index_t i = m; i < n; ++i) {
    x(i) = 0.0;
  }
  return QrApplyQ<double>(QrOperation::kQ, qr, t, c);
}

Status DirectFactorization::SolveColumn(
    std::vector<double>& work) const noexcept {
  const index_t n = structure_.cols;
  auto* data = const_cast<double*>(factors_.data());
  auto* pivots = const_cast<index_t*>(pivots_.data());
  const ArrayView<double, 2> b = HostMatrix(work.data(), n, 1);
  switch (method_) {
    case DirectMethod::kBanded:
      SolveBandedColumn(work);
      return Status::Ok();
    case DirectMethod::kQr:
      return SolveQrColumn(work);
    case DirectMethod::kCholesky:
      return CholeskySolve<double>(HostMatrix(data, n, n), b);
    case DirectMethod::kLdlt:
      return LdltSolve<double>(HostMatrix(data, n, n), HostVector(pivots, n),
                               b);
    case DirectMethod::kLu:
      return LuSolve<double>(HostMatrix(data, n, n), HostVector(pivots, n), b);
    default:
      SolveSubstitution(work);
      return Status::Ok();
  }
}

Status DirectFactorization::Solve(
    const ReadOnlyArrayView<double, 2>& b,
    const ArrayView<double, 2>& x) const noexcept {
  if (b.space() != MemorySpace::kHost || x.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "the direct solves work in host memory");
  }
  const index_t m = structure_.rows;
  const index_t n = structure_.cols;
  if (b.extent(0) != m || x.extent(0) != n || b.extent(1) != x.extent(1)) {
    return Status(ErrorCode::kShape,
                  "B must have the rows of A and X its columns, with as many "
                  "columns as B");
  }
  if (internal_direct::Intersect(internal_direct::RangeOf(b),
                                 internal_direct::RangeOf(AsReadOnly(x)))) {
    return Status(ErrorCode::kInvalidArgument,
                  "X must not share memory with B");
  }
  const index_t columns = b.extent(1);
  if (columns == 0) {
    return Status::Ok();
  }
  std::vector<double> rhs(static_cast<std::size_t>(m), 0.0);
  std::vector<double> sol(static_cast<std::size_t>(n), 0.0);
  std::vector<double> work(static_cast<std::size_t>(std::max(m, n)), 0.0);
  bool finite = true;
  bool accepted = true;
  for (index_t c = 0; c < columns; ++c) {
    for (index_t i = 0; i < m; ++i) {
      rhs[static_cast<std::size_t>(i)] = b(i, c);
    }
    internal_direct::Refined out;
    if (m == n) {
      out = internal_direct::SolveRefined(
          rhs, sol, work, norm_,
          [this](std::vector<double>& w) { return SolveColumn(w); },
          [this](const std::vector<double>& v, std::vector<double>& av) {
            Product(v, av);
          });
    } else {
      std::copy(rhs.begin(), rhs.end(), work.begin());
      out.status = SolveColumn(work);
      std::copy(work.begin(), work.begin() + n, sol.begin());
      out.finite = AllFinite(sol, n);
    }
    if (!out.status.ok()) {
      return out.status;
    }
    finite = finite && out.finite;
    accepted = accepted && out.accepted;
    for (index_t i = 0; i < n; ++i) {
      x(i, c) = sol[static_cast<std::size_t>(i)];
    }
  }
  if (!finite) {
    return Status(ErrorCode::kNumerical,
                  "the solution has an element that is not finite");
  }
  if (!accepted) {
    return Status(ErrorCode::kNumerical,
                  "the backward error of the solution exceeds 8 (n + 1) u "
                  "after iterative refinement");
  }
  return Status::Ok();
}

}  // namespace imce
