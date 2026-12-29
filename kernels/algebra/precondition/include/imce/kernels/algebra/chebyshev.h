// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The Chebyshev polynomial preconditioner of kernels.algebra (the
 *   conventions are those of precondition.h).
 *
 * For an operator @f$A@f$ whose eigenvalues lie in
 * @f$[\lambda_{\min}, \lambda_{\max}]@f$, @f$0 < \lambda_{\min} <
 * \lambda_{\max}@f$ (a symmetric positive definite matrix and bounds of its
 * spectrum), the preconditioner of degree @f$k \ge 1@f$ is
 * @f$M = p(A)@f$ with @f$p@f$ the polynomial of degree @f$k - 1@f$ for which
 * @f[
 *   1 - \lambda p(\lambda) =
 *   \frac{T_k((\theta - \lambda) / \delta)}{T_k(\theta / \delta)},
 *   \qquad \theta = \frac{\lambda_{\max} + \lambda_{\min}}{2},\quad
 *   \delta = \frac{\lambda_{\max} - \lambda_{\min}}{2},
 * @f]
 * @f$T_k@f$ the Chebyshev polynomial of the first kind: of the polynomials
 * of degree @f$k - 1@f$ it makes @f$\max |1 - \lambda p(\lambda)|@f$ over the
 * interval smallest. @f$M x@f$ is formed by @f$k@f$ steps of the Chebyshev
 * iteration for @f$A z = x@f$ from @f$z = 0@f$ (Saad, Iterative Methods for
 * Sparse Linear Systems, 2nd ed., Algorithm 12.1): @f$\sigma = \theta /
 * \delta@f$, @f$\rho_0 = 1 / \sigma@f$, @f$r = x@f$, @f$d = r / \theta@f$,
 * @f$z = d@f$, then for @f$m = 1, \dots, k - 1@f$: @f$r \leftarrow r - A
 * d@f$, @f$\rho_m = 1 / (2 \sigma - \rho_{m-1})@f$, @f$d \leftarrow
 * \rho_m \rho_{m-1} d + (2 \rho_m / \delta) r@f$, @f$z \leftarrow z + d@f$.
 * Each application of @f$M@f$ applies @f$A@f$ @f$k - 1@f$ times. When
 * @f$A@f$ is symmetric, so is @f$p(A)@f$; it is positive definite when the
 * eigenvalues are in the interval. The bounds are not checked against
 * @f$A@f$: other eigenvalues give the same polynomial, which may then not be
 * positive there.
 *
 * For degree 2 and above the preconditioner reads what @f$A@f$ reads:
 * SharesMemoryWith() is @f$A@f$'s, so Apply() and Diagonal() refuse an
 * output overlapping memory @f$A@f$ reads (ErrorCode::kInvalidArgument),
 * and CheckScale() includes @f$A@f$'s check of the scalar @f$-1@f$ it
 * applies @f$A@f$ with, so a composite containing the preconditioner is
 * refused before any work when that scalar would leave the numeric domain
 * inside @f$A@f$. Degree 1 never applies @f$A@f$.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_CHEBYSHEV_H_
#define IMCE_KERNELS_ALGEBRA_CHEBYSHEV_H_

#include <cstdint>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/precondition.h"

namespace imce {

/// The largest degree of MakeChebyshev().
/// @ingroup imce_kernels
inline constexpr std::int64_t kMaxChebyshevDegree = 1024;

/**
 * @brief The options of MakeChebyshev().
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct ChebyshevOptions {
  /// @f$\lambda_{\min} > 0@f$, in the numeric domain.
  T lambda_min = T{1};
  /// @f$\lambda_{\max} > \lambda_{\min}@f$, in the numeric domain.
  T lambda_max = T{2};
  /// The degree @f$k@f$ of the residual polynomial, 1 to
  /// kMaxChebyshevDegree (@f$p@f$ has degree @f$k - 1@f$).
  std::int64_t degree = 4;
};

/**
 * @brief The Chebyshev preconditioner @f$M = p(A)@f$ (see the file).
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class ChebyshevPreconditioner final : public Preconditioner<T> {
 public:
  /**
   * @brief Moves the preconditioner (it refers to the same operator).
   * @param[in] other The source.
   * @ingroup imce_kernels
   */
  ChebyshevPreconditioner(ChebyshevPreconditioner&& other) noexcept = default;
  /**
   * @brief Moves the preconditioner (it refers to the same operator).
   * @param[in] other The source.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  ChebyshevPreconditioner& operator=(ChebyshevPreconditioner&& other) noexcept =
      default;
  /**
   * @brief Not copyable.
   * @ingroup imce_kernels
   */
  ChebyshevPreconditioner(const ChebyshevPreconditioner&) = delete;
  /**
   * @brief Not copyable.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  ChebyshevPreconditioner& operator=(const ChebyshevPreconditioner&) = delete;
  /**
   * @brief Destroys the preconditioner (not the operator).
   * @ingroup imce_kernels
   */
  ~ChebyshevPreconditioner() override = default;

 protected:
  /**
   * @brief @f$z = p(A) x@f$ by the Chebyshev iteration (see the file).
   * @param[in] x @f$x@f$.
   * @param[out] z @f$z@f$.
   * @return OK, ErrorCode::kAllocation, or a failure of @f$A@f$'s Apply(),
   *   unchanged.
   * @ingroup imce_kernels
   */
  [[nodiscard]] Status Solve(const T* x, T* z) const noexcept override {
    const index_t n = this->rows();
    Result<Array<T, 1>> residual = internal_precondition::HostArray<T>(n);
    if (!residual.ok()) {
      return residual.status();
    }
    Result<Array<T, 1>> direction = internal_precondition::HostArray<T>(n);
    if (!direction.ok()) {
      return direction.status();
    }
    T* const r = residual->view().data();
    T* const d = direction->view().data();
    for (index_t i = 0; i < n; ++i) {
      r[i] = x[i];
      d[i] = r[i] / theta_;
      z[i] = d[i];
    }
    const T sigma = theta_ / delta_;
    T rho = T{1} / sigma;
    for (std::int64_t m = 1; m < degree_; ++m) {
      Status applied = a_->Apply(Transpose::kNo, T{-1}, direction->view(), T{1},
                                 residual->view());
      if (!applied.ok()) {
        return applied;
      }
      const T next = T{1} / ((T{2} * sigma) - rho);
      const T keep = next * rho;
      const T gain = T{2} * next / delta_;
      for (index_t i = 0; i < n; ++i) {
        d[i] = (keep * d[i]) + (gain * r[i]);
        z[i] += d[i];
      }
      rho = next;
    }
    return Status::Ok();
  }

 private:
  // The application of A in Solve() (degree 2 and above) reads what A
  // reads, and forms the scalar -1 for A: both are A's to judge.
  [[nodiscard]] Status ScaleChecked(bool transpose,
                                    T alpha) const noexcept override {
    static_cast<void>(transpose);
    static_cast<void>(alpha);
    return degree_ > 1 ? a_->CheckScale(Transpose::kNo, T{-1}) : Status::Ok();
  }

  [[nodiscard]] bool SharesMemoryChecked(
      const ArrayView<T, 1>& v) const noexcept override {
    return degree_ > 1 && a_->SharesMemoryWith(v);
  }

  ChebyshevPreconditioner(const LinearOperator<T>& a, T theta, T delta,
                          std::int64_t degree) noexcept
      : Preconditioner<T>(a.rows()),
        a_(&a),
        theta_(theta),
        delta_(delta),
        degree_(degree) {}

  template <OperatorScalar U>
  friend Result<ChebyshevPreconditioner<U>> MakeChebyshev(
      const LinearOperator<U>& a, const ChebyshevOptions<U>& options) noexcept;

  const LinearOperator<T>* a_ = nullptr;
  T theta_ = T{1};
  T delta_ = T{1};
  std::int64_t degree_ = 1;
};

/**
 * @brief Makes the Chebyshev preconditioner of degree
 *   ChebyshevOptions::degree for the interval
 *   @f$[\lambda_{\min}, \lambda_{\max}]@f$ (see the file). It keeps a
 *   pointer to `a`, which must outlive it.
 * @tparam T An OperatorScalar.
 * @param[in] a A square operator in host memory.
 * @param[in] options The interval and the degree.
 * @return The preconditioner; ErrorCode::kMemoryAccess for an operator
 *   outside host memory, ErrorCode::kShape for one that is not square,
 *   ErrorCode::kInvalidArgument for bounds outside the numeric domain,
 *   @f$\lambda_{\min} \le 0@f$, @f$\lambda_{\max} \le \lambda_{\min}@f$ or
 *   a degree outside 1 to kMaxChebyshevDegree.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<ChebyshevPreconditioner<T>> MakeChebyshev(
    const LinearOperator<T>& a, const ChebyshevOptions<T>& options) noexcept {
  if (a.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "Chebyshev: the operator must be in host memory");
  }
  if (a.rows() != a.cols()) {
    return Status(ErrorCode::kShape, "Chebyshev: the operator must be square");
  }
  if (!InOperatorDomain(options.lambda_min) ||
      !InOperatorDomain(options.lambda_max) || !(options.lambda_min > T{0}) ||
      !(options.lambda_max > options.lambda_min)) {
    return Status(ErrorCode::kInvalidArgument,
                  "Chebyshev: the bounds must satisfy 0 < lambda_min < "
                  "lambda_max in the numeric domain");
  }
  if (options.degree < 1 || options.degree > kMaxChebyshevDegree) {
    return Status(ErrorCode::kInvalidArgument,
                  "Chebyshev: the degree must be 1 to 1024");
  }
  const T theta = (options.lambda_max + options.lambda_min) / T{2};
  const T delta = (options.lambda_max - options.lambda_min) / T{2};
  return ChebyshevPreconditioner<T>(a, theta, delta, options.degree);
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_CHEBYSHEV_H_
