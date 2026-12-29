// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Inexact Newton-Krylov for @f$F(x) = 0@f$ in host memory, with
 *   matrix-free Jacobian products (analytic or forward differences),
 *   forcing terms, left and right preconditioning and a backtracking line
 *   search: SolveNewtonKrylov().
 *
 * **Iteration.** From @f$x_0@f$ (in the caller's `x`), at each iterate
 * @f$x_k@f$ that meets no criterion of NonlinearCriteria (nonlinear.h) the
 * step @f$d_k@f$ is an approximate solution of @f$J_k d = -F(x_k)@f$ by
 * SolveKrylov() (krylov.h, through its public interface) from @f$d = 0@f$,
 * with the method, restart and preconditioners of NewtonKrylovOptions,
 * the relative tolerance @f$\eta_k@f$ (the forcing term) on the Euclidean
 * norm of the true linear residual, absolute tolerance 0 and at most
 * NewtonKrylovOptions::max_linear_iterations iterations. The operator
 * @f$J_k@f$ is a CallbackOperator (matrix_operators.h) of order @f$n@f$ in
 * host memory that applies
 * - an analytic JacobianProduct, `product(x, v, jv)` writing @f$J(x) v@f$;
 * - or, for FiniteDifferenceProduct, @f$J_k v \approx (F(x_k + h v) -
 *   F(x_k)) / h@f$ with @f$h = 2^{-26} \max(\|x_k\|_2, t) / \|v\|_2@f$,
 *   @f$t@f$ NewtonKrylovOptions::typical_magnitude (1 in place of the
 *   maximum when both are 0), one residual evaluation per product, and
 *   @f$J_k 0 = 0@f$ without one.
 * Transposed products are not provided (ErrorCode::kUnavailable): the
 * methods allowed (GMRES, flexible GMRES, BiCGSTAB, BiCGSTAB(l) with
 * @f$l = 2@f$, CGS and TFQMR) never ask for them.
 *
 * A Krylov solve that converges gives @f$d_k@f$, with achieved relative
 * residual @f$\hat\eta_k = \|F_k + J_k d_k\|_2 / \|F_k\|_2@f$ (as
 * SolveKrylov() reports them). One that ends at its iteration limit or in
 * stagnation still gives @f$d_k@f$ when its reported residual is finite and
 * below @f$\|F_k\|_2@f$ (@f$\hat\eta_k < 1@f$; counted in
 * NonlinearReport::inexact_linear_solves); any other ending is
 * NonlinearOutcome::kLinearSolveFailure with the Status of SolveKrylov()
 * (ErrorCode::kNumerical), or, when the Jacobian product's own function or
 * a preconditioner failed (whatever the code of its Status),
 * NonlinearOutcome::kCallbackFailure with its Status. The preconditioners
 * are applied through CallbackOperator wrappers of order @f$n@f$ that call
 * their Apply() with @f$\alpha = 1@f$, @f$\beta = 0@f$ and record a failure.
 *
 * **Forcing terms** (ForcingTerm). kConstant: @f$\eta_k = \eta_0@f$
 * (NewtonKrylovOptions::initial_forcing). kEisenstatWalker, choice 2 of
 * Eisenstat and Walker (1996) with @f$\gamma = 0.9@f$, @f$\alpha = 2@f$:
 * @f$\eta_0 = \min(\eta_0, \eta_{\max})@f$ and for @f$k \ge 1@f$
 * @f$\eta_k = \gamma (\|F_k\|_2 / \|F_{k-1}\|_2)^2@f$, raised to
 * @f$\gamma \eta_{k-1}^2@f$ when that exceeds 0.1, then limited to
 * @f$[2^{-52}, \eta_{\max}]@f$ (@f$\eta_{\max}@f$
 * NewtonKrylovOptions::max_forcing).
 *
 * **Globalisation** (NewtonKrylovGlobalization). kNone: the full step
 * @f$x_{k+1} = x_k + d_k@f$, an iterate or residual that is not finite
 * ending the solve with NonlinearOutcome::kNotFinite. kLineSearch: the
 * backtracking of nonlinear_newton.h (the same sequence of @f$\lambda@f$
 * and the same rejections) with the inexact-Newton sufficient decrease
 * @f$\|F(x_k + \lambda d_k)\|_2 \le (1 - \alpha \lambda (1 - \hat\eta_k))
 * \|F_k\|_2@f$ (Eisenstat and Walker, 1994), and
 * NonlinearOutcome::kLineSearchFailure after
 * NewtonKrylovOptions::max_rejections rejections at one iterate. A full step
 * that leaves @f$x_k@f$ unchanged is NonlinearOutcome::kStagnation.
 *
 * **Iterations and work.** NonlinearReport::iterations counts the steps
 * taken as in nonlinear_newton.h; NonlinearReport::linear_solves the
 * Krylov solves started (failed ones included) and linear_iterations the
 * sum of the iterations SolveKrylov() reports for them;
 * NonlinearReport::jacobian_products and preconditioner_applications count
 * every call of the Jacobian operator's function and of a preconditioner
 * wrapper, a failed one included; NonlinearReport::residual_evaluations
 * every evaluation of @f$F@f$ (those of the products included). The
 * AlgebraWork gains one nonlinear solve (and one failed solve on failure),
 * every residual evaluation and every iteration (as a Newton iteration); a
 * Krylov solve is not a dense linear solve and AlgebraWork has no count
 * for it, so the Krylov counts are in the report only.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_NEWTON_KRYLOV_H_
#define IMCE_KERNELS_ALGEBRA_NEWTON_KRYLOV_H_

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/matrix_operators.h"
#include "imce/kernels/algebra/newton.h"
#include "imce/kernels/algebra/nonlinear.h"
#include "imce/kernels/algebra/nonlinear_newton.h"
#include "imce/kernels/algebra/work.h"

namespace imce {

/**
 * @brief The product argument of SolveNewtonKrylov() that asks for forward
 *   differences (see the file).
 * @ingroup imce_kernels
 */
struct FiniteDifferenceProduct {};

/**
 * @brief A Jacobian product: called as `product(x, v, jv)`, it writes
 *   @f$J(x) v@f$ into `jv` (all three of @f$n@f$ elements in host memory)
 *   and returns a Status; a failed Status ends the solve and is returned.
 * @tparam F The function type.
 * @ingroup imce_kernels
 */
template <typename F>
concept JacobianProduct =
    std::invocable<F&, const VectorView&, const VectorView&,
                   const VectorView&> &&
    std::same_as<std::invoke_result_t<F&, const VectorView&, const VectorView&,
                                      const VectorView&>,
                 Status>;

/**
 * @brief A product argument: a JacobianProduct or FiniteDifferenceProduct.
 * @tparam P The argument type.
 * @ingroup imce_kernels
 */
template <typename P>
concept NewtonKrylovProduct =
    JacobianProduct<P> ||
    std::same_as<std::remove_cvref_t<P>, FiniteDifferenceProduct>;

/**
 * @brief The forcing terms of SolveNewtonKrylov() (see the file).
 * @ingroup imce_kernels
 */
enum class ForcingTerm : std::uint8_t {
  /// @f$\eta_k = \eta_0@f$.
  kConstant,
  /// Choice 2 of Eisenstat and Walker with safeguards.
  kEisenstatWalker,
};

/**
 * @brief The globalisation of SolveNewtonKrylov() (see the file).
 * @ingroup imce_kernels
 */
enum class NewtonKrylovGlobalization : std::uint8_t {
  /// Full steps.
  kNone,
  /// Backtracking with the inexact-Newton sufficient decrease.
  kLineSearch,
};

/**
 * @brief The options of SolveNewtonKrylov().
 * @ingroup imce_kernels
 */
struct NewtonKrylovOptions {
  /// The criteria and the iteration limit.
  NonlinearCriteria criteria;
  /// The Krylov method: kGmres, kFlexibleGmres, kBicgstab, kBicgstabL,
  /// kCgs or kTfqmr.
  KrylovMethod method = KrylovMethod::kGmres;
  /// The restart length of GMRES and flexible GMRES, 1 to
  /// kMaxKrylovRestart.
  std::int64_t restart = 30;
  /// The most Krylov iterations of one linear solve, at least 1.
  std::int64_t max_linear_iterations = 1000;
  /// The left preconditioner @f$M_L \approx J^{-1}@f$, or null; not owned.
  const LinearOperator<double>* left = nullptr;
  /// The right preconditioner @f$M_R \approx J^{-1}@f$, or null; not owned.
  const LinearOperator<double>* right = nullptr;
  /// The forcing terms.
  ForcingTerm forcing = ForcingTerm::kEisenstatWalker;
  /// @f$\eta_0@f$, in @f$[2^{-52}, 1)@f$.
  double initial_forcing = 0.5;
  /// @f$\eta_{\max}@f$, in @f$[2^{-52}, 1)@f$.
  double max_forcing = 0.9;
  /// The globalisation.
  NewtonKrylovGlobalization globalization =
      NewtonKrylovGlobalization::kLineSearch;
  /// @f$\alpha@f$ of the line search, in @f$[2^{-500}, 1/2]@f$.
  double sufficient_decrease = 1e-4;
  /// The rejections allowed at one iterate, 0 to kMaxNonlinearRejections.
  std::int64_t max_rejections = 30;
  /// @f$t \ge 0@f$ of the finite-difference increment, in the domain.
  double typical_magnitude = 0.0;
};

namespace internal_nonlinear {

/// @brief @f$2^{-52}@f$, the smallest forcing term (see newton_krylov.h).
inline constexpr double kMinForcing = 0x1p-52;

/**
 * @brief The forcing term of Eisenstat and Walker's choice 2 for
 *   @f$k \ge 1@f$ (see newton_krylov.h).
 * @param[in] previous @f$\eta_{k-1}@f$.
 * @param[in] ratio @f$\|F_k\|_2 / \|F_{k-1}\|_2@f$.
 * @param[in] maximum @f$\eta_{\max}@f$.
 * @return @f$\eta_k@f$.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double NextForcing(double previous, double ratio,
                                        double maximum) noexcept {
  double eta = 0.9 * ratio * ratio;
  const double safeguard = 0.9 * previous * previous;
  if (safeguard > 0.1) {
    eta = std::max(eta, safeguard);
  }
  // maximum >= kMinForcing (checked), so the bounds are ordered.
  return std::clamp(eta, kMinForcing, maximum);
}

/**
 * @brief The checks of the options and operands of SolveNewtonKrylov().
 * @param[in] x The initial guess.
 * @param[in] options The options.
 * @return OK, or the refusal SolveNewtonKrylov() documents.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckNewtonKrylov(
    const VectorView& x, const NewtonKrylovOptions& options) noexcept {
  if (Status checked = CheckCriteria(options.criteria); !checked.ok()) {
    return checked;
  }
  switch (options.method) {
    case KrylovMethod::kGmres:
    case KrylovMethod::kFlexibleGmres:
    case KrylovMethod::kBicgstab:
    case KrylovMethod::kBicgstabL:
    case KrylovMethod::kCgs:
    case KrylovMethod::kTfqmr:
      break;
    default:
      return Status(ErrorCode::kInvalidArgument,
                    "the Krylov method must be GMRES, flexible GMRES, "
                    "BiCGSTAB, BiCGSTAB(l), CGS or TFQMR");
  }
  if (options.restart < 1 || options.restart > kMaxKrylovRestart) {
    return Status(ErrorCode::kInvalidArgument,
                  "restart must lie in 1 to kMaxKrylovRestart");
  }
  if (options.max_linear_iterations < 1) {
    return Status(ErrorCode::kInvalidArgument,
                  "max_linear_iterations must be at least 1");
  }
  if (options.forcing != ForcingTerm::kConstant &&
      options.forcing != ForcingTerm::kEisenstatWalker) {
    return Status(ErrorCode::kInvalidArgument,
                  "a ForcingTerm outside its enumerators");
  }
  if (!InHalfOpenRange(options.initial_forcing, kMinForcing, 1.0) ||
      !InHalfOpenRange(options.max_forcing, kMinForcing, 1.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "initial_forcing and max_forcing must lie in [2^-52, 1)");
  }
  if (options.globalization != NewtonKrylovGlobalization::kNone &&
      options.globalization != NewtonKrylovGlobalization::kLineSearch) {
    return Status(ErrorCode::kInvalidArgument,
                  "a NewtonKrylovGlobalization outside its enumerators");
  }
  if (!InRange(options.sufficient_decrease, kDomainLow, 0.5)) {
    return Status(ErrorCode::kInvalidArgument,
                  "sufficient_decrease must lie in [2^-500, 1/2]");
  }
  if (options.max_rejections < 0 ||
      options.max_rejections > kMaxNonlinearRejections) {
    return Status(ErrorCode::kInvalidArgument,
                  "max_rejections must lie in 0 to kMaxNonlinearRejections");
  }
  if (!IsTolerance(options.typical_magnitude)) {
    return Status(ErrorCode::kInvalidArgument,
                  "typical_magnitude must be zero or positive of magnitude "
                  "in [2^-500, 2^500]");
  }
  const LinearOperator<double>* preconditioners[] = {options.left,
                                                     options.right};
  for (const LinearOperator<double>* m : preconditioners) {
    if (m == nullptr) {
      continue;
    }
    if (m->rows() != x.size() || m->cols() != x.size()) {
      return Status(ErrorCode::kShape,
                    "a preconditioner must be square of the order of x");
    }
    if (m->space() != MemorySpace::kHost) {
      return Status(ErrorCode::kMemoryAccess,
                    "a preconditioner must be in host memory");
    }
  }
  return Status::Ok();
}

/**
 * @brief The memory of one SolveNewtonKrylov() call.
 * @ingroup imce_kernels
 */
struct KrylovScratch {
  Array<double, 1> f;        ///< @f$F(x_k)@f$.
  Array<double, 1> trial;    ///< The trial point, and the product's point.
  Array<double, 1> f_trial;  ///< @f$F@f$ at the trial point.
  Array<double, 1> step;     ///< @f$d_k@f$.
  Array<double, 1> rhs;      ///< @f$-F(x_k)@f$.
  Array<double, 1> v;        ///< The vector of a product.
  Array<double, 1> f_shift;  ///< @f$F(x_k + h v)@f$.
  Array<double, 1> s;        ///< Scratch.
};

/**
 * @brief The Jacobian product of SolveNewtonKrylov() as the function of a
 *   CallbackOperator.
 * @tparam Residual The residual type.
 * @tparam Product The product argument type.
 * @ingroup imce_kernels
 */
template <typename Residual, typename Product>
struct ProductFunction {
  Residual* residual;            ///< @f$F@f$.
  Product* product;              ///< The analytic product, or the tag.
  const VectorView* x;           ///< @f$x_k@f$.
  const VectorView* f;           ///< @f$F(x_k)@f$.
  const KrylovScratch* scratch;  ///< The memory.
  double typical;                ///< @f$t@f$.
  NonlinearReport* report;       ///< Counts the evaluations.
  AlgebraWork* work;             ///< Counts the evaluations.
  Status* failure;               ///< Receives a failed Status of a function.

  /**
   * @brief Writes @f$t = J_k v@f$.
   * @param[in] op Transpose::kNo; anything else is unavailable.
   * @param[in] in @f$v@f$.
   * @param[out] out @f$J_k v@f$, zero on entry.
   * @return OK, ErrorCode::kUnavailable for a transposed product, or the
   *   failed Status of the residual or the product.
   */
  Status operator()(Transpose op, const ReadOnlyArrayView<double, 1>& in,
                    const ArrayView<double, 1>& out) const noexcept {
    if (op != Transpose::kNo) {
      return Status(ErrorCode::kUnavailable,
                    "the Jacobian product has no transpose");
    }
    ++report->jacobian_products;
    const VectorView v = scratch->v.view();
    for (index_t i = 0; i < v.size(); ++i) {
      v(i) = in(i);
    }
    Status status;
    if constexpr (std::same_as<std::remove_cvref_t<Product>,
                               FiniteDifferenceProduct>) {
      const double v_norm = Norm2(v);
      if (v_norm == 0.0) {
        for (index_t i = 0; i < out.extent(0); ++i) {
          out(i) = 0.0;
        }
        return Status::Ok();
      }
      double magnitude = std::max(Norm2(*x), typical);
      if (magnitude == 0.0) {
        magnitude = 1.0;
      }
      const double h = (0x1p-26 * magnitude) / v_norm;
      const VectorView point = scratch->trial.view();
      const VectorView shifted = scratch->f_shift.view();
      for (index_t i = 0; i < v.size(); ++i) {
        point(i) = (*x)(i) + (h * v(i));
      }
      status = Evaluate(*residual, point, shifted, *report, *work);
      if (status.ok()) {
        for (index_t i = 0; i < out.extent(0); ++i) {
          out(i) = (shifted(i) - (*f)(i)) / h;
        }
      }
    } else {
      status = (*product)(std::as_const(*x), std::as_const(v), out);
    }
    if (!status.ok()) {
      *failure = status;
    }
    return status;
  }
};

/**
 * @brief A caller's preconditioner as the function of a CallbackOperator,
 *   so that its failure is told apart from one of the Krylov solve.
 * @ingroup imce_kernels
 */
struct PreconditionerFunction {
  const LinearOperator<double>* preconditioner;  ///< The caller's operator.
  Status* failure;          ///< Receives its failed Status.
  NonlinearReport* report;  ///< Counts the applications.

  /**
   * @brief Writes @f$z = M r@f$ (or @f$M^T r@f$).
   * @param[in] op Whether to transpose.
   * @param[in] in @f$r@f$.
   * @param[out] out @f$z@f$.
   * @return The Status of the caller's operator.
   */
  Status operator()(Transpose op, const ReadOnlyArrayView<double, 1>& in,
                    const ArrayView<double, 1>& out) const noexcept {
    ++report->preconditioner_applications;
    Status status = preconditioner->Apply(op, 1.0, in, 0.0, out);
    if (!status.ok()) {
      *failure = status;
    }
    return status;
  }
};

/// @brief The operator type of a wrapped preconditioner.
using PreconditionerOperator =
    CallbackOperator<double, PreconditionerFunction, NoDiagonal>;

/**
 * @brief Solves for the Newton-Krylov step @f$d_k@f$ (see newton_krylov.h)
 *   and judges the Krylov solve's ending.
 * @param[in] jacobian The operator @f$J_k@f$.
 * @param[in] krylov The Krylov options, with @f$\eta_k@f$ as relative
 *   tolerance.
 * @param[in] f @f$F(x_k)@f$.
 * @param[in] scratch The memory: `rhs` receives @f$-F(x_k)@f$, `step`
 *   @f$d_k@f$.
 * @param[in] failure The failed Status of the product's function or of a
 *   preconditioner, if any.
 * @param[in,out] report Gains one Krylov solve and its iterations (and an
 *   inexact solve);
 *   receives the outcome on failure.
 * @param[out] achieved @f$\hat\eta_k@f$.
 * @return OK when the step is usable; otherwise the failed Status of the
 *   product or of a preconditioner (kCallbackFailure, whatever its code) or
 *   of SolveKrylov() (kLinearSolveFailure, or kCallbackFailure for a code
 *   other than ErrorCode::kNumerical).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status KrylovStep(
    const LinearOperator<double>& jacobian, const KrylovOptions<double>& krylov,
    const VectorView& f, const KrylovScratch& scratch, const Status& failure,
    NonlinearReport& report, double& achieved) noexcept {
  const VectorView rhs = scratch.rhs.view();
  const VectorView step = scratch.step.view();
  for (index_t i = 0; i < f.size(); ++i) {
    rhs(i) = -f(i);
    step(i) = 0.0;
  }
  KrylovReport linear;
  ++report.linear_solves;
  Status status = SolveKrylov<double>(jacobian, rhs, step, krylov, linear);
  report.linear_iterations += linear.iterations;
  if (!failure.ok()) {
    report.outcome = NonlinearOutcome::kCallbackFailure;
    return failure;
  }
  achieved = linear.residual_norm / linear.initial_residual_norm;
  if (status.ok()) {
    return status;
  }
  if (status.code() == ErrorCode::kNumerical &&
      (linear.outcome == KrylovOutcome::kIterationLimit ||
       linear.outcome == KrylovOutcome::kStagnation) &&
      std::isfinite(linear.residual_norm) &&
      linear.residual_norm < linear.initial_residual_norm && AllFinite(step)) {
    ++report.inexact_linear_solves;
    return Status::Ok();
  }
  report.outcome = status.code() == ErrorCode::kNumerical
                       ? NonlinearOutcome::kLinearSolveFailure
                       : NonlinearOutcome::kCallbackFailure;
  return status;
}

/**
 * @brief The Krylov options of SolveNewtonKrylov() before the forcing term
 *   is set.
 * @param[in] options The options of SolveNewtonKrylov().
 * @return The method, preconditioners, restart and limit; absolute
 *   tolerance 0.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline KrylovOptions<double> LinearOptions(
    const NewtonKrylovOptions& options) noexcept {
  KrylovOptions<double> krylov;
  krylov.method = options.method;
  krylov.left = options.left;
  krylov.right = options.right;
  krylov.absolute_tolerance = 0.0;
  krylov.max_iterations = options.max_linear_iterations;
  krylov.restart = options.restart;
  return krylov;
}

/**
 * @brief Wraps a caller's preconditioner in a PreconditionerOperator.
 * @param[in] m The caller's preconditioner, or null.
 * @param[in] n The order.
 * @param[in] failure Receives the preconditioner's failed Status.
 * @param[in] report Counts the preconditioner's applications.
 * @param[out] wrapped Receives the wrapper (unchanged for a null `m`).
 * @param[out] used Points to the wrapper (unchanged for a null `m`).
 * @return OK, or the failed Status of the wrapper's allocation.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status WrapPreconditioner(
    const LinearOperator<double>* m, index_t n, Status* failure,
    NonlinearReport* report, Result<PreconditionerOperator>& wrapped,
    const LinearOperator<double>*& used) noexcept {
  if (m == nullptr) {
    return Status::Ok();
  }
  wrapped = MakeCallbackOperator<double>(
      n, n, MemorySpace::kHost, PreconditionerFunction{m, failure, report});
  if (!wrapped.ok()) {
    return wrapped.status();
  }
  used = &*wrapped;
  return Status::Ok();
}

/**
 * @brief Takes the step along @f$d_k@f$ as the globalisation chooses (see
 *   newton_krylov.h) and counts it.
 * @tparam Evaluate A counted evaluation (as for Begin()).
 * @param[in] evaluate The counted evaluation.
 * @param[in] x @f$x_k@f$.
 * @param[in] f_norm2 @f$\|F(x_k)\|_2@f$.
 * @param[in] achieved @f$\hat\eta_k@f$.
 * @param[in] options As in SolveNewtonKrylov().
 * @param[in] scratch The memory: `step` holds @f$d_k@f$; `trial` and
 *   `f_trial` receive the accepted point and its residual.
 * @param[in,out] report Gains the iteration and the rejections; receives
 *   the outcome on failure.
 * @param[in,out] work Gains the iteration.
 * @param[out] trial_norm The criterion norm of the accepted residual.
 * @return OK when a point was accepted; otherwise the failure.
 * @ingroup imce_kernels
 */
template <typename Evaluate>
[[nodiscard]] Status TakeKrylovStep(Evaluate& evaluate, const VectorView& x,
                                    double f_norm2, double achieved,
                                    const NewtonKrylovOptions& options,
                                    const KrylovScratch& scratch,
                                    NonlinearReport& report, AlgebraWork& work,
                                    double& trial_norm) noexcept {
  const VectorView trial = scratch.trial.view();
  const VectorView f_trial = scratch.f_trial.view();
  const VectorView step = scratch.step.view();
  if (options.globalization == NewtonKrylovGlobalization::kNone) {
    Advance(x, step, 1.0, trial);
    ++work.newton_iterations;
    ++report.iterations;
    return TryFullStep(evaluate, x, trial, f_trial, options.criteria.norm,
                       report, trial_norm);
  }
  Status status = LineSearch(evaluate, x, step, f_norm2, 1.0 - achieved,
                             options.sufficient_decrease,
                             options.max_rejections, trial, f_trial, report);
  if (status.ok()) {
    trial_norm = Norm(f_trial, options.criteria.norm);
    ++work.newton_iterations;
    ++report.iterations;
  }
  return status;
}

/**
 * @brief The iteration of SolveNewtonKrylov() after its checks and
 *   allocation.
 * @param[in] residual As in SolveNewtonKrylov().
 * @param[in] product As in SolveNewtonKrylov().
 * @param[in,out] x As in SolveNewtonKrylov().
 * @param[in] options As in SolveNewtonKrylov().
 * @param[in] scratch The memory.
 * @param[in,out] report As in SolveNewtonKrylov().
 * @param[in,out] work As in SolveNewtonKrylov().
 * @return As SolveNewtonKrylov() after its checks.
 * @ingroup imce_kernels
 */
template <typename Residual, typename Product>
[[nodiscard]] Status IterateNewtonKrylov(Residual& residual, Product& product,
                                         const VectorView& x,
                                         const NewtonKrylovOptions& options,
                                         const KrylovScratch& scratch,
                                         NonlinearReport& report,
                                         AlgebraWork& work) noexcept {
  const NonlinearCriteria& criteria = options.criteria;
  const VectorView f = scratch.f.view();
  const auto evaluate = [&](const VectorView& point, const VectorView& out) {
    return Evaluate(residual, point, out, report, work);
  };
  Status status = Begin(evaluate, x, f, criteria, report);
  if (!status.ok()) {
    return status;
  }
  // The product reads x and f, whose memory stays the same: accepted steps
  // are copied into it.
  Status failure;
  ProductFunction<Residual, Product> function{
      &residual, &product, &x,      &f, &scratch, options.typical_magnitude,
      &report,   &work,    &failure};
  Result<
      CallbackOperator<double, ProductFunction<Residual, Product>, NoDiagonal>>
      made = MakeCallbackOperator<double>(x.size(), x.size(),
                                          MemorySpace::kHost, function);
  if (!made.ok()) {
    report.outcome = NonlinearOutcome::kCallbackFailure;
    return made.status();
  }
  KrylovOptions<double> krylov = LinearOptions(options);
  // The preconditioners are applied through wrappers that record their
  // failures in `failure` (the product's channel).
  Result<PreconditionerOperator> left =
      Status(ErrorCode::kUnavailable, "no left preconditioner");
  Result<PreconditionerOperator> right =
      Status(ErrorCode::kUnavailable, "no right preconditioner");
  status = WrapPreconditioner(options.left, x.size(), &failure, &report, left,
                              krylov.left);
  if (status.ok()) {
    status = WrapPreconditioner(options.right, x.size(), &failure, &report,
                                right, krylov.right);
  }
  if (!status.ok()) {
    report.outcome = NonlinearOutcome::kCallbackFailure;
    return status;
  }
  double eta = options.forcing == ForcingTerm::kConstant
                   ? options.initial_forcing
                   : std::min(options.initial_forcing, options.max_forcing);
  double previous_norm2 = 0.0;
  for (std::int64_t k = 0;; ++k) {
    if (Finished(x, criteria, k, report, status)) {
      return status;
    }
    const double f_norm2 = Norm2(f);
    if (k > 0 && options.forcing == ForcingTerm::kEisenstatWalker) {
      eta = NextForcing(eta, f_norm2 / previous_norm2, options.max_forcing);
    }
    krylov.relative_tolerance = eta;
    double achieved = 0.0;
    status = KrylovStep(*made, krylov, f, scratch, failure, report, achieved);
    if (!status.ok()) {
      return status;
    }
    double trial_norm = 0.0;
    status = TakeKrylovStep(evaluate, x, f_norm2, achieved, options, scratch,
                            report, work, trial_norm);
    if (!status.ok()) {
      return status;
    }
    previous_norm2 = f_norm2;
    Accept(scratch.trial.view(), scratch.f_trial.view(), trial_norm,
           criteria.norm, x, f, scratch.s.view(), report);
  }
}

}  // namespace internal_nonlinear

/**
 * @brief Solves @f$F(x) = 0@f$ by inexact Newton-Krylov (see the file)
 *   from the initial guess in `x`.
 *
 * Runs on the calling thread and completes before it returns. `residual`
 * is called with `x` or with scratch memory holding a trial or difference
 * point and writes into scratch memory; `product` is called with `x`, a
 * scratch vector @f$v@f$ and an output vector. They must not keep the
 * views, and must not change `x`. The preconditioners are applied by
 * SolveKrylov() and must stay valid during the call.
 *
 * The checks before any work leave `x`, `report` and `work` unchanged and
 * call no function or operator. After them `report` is reset and written,
 * and `work` gains what was done (see the file), also on failure.
 * @param[in] residual @f$F@f$, a NewtonResidual (newton.h).
 * @param[in] product A JacobianProduct, or FiniteDifferenceProduct.
 * @param[in,out] x @f$x_0@f$ on entry; the last accepted iterate on
 *   return (see nonlinear.h); host memory, sharing none with `report` or
 *   `work`.
 * @param[in] options The criteria, the Krylov solve, the forcing terms and
 *   the globalisation.
 *   They are copied on entry, so `x`, `report` or `work` may lie over
 *   them without changing the criteria during the solve.
 * @param[out] report What the solve did.
 * @param[in,out] work The work charged.
 * @retval ErrorCode::kOk a criterion was met (NonlinearReport::outcome
 *   says which); the iterate is in `x`.
 * @retval ErrorCode::kShape a preconditioner is not square of order
 *   @f$n@f$.
 * @retval ErrorCode::kMemoryAccess `x` or a preconditioner is not in host
 *   memory.
 * @retval ErrorCode::kInvalidArgument a criterion is refused
 *   (nonlinear.h); the method is not one of those allowed; `restart`
 *   lies outside 1 to kMaxKrylovRestart; `max_linear_iterations` is below
 *   1; the forcing term or the globalisation is outside its enumerators;
 *   `initial_forcing` or `max_forcing` lies outside @f$[2^{-52}, 1)@f$;
 *   `sufficient_decrease` outside @f$[2^{-500}, 1/2]@f$; `max_rejections`
 *   outside 0 to kMaxNonlinearRejections; `typical_magnitude` is negative
 *   or outside the domain; or `x` shares memory with `report` or `work`.
 * @retval ErrorCode::kNumerical the outcome in NonlinearReport::outcome
 *   (for kLinearSolveFailure the Status of SolveKrylov()).
 * @return Otherwise the failed Status of `residual` or `product`, of a
 *   preconditioner or of an allocation (NonlinearOutcome::kCallbackFailure).
 * @note Not thread-safe for the same arguments; runs on the host only.
 * @ingroup imce_kernels
 */
template <NewtonResidual Residual, NewtonKrylovProduct Product>
[[nodiscard]] Status SolveNewtonKrylov(Residual&& residual, Product&& product,
                                       const VectorView& x,
                                       const NewtonKrylovOptions& options,
                                       NonlinearReport& report,
                                       AlgebraWork& work) noexcept {
  // A copy: x, report or work may lie over the options, which the
  // iteration must not see change.
  const NewtonKrylovOptions settings = options;
  if (Status checked = internal_nonlinear::CheckNewtonKrylov(x, settings);
      !checked.ok()) {
    return checked;
  }
  if (Status checked = internal_nonlinear::CheckIterate(x, report, work);
      !checked.ok()) {
    return checked;
  }
  report = NonlinearReport();
  ++work.nonlinear_solves;
  internal_nonlinear::KrylovScratch scratch;
  Status status = Status::Ok();
  Array<double, 1>* vectors[] = {
      &scratch.f,   &scratch.trial, &scratch.f_trial, &scratch.step,
      &scratch.rhs, &scratch.v,     &scratch.f_shift, &scratch.s};
  for (Array<double, 1>* v : vectors) {
    Result<Array<double, 1>> made = internal_nonlinear::HostVector(x.size());
    if (!made.ok()) {
      status = made.status();
      break;
    }
    *v = std::move(made).value();
  }
  if (status.ok()) {
    status = internal_nonlinear::IterateNewtonKrylov(
        residual, product, x, settings, scratch, report, work);
  } else {
    report.outcome = NonlinearOutcome::kCallbackFailure;
  }
  if (!status.ok()) {
    ++work.failed_nonlinear_solves;
  }
  return status;
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_NEWTON_KRYLOV_H_
