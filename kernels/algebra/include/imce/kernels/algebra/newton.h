// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Newton's method for a nonlinear system @f$F(x) = 0@f$ of
 *   @f$n@f$ equations, with convergence control and charged work, in host
 *   memory.
 *
 * Written from the mathematics: from @f$x_0@f$, each iteration solves
 * @f$J(x_k)\,\delta_k = -F(x_k)@f$ with SolveDense() and takes the full
 * step @f$x_{k+1} = x_k + \delta_k@f$. The iteration stops, converged, at
 * the first evaluated iterate whose residual satisfies
 * @f$\|F(x_k)\|_\infty \le \max(\tau_a, \tau_r \|F(x_0)\|_\infty)@f$
 * (@f$x_0@f$ itself included), and fails after the allowed number of
 * iterations. Near a root where @f$J@f$ is Lipschitz and nonsingular the
 * error falls quadratically, @f$\|x_{k+1} - x^*\| \le
 * C \|x_k - x^*\|^2@f$; far from a root the full step may diverge, and no
 * line search or damping is done.
 *
 * The iterates live in a NewtonWorkspace: the caller's @f$x@f$ is read
 * once and written once, on success only, so a failed solve leaves it
 * unchanged.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_NEWTON_H_
#define IMCE_KERNELS_ALGEBRA_NEWTON_H_

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas1.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/dense.h"
#include "imce/kernels/algebra/work.h"

namespace imce {

/**
 * @brief A residual @f$F@f$: called as `residual(x, f)`, it writes
 *   @f$F(x)@f$ into `f` (both of @f$n@f$ elements in host memory) and
 *   returns a Status; a failed Status ends the solve and is returned by
 *   it.
 * @ingroup imce_kernels
 */
template <typename F>
concept NewtonResidual =
    std::invocable<F&, const VectorView&, const VectorView&> &&
    std::same_as<std::invoke_result_t<F&, const VectorView&, const VectorView&>,
                 Status>;

/**
 * @brief A Jacobian @f$J = F'@f$: called as `jacobian(x, j)`, it writes
 *   @f$J(x)@f$ into the @f$n \times n@f$ matrix `j` (in host memory,
 *   @f$j(r, c) = \partial F_r / \partial x_c@f$; every entry must be
 *   written) and returns a Status; a failed Status ends the solve and is
 *   returned by it.
 * @ingroup imce_kernels
 */
template <typename F>
concept NewtonJacobian =
    std::invocable<F&, const VectorView&, const MatrixView&> &&
    std::same_as<std::invoke_result_t<F&, const VectorView&, const MatrixView&>,
                 Status>;

/**
 * @brief The convergence control of SolveNewton().
 * @ingroup imce_kernels
 */
struct NewtonOptions {
  /// @f$\tau_a \ge 0@f$, the absolute tolerance on
  /// @f$\|F(x_k)\|_\infty@f$.
  double absolute_tolerance = 1e-12;
  /// @f$\tau_r \ge 0@f$, the tolerance relative to
  /// @f$\|F(x_0)\|_\infty@f$.
  double relative_tolerance = 0.0;
  /// The largest number of iterations, @f$\ge 0@f$ and at most the
  /// capacity of the workspace.
  std::int64_t max_iterations = 50;
};

/**
 * @brief What a call of SolveNewton() did; written by every call that
 *   passed its checks, successful or not.
 * @ingroup imce_kernels
 */
struct NewtonReport {
  /// Iterations taken (steps solved for and taken).
  std::int64_t iterations = 0;
  /// @f$\|F(x_0)\|_\infty@f$; NaN until it is evaluated.
  double initial_residual_norm = std::numeric_limits<double>::quiet_NaN();
  /// @f$\|F\|_\infty@f$ at the last evaluated iterate; NaN until then.
  double residual_norm = std::numeric_limits<double>::quiet_NaN();
  /// Whether the tolerance was met.
  bool converged = false;
};

class NewtonWorkspace;

namespace internal_algebra {
struct NewtonWorkspaceAccess;
}  // namespace internal_algebra

/**
 * @brief The memory of SolveNewton() for systems of @f$n@f$ unknowns:
 *   the iterate, residual, step and Jacobian, and the history of
 *   @f$\|F(x_k)\|_\infty@f$, all in host memory.
 *
 * Move-only. Made by CreateNewtonWorkspace(). A default-constructed or
 * moved-from workspace holds no memory (@f$n = 0@f$, capacity 0, no
 * history) and SolveNewton() refuses it. The views it returns are valid
 * while the workspace lives and is not moved from or assigned to; they
 * are the solver's scratch memory, and a solve overwrites them.
 * @ingroup imce_kernels
 */
class NewtonWorkspace {
 public:
  NewtonWorkspace() noexcept = default;

  /// @brief @f$n@f$. @return The number of unknowns.
  [[nodiscard]] extent_t unknowns() const noexcept { return iterate_.size(); }
  /**
   * @brief The most iterations a solve may take.
   * @return The capacity: the history's size less one, 0 when the
   *   workspace holds no memory.
   */
  [[nodiscard]] std::int64_t capacity() const noexcept {
    return residual_norms_.size() == 0 ? 0 : residual_norms_.size() - 1;
  }
  /**
   * @brief @f$\|F(x_k)\|_\infty@f$ of the last solve, for
   *   @f$k = 0, \dots,@f$ NewtonReport::iterations (fewer when an
   *   evaluation failed, none when the initial guess is not finite, and
   *   without the last iterate when it is not finite); the rest is
   *   unspecified.
   * @return A view of capacity + 1 elements in host memory.
   */
  [[nodiscard]] VectorView residual_norms() const noexcept {
    return residual_norms_.view();
  }
  /// @brief The iterate. @return A view of @f$n@f$ elements.
  [[nodiscard]] VectorView iterate() const noexcept { return iterate_.view(); }
  /// @brief The residual. @return A view of @f$n@f$ elements.
  [[nodiscard]] VectorView residual() const noexcept {
    return residual_.view();
  }
  /// @brief The step. @return A view of @f$n@f$ elements.
  [[nodiscard]] VectorView step() const noexcept { return step_.view(); }
  /// @brief The Jacobian. @return A view of @f$n \times n@f$ elements.
  [[nodiscard]] MatrixView jacobian() const noexcept {
    return jacobian_.view();
  }

 private:
  friend struct internal_algebra::NewtonWorkspaceAccess;

  Array<double, 1> iterate_;
  Array<double, 1> residual_;
  Array<double, 1> step_;
  Array<double, 2> jacobian_;
  Array<double, 1> residual_norms_;
};

namespace internal_algebra {

/**
 * @brief Allocates the members of a NewtonWorkspace for
 *   CreateNewtonWorkspace().
 * @ingroup imce_kernels
 */
struct NewtonWorkspaceAccess {
  /**
   * @brief Allocates every member of `made` in host memory.
   * @param[out] made A default-constructed workspace.
   * @param[in] vector The extents of the vectors, @f$n@f$.
   * @param[in] matrix The extents of the Jacobian, @f$n \times n@f$.
   * @param[in] history The extents of the history, capacity + 1.
   * @return OK, or the failure of an allocation.
   */
  static Status Allocate(NewtonWorkspace& made, const Extents<1>& vector,
                         const Extents<2>& matrix,
                         const Extents<1>& history) noexcept {
    Status status = Assign(vector, made.iterate_);
    if (status.ok()) {
      status = Assign(vector, made.residual_);
    }
    if (status.ok()) {
      status = Assign(vector, made.step_);
    }
    if (status.ok()) {
      status = Assign(matrix, made.jacobian_);
    }
    if (status.ok()) {
      status = Assign(history, made.residual_norms_);
    }
    return status;
  }

 private:
  template <rank_t Rank>
  static Status Assign(const Extents<Rank>& extents,
                       Array<double, Rank>& into) noexcept {
    Result<Array<double, Rank>> made =
        CreateArray<double>(MemorySpace::kHost, extents);
    if (!made.ok()) {
      return made.status();
    }
    into = std::move(made).value();
    return Status::Ok();
  }
};

}  // namespace internal_algebra

/**
 * @brief Allocates a NewtonWorkspace.
 * @param[in] unknowns @f$n \ge 0@f$.
 * @param[in] capacity The most iterations a solve may take,
 *   @f$\ge 0@f$; the history holds capacity + 1 norms.
 * @return The workspace.
 * @retval ErrorCode::kShape `unknowns` or `capacity` is negative.
 * @retval ErrorCode::kOverflow @f$n^2@f$ or capacity + 1 does not fit.
 * @retval ErrorCode::kAllocation memory could not be allocated.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<NewtonWorkspace> CreateNewtonWorkspace(
    extent_t unknowns, std::int64_t capacity) noexcept {
  if (unknowns < 0 || capacity < 0) {
    return Status(ErrorCode::kShape,
                  "the unknowns and the capacity must not be negative");
  }
  if (capacity == std::numeric_limits<std::int64_t>::max()) {
    return Status(ErrorCode::kOverflow, "capacity + 1 does not fit");
  }
  const Result<Extents<1>> vector = MakeExtents(unknowns);
  const Result<Extents<2>> matrix = MakeExtents(unknowns, unknowns);
  const Result<Extents<1>> history = MakeExtents(capacity + 1);
  if (!vector.ok()) {
    return vector.status();
  }
  if (!matrix.ok()) {
    return matrix.status();
  }
  if (!history.ok()) {
    return history.status();
  }
  NewtonWorkspace made;
  Status status = internal_algebra::NewtonWorkspaceAccess::Allocate(
      made, *vector, *matrix, *history);
  if (!status.ok()) {
    return status;
  }
  return made;
}

namespace internal_algebra {

/**
 * @brief @f$\|v\|_\infty@f$ of a host vector; NaN when an element is NaN.
 * @param[in] v A vector in host memory.
 * @return The largest magnitude, 0 for an empty vector.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double MaxNorm(const VectorView& v) noexcept {
  double largest = 0.0;
  for (index_t i = 0; i < v.size(); ++i) {
    const double magnitude = std::fabs(v(i));
    if (std::isnan(magnitude)) {
      return magnitude;
    }
    largest = std::max(largest, magnitude);
  }
  return largest;
}

/**
 * @brief Whether a tolerance is usable: finite and not negative.
 * @param[in] value The tolerance.
 * @return `true` when @f$0 \le@f$ `value` @f$< \infty@f$.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool IsTolerance(double value) noexcept {
  return std::isfinite(value) && value >= 0.0;
}

}  // namespace internal_algebra

namespace internal_algebra {

/**
 * @brief Whether two ranges of bytes share an address.
 * @param[in] a The first byte of one range.
 * @param[in] a_bytes Its length in bytes.
 * @param[in] b The first byte of the other range.
 * @param[in] b_bytes Its length in bytes.
 * @return `true` when both ranges are non-empty and intersect.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool IntersectBytes(const void* a, extent_t a_bytes,
                                         const void* b,
                                         extent_t b_bytes) noexcept {
  if (a_bytes == 0 || b_bytes == 0) {
    return false;
  }
  // Compared as integers: the ranges may belong to different objects.
  const auto a_begin = reinterpret_cast<std::uintptr_t>(a);
  const auto b_begin = reinterpret_cast<std::uintptr_t>(b);
  return a_begin < b_begin + static_cast<std::uintptr_t>(b_bytes) &&
         b_begin < a_begin + static_cast<std::uintptr_t>(a_bytes);
}

/**
 * @brief Whether every element of a host vector is finite.
 * @param[in] v A vector in host memory.
 * @return `true` when no element is infinite or NaN.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool AllFinite(const VectorView& v) noexcept {
  for (index_t i = 0; i < v.size(); ++i) {
    if (!std::isfinite(v(i))) {
      return false;
    }
  }
  return true;
}

/**
 * @brief The checks of SolveNewton() before any work.
 * @param[in] x The initial guess.
 * @param[in] options The convergence control.
 * @param[in] workspace The workspace.
 * @param[in] report The report, which `x` must not overlap.
 * @param[in] work The work, which `x` must not overlap.
 * @return OK, or the refusal SolveNewton() documents.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckNewton(const VectorView& x,
                                        const NewtonOptions& options,
                                        const NewtonWorkspace& workspace,
                                        const NewtonReport& report,
                                        const AlgebraWork& work) noexcept {
  if (x.size() != workspace.unknowns()) {
    return Status(ErrorCode::kShape,
                  "x must have as many elements as the workspace has "
                  "unknowns");
  }
  if (x.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "SolveNewton works in host memory; copy x to the host");
  }
  if (!IsTolerance(options.absolute_tolerance) ||
      !IsTolerance(options.relative_tolerance)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a tolerance must be finite and not negative");
  }
  if (options.max_iterations < 0 ||
      options.max_iterations > workspace.capacity()) {
    return Status(ErrorCode::kInvalidArgument,
                  "max_iterations must be between 0 and the workspace's "
                  "capacity");
  }
  if (workspace.residual_norms().size() == 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the workspace holds no memory (default-constructed or "
                  "moved from); make it with CreateNewtonWorkspace");
  }
  const extent_t x_span = x.layout().required_span();
  if (IntersectBytes(x.data(), x_span * extent_t{sizeof(double)}, &report,
                     sizeof(report)) ||
      IntersectBytes(x.data(), x_span * extent_t{sizeof(double)}, &work,
                     sizeof(work))) {
    return Status(ErrorCode::kInvalidArgument,
                  "x shares memory with the report or the work");
  }
  const VectorView vectors[] = {workspace.iterate(), workspace.residual(),
                                workspace.step(), workspace.residual_norms()};
  for (const VectorView& v : vectors) {
    if (Intersect(x.data(), x_span, v.data(), v.layout().required_span())) {
      return Status(ErrorCode::kInvalidArgument,
                    "x shares memory with the workspace");
    }
  }
  const MatrixView j = workspace.jacobian();
  if (Intersect(x.data(), x_span, j.data(), j.layout().required_span())) {
    return Status(ErrorCode::kInvalidArgument,
                  "x shares memory with the workspace");
  }
  return Status::Ok();
}

/**
 * @brief Copies the elements of one host vector into another of the same
 *   size.
 * @param[in] from The source.
 * @param[out] to The destination.
 * @ingroup imce_kernels
 */
inline void CopyElements(const VectorView& from,
                         const VectorView& to) noexcept {
  for (index_t i = 0; i < from.size(); ++i) {
    to(i) = from(i);
  }
}

/**
 * @brief The iteration of SolveNewton(), after its checks: everything
 *   SolveNewton() does except counting the nonlinear solve and its
 *   failure.
 * @param[in] residual @f$F@f$.
 * @param[in] jacobian @f$J@f$.
 * @param[in,out] x As in SolveNewton().
 * @param[in] options As in SolveNewton().
 * @param[in,out] workspace As in SolveNewton().
 * @param[out] report As in SolveNewton().
 * @param[in,out] work As in SolveNewton().
 * @return As SolveNewton() after its checks.
 * @ingroup imce_kernels
 */
template <typename Residual, typename Jacobian>
[[nodiscard]] Status IterateNewton(Residual& residual, Jacobian& jacobian,
                                   const VectorView& x,
                                   const NewtonOptions& options,
                                   const NewtonWorkspace& workspace,
                                   NewtonReport& report,
                                   AlgebraWork& work) noexcept {
  const VectorView iterate = workspace.iterate();
  const VectorView f = workspace.residual();
  const VectorView step = workspace.step();
  const VectorView norms = workspace.residual_norms();
  const MatrixView j = workspace.jacobian();
  CopyElements(x, iterate);
  if (!AllFinite(iterate)) {
    return Status(ErrorCode::kNumerical,
                  "the initial guess has an element that is not finite");
  }
  double tolerance = 0.0;
  for (std::int64_t k = 0;; ++k) {
    ++work.residual_evaluations;
    Status status = residual(std::as_const(iterate), std::as_const(f));
    if (!status.ok()) {
      return status;
    }
    const double norm = MaxNorm(f);
    norms(k) = norm;
    report.residual_norm = norm;
    if (k == 0) {
      report.initial_residual_norm = norm;
      tolerance = std::max(options.absolute_tolerance,
                           options.relative_tolerance * norm);
    }
    if (!std::isfinite(norm)) {
      return Status(ErrorCode::kNumerical,
                    "the residual has an element that is not finite");
    }
    if (norm <= tolerance) {
      report.converged = true;
      CopyElements(iterate, x);
      return Status::Ok();
    }
    if (k == options.max_iterations) {
      return Status(ErrorCode::kNumerical,
                    "Newton's method did not meet the tolerance within "
                    "max_iterations iterations");
    }
    ++work.jacobian_evaluations;
    status = jacobian(std::as_const(iterate), j);
    if (!status.ok()) {
      return status;
    }
    for (index_t i = 0; i < f.size(); ++i) {
      step(i) = -f(i);
    }
    status = SolveDense(j, step, work);
    if (!status.ok()) {
      return status;
    }
    for (index_t i = 0; i < f.size(); ++i) {
      iterate(i) += step(i);
    }
    ++work.newton_iterations;
    ++report.iterations;
    // A finite step can still take an iterate past the largest double.
    if (!AllFinite(iterate)) {
      return Status(ErrorCode::kNumerical,
                    "an iterate has an element that is not finite");
    }
  }
}

}  // namespace internal_algebra

/**
 * @brief Solves @f$F(x) = 0@f$ by Newton's method from the initial guess
 *   in `x`, writing the root into `x` on success only.
 *
 * Runs on the calling thread and completes before it returns. `residual`
 * and `jacobian` are called with the workspace's iterate (never with `x`
 * itself) and with workspace memory to write; they must not keep the
 * views. Each iterate's residual is evaluated once; the Jacobian is
 * evaluated at each iterate from which a step is taken.
 *
 * Failures after the checks leave `x` unchanged, write `report` and charge
 * `work` with all the work done. The checks before any work leave `x`,
 * `report` and `work` unchanged.
 * @param[in] residual @f$F@f$, a NewtonResidual.
 * @param[in] jacobian @f$J@f$, a NewtonJacobian.
 * @param[in,out] x @f$x_0@f$ on entry, the root on success; @f$n@f$
 *   elements in host memory, sharing no memory with `workspace`, `report`
 *   or `work`.
 * @param[in] options The tolerances and the iteration limit.
 * @param[in,out] workspace Memory for @f$n@f$ unknowns and at least
 *   `options.max_iterations` iterations.
 * @param[out] report What the solve did.
 * @param[in,out] work Gains one nonlinear solve (and one failed nonlinear
 *   solve when it fails), each residual and Jacobian evaluation, each
 *   linear solve and each iteration.
 * @retval ErrorCode::kOk the tolerance was met; the root is in `x`.
 * @retval ErrorCode::kShape `x` does not have the workspace's @f$n@f$
 *   elements.
 * @retval ErrorCode::kMemoryAccess `x` is not in host memory.
 * @retval ErrorCode::kInvalidArgument a tolerance is negative or not
 *   finite, `options.max_iterations` is negative or larger than the
 *   workspace's capacity, the workspace holds no memory
 *   (default-constructed or moved from), or `x` shares memory with the
 *   workspace, `report` or `work`.
 * @retval ErrorCode::kNumerical the initial guess or an iterate has an
 *   element that is not finite (a finite step may overflow it), the
 *   tolerance was not met within `options.max_iterations` iterations, a
 *   residual norm is not finite,
 *   or a linear solve failed (a Jacobian singular to working precision or
 *   not finite, or a step that is not finite).
 * @return Otherwise the failed Status of `residual` or `jacobian`.
 * @note Not thread-safe for the same workspace or arguments; runs on the
 *   host only.
 * @ingroup imce_kernels
 */
template <NewtonResidual Residual, NewtonJacobian Jacobian>
[[nodiscard]] Status SolveNewton(Residual&& residual, Jacobian&& jacobian,
                                 const VectorView& x,
                                 const NewtonOptions& options,
                                 const NewtonWorkspace& workspace,
                                 NewtonReport& report,
                                 AlgebraWork& work) noexcept {
  Status status =
      internal_algebra::CheckNewton(x, options, workspace, report, work);
  if (!status.ok()) {
    return status;
  }
  report = NewtonReport();
  ++work.nonlinear_solves;
  status = internal_algebra::IterateNewton(residual, jacobian, x, options,
                                           workspace, report, work);
  if (!status.ok()) {
    ++work.failed_nonlinear_solves;
  }
  return status;
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_NEWTON_H_
