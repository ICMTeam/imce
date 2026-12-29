// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Incomplete factorisation preconditioners of kernels.algebra:
 *   ILU(0), ILUT and IC(0) of a sparse matrix (the conventions, checks and
 *   report are those of precondition.h).
 *
 * - ILU(0) (MakeIlu0()): @f$A \approx L U@f$, @f$L@f$ unit lower and
 *   @f$U@f$ upper triangular, both restricted to the pattern of @f$A@f$, by
 *   the IKJ elimination (Saad, Iterative Methods for Sparse Linear Systems,
 *   2nd ed., Algorithm 10.4): for each row @f$i@f$ and each stored
 *   @f$k < i@f$ in increasing order, @f$a_{ik} \leftarrow a_{ik} /
 *   a_{kk}@f$, then @f$a_{ij} \leftarrow a_{ij} - a_{ik} a_{kj}@f$ for each
 *   stored @f$j > k@f$ of row @f$k@f$ that is stored in row @f$i@f$ (other
 *   updates are dropped). Defined when every @f$u_{ii}@f$ is stored and
 *   nonzero.
 * - ILUT(@f$\tau, p@f$) (MakeIlut()): Saad's Algorithm 10.6, row by row:
 *   @f$w@f$ is row @f$i@f$ of @f$A@f$ and @f$t = \tau \|a_{i*}\|_2@f$ (the
 *   stored entries); for @f$k < i@f$ in increasing order with
 *   @f$w_k \ne 0@f$ (fill entries included as they appear), @f$w_k
 *   \leftarrow w_k / u_{kk}@f$, dropped (set to 0) when @f$|w_k| < t@f$,
 *   otherwise @f$w \leftarrow w - w_k u_{k*}@f$ over the strict upper part
 *   of row @f$k@f$ of @f$U@f$; then every off-diagonal entry with
 *   @f$|w_j| < t@f$ or @f$w_j = 0@f$ is dropped, and of the strict lower
 *   and of the strict upper part only the @f$p@f$ largest in magnitude are
 *   kept (ties: the smaller column); the diagonal is always kept. The kept
 *   entries form row @f$i@f$ of @f$L@f$ (unit diagonal) and @f$U@f$.
 *   Defined when every @f$u_{ii} \ne 0@f$. With @f$\tau = 0@f$ and
 *   @f$p \ge n - 1@f$ nothing is dropped but exact zeros: it is the LU
 *   factorisation without pivoting.
 * - IC(0) (MakeIc0()): the incomplete Cholesky factor @f$L@f$ of the
 *   symmetric matrix that the lower triangle of @f$A@f$ defines (entries
 *   above the diagonal are not read), on the pattern of that triangle:
 *   for each row @f$i@f$ and each stored @f$j < i@f$ in increasing order
 *   @f$l_{ij} = (a_{ij} - \sum_{k<j} l_{ik} l_{jk}) / l_{jj}@f$ (the sum
 *   over the @f$k@f$ stored in both rows, increasing), then
 *   @f$l_{ii} = \sqrt{a_{ii} - \sum_{k<i} l_{ik}^2}@f$. Defined when every
 *   pivot under the root is positive; @f$M = L^{-T} L^{-1}@f$ is then
 *   symmetric positive definite.
 *
 * @f$M = U^{-1} L^{-1}@f$ (ILU(0), ILUT) or @f$L^{-T} L^{-1}@f$ (IC(0)) is
 * applied by a forward and a backward triangular solve, sums in increasing
 * column order. The factors' patterns depend on the values only through
 * the rules above, so the same matrix gives the same factors.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_INCOMPLETE_FACTORIZATION_H_
#define IMCE_KERNELS_ALGEBRA_INCOMPLETE_FACTORIZATION_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/precondition.h"

namespace imce {

namespace internal_precondition {

/**
 * @brief Triangular factors in CSR form: a unit lower or a general lower
 *   factor and an upper factor whose rows start with the diagonal.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct Factors {
  /// The @f$n + 1@f$ row offsets of the lower factor.
  Array<index_t, 1> lower_offsets;
  /// The columns of the lower factor.
  Array<index_t, 1> lower_columns;
  /// The values of the lower factor.
  Array<T, 1> lower_values;
  /// The @f$n + 1@f$ row offsets of the upper factor.
  Array<index_t, 1> upper_offsets;
  /// The columns of the upper factor (the diagonal first in each row).
  Array<index_t, 1> upper_columns;
  /// The values of the upper factor.
  Array<T, 1> upper_values;
};

/**
 * @brief Forward solve with a unit lower factor: @f$y_i = x_i -
 *   \sum_{j<i} l_{ij} y_j@f$.
 * @tparam T An OperatorScalar.
 * @param[in] n The order.
 * @param[in] o The row offsets.
 * @param[in] c The columns (all below the diagonal).
 * @param[in] v The values.
 * @param[in] x @f$x@f$.
 * @param[out] y @f$y@f$.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
void UnitLowerSolve(index_t n, const index_t* o, const index_t* c, const T* v,
                    const T* x, T* y) noexcept {
  for (index_t i = 0; i < n; ++i) {
    T sum = T{0};
    for (index_t k = o[i]; k < o[i + 1]; ++k) {
      sum += v[k] * y[c[k]];
    }
    y[i] = x[i] - sum;
  }
}

/**
 * @brief Backward solve in place with an upper factor whose rows start
 *   with the diagonal: @f$z_i = (y_i - \sum_{j>i} u_{ij} z_j) / u_{ii}@f$.
 * @tparam T An OperatorScalar.
 * @param[in] n The order.
 * @param[in] o The row offsets.
 * @param[in] c The columns.
 * @param[in] v The values.
 * @param[in,out] z @f$y@f$ on entry, @f$z@f$ on return.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
void UpperSolve(index_t n, const index_t* o, const index_t* c, const T* v,
                T* z) noexcept {
  for (index_t i = n - 1; i >= 0; --i) {
    T sum = T{0};
    for (index_t k = o[i] + 1; k < o[i + 1]; ++k) {
      sum += v[k] * z[c[k]];
    }
    z[i] = (z[i] - sum) / v[o[i]];
  }
}

}  // namespace internal_precondition

/**
 * @brief The options of MakeIlut().
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct IlutOptions {
  /// The drop tolerance @f$\tau \ge 0@f$, in the numeric domain.
  T drop_tolerance = T{0};
  /// The fill @f$p \ge 0@f$: the most entries kept in the strict lower and
  /// in the strict upper part of each row (values above @f$n - 1@f$ act as
  /// @f$n - 1@f$).
  std::int64_t fill = 10;
};

/**
 * @brief ILU(0) or ILUT: @f$M = U^{-1} L^{-1}@f$ (see the file).
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class IncompleteLuPreconditioner final : public Preconditioner<T> {
 public:
  /**
   * @brief Moves the preconditioner.
   * @param[in] other The source.
   * @ingroup imce_kernels
   */
  IncompleteLuPreconditioner(IncompleteLuPreconditioner&& other) noexcept =
      default;
  /**
   * @brief Moves the preconditioner.
   * @param[in] other The source.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  IncompleteLuPreconditioner& operator=(
      IncompleteLuPreconditioner&& other) noexcept = default;
  /**
   * @brief Not copyable: it owns its factors.
   * @ingroup imce_kernels
   */
  IncompleteLuPreconditioner(const IncompleteLuPreconditioner&) = delete;
  /**
   * @brief Not copyable: it owns its factors.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  IncompleteLuPreconditioner& operator=(const IncompleteLuPreconditioner&) =
      delete;
  /**
   * @brief Destroys the preconditioner.
   * @ingroup imce_kernels
   */
  ~IncompleteLuPreconditioner() override = default;

 protected:
  /**
   * @brief @f$z = U^{-1} L^{-1} x@f$.
   * @param[in] x @f$x@f$.
   * @param[out] z @f$z@f$.
   * @return OK.
   * @ingroup imce_kernels
   */
  [[nodiscard]] Status Solve(const T* x, T* z) const noexcept override {
    const index_t n = this->rows();
    internal_precondition::UnitLowerSolve<T>(
        n, f_.lower_offsets.view().data(), f_.lower_columns.view().data(),
        f_.lower_values.view().data(), x, z);
    internal_precondition::UpperSolve<T>(n, f_.upper_offsets.view().data(),
                                         f_.upper_columns.view().data(),
                                         f_.upper_values.view().data(), z);
    return Status::Ok();
  }

 private:
  IncompleteLuPreconditioner(index_t n,
                             internal_precondition::Factors<T>&& f) noexcept
      : Preconditioner<T>(n), f_(std::move(f)) {}

  template <OperatorScalar U>
  friend Result<IncompleteLuPreconditioner<U>> MakeIlu0(
      const CsrMatrix<U>& a, PreconditionerReport* report) noexcept;
  template <OperatorScalar U>
  friend Result<IncompleteLuPreconditioner<U>> MakeIlut(
      const CsrMatrix<U>& a, const IlutOptions<U>& options,
      PreconditionerReport* report) noexcept;

  internal_precondition::Factors<T> f_;
};

namespace internal_precondition {

/**
 * @brief Allocates factors of the given sizes.
 * @tparam T An OperatorScalar.
 * @param[in] n The order.
 * @param[in] lower The capacity of the lower factor.
 * @param[in] upper The capacity of the upper factor.
 * @return The factors (zero), or ErrorCode::kAllocation.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Factors<T>> MakeFactors(index_t n, index_t lower,
                                             index_t upper) noexcept {
  Result<Array<index_t, 1>> lo = HostArray<index_t>(n + 1);
  Result<Array<index_t, 1>> lc = HostArray<index_t>(lower);
  Result<Array<T, 1>> lv = HostArray<T>(lower);
  Result<Array<index_t, 1>> uo = HostArray<index_t>(n + 1);
  Result<Array<index_t, 1>> uc = HostArray<index_t>(upper);
  Result<Array<T, 1>> uv = HostArray<T>(upper);
  for (const Status& s : {lo.status(), lc.status(), lv.status(), uo.status(),
                          uc.status(), uv.status()}) {
    if (!s.ok()) {
      return s;
    }
  }
  return Factors<T>{std::move(lo).value(), std::move(lc).value(),
                    std::move(lv).value(), std::move(uo).value(),
                    std::move(uc).value(), std::move(uv).value()};
}

/**
 * @brief The ILU(0) elimination of row `i` in place (see the file).
 * @tparam T An OperatorScalar.
 * @param[in] a The matrix's pattern.
 * @param[in,out] w The values, rows before `i` already factored.
 * @param[in] diagonal The position of each row's stored diagonal.
 * @param[in,out] position Scratch of @f$n@f$ entries, @f$-1@f$ on entry and
 *   on return.
 * @param[in] i The row.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
void EliminateIlu0Row(const HostCsr<T>& a, T* w, const index_t* diagonal,
                      const ArrayView<index_t, 1>& position,
                      index_t i) noexcept {
  for (index_t k = a.offsets[i]; k < a.offsets[i + 1]; ++k) {
    position(a.columns[k]) = k;
  }
  for (index_t k = a.offsets[i]; k < a.offsets[i + 1] && a.columns[k] < i;
       ++k) {
    const index_t r = a.columns[k];
    w[k] /= w[diagonal[r]];
    for (index_t q = diagonal[r] + 1; q < a.offsets[r + 1]; ++q) {
      const index_t at = position(a.columns[q]);
      if (at >= 0) {
        w[at] -= w[k] * w[q];
      }
    }
  }
  for (index_t k = a.offsets[i]; k < a.offsets[i + 1]; ++k) {
    position(a.columns[k]) = -1;
  }
}

/**
 * @brief Splits factored ILU(0) values into the lower and upper factors.
 * @tparam T An OperatorScalar.
 * @param[in] a The matrix's pattern.
 * @param[in] w The factored values.
 * @param[in] diagonal The position of each row's diagonal.
 * @param[in,out] f The factors, of the right capacities.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
void SplitIlu0(const HostCsr<T>& a, const T* w, const index_t* diagonal,
               Factors<T>& f) noexcept {
  index_t* const lo = f.lower_offsets.view().data();
  index_t* const lc = f.lower_columns.view().data();
  T* const lv = f.lower_values.view().data();
  index_t* const uo = f.upper_offsets.view().data();
  index_t* const uc = f.upper_columns.view().data();
  T* const uv = f.upper_values.view().data();
  index_t nl = 0;
  index_t nu = 0;
  for (index_t i = 0; i < a.n; ++i) {
    lo[i] = nl;
    uo[i] = nu;
    for (index_t k = a.offsets[i]; k < diagonal[i]; ++k) {
      lc[nl] = a.columns[k];
      lv[nl] = w[k];
      ++nl;
    }
    for (index_t k = diagonal[i]; k < a.offsets[i + 1]; ++k) {
      uc[nu] = a.columns[k];
      uv[nu] = w[k];
      ++nu;
    }
  }
  lo[a.n] = nl;
  uo[a.n] = nu;
}

}  // namespace internal_precondition

/**
 * @brief Makes the ILU(0) preconditioner of `a` (see the file).
 * @tparam T An OperatorScalar.
 * @param[in] a A square matrix in host memory; not changed.
 * @param[out] report The report, or null (see precondition.h).
 * @return The preconditioner, a refusal (see precondition.h), or
 *   ErrorCode::kNumerical with PreconditionerFailure::kZeroPivot at the
 *   first row whose diagonal entry is not stored or whose @f$u_{ii}@f$ is
 *   exactly zero.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<IncompleteLuPreconditioner<T>> MakeIlu0(
    const CsrMatrix<T>& a, PreconditionerReport* report = nullptr) noexcept {
  namespace ip = internal_precondition;
  if (Status checked = ip::CheckMatrix<T>(a); !checked.ok()) {
    return checked;
  }
  const ip::HostCsr<T> m = ip::Raw(a);
  const index_t count = m.offsets[m.n];
  Result<Array<T, 1>> values = ip::HostArray<T>(count);
  Result<Array<index_t, 1>> diagonal = ip::HostArray<index_t>(m.n);
  Result<Array<index_t, 1>> position = ip::HostArray<index_t>(m.n);
  for (const Status& s :
       {values.status(), diagonal.status(), position.status()}) {
    if (!s.ok()) {
      return s;
    }
  }
  T* const w = values->view().data();
  index_t* const d = diagonal->view().data();
  index_t* const p = position->view().data();
  for (index_t k = 0; k < count; ++k) {
    w[k] = m.values[k];
  }
  for (index_t i = 0; i < m.n; ++i) {
    p[i] = -1;
  }
  for (index_t i = 0; i < m.n; ++i) {
    d[i] = ip::FindDiagonal(m, i);
    if (d[i] < 0) {
      return ip::Failed(report, PreconditionerFailure::kZeroPivot, i,
                        "ILU(0): a diagonal entry is not stored");
    }
    ip::EliminateIlu0Row(m, w, d, position->view(), i);
    if (w[d[i]] == T{0}) {
      return ip::Failed(report, PreconditionerFailure::kZeroPivot, i,
                        "ILU(0): a pivot is zero");
    }
  }
  index_t lower = 0;
  for (index_t i = 0; i < m.n; ++i) {
    lower += d[i] - m.offsets[i];
  }
  Result<ip::Factors<T>> f = ip::MakeFactors<T>(m.n, lower, count - lower);
  if (!f.ok()) {
    return f.status();
  }
  ip::SplitIlu0(m, w, d, *f);
  ip::Succeeded(report, count);
  return IncompleteLuPreconditioner<T>(m.n, std::move(f).value());
}

namespace internal_precondition {

/**
 * @brief The dense work row of ILUT and its list of nonzero columns.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct IlutRow {
  /// The values @f$w_j@f$ (zero where not listed).
  T* w = nullptr;
  /// Whether column @f$j@f$ is listed (0 or 1).
  std::uint8_t* listed = nullptr;
  /// Whether column @f$j@f$ of the lower part was eliminated (0 or 1).
  std::uint8_t* done = nullptr;
  /// The listed columns.
  index_t* list = nullptr;
  /// The number of listed columns.
  index_t size = 0;
};

/**
 * @brief Keeps the `p` entries of largest magnitude among `part`
 *   (ties: the smaller column), then sorts the kept ones by column.
 * @tparam T An OperatorScalar.
 * @param[in] w The values.
 * @param[in,out] part The candidate columns; the first entries on return
 *   are the kept ones, in increasing column order.
 * @param[in] count The candidates.
 * @param[in] p The most to keep.
 * @return The kept count.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] index_t KeepLargest(const T* w, index_t* part, index_t count,
                                  index_t p) noexcept {
  // A NaN (outside the numeric domain) counts as the smallest magnitude,
  // which keeps the order a strict weak ordering.
  std::sort(part, part + count, [w](index_t x, index_t y) {
    const T ax = std::isnan(w[x]) ? T{-1} : std::fabs(w[x]);
    const T ay = std::isnan(w[y]) ? T{-1} : std::fabs(w[y]);
    return ax > ay || (ax == ay && x < y);
  });
  const index_t kept = count < p ? count : p;
  std::sort(part, part + kept);
  return kept;
}

/**
 * @brief The elimination of row `i` of ILUT (see the file) into `row`.
 * @tparam T An OperatorScalar.
 * @param[in] a The matrix.
 * @param[in] f The factors of the rows before `i`.
 * @param[in] i The row.
 * @param[in] t The drop threshold @f$\tau \|a_{i*}\|_2@f$.
 * @param[in,out] row The work row, empty on entry.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
void EliminateIlutRow(const HostCsr<T>& a, const Factors<T>& f, index_t i, T t,
                      IlutRow<T>& row) noexcept {
  const index_t* const uo = f.upper_offsets.view().data();
  const index_t* const uc = f.upper_columns.view().data();
  const T* const uv = f.upper_values.view().data();
  for (index_t k = a.offsets[i]; k < a.offsets[i + 1]; ++k) {
    const index_t j = a.columns[k];
    row.w[j] = a.values[k];
    row.listed[j] = 1;
    row.list[row.size++] = j;
  }
  while (true) {
    index_t k = i;
    for (index_t q = 0; q < row.size; ++q) {
      const index_t j = row.list[q];
      if (j < k && row.done[j] == 0 && row.w[j] != T{0}) {
        k = j;
      }
    }
    if (k == i) {
      return;
    }
    row.done[k] = 1;
    row.w[k] /= uv[uo[k]];
    if (std::fabs(row.w[k]) < t) {
      row.w[k] = T{0};
      continue;
    }
    for (index_t q = uo[k] + 1; q < uo[k + 1]; ++q) {
      const index_t j = uc[q];
      if (row.listed[j] == 0) {
        row.listed[j] = 1;
        row.w[j] = T{0};
        row.list[row.size++] = j;
      }
      row.w[j] -= row.w[k] * uv[q];
    }
  }
}

/**
 * @brief Drops, selects and stores row `i` of ILUT, then clears the work
 *   row.
 * @tparam T An OperatorScalar.
 * @param[in] i The row.
 * @param[in] t The drop threshold.
 * @param[in] p The fill.
 * @param[in,out] row The work row; empty on return.
 * @param[in,out] scratch Scratch of @f$n@f$ columns.
 * @param[in,out] f The factors; row `i` appended.
 * @param[in,out] nl The entries of the lower factor so far.
 * @param[in,out] nu The entries of the upper factor so far.
 * @return The diagonal @f$u_{ii}@f$.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] T StoreIlutRow(index_t i, T t, index_t p, IlutRow<T>& row,
                             index_t* scratch, Factors<T>& f, index_t& nl,
                             index_t& nu) noexcept {
  index_t lower = 0;
  for (index_t q = 0; q < row.size; ++q) {
    const index_t j = row.list[q];
    if (j < i && row.w[j] != T{0} && !(std::fabs(row.w[j]) < t)) {
      scratch[lower++] = j;
    }
  }
  const index_t kept_lower = KeepLargest(row.w, scratch, lower, p);
  for (index_t q = 0; q < kept_lower; ++q) {
    f.lower_columns.view().data()[nl] = scratch[q];
    f.lower_values.view().data()[nl] = row.w[scratch[q]];
    ++nl;
  }
  index_t upper = 0;
  for (index_t q = 0; q < row.size; ++q) {
    const index_t j = row.list[q];
    if (j > i && row.w[j] != T{0} && !(std::fabs(row.w[j]) < t)) {
      scratch[upper++] = j;
    }
  }
  const index_t kept_upper = KeepLargest(row.w, scratch, upper, p);
  const T diagonal = row.w[i];
  f.upper_columns.view().data()[nu] = i;
  f.upper_values.view().data()[nu] = diagonal;
  ++nu;
  for (index_t q = 0; q < kept_upper; ++q) {
    f.upper_columns.view().data()[nu] = scratch[q];
    f.upper_values.view().data()[nu] = row.w[scratch[q]];
    ++nu;
  }
  for (index_t q = 0; q < row.size; ++q) {
    const index_t j = row.list[q];
    row.w[j] = T{0};
    row.listed[j] = 0;
    row.done[j] = 0;
  }
  row.size = 0;
  f.lower_offsets.view().data()[i + 1] = nl;
  f.upper_offsets.view().data()[i + 1] = nu;
  return diagonal;
}

/**
 * @brief The capacities of the ILUT factors with fill `p`:
 *   @f$\sum_i \min(p, i)@f$ and @f$\sum_i (1 + \min(p, n - 1 - i))@f$.
 * @param[in] n The order.
 * @param[in] p The fill, at least 0.
 * @param[out] lower The lower capacity.
 * @param[out] upper The upper capacity.
 * @return OK, or ErrorCode::kOverflow.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status IlutCapacity(index_t n, index_t p, index_t& lower,
                                         index_t& upper) noexcept {
  lower = 0;
  upper = 0;
  for (index_t i = 0; i < n; ++i) {
    Result<index_t> l = Sum(lower, i < p ? i : p);
    if (!l.ok()) {
      return l.status();
    }
    lower = *l;
    Result<index_t> u = Sum(upper, 1 + (n - 1 - i < p ? n - 1 - i : p));
    if (!u.ok()) {
      return u.status();
    }
    upper = *u;
  }
  return Status::Ok();
}

}  // namespace internal_precondition

/**
 * @brief Makes the ILUT(@f$\tau, p@f$) preconditioner of `a` (see the
 *   file).
 * @tparam T An OperatorScalar.
 * @param[in] a A square matrix in host memory; not changed.
 * @param[in] options @f$\tau@f$ and @f$p@f$.
 * @param[out] report The report, or null (see precondition.h).
 * @return The preconditioner; a refusal (see precondition.h; @f$\tau@f$
 *   negative or outside the numeric domain, or @f$p < 0@f$:
 *   ErrorCode::kInvalidArgument); or ErrorCode::kNumerical with
 *   PreconditionerFailure::kZeroPivot at the first row whose
 *   @f$u_{ii}@f$ is zero.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<IncompleteLuPreconditioner<T>> MakeIlut(
    const CsrMatrix<T>& a, const IlutOptions<T>& options,
    PreconditionerReport* report = nullptr) noexcept {
  namespace ip = internal_precondition;
  if (Status checked = ip::CheckMatrix<T>(a); !checked.ok()) {
    return checked;
  }
  if (!InOperatorDomain(options.drop_tolerance) ||
      options.drop_tolerance < T{0}) {
    return Status(ErrorCode::kInvalidArgument,
                  "ILUT: the drop tolerance must be at least 0 and in the "
                  "numeric domain");
  }
  if (options.fill < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "ILUT: the fill must be at least 0");
  }
  const ip::HostCsr<T> m = ip::Raw(a);
  const index_t p = options.fill < m.n ? options.fill : m.n;
  index_t lower = 0;
  index_t upper = 0;
  if (Status sized = ip::IlutCapacity(m.n, p, lower, upper); !sized.ok()) {
    return sized;
  }
  Result<ip::Factors<T>> f = ip::MakeFactors<T>(m.n, lower, upper);
  Result<Array<T, 1>> w = ip::HostArray<T>(m.n);
  Result<Array<std::uint8_t, 1>> listed = ip::HostArray<std::uint8_t>(m.n);
  Result<Array<std::uint8_t, 1>> done = ip::HostArray<std::uint8_t>(m.n);
  Result<Array<index_t, 1>> list = ip::HostArray<index_t>(m.n);
  Result<Array<index_t, 1>> scratch = ip::HostArray<index_t>(m.n);
  for (const Status& s : {f.status(), w.status(), listed.status(),
                          done.status(), list.status(), scratch.status()}) {
    if (!s.ok()) {
      return s;
    }
  }
  ip::IlutRow<T> row{w->view().data(), listed->view().data(),
                     done->view().data(), list->view().data(), 0};
  index_t nl = 0;
  index_t nu = 0;
  for (index_t i = 0; i < m.n; ++i) {
    T squares = T{0};
    for (index_t k = m.offsets[i]; k < m.offsets[i + 1]; ++k) {
      squares += m.values[k] * m.values[k];
    }
    const T t = options.drop_tolerance * std::sqrt(squares);
    ip::EliminateIlutRow(m, *f, i, t, row);
    const T diagonal =
        ip::StoreIlutRow(i, t, p, row, scratch->view().data(), *f, nl, nu);
    if (diagonal == T{0}) {
      return ip::Failed(report, PreconditionerFailure::kZeroPivot, i,
                        "ILUT: a pivot is zero");
    }
  }
  ip::Succeeded(report, nl + nu);
  return IncompleteLuPreconditioner<T>(m.n, std::move(f).value());
}

/**
 * @brief IC(0): @f$M = L^{-T} L^{-1}@f$ (see the file).
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class IncompleteCholeskyPreconditioner final : public Preconditioner<T> {
 public:
  /**
   * @brief Moves the preconditioner.
   * @param[in] other The source.
   * @ingroup imce_kernels
   */
  IncompleteCholeskyPreconditioner(
      IncompleteCholeskyPreconditioner&& other) noexcept = default;
  /**
   * @brief Moves the preconditioner.
   * @param[in] other The source.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  IncompleteCholeskyPreconditioner& operator=(
      IncompleteCholeskyPreconditioner&& other) noexcept = default;
  /**
   * @brief Not copyable: it owns its factor.
   * @ingroup imce_kernels
   */
  IncompleteCholeskyPreconditioner(const IncompleteCholeskyPreconditioner&) =
      delete;
  /**
   * @brief Not copyable: it owns its factor.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  IncompleteCholeskyPreconditioner& operator=(
      const IncompleteCholeskyPreconditioner&) = delete;
  /**
   * @brief Destroys the preconditioner.
   * @ingroup imce_kernels
   */
  ~IncompleteCholeskyPreconditioner() override = default;

 protected:
  /**
   * @brief @f$z = L^{-T} L^{-1} x@f$: @f$y_i = (x_i - \sum_{j<i} l_{ij}
   *   y_j) / l_{ii}@f$, then for @f$i = n - 1@f$ down to 0 @f$z_i = y_i /
   *   l_{ii}@f$ and @f$y_j \leftarrow y_j - l_{ij} z_i@f$ for the stored
   *   @f$j < i@f$ in increasing order.
   * @param[in] x @f$x@f$.
   * @param[out] z @f$z@f$.
   * @return OK.
   * @ingroup imce_kernels
   */
  [[nodiscard]] Status Solve(const T* x, T* z) const noexcept override {
    const index_t n = this->rows();
    const index_t* const o = offsets_.view().data();
    const index_t* const c = columns_.view().data();
    const T* const v = values_.view().data();
    for (index_t i = 0; i < n; ++i) {
      T sum = T{0};
      for (index_t k = o[i]; k < o[i + 1] - 1; ++k) {
        sum += v[k] * z[c[k]];
      }
      z[i] = (x[i] - sum) / v[o[i + 1] - 1];
    }
    for (index_t i = n - 1; i >= 0; --i) {
      z[i] /= v[o[i + 1] - 1];
      for (index_t k = o[i]; k < o[i + 1] - 1; ++k) {
        z[c[k]] -= v[k] * z[i];
      }
    }
    return Status::Ok();
  }

 private:
  IncompleteCholeskyPreconditioner(index_t n, Array<index_t, 1>&& offsets,
                                   Array<index_t, 1>&& columns,
                                   Array<T, 1>&& values) noexcept
      : Preconditioner<T>(n),
        offsets_(std::move(offsets)),
        columns_(std::move(columns)),
        values_(std::move(values)) {}

  template <OperatorScalar U>
  friend Result<IncompleteCholeskyPreconditioner<U>> MakeIc0(
      const CsrMatrix<U>& a, PreconditionerReport* report) noexcept;

  Array<index_t, 1> offsets_;
  Array<index_t, 1> columns_;
  Array<T, 1> values_;
};

namespace internal_precondition {

/**
 * @brief Copies the pattern and values of the lower triangle of `a`.
 * @tparam T An OperatorScalar.
 * @param[in] a The matrix.
 * @param[out] o The @f$n + 1@f$ offsets.
 * @param[out] c The columns.
 * @param[out] v The values.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
void CopyLower(const HostCsr<T>& a, index_t* o, index_t* c, T* v) noexcept {
  index_t count = 0;
  for (index_t i = 0; i < a.n; ++i) {
    o[i] = count;
    for (index_t k = a.offsets[i]; k < a.offsets[i + 1] && a.columns[k] <= i;
         ++k) {
      c[count] = a.columns[k];
      v[count] = a.values[k];
      ++count;
    }
  }
  o[a.n] = count;
}

/**
 * @brief Factors row `i` of IC(0) in place (see the file).
 * @tparam T An OperatorScalar.
 * @param[in] o The offsets of the lower triangle.
 * @param[in] c Its columns.
 * @param[in,out] v Its values; row `i` becomes row `i` of @f$L@f$.
 * @param[in,out] w Scratch of @f$n@f$ zeros (zero again on return).
 * @param[in] i The row, whose last stored column is `i`.
 * @return The pivot @f$a_{ii} - \sum_k l_{ik}^2@f$ (its root is stored when
 *   it is positive).
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] T FactorIc0Row(const index_t* o, const index_t* c, T* v, T* w,
                             index_t i) noexcept {
  const index_t last = o[i + 1] - 1;
  for (index_t k = o[i]; k < last; ++k) {
    const index_t j = c[k];
    T sum = T{0};
    for (index_t q = o[j]; q < o[j + 1] - 1; ++q) {
      sum += w[c[q]] * v[q];
    }
    v[k] = (v[k] - sum) / v[o[j + 1] - 1];
    w[j] = v[k];
  }
  T squares = T{0};
  for (index_t k = o[i]; k < last; ++k) {
    squares += v[k] * v[k];
    w[c[k]] = T{0};
  }
  const T pivot = v[last] - squares;
  if (pivot > T{0}) {
    v[last] = std::sqrt(pivot);
  }
  return pivot;
}

}  // namespace internal_precondition

/**
 * @brief Makes the IC(0) preconditioner of `a` (see the file).
 * @tparam T An OperatorScalar.
 * @param[in] a A square matrix in host memory (its lower triangle is
 *   read); not changed.
 * @param[out] report The report, or null (see precondition.h).
 * @return The preconditioner, a refusal (see precondition.h), or
 *   ErrorCode::kNumerical with PreconditionerFailure::kNonPositivePivot at
 *   the first row whose diagonal entry is not stored or whose pivot is not
 *   positive.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<IncompleteCholeskyPreconditioner<T>> MakeIc0(
    const CsrMatrix<T>& a, PreconditionerReport* report = nullptr) noexcept {
  namespace ip = internal_precondition;
  if (Status checked = ip::CheckMatrix<T>(a); !checked.ok()) {
    return checked;
  }
  const ip::HostCsr<T> m = ip::Raw(a);
  index_t count = 0;
  for (index_t i = 0; i < m.n; ++i) {
    for (index_t k = m.offsets[i]; k < m.offsets[i + 1] && m.columns[k] <= i;
         ++k) {
      ++count;
    }
  }
  Result<Array<index_t, 1>> offsets = ip::HostArray<index_t>(m.n + 1);
  Result<Array<index_t, 1>> columns = ip::HostArray<index_t>(count);
  Result<Array<T, 1>> values = ip::HostArray<T>(count);
  Result<Array<T, 1>> work = ip::HostArray<T>(m.n);
  for (const Status& s :
       {offsets.status(), columns.status(), values.status(), work.status()}) {
    if (!s.ok()) {
      return s;
    }
  }
  index_t* const o = offsets->view().data();
  index_t* const c = columns->view().data();
  T* const v = values->view().data();
  ip::CopyLower(m, o, c, v);
  for (index_t i = 0; i < m.n; ++i) {
    if (o[i + 1] == o[i] || c[o[i + 1] - 1] != i) {
      return ip::Failed(report, PreconditionerFailure::kNonPositivePivot, i,
                        "IC(0): a diagonal entry is not stored");
    }
    const T pivot = ip::FactorIc0Row(o, c, v, work->view().data(), i);
    if (!(pivot > T{0})) {
      return ip::Failed(report, PreconditionerFailure::kNonPositivePivot, i,
                        "IC(0): a pivot is not positive");
    }
  }
  ip::Succeeded(report, count);
  return IncompleteCholeskyPreconditioner<T>(m.n, std::move(offsets).value(),
                                             std::move(columns).value(),
                                             std::move(values).value());
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_INCOMPLETE_FACTORIZATION_H_
