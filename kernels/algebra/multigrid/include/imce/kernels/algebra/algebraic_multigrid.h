// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Algebraic multigrid of kernels.algebra: smoothed aggregation and
 *   classical (Ruge–Stüben) coarsening, building the hierarchy of
 *   multigrid.h from the matrix alone.
 *
 * MakeAlgebraicMultigrid() coarsens each level @f$A = A_l@f$ (positive
 * diagonal, checked by the hierarchy) by one of two methods; both take the
 * rows and their entries in stored order, so ties are broken by the
 * smaller index and the same matrix gives the same hierarchy.
 *
 * **Smoothed aggregation** (Vaněk, Mandel and Brezina 1996), for
 * symmetric positive definite matrices with the constant as near-null
 * space. Point @f$j \ne i@f$ is a strong neighbour of @f$i@f$ when
 * @f$a_{ij} \ne 0@f$ and @f$|a_{ij}| \ge \theta \sqrt{a_{ii} a_{jj}}@f$
 * (@f$\theta@f$ = AlgebraicMultigridOptions::aggregation_strength); a
 * point without strong neighbours is isolated and belongs to no aggregate.
 * Pass 1 visits the points in increasing order and makes each point that
 * is not isolated, not aggregated and whose strong neighbours are all not
 * aggregated the root of a new aggregate of itself and those neighbours.
 * Pass 2 visits the remaining points that are not isolated in increasing
 * order and adds each to the pass-1 aggregate of its first strong
 * neighbour (in stored order) that pass 1 aggregated; one exists, since
 * pass 1 did not make the point a root only because such a neighbour was
 * aggregated. Aggregates are numbered in order of creation. The tentative
 * prolongation is @f$T_{i,a} = 1/\sqrt{|a|}@f$ for @f$i@f$ in aggregate
 * @f$a@f$ (orthonormal columns), and @f$P = T - (\omega/\rho) D^{-1} A T@f$
 * with @f$\omega@f$ = AlgebraicMultigridOptions::prolongation_weight and
 * @f$\rho = \max_i \sum_j |a_{ij}| / a_{ii}@f$ (the Gershgorin bound of
 * @f$\rho(D^{-1} A)@f$); entries of @f$P@f$ exactly zero are not stored.
 * @f$R = P^T@f$.
 *
 * **Classical coarsening** (Ruge and Stüben 1987; direct interpolation as
 * in Stüben 2001), for symmetric positive definite matrices whose large
 * off-diagonal entries are negative (M-matrices and matrices close to
 * them). Point @f$i@f$ depends strongly on @f$j \ne i@f$ when
 * @f$a_{ij} < 0@f$ and @f$-a_{ij} \ge \theta \max_{k \ne i}(-a_{ik})@f$
 * (@f$\theta@f$ = AlgebraicMultigridOptions::classical_strength); @f$S_i@f$
 * is the set @f$i@f$ depends on and @f$S_i^T@f$ the set depending on
 * @f$i@f$. A point with both sets empty is an F-point. The others start
 * undecided with weight @f$\lambda_i = |S_i^T|@f$; repeatedly the
 * undecided point of largest @f$\lambda@f$ (the smallest index among
 * equal ones) becomes a C-point, each undecided @f$j \in S_i^T@f$ becomes
 * an F-point and adds 1 to @f$\lambda_k@f$ of each undecided @f$k \in
 * S_j@f$, and each undecided @f$k \in S_i@f$ loses 1. C-points are
 * numbered in increasing order. @f$P@f$ has the row @f$e_{c(i)}^T@f$ for
 * a C-point; for an F-point with interpolatory set @f$C_i = S_i \cap C@f$
 * not empty, @f$w_{ij} = -\alpha_i a_{ij} / \tilde a_{ii}@f$ for @f$j \in
 * C_i@f$, with @f$\tilde a_{ii} = a_{ii} + \sum_{k \ne i,\, a_{ik} > 0}
 * a_{ik}@f$ and @f$\alpha_i = \sum_{k \ne i,\, a_{ik} < 0} a_{ik} /
 * \sum_{j \in C_i} a_{ij}@f$; an F-point with @f$C_i@f$ empty has an
 * empty row. @f$R = P^T@f$.
 *
 * **Failures.** A coarsening that selects no coarse unknown gives
 * MultigridFailure::kEmptyCoarseLevel, one that keeps more than
 * AlgebraicMultigridOptions::stall_ratio times the unknowns
 * MultigridFailure::kCoarseningStalled (each with ErrorCode::kNumerical,
 * the level and row @f$-1@f$); the hierarchy's own failures are stated in
 * multigrid.h.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_ALGEBRAIC_MULTIGRID_H_
#define IMCE_KERNELS_ALGEBRA_ALGEBRAIC_MULTIGRID_H_

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/sparse/sparse_blas.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/multigrid.h"
#include "imce/kernels/algebra/precondition.h"

namespace imce {

/**
 * @brief The algebraic coarsening (see the file).
 * @ingroup imce_kernels
 */
enum class AlgebraicCoarsening : std::uint8_t {
  /// Smoothed aggregation.
  kSmoothedAggregation = 0,
  /// Classical (Ruge–Stüben) coarsening with direct interpolation.
  kClassical = 1,
};

/**
 * @brief The options of the algebraic coarsening.
 * @ingroup imce_kernels
 */
struct AlgebraicMultigridOptions {
  /// The method.
  AlgebraicCoarsening coarsening = AlgebraicCoarsening::kSmoothedAggregation;
  /// Smoothed aggregation: the strength threshold @f$\theta@f$, in
  /// @f$[0, 1]@f$.
  double aggregation_strength = 0.0;
  /// Classical: the strength threshold @f$\theta@f$, in @f$[0, 1]@f$.
  double classical_strength = 0.25;
  /// Smoothed aggregation: the weight @f$\omega@f$ of the prolongation
  /// smoother, in @f$(0, 2)@f$.
  double prolongation_weight = 4.0 / 3.0;
  /// The largest accepted ratio of coarse to fine unknowns, in
  /// @f$(0, 1]@f$.
  double stall_ratio = 0.9;
};

namespace internal_multigrid {

/**
 * @brief Refuses algebraic options outside their ranges.
 * @param[in] o The options.
 * @return OK or ErrorCode::kInvalidArgument.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckAlgebraicOptions(
    const AlgebraicMultigridOptions& o) noexcept {
  if (o.coarsening != AlgebraicCoarsening::kSmoothedAggregation &&
      o.coarsening != AlgebraicCoarsening::kClassical) {
    return Status(ErrorCode::kInvalidArgument,
                  "an AlgebraicCoarsening outside its enumerators");
  }
  if (!InRange(o.aggregation_strength, 0.0, 1.0, false, false) ||
      !InRange(o.classical_strength, 0.0, 1.0, false, false)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a strength threshold must be in [0, 1]");
  }
  if (!InRange(o.prolongation_weight, 0.0, 2.0, true, true)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the prolongation weight must be in (0, 2)");
  }
  if (!InRange(o.stall_ratio, 0.0, 1.0, true, false)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the stall ratio must be in (0, 1]");
  }
  return Status::Ok();
}

/**
 * @brief The strong neighbours of each point for smoothed aggregation.
 * @tparam T An OperatorScalar.
 * @param[in] m The matrix.
 * @param[in] d Its (positive) diagonal.
 * @param[in] theta @f$\theta@f$.
 * @return For each point its strong neighbours in stored order.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] std::vector<std::vector<index_t>> AggregationStrength(
    const internal_precondition::HostCsr<T>& m, const std::vector<T>& d,
    double theta) noexcept {
  std::vector<std::vector<index_t>> strong(static_cast<std::size_t>(m.n));
  for (index_t i = 0; i < m.n; ++i) {
    const double di = static_cast<double>(d[static_cast<std::size_t>(i)]);
    for (index_t k = m.offsets[i]; k < m.offsets[i + 1]; ++k) {
      const index_t j = m.columns[k];
      const double v = std::fabs(static_cast<double>(m.values[k]));
      const double dj = static_cast<double>(d[static_cast<std::size_t>(j)]);
      if (j != i && v != 0.0 && v >= theta * std::sqrt(di * dj)) {
        strong[static_cast<std::size_t>(i)].push_back(j);
      }
    }
  }
  return strong;
}

/**
 * @brief The aggregates of smoothed aggregation (see the file).
 * @param[in] strong The strong neighbours of each point.
 * @param[out] count The number of aggregates.
 * @return The aggregate of each point, or @f$-1@f$ for an isolated point.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline std::vector<index_t> Aggregate(
    const std::vector<std::vector<index_t>>& strong, index_t& count) noexcept {
  const std::size_t n = strong.size();
  std::vector<index_t> agg(n, -1);
  count = 0;
  for (std::size_t i = 0; i < n; ++i) {  // pass 1
    if (strong[i].empty() || agg[i] >= 0) {
      continue;
    }
    const bool free = std::none_of(
        strong[i].begin(), strong[i].end(),
        [&](index_t j) { return agg[static_cast<std::size_t>(j)] >= 0; });
    if (free) {
      agg[i] = count;
      for (const index_t j : strong[i]) {
        agg[static_cast<std::size_t>(j)] = count;
      }
      ++count;
    }
  }
  const std::vector<index_t> first = agg;
  for (std::size_t i = 0; i < n; ++i) {  // pass 2
    if (strong[i].empty() || agg[i] >= 0) {
      continue;
    }
    for (const index_t j : strong[i]) {
      if (first[static_cast<std::size_t>(j)] >= 0) {
        agg[i] = first[static_cast<std::size_t>(j)];
        break;
      }
    }
  }
  return agg;
}

/**
 * @brief Sorts a row's (column, value) pairs by column, drops values
 *   exactly zero and appends the row.
 * @tparam T An OperatorScalar.
 * @param[in,out] row The pairs, columns distinct.
 * @param[in,out] offsets The offsets.
 * @param[in,out] columns The columns.
 * @param[in,out] values The values.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
void AppendRow(std::vector<std::pair<index_t, T>>& row,
               std::vector<index_t>& offsets, std::vector<index_t>& columns,
               std::vector<T>& values) noexcept {
  std::sort(row.begin(), row.end(),
            [](const std::pair<index_t, T>& x, const std::pair<index_t, T>& y) {
              return x.first < y.first;
            });
  for (const std::pair<index_t, T>& e : row) {
    if (e.second != T{0}) {
      columns.push_back(e.first);
      values.push_back(e.second);
    }
  }
  offsets.push_back(static_cast<index_t>(columns.size()));
}

/**
 * @brief The smoothed prolongation @f$P = T - (\omega/\rho) D^{-1} A T@f$
 *   of the aggregates.
 * @tparam T An OperatorScalar.
 * @param[in] m The matrix.
 * @param[in] d Its diagonal.
 * @param[in] agg The aggregate of each point, or @f$-1@f$.
 * @param[in] count The number of aggregates.
 * @param[in] omega @f$\omega@f$.
 * @return @f$P@f$, or a failure of HostCsr().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<CsrMatrix<T>> SmoothedProlongation(
    const internal_precondition::HostCsr<T>& m, const std::vector<T>& d,
    const std::vector<index_t>& agg, index_t count, double omega) noexcept {
  const auto n = static_cast<std::size_t>(m.n);
  std::vector<index_t> sizes(static_cast<std::size_t>(count), 0);
  for (const index_t a : agg) {
    if (a >= 0) {
      ++sizes[static_cast<std::size_t>(a)];
    }
  }
  const auto tentative = [&](std::size_t i) {
    const index_t a = agg[i];
    return a < 0 ? T{0}
                 : T{1} / std::sqrt(static_cast<T>(
                              sizes[static_cast<std::size_t>(a)]));
  };
  T rho{0};
  for (index_t i = 0; i < m.n; ++i) {
    T s{0};
    for (index_t k = m.offsets[i]; k < m.offsets[i + 1]; ++k) {
      s += std::fabs(m.values[k]);
    }
    rho = std::max(rho, s / d[static_cast<std::size_t>(i)]);
  }
  const T scale = static_cast<T>(omega) / rho;
  std::vector<index_t> offsets{0};
  std::vector<index_t> columns;
  std::vector<T> values;
  std::vector<index_t> slot(static_cast<std::size_t>(count), -1);
  std::vector<std::pair<index_t, T>> row;
  for (std::size_t i = 0; i < n; ++i) {
    row.clear();
    const auto add = [&](index_t c, T v) {
      index_t& s = slot[static_cast<std::size_t>(c)];
      if (s < 0) {
        s = static_cast<index_t>(row.size());
        row.emplace_back(c, T{0});
      }
      row[static_cast<std::size_t>(s)].second += v;
    };
    if (agg[i] >= 0) {
      add(agg[i], tentative(i));
    }
    const auto ii = static_cast<index_t>(i);
    for (index_t k = m.offsets[ii]; k < m.offsets[ii + 1]; ++k) {
      const auto j = static_cast<std::size_t>(m.columns[k]);
      if (agg[j] >= 0) {
        add(agg[j], -(scale * (m.values[k] / d[i])) * tentative(j));
      }
    }
    for (const std::pair<index_t, T>& e : row) {
      slot[static_cast<std::size_t>(e.first)] = -1;
    }
    AppendRow(row, offsets, columns, values);
  }
  return HostCsr<T>(m.n, count, offsets, columns, values);
}

/**
 * @brief The strong dependencies @f$S_i@f$ of classical coarsening.
 * @tparam T An OperatorScalar.
 * @param[in] m The matrix.
 * @param[in] theta @f$\theta@f$.
 * @return For each point the points it depends on strongly, in stored
 *   order.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] std::vector<std::vector<index_t>> ClassicalStrength(
    const internal_precondition::HostCsr<T>& m, double theta) noexcept {
  std::vector<std::vector<index_t>> s(static_cast<std::size_t>(m.n));
  for (index_t i = 0; i < m.n; ++i) {
    double largest = 0.0;
    for (index_t k = m.offsets[i]; k < m.offsets[i + 1]; ++k) {
      if (m.columns[k] != i) {
        largest = std::max(largest, -static_cast<double>(m.values[k]));
      }
    }
    if (!(largest > 0.0)) {
      continue;
    }
    for (index_t k = m.offsets[i]; k < m.offsets[i + 1]; ++k) {
      const double v = -static_cast<double>(m.values[k]);
      if (m.columns[k] != i && v > 0.0 && v >= theta * largest) {
        s[static_cast<std::size_t>(i)].push_back(m.columns[k]);
      }
    }
  }
  return s;
}

/**
 * @brief The C/F splitting of classical coarsening (see the file).
 * @param[in] s The strong dependencies @f$S_i@f$.
 * @param[out] count The number of C-points.
 * @return For each point its coarse index, or @f$-1@f$ for an F-point.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline std::vector<index_t> Split(
    const std::vector<std::vector<index_t>>& s, index_t& count) noexcept {
  const std::size_t n = s.size();
  std::vector<std::vector<index_t>> st(n);
  for (std::size_t i = 0; i < n; ++i) {
    for (const index_t j : s[i]) {
      st[static_cast<std::size_t>(j)].push_back(static_cast<index_t>(i));
    }
  }
  enum : std::uint8_t { kUndecided, kCoarse, kFine };
  std::vector<std::uint8_t> state(n, kUndecided);
  std::vector<index_t> lambda(n, 0);
  std::set<std::pair<index_t, index_t>> queue;  // (-lambda, i)
  for (std::size_t i = 0; i < n; ++i) {
    if (s[i].empty() && st[i].empty()) {
      state[i] = kFine;
    } else {
      lambda[i] = static_cast<index_t>(st[i].size());
      queue.emplace(-lambda[i], static_cast<index_t>(i));
    }
  }
  const auto change = [&](index_t k, index_t delta) {
    const auto u = static_cast<std::size_t>(k);
    queue.erase({-lambda[u], k});
    lambda[u] += delta;
    queue.emplace(-lambda[u], k);
  };
  while (!queue.empty()) {
    const index_t i = queue.begin()->second;
    queue.erase(queue.begin());
    state[static_cast<std::size_t>(i)] = kCoarse;
    for (const index_t j : st[static_cast<std::size_t>(i)]) {
      if (state[static_cast<std::size_t>(j)] != kUndecided) {
        continue;
      }
      state[static_cast<std::size_t>(j)] = kFine;
      queue.erase({-lambda[static_cast<std::size_t>(j)], j});
      for (const index_t k : s[static_cast<std::size_t>(j)]) {
        if (state[static_cast<std::size_t>(k)] == kUndecided) {
          change(k, 1);
        }
      }
    }
    for (const index_t k : s[static_cast<std::size_t>(i)]) {
      if (state[static_cast<std::size_t>(k)] == kUndecided) {
        change(k, -1);
      }
    }
  }
  std::vector<index_t> coarse(n, -1);
  count = 0;
  for (std::size_t i = 0; i < n; ++i) {
    if (state[i] == kCoarse) {
      coarse[i] = count++;
    }
  }
  return coarse;
}

/**
 * @brief The direct interpolation of classical coarsening (see the file).
 * @tparam T An OperatorScalar.
 * @param[in] m The matrix.
 * @param[in] s The strong dependencies.
 * @param[in] coarse The coarse index of each point, or @f$-1@f$.
 * @param[in] count The number of C-points.
 * @return @f$P@f$, or a failure of HostCsr().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<CsrMatrix<T>> DirectInterpolation(
    const internal_precondition::HostCsr<T>& m,
    const std::vector<std::vector<index_t>>& s,
    const std::vector<index_t>& coarse, index_t count) noexcept {
  std::vector<index_t> offsets{0};
  std::vector<index_t> columns;
  std::vector<T> values;
  std::vector<std::uint8_t> interpolatory(coarse.size(), 0);
  std::vector<std::pair<index_t, T>> row;
  for (index_t i = 0; i < m.n; ++i) {
    const auto u = static_cast<std::size_t>(i);
    row.clear();
    if (coarse[u] >= 0) {
      row.emplace_back(coarse[u], T{1});
      AppendRow(row, offsets, columns, values);
      continue;
    }
    for (const index_t j : s[u]) {
      if (coarse[static_cast<std::size_t>(j)] >= 0) {
        interpolatory[static_cast<std::size_t>(j)] = 1;
      }
    }
    T diagonal{0};
    T negative{0};
    T chosen{0};
    for (index_t k = m.offsets[i]; k < m.offsets[i + 1]; ++k) {
      const index_t j = m.columns[k];
      const T v = m.values[k];
      if (j == i) {
        diagonal += v;
      } else if (v > T{0}) {
        diagonal += v;
      } else if (v < T{0}) {
        negative += v;
        if (interpolatory[static_cast<std::size_t>(j)] != 0) {
          chosen += v;
        }
      }
    }
    if (chosen != T{0}) {
      const T alpha = negative / chosen;
      for (index_t k = m.offsets[i]; k < m.offsets[i + 1]; ++k) {
        const auto j = static_cast<std::size_t>(m.columns[k]);
        if (interpolatory[j] != 0) {
          row.emplace_back(coarse[j], -(alpha * m.values[k]) / diagonal);
        }
      }
    }
    for (const index_t j : s[u]) {
      interpolatory[static_cast<std::size_t>(j)] = 0;
    }
    AppendRow(row, offsets, columns, values);
  }
  return HostCsr<T>(m.n, count, offsets, columns, values);
}

}  // namespace internal_multigrid

/**
 * @brief Makes the algebraic hierarchy of a matrix by smoothed aggregation
 *   or classical coarsening (see the file and multigrid.h).
 * @tparam T An OperatorScalar.
 * @param[in] a The square matrix, in host memory; copied.
 * @param[in] algebraic The options of the coarsening.
 * @param[in] options The options of the hierarchy.
 * @param[out] report The report, or null.
 * @return The hierarchy; ErrorCode::kNumerical with the report naming the
 *   failure; or a refusal, writing nothing: ErrorCode::kMemoryAccess for a
 *   matrix outside host memory, ErrorCode::kShape for a matrix that is not
 *   square, ErrorCode::kInvalidArgument for options outside their ranges.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Multigrid<T>> MakeAlgebraicMultigrid(
    const CsrMatrix<T>& a, const AlgebraicMultigridOptions& algebraic,
    const MultigridOptions& options, MultigridReport* report) noexcept {
  Status checked = internal_precondition::CheckMatrix(a);
  if (checked.ok()) {
    checked = internal_multigrid::CheckOptions(options);
  }
  if (checked.ok()) {
    checked = internal_multigrid::CheckAlgebraicOptions(algebraic);
  }
  if (!checked.ok()) {
    return checked;
  }
  auto coarsen = [&](std::int64_t /*level*/, const CsrMatrix<T>& level,
                     CsrMatrix<T>& p, CsrMatrix<T>& r,
                     internal_multigrid::Coarsened& c,
                     index_t& /*row*/) -> Status {
    const internal_precondition::HostCsr<T> m =
        internal_precondition::Raw(level);
    std::vector<T> d;
    static_cast<void>(internal_multigrid::PositiveDiagonal(level, d));
    index_t count = 0;
    Result<CsrMatrix<T>> made = CsrMatrix<T>{};
    if (algebraic.coarsening == AlgebraicCoarsening::kSmoothedAggregation) {
      const std::vector<std::vector<index_t>> strong =
          internal_multigrid::AggregationStrength(
              m, d, algebraic.aggregation_strength);
      const std::vector<index_t> agg =
          internal_multigrid::Aggregate(strong, count);
      if (count > 0) {
        made = internal_multigrid::SmoothedProlongation(
            m, d, agg, count, algebraic.prolongation_weight);
      }
    } else {
      const std::vector<std::vector<index_t>> s =
          internal_multigrid::ClassicalStrength(m,
                                                algebraic.classical_strength);
      const std::vector<index_t> coarse = internal_multigrid::Split(s, count);
      if (count > 0) {
        made = internal_multigrid::DirectInterpolation(m, s, coarse, count);
      }
    }
    if (count == 0) {
      c.failure = MultigridFailure::kEmptyCoarseLevel;
      return Status::Ok();
    }
    if (static_cast<double>(count) >
        algebraic.stall_ratio * static_cast<double>(m.n)) {
      c.failure = MultigridFailure::kCoarseningStalled;
      return Status::Ok();
    }
    if (!made.ok()) {
      return made.status();
    }
    Result<CsrMatrix<T>> transposed = SparseTranspose(*made);
    if (!transposed.ok()) {
      return transposed.status();
    }
    p = std::move(made).value();
    r = std::move(transposed).value();
    return Status::Ok();
  };
  return internal_multigrid::Build(a, options, report, coarsen);
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_ALGEBRAIC_MULTIGRID_H_
