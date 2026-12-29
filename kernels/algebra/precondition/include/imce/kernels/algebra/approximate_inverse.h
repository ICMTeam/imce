// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The sparse approximate inverse preconditioner of kernels.algebra
 *   (the conventions, checks and report are those of precondition.h).
 *
 * MakeSparseApproximateInverse() forms @f$M@f$ with the pattern of @f$A@f$
 * that minimises @f$\|A M - I\|_F@f$ (static-pattern SPAI; Grote and
 * Huckle, SIAM J. Sci. Comput. 18 (1997) 838-853, with the pattern fixed).
 * The problem splits into one least-squares problem per column: column
 * @f$j@f$ of @f$M@f$ is supported on @f$J = \{i : a_{ij}\ \text{stored}\}@f$
 * and minimises @f$\|A(I, J)\, m - e_j(I)\|_2@f$, @f$I@f$ the rows in which
 * a column of @f$J@f$ stores an entry (in increasing order). Each problem is
 * solved by Householder QR of the dense @f$|I| \times |J|@f$ matrix
 * @f$A(I, J)@f$ (column norms as the root of a sum of squares, the
 * reflector @f$v = b - \alpha e_1@f$ with @f$\alpha = -\mathrm{sign}(b_1)
 * \|b\|_2@f$, sign(0) = +1) and back substitution. It is defined when
 * every @f$A(I, J)@f$ has full column rank: a Householder column norm that
 * is exactly zero (a zero column, or more columns than rows) is reported
 * as PreconditionerFailure::kRankDeficient for that column @f$j@f$. As
 * @f$A M \approx I@f$ is minimised, @f$M@f$ is a right preconditioner by
 * construction; it may be used on either side. @f$M x@f$ is applied as
 * @f$z = \sum_j x_j m_j@f$, the columns in increasing order.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_APPROXIMATE_INVERSE_H_
#define IMCE_KERNELS_ALGEBRA_APPROXIMATE_INVERSE_H_

#include <algorithm>
#include <cmath>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/precondition.h"

namespace imce {

/**
 * @brief The sparse approximate inverse @f$M@f$, stored by columns (see the
 *   file).
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class SparseApproximateInverse final : public Preconditioner<T> {
 public:
  /**
   * @brief Moves the preconditioner.
   * @param[in] other The source.
   * @ingroup imce_kernels
   */
  SparseApproximateInverse(SparseApproximateInverse&& other) noexcept = default;
  /**
   * @brief Moves the preconditioner.
   * @param[in] other The source.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  SparseApproximateInverse& operator=(
      SparseApproximateInverse&& other) noexcept = default;
  /**
   * @brief Not copyable: it owns its matrix.
   * @ingroup imce_kernels
   */
  SparseApproximateInverse(const SparseApproximateInverse&) = delete;
  /**
   * @brief Not copyable: it owns its matrix.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  SparseApproximateInverse& operator=(const SparseApproximateInverse&) = delete;
  /**
   * @brief Destroys the preconditioner.
   * @ingroup imce_kernels
   */
  ~SparseApproximateInverse() override = default;

 protected:
  /**
   * @brief @f$z = M x = \sum_j x_j m_j@f$.
   * @param[in] x @f$x@f$.
   * @param[out] z @f$z@f$.
   * @return OK.
   * @ingroup imce_kernels
   */
  [[nodiscard]] Status Solve(const T* x, T* z) const noexcept override {
    const index_t n = this->rows();
    const index_t* const o = offsets_.view().data();
    const index_t* const r = rows_.view().data();
    const T* const v = values_.view().data();
    for (index_t i = 0; i < n; ++i) {
      z[i] = T{0};
    }
    for (index_t j = 0; j < n; ++j) {
      for (index_t k = o[j]; k < o[j + 1]; ++k) {
        z[r[k]] += v[k] * x[j];
      }
    }
    return Status::Ok();
  }

 private:
  SparseApproximateInverse(index_t n, Array<index_t, 1>&& offsets,
                           Array<index_t, 1>&& rows,
                           Array<T, 1>&& values) noexcept
      : Preconditioner<T>(n),
        offsets_(std::move(offsets)),
        rows_(std::move(rows)),
        values_(std::move(values)) {}

  template <OperatorScalar U>
  friend Result<SparseApproximateInverse<U>> MakeSparseApproximateInverse(
      const CsrMatrix<U>& a, PreconditionerReport* report) noexcept;

  Array<index_t, 1> offsets_;
  Array<index_t, 1> rows_;
  Array<T, 1> values_;
};

namespace internal_precondition {

/**
 * @brief The columns of a CSR matrix: for each column its rows (increasing)
 *   and values.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct Columns {
  /// The @f$n + 1@f$ column offsets.
  Array<index_t, 1> offsets;
  /// The row of each entry.
  Array<index_t, 1> rows;
  /// The value of each entry.
  Array<T, 1> values;
};

/**
 * @brief The columns of `a` by a counting sort (rows increasing within a
 *   column).
 * @tparam T An OperatorScalar.
 * @param[in] a The matrix.
 * @return The columns, or ErrorCode::kAllocation.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Columns<T>> ColumnsOf(const HostCsr<T>& a) noexcept {
  const index_t count = a.offsets[a.n];
  Result<Array<index_t, 1>> o = HostArray<index_t>(a.n + 1);
  Result<Array<index_t, 1>> r = HostArray<index_t>(count);
  Result<Array<T, 1>> v = HostArray<T>(count);
  Result<Array<index_t, 1>> next = HostArray<index_t>(a.n);
  for (const Status& s : {o.status(), r.status(), v.status(), next.status()}) {
    if (!s.ok()) {
      return s;
    }
  }
  index_t* const offsets = o->view().data();
  index_t* const at = next->view().data();
  for (index_t k = 0; k < count; ++k) {
    ++offsets[a.columns[k] + 1];
  }
  for (index_t j = 0; j < a.n; ++j) {
    offsets[j + 1] += offsets[j];
    at[j] = offsets[j];
  }
  for (index_t i = 0; i < a.n; ++i) {
    for (index_t k = a.offsets[i]; k < a.offsets[i + 1]; ++k) {
      const index_t q = at[a.columns[k]]++;
      r->view().data()[q] = i;
      v->view().data()[q] = a.values[k];
    }
  }
  return Columns<T>{std::move(o).value(), std::move(r).value(),
                    std::move(v).value()};
}

/**
 * @brief The rows @f$I@f$ of column @f$j@f$'s problem, in increasing
 *   order.
 * @tparam T An OperatorScalar.
 * @param[in] c The columns of @f$A@f$.
 * @param[in] j The column.
 * @param[in,out] mark Scratch of @f$n@f$ entries, @f$-1@f$ on entry; on
 *   return the local index of each row of @f$I@f$ (and @f$-1@f$ elsewhere).
 * @param[out] rows @f$I@f$.
 * @return @f$|I|@f$.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] index_t ProblemRows(const Columns<T>& c, index_t j, index_t* mark,
                                  index_t* rows) noexcept {
  const index_t* const o = c.offsets.view().data();
  const index_t* const r = c.rows.view().data();
  index_t count = 0;
  for (index_t k = o[j]; k < o[j + 1]; ++k) {
    const index_t col = r[k];  // a column of J
    for (index_t q = o[col]; q < o[col + 1]; ++q) {
      if (mark[r[q]] < 0) {
        mark[r[q]] = 0;
        rows[count++] = r[q];
      }
    }
  }
  std::sort(rows, rows + count);
  for (index_t q = 0; q < count; ++q) {
    mark[rows[q]] = q;
  }
  return count;
}

/**
 * @brief Solves @f$\min \|B m - e\|_2@f$ by Householder QR in place.
 * @tparam T An OperatorScalar.
 * @param[in,out] b The @f$p \times q@f$ matrix by columns; destroyed.
 * @param[in] p The rows.
 * @param[in] q The columns.
 * @param[in,out] e The right-hand side of @f$p@f$ elements; destroyed.
 * @param[out] m The @f$q@f$ elements of the solution.
 * @return `false` when a Householder column norm is exactly zero.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] bool LeastSquares(T* b, index_t p, index_t q, T* e,
                                T* m) noexcept {
  for (index_t c = 0; c < q; ++c) {
    T squares = T{0};
    for (index_t r = c; r < p; ++r) {
      squares += b[r + (c * p)] * b[r + (c * p)];
    }
    const T norm = std::sqrt(squares);
    if (norm == T{0}) {
      return false;
    }
    T* const v = b + (c * p);
    const T alpha = v[c] < T{0} ? norm : -norm;
    v[c] -= alpha;
    T vv = T{0};
    for (index_t r = c; r < p; ++r) {
      vv += v[r] * v[r];
    }
    for (index_t j = c + 1; j <= q; ++j) {
      T* const w = j < q ? b + (j * p) : e;
      T dot = T{0};
      for (index_t r = c; r < p; ++r) {
        dot += v[r] * w[r];
      }
      const T f = T{2} * dot / vv;
      for (index_t r = c; r < p; ++r) {
        w[r] -= f * v[r];
      }
    }
    v[c] = alpha;  // R(c, c); the reflector is no longer needed.
  }
  for (index_t c = q - 1; c >= 0; --c) {
    T sum = e[c];
    for (index_t j = c + 1; j < q; ++j) {
      sum -= b[c + (j * p)] * m[j];
    }
    m[c] = sum / b[c + (c * p)];
  }
  return true;
}

/**
 * @brief The largest @f$|I_j| \, |J_j|@f$ over the columns, an upper bound
 *   of each column's dense problem.
 * @tparam T An OperatorScalar.
 * @param[in] c The columns of @f$A@f$.
 * @param[in] n The order.
 * @return The bound (@f$|I_j|@f$ bounded by @f$n@f$), or
 *   ErrorCode::kOverflow.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<index_t> ProblemBound(const Columns<T>& c,
                                           index_t n) noexcept {
  const index_t* const o = c.offsets.view().data();
  index_t bound = 0;
  for (index_t j = 0; j < n; ++j) {
    Result<index_t> size = Product(n, o[j + 1] - o[j]);
    if (!size.ok()) {
      return size.status();
    }
    bound = *size > bound ? *size : bound;
  }
  return bound;
}

}  // namespace internal_precondition

/**
 * @brief Makes the sparse approximate inverse of `a` on its pattern (see
 *   the file).
 * @tparam T An OperatorScalar.
 * @param[in] a A square matrix in host memory; not changed.
 * @param[out] report The report, or null (see precondition.h); its row is
 *   the column of a failure.
 * @return The preconditioner, a refusal (see precondition.h), or
 *   ErrorCode::kNumerical with PreconditionerFailure::kRankDeficient at the
 *   first column whose problem is rank-deficient.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<SparseApproximateInverse<T>> MakeSparseApproximateInverse(
    const CsrMatrix<T>& a, PreconditionerReport* report = nullptr) noexcept {
  namespace ip = internal_precondition;
  if (Status checked = ip::CheckMatrix<T>(a); !checked.ok()) {
    return checked;
  }
  const ip::HostCsr<T> m = ip::Raw(a);
  Result<ip::Columns<T>> c = ip::ColumnsOf(m);
  if (!c.ok()) {
    return c.status();
  }
  Result<index_t> bound = ip::ProblemBound(*c, m.n);
  if (!bound.ok()) {
    return bound.status();
  }
  const index_t count = m.offsets[m.n];
  Result<Array<T, 1>> values = ip::HostArray<T>(count);
  Result<Array<T, 1>> dense = ip::HostArray<T>(*bound);
  Result<Array<T, 1>> rhs = ip::HostArray<T>(m.n);
  Result<Array<index_t, 1>> mark = ip::HostArray<index_t>(m.n);
  Result<Array<index_t, 1>> rows = ip::HostArray<index_t>(m.n);
  for (const Status& s : {values.status(), dense.status(), rhs.status(),
                          mark.status(), rows.status()}) {
    if (!s.ok()) {
      return s;
    }
  }
  const index_t* const co = c->offsets.view().data();
  const index_t* const cr = c->rows.view().data();
  const T* const cv = c->values.view().data();
  index_t* const mk = mark->view().data();
  T* const b = dense->view().data();
  T* const e = rhs->view().data();
  for (index_t i = 0; i < m.n; ++i) {
    mk[i] = -1;
  }
  for (index_t j = 0; j < m.n; ++j) {
    const index_t p = ip::ProblemRows(*c, j, mk, rows->view().data());
    const index_t q = co[j + 1] - co[j];
    for (index_t t = 0; t < p * q; ++t) {
      b[t] = T{0};
    }
    for (index_t local = 0; local < q; ++local) {
      const index_t col = cr[co[j] + local];
      for (index_t k = co[col]; k < co[col + 1]; ++k) {
        b[mk[cr[k]] + (local * p)] = cv[k];
      }
    }
    for (index_t r = 0; r < p; ++r) {
      e[r] = rows->view().data()[r] == j ? T{1} : T{0};
      mk[rows->view().data()[r]] = -1;
    }
    if (!ip::LeastSquares(b, p, q, e, values->view().data() + co[j])) {
      return ip::Failed(report, PreconditionerFailure::kRankDeficient, j,
                        "sparse approximate inverse: a column's problem is "
                        "rank-deficient");
    }
  }
  ip::Succeeded(report, count);
  return SparseApproximateInverse<T>(m.n, std::move(c->offsets),
                                     std::move(c->rows),
                                     std::move(values).value());
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_APPROXIMATE_INVERSE_H_
