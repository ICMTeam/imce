// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The fixed-point iteration @f$x = G(x)@f$ with relaxation and
 *   Anderson acceleration, in host memory: SolveFixedPoint().
 *
 * **Iteration.** With the residual @f$f_k = G(x_k) - x_k@f$ (the
 * @f$F@f$ of nonlinear.h, whose criteria decide convergence) and the
 * relaxation @f$\omega@f$ (FixedPointOptions::relaxation):
 * - depth @f$m = 0@f$ (FixedPointOptions::anderson_depth): the relaxed
 *   iteration @f$x_{k+1} = x_k + \omega f_k@f$, @f$= (1 - \omega) x_k +
 *   \omega G(x_k)@f$;
 * - depth @f$m \ge 1@f$: Anderson acceleration (Walker and Ni, 2011) with
 *   the last @f$m_k \le \min(m, k)@f$ differences @f$\Delta x_i = x_{i+1} -
 *   x_i@f$ and @f$\Delta f_i = f_{i+1} - f_i@f$ as the columns of
 *   @f$X_k@f$ and @f$\mathcal{F}_k@f$ (oldest first):
 *   @f$\gamma_k = \arg\min_\gamma \|f_k - \mathcal{F}_k \gamma\|_2@f$,
 *   @f$x_{k+1} = x_k + \omega f_k - (X_k + \omega \mathcal{F}_k)\gamma_k@f$.
 *   The least-squares problem is solved by modified Gram-Schmidt QR of
 *   @f$\mathcal{F}_k@f$; while a diagonal element @f$|r_{jj}|@f$ is at most
 *   @f$2^{-26}@f$ times the Euclidean norm of its column (or that norm is
 *   0), the oldest column is dropped and the factorisation repeated. On a
 *   linear map Anderson acceleration with @f$m \ge n@f$ and
 *   @f$\omega = 1@f$ and its full, untruncated history of full rank is
 *   equivalent to GMRES in exact arithmetic as long as GMRES does not
 *   stagnate (Walker and Ni). The implementation does not keep that
 *   history in general: its rank test drops a column whose @f$|r_{jj}|@f$
 *   falls below @f$2^{-26}@f$ of its norm even when the columns are
 *   linearly independent, and then the equivalence is lost. No bound on
 *   the iterations is therefore claimed in general (the tests show one
 *   linear map solved in at most @f$n + 1@f$ iterations); where GMRES
 *   stagnates Anderson acceleration can repeat an
 *   iterate, which ends the solve with NonlinearOutcome::kStagnation (for
 *   @f$G(x, y) = (x - y, y - x)@f$ from @f$(0, 1)@f$ with @f$m = 2@f$ the
 *   second step returns to @f$x_1 = (-1, 1)@f$).
 * A step whose iterate has an element that is not finite, or whose
 * residual norm is not finite, ends the solve with
 * NonlinearOutcome::kNotFinite; a step that leaves every element of
 * @f$x_k@f$ unchanged with NonlinearOutcome::kStagnation. `x` holds the
 * last accepted iterate (nonlinear.h); on convergence by the residual
 * that is @f$x_k@f$, not @f$G(x_k)@f$.
 *
 * **Iterations and work.** NonlinearReport::iterations counts the
 * accepted steps; NonlinearReport::residual_evaluations the evaluations of
 * @f$G@f$. The AlgebraWork gains one nonlinear solve (and one failed solve
 * on failure) and every evaluation of @f$G@f$ as a residual evaluation;
 * nothing else (the iteration is not a Newton iteration).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_FIXED_POINT_H_
#define IMCE_KERNELS_ALGEBRA_FIXED_POINT_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/kernels/algebra/newton.h"
#include "imce/kernels/algebra/nonlinear.h"
#include "imce/kernels/algebra/work.h"

namespace imce {

/**
 * @brief The largest FixedPointOptions::anderson_depth.
 * @ingroup imce_kernels
 */
inline constexpr std::int64_t kMaxAndersonDepth = 64;

/**
 * @brief The options of SolveFixedPoint().
 * @ingroup imce_kernels
 */
struct FixedPointOptions {
  /// The criteria and the iteration limit.
  NonlinearCriteria criteria;
  /// @f$\omega@f$, in @f$[2^{-500}, 2]@f$.
  double relaxation = 1.0;
  /// @f$m@f$, 0 (no acceleration) to kMaxAndersonDepth.
  std::int64_t anderson_depth = 0;
};

namespace internal_nonlinear {

/**
 * @brief The memory of one SolveFixedPoint() call.
 * @ingroup imce_kernels
 */
struct FixedPointScratch {
  Array<double, 1> g;        ///< @f$G(x)@f$ of the trial point.
  Array<double, 1> f;        ///< @f$f_k@f$.
  Array<double, 1> trial;    ///< @f$x_{k+1}@f$ before it is accepted.
  Array<double, 1> f_trial;  ///< @f$f_{k+1}@f$.
  Array<double, 1> s;        ///< Scratch.
  Array<double, 1> gamma;    ///< @f$\gamma_k@f$ and @f$Q^T f_k@f$.
  Array<double, 2> dx;       ///< @f$\Delta x@f$, column @f$i \bmod m@f$.
  Array<double, 2> df;       ///< @f$\Delta f@f$, column @f$i \bmod m@f$.
  Array<double, 2> q;        ///< @f$Q@f$, @f$n \times m@f$.
  Array<double, 2> r;        ///< @f$R@f$, @f$m \times m@f$.
};

/**
 * @brief Evaluates @f$f = G(x) - x@f$, counting the evaluation.
 * @param[in] map @f$G@f$.
 * @param[in] x The point.
 * @param[out] g @f$G(x)@f$.
 * @param[out] f @f$G(x) - x@f$.
 * @param[in,out] report Gains one evaluation.
 * @param[in,out] work Gains one residual evaluation.
 * @return The Status of `map`.
 * @ingroup imce_kernels
 */
template <typename Map>
[[nodiscard]] Status EvaluateMap(Map& map, const VectorView& x,
                                 const VectorView& g, const VectorView& f,
                                 NonlinearReport& report,
                                 AlgebraWork& work) noexcept {
  ++work.residual_evaluations;
  ++report.residual_evaluations;
  Status status = map(std::as_const(x), std::as_const(g));
  if (status.ok()) {
    for (index_t i = 0; i < x.size(); ++i) {
      f(i) = g(i) - x(i);
    }
  }
  return status;
}

/**
 * @brief Solves the Anderson least-squares problem for the stored
 *   columns, dropping the oldest while the factor is ill-conditioned (see
 *   fixed_point.h).
 * @param[in] scratch The memory; `gamma` receives @f$\gamma@f$ for the
 *   columns kept.
 * @param[in] f @f$f_k@f$.
 * @param[in] depth @f$m@f$.
 * @param[in,out] first The storage index of the oldest column (advanced
 *   when columns are dropped).
 * @param[in,out] count The columns stored (reduced when columns are
 *   dropped).
 * @ingroup imce_kernels
 */
inline void AndersonCoefficients(const FixedPointScratch& scratch,
                                 const VectorView& f, std::int64_t depth,
                                 std::int64_t& first,
                                 std::int64_t& count) noexcept {
  const MatrixView df = scratch.df.view();
  const MatrixView q = scratch.q.view();
  const MatrixView r = scratch.r.view();
  const VectorView gamma = scratch.gamma.view();
  const VectorView column = scratch.s.view();
  const index_t n = f.size();
  while (count > 0) {
    bool dropped = false;
    for (std::int64_t j = 0; j < count && !dropped; ++j) {
      const index_t stored = (first + j) % depth;
      for (index_t i = 0; i < n; ++i) {
        column(i) = df(i, stored);
      }
      const double original = Norm2(column);
      for (std::int64_t p = 0; p < j; ++p) {
        double dot = 0.0;
        for (index_t i = 0; i < n; ++i) {
          dot += q(i, p) * column(i);
        }
        r(p, j) = dot;
        for (index_t i = 0; i < n; ++i) {
          column(i) -= dot * q(i, p);
        }
      }
      const double diagonal = Norm2(column);
      if (!(original > 0.0) || !(diagonal > 0x1p-26 * original)) {
        first = (first + 1) % depth;
        --count;
        dropped = true;
        break;
      }
      r(j, j) = diagonal;
      for (index_t i = 0; i < n; ++i) {
        q(i, j) = column(i) / diagonal;
      }
    }
    if (!dropped) {
      break;
    }
  }
  // gamma = R^-1 Q^T f, the projections taken as modified Gram-Schmidt.
  for (index_t i = 0; i < n; ++i) {
    column(i) = f(i);
  }
  for (std::int64_t j = 0; j < count; ++j) {
    double dot = 0.0;
    for (index_t i = 0; i < n; ++i) {
      dot += q(i, j) * column(i);
    }
    gamma(j) = dot;
    for (index_t i = 0; i < n; ++i) {
      column(i) -= dot * q(i, j);
    }
  }
  for (std::int64_t j = count - 1; j >= 0; --j) {
    double sum = gamma(j);
    for (std::int64_t p = j + 1; p < count; ++p) {
      sum -= r(j, p) * gamma(p);
    }
    gamma(j) = sum / r(j, j);
  }
}

/**
 * @brief Forms the next iterate of the fixed-point iteration (see
 *   fixed_point.h): the relaxed step, corrected by Anderson acceleration
 *   when differences are stored.
 * @param[in] x @f$x_k@f$.
 * @param[in] f @f$f_k@f$.
 * @param[in] options As in SolveFixedPoint().
 * @param[in] scratch The memory; `trial` receives @f$x_{k+1}@f$.
 * @param[in,out] first The storage index of the oldest difference.
 * @param[in,out] count The differences stored.
 * @ingroup imce_kernels
 */
inline void FixedPointTrial(const VectorView& x, const VectorView& f,
                            const FixedPointOptions& options,
                            const FixedPointScratch& scratch,
                            std::int64_t& first, std::int64_t& count) noexcept {
  const double omega = options.relaxation;
  const std::int64_t depth = options.anderson_depth;
  const VectorView trial = scratch.trial.view();
  for (index_t i = 0; i < x.size(); ++i) {
    trial(i) = x(i) + (omega * f(i));
  }
  if (count == 0) {
    return;
  }
  AndersonCoefficients(scratch, f, depth, first, count);
  const MatrixView dx = scratch.dx.view();
  const MatrixView df = scratch.df.view();
  const VectorView gamma = scratch.gamma.view();
  for (std::int64_t j = 0; j < count; ++j) {
    const index_t stored = (first + j) % depth;
    for (index_t i = 0; i < x.size(); ++i) {
      trial(i) -= (dx(i, stored) + (omega * df(i, stored))) * gamma(j);
    }
  }
}

/**
 * @brief Stores the differences @f$\Delta x_k@f$ and @f$\Delta f_k@f$ of an
 *   accepted step, replacing the oldest when @f$m@f$ are stored.
 * @param[in] x @f$x_k@f$.
 * @param[in] f @f$f_k@f$.
 * @param[in] depth @f$m@f$ (nothing is stored for 0).
 * @param[in] scratch The memory; `trial` and `f_trial` hold @f$x_{k+1}@f$
 *   and @f$f_{k+1}@f$.
 * @param[in,out] first The storage index of the oldest difference.
 * @param[in,out] count The differences stored.
 * @ingroup imce_kernels
 */
inline void Remember(const VectorView& x, const VectorView& f,
                     std::int64_t depth, const FixedPointScratch& scratch,
                     std::int64_t& first, std::int64_t& count) noexcept {
  if (depth == 0) {
    return;
  }
  std::int64_t slot = (first + count) % depth;
  if (count == depth) {
    slot = first;
    first = (first + 1) % depth;
  } else {
    ++count;
  }
  const VectorView trial = scratch.trial.view();
  const VectorView f_trial = scratch.f_trial.view();
  const MatrixView dx = scratch.dx.view();
  const MatrixView df = scratch.df.view();
  for (index_t i = 0; i < x.size(); ++i) {
    dx(i, slot) = trial(i) - x(i);
    df(i, slot) = f_trial(i) - f(i);
  }
}

/**
 * @brief The iteration of SolveFixedPoint() after its checks and
 *   allocation.
 * @param[in] map As in SolveFixedPoint().
 * @param[in,out] x As in SolveFixedPoint().
 * @param[in] options As in SolveFixedPoint().
 * @param[in] scratch The memory.
 * @param[in,out] report As in SolveFixedPoint().
 * @param[in,out] work As in SolveFixedPoint().
 * @return As SolveFixedPoint() after its checks.
 * @ingroup imce_kernels
 */
template <typename Map>
[[nodiscard]] Status IterateFixedPoint(Map& map, const VectorView& x,
                                       const FixedPointOptions& options,
                                       const FixedPointScratch& scratch,
                                       NonlinearReport& report,
                                       AlgebraWork& work) noexcept {
  const NonlinearCriteria& criteria = options.criteria;
  const VectorView f = scratch.f.view();
  const VectorView trial = scratch.trial.view();
  const VectorView f_trial = scratch.f_trial.view();
  const auto evaluate = [&](const VectorView& point, const VectorView& out) {
    return EvaluateMap(map, point, scratch.g.view(), out, report, work);
  };
  Status status = Begin(evaluate, x, f, criteria, report);
  if (!status.ok()) {
    return status;
  }
  std::int64_t first = 0;
  std::int64_t count = 0;
  for (std::int64_t k = 0;; ++k) {
    if (Finished(x, criteria, k, report, status)) {
      return status;
    }
    FixedPointTrial(x, f, options, scratch, first, count);
    double trial_norm = 0.0;
    status = TryFullStep(evaluate, x, trial, f_trial, criteria.norm, report,
                         trial_norm);
    if (!status.ok()) {
      return status;
    }
    Remember(x, f, options.anderson_depth, scratch, first, count);
    ++report.iterations;
    Accept(trial, f_trial, trial_norm, criteria.norm, x, f, scratch.s.view(),
           report);
  }
}

}  // namespace internal_nonlinear

/**
 * @brief Solves @f$x = G(x)@f$ by the relaxed fixed-point iteration with
 *   optional Anderson acceleration (see the file), from the initial guess
 *   in `x`.
 *
 * Runs on the calling thread and completes before it returns. `map` is
 * called as a NewtonResidual (newton.h), `map(x, g)` writing @f$G(x)@f$
 * into scratch memory, with `x` or scratch memory holding the next
 * iterate; it must not keep the views or change its first argument.
 *
 * The checks before any work leave `x`, `report` and `work` unchanged and
 * do not call `map`. After them `report` is reset and written, and `work`
 * gains what was done (see the file), also on failure.
 * @param[in] map @f$G@f$, a NewtonResidual.
 * @param[in,out] x @f$x_0@f$ on entry; the last accepted iterate on
 *   return (see nonlinear.h); host memory, sharing none with `report` or
 *   `work`.
 * @param[in] options The criteria, @f$\omega@f$ and @f$m@f$.
 *   They are copied on entry, so `x`, `report` or `work` may lie over
 *   them without changing the criteria during the solve.
 * @param[out] report What the solve did.
 * @param[in,out] work The work charged.
 * @retval ErrorCode::kOk a criterion was met (NonlinearReport::outcome
 *   says which); the iterate is in `x`.
 * @retval ErrorCode::kMemoryAccess `x` is not in host memory.
 * @retval ErrorCode::kInvalidArgument a criterion is refused
 *   (nonlinear.h), `relaxation` lies outside @f$[2^{-500}, 2]@f$,
 *   `anderson_depth` outside 0 to kMaxAndersonDepth, or `x` shares memory
 *   with `report` or `work`.
 * @retval ErrorCode::kNumerical the outcome in NonlinearReport::outcome.
 * @return Otherwise the failed Status of `map` or of an allocation
 *   (NonlinearOutcome::kCallbackFailure).
 * @note Not thread-safe for the same arguments; runs on the host only.
 * @ingroup imce_kernels
 */
template <NewtonResidual Map>
[[nodiscard]] Status SolveFixedPoint(Map&& map, const VectorView& x,
                                     const FixedPointOptions& options,
                                     NonlinearReport& report,
                                     AlgebraWork& work) noexcept {
  // A copy: x, report or work may lie over the options, which the
  // iteration must not see change.
  const FixedPointOptions settings = options;
  if (Status checked = internal_nonlinear::CheckCriteria(settings.criteria);
      !checked.ok()) {
    return checked;
  }
  if (!internal_nonlinear::InRange(settings.relaxation,
                                   internal_nonlinear::kDomainLow, 2.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "relaxation must lie in [2^-500, 2]");
  }
  if (settings.anderson_depth < 0 ||
      settings.anderson_depth > kMaxAndersonDepth) {
    return Status(ErrorCode::kInvalidArgument,
                  "anderson_depth must lie in 0 to kMaxAndersonDepth");
  }
  if (Status checked = internal_nonlinear::CheckIterate(x, report, work);
      !checked.ok()) {
    return checked;
  }
  report = NonlinearReport();
  ++work.nonlinear_solves;
  const extent_t n = x.size();
  const extent_t m = settings.anderson_depth;
  internal_nonlinear::FixedPointScratch scratch;
  Status status = Status::Ok();
  Array<double, 1>* vectors[] = {&scratch.g, &scratch.f, &scratch.trial,
                                 &scratch.f_trial, &scratch.s};
  for (Array<double, 1>* v : vectors) {
    Result<Array<double, 1>> made = internal_nonlinear::HostVector(n);
    if (!made.ok()) {
      status = made.status();
      break;
    }
    *v = std::move(made).value();
  }
  if (status.ok()) {
    Result<Array<double, 1>> made = internal_nonlinear::HostVector(m);
    if (made.ok()) {
      scratch.gamma = std::move(made).value();
    } else {
      status = made.status();
    }
  }
  Array<double, 2>* tall[] = {&scratch.dx, &scratch.df, &scratch.q};
  for (Array<double, 2>* a : tall) {
    if (!status.ok()) {
      break;
    }
    Result<Array<double, 2>> made = internal_nonlinear::HostMatrix(n, m);
    if (!made.ok()) {
      status = made.status();
      break;
    }
    *a = std::move(made).value();
  }
  if (status.ok()) {
    Result<Array<double, 2>> made = internal_nonlinear::HostMatrix(m, m);
    if (made.ok()) {
      scratch.r = std::move(made).value();
    } else {
      status = made.status();
    }
  }
  if (status.ok()) {
    status = internal_nonlinear::IterateFixedPoint(map, x, settings, scratch,
                                                   report, work);
  } else {
    report.outcome = NonlinearOutcome::kCallbackFailure;
  }
  if (!status.ok()) {
    ++work.failed_nonlinear_solves;
  }
  return status;
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_FIXED_POINT_H_
