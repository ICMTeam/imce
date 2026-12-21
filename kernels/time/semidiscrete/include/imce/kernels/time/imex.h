// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Implicit–explicit (IMEX) one-step methods for a semidiscrete
 *   state, @f$u' = -A u + g(t) + E(t, u)@f$ with @f$A@f$ symmetric
 *   tridiagonal, positive semidefinite, treated implicitly together with
 *   @f$g@f$, and @f$E@f$ treated explicitly; their stage solves, direct or
 *   iterative, and the record of the algebraic residuals.
 *
 * Written from the mathematics (docs/mathematics/benchmarks.md, section C)
 * and the IMEX Runge–Kutta tableaux of Ascher, Ruuth and Spiteri (Appl.
 * Numer. Math. 25 (1997) 151–167). Write @f$F_I(t, u) = -A u + g(t)@f$ and
 * @f$F_E = E@f$; a step goes from @f$t@f$ to @f$t + \Delta t@f$.
 *
 * - **IMEX Euler** (order 1):
 *   @f$u_{n+1} = u_n + \Delta t\, F_I(t + \Delta t, u_{n+1})
 *   + \Delta t\, F_E(t, u_n)@f$. Without an explicit term it is backward
 *   Euler.
 * - **ARS(2,2,2)** (order 2, stiffly accurate, L-stable implicit part),
 *   @f$\gamma = 1 - 1/\sqrt 2@f$, @f$\delta = 1 - 1/(2\gamma)
 *   = -1/\sqrt 2@f$:
 *   @f$U = u_n + \gamma\Delta t\, F_I(t + \gamma\Delta t, U)
 *   + \gamma\Delta t\, F_E(t, u_n)@f$, then
 *   @f$u_{n+1} = u_n + \Delta t\,[(1 - \gamma) F_I(t + \gamma\Delta t, U)
 *   + \gamma F_I(t + \Delta t, u_{n+1})]
 *   + \Delta t\,[\delta F_E(t, u_n) + (1 - \delta) F_E(t + \gamma\Delta t,
 *   U)]@f$.
 *
 * Each implicit stage solves @f$(I + c A) x = b@f$ (@f$c = \Delta t@f$ or
 * @f$\gamma\Delta t@f$), a symmetric positive definite system whose
 * eigenvalues are at least 1. StageSolver::kDirect eliminates it (the
 * Thomas algorithm, stable for this diagonally dominant matrix);
 * StageSolver::kConjugateGradient iterates from the current state until
 * the residual @f$r = b - (I + cA)x@f$, recomputed from @f$x@f$, has
 * Euclidean norm at most StageSolveOptions::residual_tolerance. For every
 * stage solve the norm @f$\|r\|_2@f$ of that recomputed residual is
 * recorded in ImexWork (sum and maximum).
 *
 * **Effect on the state.** Since @f$\|(I + cA)^{-1}\|_2 \le 1@f$, without
 * an explicit term a perturbation of the state is not amplified by a step
 * of either method, and a stage residual @f$r@f$ moves the end state of
 * the step by at most @f$\|r\|_2@f$ (for ARS(2,2,2): the factors are
 * @f$|1 - (1 - 2\gamma) z| / (1 + \gamma z)^2 \le 1@f$ and
 * @f$(1 - \gamma) z / (1 + \gamma z)^2 \le (1 - \gamma)/(4\gamma) < 1@f$
 * for each eigenvalue @f$z \ge 0@f$ of @f$\Delta t A@f$). So two
 * integrations of the same problem (the same @f$A@f$, @f$g@f$, @f$u(t_0)@f$,
 * method, interval and number of steps), each with its own stage solves,
 * differ at the end, in exact arithmetic apart from the solves, by at most
 * the sum of their two ImexWork::residual_sum. A target @f$Q@f$ that is
 * 1-Lipschitz in the Euclidean norm, @f$|Q(x) - Q(y)| \le \|x - y\|_2@f$
 * (a node value, or the largest error over a set of nodes), moves by at
 * most the same amount: the residual sums are a computable bound of the
 * algebraic effect on it. With an explicit term the residuals are recorded
 * but this bound is not claimed.
 *
 * No stability check is made for the explicit term: the caller chooses the
 * step. The work is on the host only.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_TIME_IMEX_H_
#define IMCE_KERNELS_TIME_IMEX_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <string_view>
#include <type_traits>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {

/**
 * @brief An IMEX one-step method of this file.
 * @ingroup imce_kernels
 */
enum class ImexMethod : std::uint8_t {
  /// IMEX Euler, order 1; backward Euler without an explicit term.
  kImexEuler,
  /// ARS(2,2,2), order 2, two implicit stages.
  kImexArs222,
};

/**
 * @brief What a method is.
 * @ingroup imce_kernels
 */
struct ImexMethodTraits {
  /// The method's identifier.
  std::string_view id;
  /// The order of the solution it delivers.
  int order = 0;
  /// The implicit stage solves of one step.
  int implicit_stages = 0;
};

/**
 * @brief Describes a method.
 * @param[in] method The method.
 * @return Its traits: `imex_euler` (order 1, 1 implicit stage),
 *   `imex_ars222` (order 2, 2 implicit stages); empty traits (order 0)
 *   for a value that names no method.
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr ImexMethodTraits DescribeImexMethod(
    ImexMethod method) noexcept {
  switch (method) {
    case ImexMethod::kImexEuler:
      return {"imex_euler", 1, 1};
    case ImexMethod::kImexArs222:
      return {"imex_ars222", 2, 2};
  }
  return {};
}

/**
 * @brief Whether a value of ImexMethod names a method.
 * @param[in] method The value.
 * @return Whether it is one of the enumerators.
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr bool IsImexMethod(ImexMethod method) noexcept {
  return DescribeImexMethod(method).order > 0;
}

/**
 * @brief How an implicit stage is solved.
 * @ingroup imce_kernels
 */
enum class StageSolver : std::uint8_t {
  /// Gaussian elimination of the tridiagonal system (Thomas algorithm).
  kDirect,
  /// Conjugate gradients from the current state to a residual tolerance.
  kConjugateGradient,
};

/**
 * @brief The options of the implicit stage solves.
 * @ingroup imce_kernels
 */
struct StageSolveOptions {
  /// The solver.
  StageSolver solver = StageSolver::kDirect;
  /// The largest Euclidean norm of a stage residual: finite and at least
  /// 0; positive for StageSolver::kConjugateGradient. A stage whose
  /// recomputed residual exceeds a positive tolerance fails; 0 sets no
  /// limit for StageSolver::kDirect.
  double residual_tolerance = 0.0;
  /// The most conjugate-gradient iterations of one stage solve, at least
  /// 1; a stage solve that has not converged when they are used up fails.
  std::int64_t max_iterations = 100000;
};

/**
 * @brief A symmetric tridiagonal matrix @f$A@f$ of order @f$n@f$, viewed:
 *   `diagonal` (@f$n@f$ elements) and `off_diagonal` (@f$n - 1@f$, element
 *   @f$j@f$ is @f$A_{j,j+1} = A_{j+1,j}@f$), both in host memory and only
 *   read.
 * @ingroup imce_kernels
 */
struct SymmetricTridiagonalView {
  /// The diagonal.
  ArrayView<double, 1> diagonal;
  /// The off-diagonal.
  ArrayView<double, 1> off_diagonal;
};

/**
 * @brief Raw counts of the work of IntegrateImex() and the record of its
 *   algebraic residuals; every field starts at zero and only grows.
 *
 * The counts are 64-bit and not checked for overflow.
 * @note Not thread-safe: one ImexWork is updated by one thread at a time.
 * @ingroup imce_kernels
 */
struct ImexWork {
  /// Steps completed.
  std::int64_t steps = 0;
  /// Steps that failed (at most one per integration).
  std::int64_t failed_steps = 0;
  /// Evaluations of @f$g(t)@f$.
  std::int64_t source_evaluations = 0;
  /// Evaluations of @f$E(t, u)@f$.
  std::int64_t explicit_evaluations = 0;
  /// Products @f$A x@f$, outside the stage solves.
  std::int64_t operator_applications = 0;
  /// Implicit stage solves started, successful or not.
  std::int64_t stage_solves = 0;
  /// Unknowns of all those stage solves, summed.
  std::int64_t stage_unknowns = 0;
  /// Conjugate-gradient iterations, each with one product by
  /// @f$I + cA@f$.
  std::int64_t solver_iterations = 0;
  /// The sum of @f$\|r\|_2@f$ over the completed stage solves.
  double residual_sum = 0.0;
  /// The largest @f$\|r\|_2@f$ of a completed stage solve.
  double residual_max = 0.0;
};

/**
 * @brief The empty explicit term, @f$E = 0@f$: no evaluation is made.
 * @ingroup imce_kernels
 */
struct NoExplicitTerm {};

/**
 * @brief A source @f$g@f$: `g(t, out)` writes @f$g(t)@f$ into `out` and
 *   returns a Status, without throwing.
 * @ingroup imce_kernels
 */
template <class G>
concept ImexSource = requires(G& g, double t, const ArrayView<double, 1>& out) {
  { g(t, out) } noexcept -> std::same_as<Status>;
};

/**
 * @brief An explicit term: NoExplicitTerm, or `e(t, u, out)` that writes
 *   @f$E(t, u)@f$ into `out` without changing `u` and returns a Status,
 *   without throwing.
 * @ingroup imce_kernels
 */
template <class E>
concept ImexExplicitTerm =
    std::same_as<std::remove_cvref_t<E>, NoExplicitTerm> ||
    requires(E& e, double t, const ArrayView<double, 1>& u,
             const ArrayView<double, 1>& out) {
      { e(t, u, out) } noexcept -> std::same_as<Status>;
    };

/// The vectors of @f$n@f$ elements the scratch of IntegrateImex() holds.
inline constexpr extent_t kImexScratchVectors = 10;

namespace internal_kernels_time_imex {

/// @brief The scratch vectors of a step.
struct Vectors {
  /// The state at the start of the integration.
  ArrayView<double, 1> start;
  /// The stage value @f$U@f$.
  ArrayView<double, 1> stage;
  /// The right-hand side of a stage solve.
  ArrayView<double, 1> rhs;
  /// Values of @f$g@f$.
  ArrayView<double, 1> source;
  /// @f$E(t, u_n)@f$.
  ArrayView<double, 1> explicit_first;
  /// @f$E(t + \gamma\Delta t, U)@f$.
  ArrayView<double, 1> explicit_second;
  /// @f$F_I(t + \gamma\Delta t, U)@f$.
  ArrayView<double, 1> implicit_first;
  /// Residual, or the eliminated upper diagonal.
  ArrayView<double, 1> residual;
  /// Search direction.
  ArrayView<double, 1> direction;
  /// Product of the matrix and the direction.
  ArrayView<double, 1> product;
};

/**
 * @brief Whether two vectors share an address.
 * @param[in] a One vector.
 * @param[in] b The other.
 * @return `true` when both are non-empty and their memory intersects.
 */
[[nodiscard]] inline bool Overlap(const ArrayView<double, 1>& a,
                                  const ArrayView<double, 1>& b) noexcept {
  const extent_t a_span = a.layout().required_span();
  const extent_t b_span = b.layout().required_span();
  if (a_span == 0 || b_span == 0) {
    return false;
  }
  // Compared as integers: the vectors may belong to different allocations.
  const auto a_begin = reinterpret_cast<std::uintptr_t>(a.data());
  const auto b_begin = reinterpret_cast<std::uintptr_t>(b.data());
  const auto a_end =
      a_begin + (static_cast<std::uintptr_t>(a_span) * sizeof(double));
  const auto b_end =
      b_begin + (static_cast<std::uintptr_t>(b_span) * sizeof(double));
  return a_begin < b_end && b_begin < a_end;
}

/**
 * @brief Checks the size and memory space of one vector.
 * @param[in] values The vector.
 * @param[in] expected The size it must have.
 * @return OK, kShape for another size or kMemoryAccess for memory that is
 *   not the host's.
 */
[[nodiscard]] inline Status CheckVector(const ArrayView<double, 1>& values,
                                        extent_t expected) noexcept {
  if (values.size() != expected) {
    return Status(ErrorCode::kShape,
                  "a vector does not have the size it needs");
  }
  if (values.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "kernels.time works in host memory");
  }
  return Status::Ok();
}

/**
 * @brief Checks the vectors: sizes, memory space and sharing.
 * @param[in] op The matrix.
 * @param[in] u The state.
 * @param[in] scratch The scratch.
 * @return OK, kInvalidArgument for an empty state or vectors that share
 *   memory, kShape or kMemoryAccess.
 */
[[nodiscard]] inline Status CheckVectors(
    const SymmetricTridiagonalView& op, const ArrayView<double, 1>& u,
    const ArrayView<double, 1>& scratch) noexcept {
  const extent_t n = u.size();
  if (n < 1) {
    return Status(ErrorCode::kInvalidArgument, "the state is empty");
  }
  if (Status s = CheckVector(u, n); !s.ok()) {
    return s;
  }
  if (Status s = CheckVector(op.diagonal, n); !s.ok()) {
    return s;
  }
  if (Status s = CheckVector(op.off_diagonal, n - 1); !s.ok()) {
    return s;
  }
  if (scratch.size() / kImexScratchVectors != n ||
      scratch.size() % kImexScratchVectors != 0) {
    return Status(ErrorCode::kShape,
                  "the scratch does not have kImexScratchVectors times the "
                  "size of the state");
  }
  if (Status s = CheckVector(scratch, scratch.size()); !s.ok()) {
    return s;
  }
  if (Overlap(u, scratch) || Overlap(u, op.diagonal) ||
      Overlap(u, op.off_diagonal) || Overlap(scratch, op.diagonal) ||
      Overlap(scratch, op.off_diagonal)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the state or the scratch shares memory with another "
                  "vector");
  }
  return Status::Ok();
}

/**
 * @brief Whether @f$d \ge a + b@f$ in exact arithmetic, for finite
 *   @f$a, b \ge 0@f$ and finite @f$d@f$.
 *
 * With @f$s@f$ the rounded sum and @f$e = (a + b) - s@f$ its exact error
 * (Fast2Sum, @f$a \ge b@f$): @f$d > s@f$ implies @f$d \ge a + b@f$, since
 * the next double above @f$s@f$ exceeds it by more than @f$|e|@f$;
 * @f$d < s@f$ implies @f$d < a + b@f$, since rounding to nearest skips no
 * double; and for @f$d = s@f$ the condition is @f$e \le 0@f$.
 * @param[in] d The diagonal entry.
 * @param[in] a One magnitude.
 * @param[in] b The other.
 * @return The exact comparison; false when the sum overflows.
 */
[[nodiscard]] inline bool AtLeastSum(double d, double a, double b) noexcept {
  const double large = std::max(a, b);
  const double small = std::min(a, b);
  const double sum = large + small;
  if (!std::isfinite(sum)) {
    return false;
  }
  if (d != sum) {
    return d > sum;
  }
  const double error = small - (sum - large);
  return error <= 0.0;
}

/**
 * @brief Checks that the matrix is finite, with a diagonal at least the
 *   sum of the magnitudes of the off-diagonal entries of its row, compared
 *   exactly (so it is positive semidefinite).
 * @param[in] op The matrix, of checked sizes.
 * @return OK or kInvalidArgument.
 */
[[nodiscard]] inline Status CheckMatrix(
    const SymmetricTridiagonalView& op) noexcept {
  const extent_t n = op.diagonal.size();
  for (index_t j = 0; j < n; ++j) {
    const double left = j > 0 ? std::abs(op.off_diagonal(j - 1)) : 0.0;
    const double right = j + 1 < n ? std::abs(op.off_diagonal(j)) : 0.0;
    const double diagonal = op.diagonal(j);
    if (!std::isfinite(left) || !std::isfinite(right) ||
        !std::isfinite(diagonal) || !AtLeastSum(diagonal, left, right)) {
      return Status(ErrorCode::kInvalidArgument,
                    "the matrix is not finite and weakly diagonally dominant "
                    "with a nonnegative diagonal");
    }
  }
  return Status::Ok();
}

/**
 * @brief The end @f$t_k = t_0 + (k/N)(t_1 - t_0)@f$ of step @f$k@f$, and
 *   @f$t_1@f$ exactly for @f$k = N@f$.
 * @param[in] t0 The start.
 * @param[in] t1 The end.
 * @param[in] k The step, 1 to @f$N@f$.
 * @param[in] steps @f$N@f$.
 * @param[in] count @f$N@f$ as a double.
 * @return @f$t_k@f$.
 */
[[nodiscard]] inline double StepEnd(double t0, double t1, std::int64_t k,
                                    std::int64_t steps, double count) noexcept {
  return k == steps ? t1 : t0 + ((static_cast<double>(k) / count) * (t1 - t0));
}

/**
 * @brief Checks the interval, the number of steps (every step of positive
 *   length) and the solve options.
 * @param[in] t0 The start.
 * @param[in] t1 The end.
 * @param[in] steps The number of steps.
 * @param[in] solve The options.
 * @return OK or kInvalidArgument.
 */
[[nodiscard]] inline Status CheckSchedule(
    double t0, double t1, std::int64_t steps,
    const StageSolveOptions& solve) noexcept {
  constexpr std::int64_t kMaxSteps = std::int64_t{1} << 53;
  if (!std::isfinite(t0) || !std::isfinite(t1) || !(t1 > t0) ||
      !std::isfinite(t1 - t0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the interval is not finite and non-empty");
  }
  if (steps < 1 || steps > kMaxSteps) {
    return Status(ErrorCode::kInvalidArgument,
                  "the number of steps is not between 1 and 2^53");
  }
  const auto count = static_cast<double>(steps);
  double previous = t0;
  for (std::int64_t k = 1; k <= steps; ++k) {
    const double next = StepEnd(t0, t1, k, steps, count);
    if (!(next > previous)) {
      return Status(ErrorCode::kInvalidArgument, "a step has zero length");
    }
    previous = next;
  }
  const bool iterative = solve.solver == StageSolver::kConjugateGradient;
  if ((solve.solver != StageSolver::kDirect && !iterative) ||
      !std::isfinite(solve.residual_tolerance) ||
      !(solve.residual_tolerance >= 0.0) ||
      (iterative && !(solve.residual_tolerance > 0.0)) ||
      solve.max_iterations < 1) {
    return Status(ErrorCode::kInvalidArgument,
                  "the stage solve options are invalid");
  }
  return Status::Ok();
}

/**
 * @brief @f$y = (I + cA) x@f$, or @f$y = A x@f$ for @f$c@f$ = NaN.
 * @param[in] op The matrix.
 * @param[in] c The factor, or NaN.
 * @param[in] x The vector.
 * @param[out] y The product; distinct from `x`.
 */
inline void Multiply(const SymmetricTridiagonalView& op, double c,
                     const ArrayView<double, 1>& x,
                     const ArrayView<double, 1>& y) noexcept {
  const extent_t n = x.size();
  for (index_t j = 0; j < n; ++j) {
    double ax = op.diagonal(j) * x(j);
    if (j > 0) {
      ax += op.off_diagonal(j - 1) * x(j - 1);
    }
    if (j + 1 < n) {
      ax += op.off_diagonal(j) * x(j + 1);
    }
    y(j) = std::isnan(c) ? ax : x(j) + (c * ax);
  }
}

/**
 * @brief The Euclidean norm of @f$r = b - (I + cA)x@f$, with @f$r@f$
 *   written into `residual`; computed as @f$m \sqrt{\sum_j (r_j/m)^2}@f$
 *   with @f$m = \max_j |r_j|@f$, so that no square underflows to a false
 *   zero or overflows.
 * @param[in] op The matrix.
 * @param[in] c The factor.
 * @param[in] b The right-hand side.
 * @param[in] x The solution.
 * @param[out] residual The residual.
 * @return The norm; not finite when an element is not.
 */
[[nodiscard]] inline double Residual(
    const SymmetricTridiagonalView& op, double c, const ArrayView<double, 1>& b,
    const ArrayView<double, 1>& x,
    const ArrayView<double, 1>& residual) noexcept {
  Multiply(op, c, x, residual);
  double largest = 0.0;
  for (index_t j = 0; j < x.size(); ++j) {
    residual(j) = b(j) - residual(j);
    largest = std::max(largest, std::abs(residual(j)));
    if (!std::isfinite(residual(j))) {
      return std::numeric_limits<double>::quiet_NaN();
    }
  }
  if (largest == 0.0) {
    return 0.0;
  }
  double sum = 0.0;
  for (index_t j = 0; j < x.size(); ++j) {
    const double scaled = residual(j) / largest;
    sum += scaled * scaled;
  }
  return largest * std::sqrt(sum);
}

/**
 * @brief Solves @f$(I + cA) x = b@f$ by elimination.
 * @param[in] op The matrix.
 * @param[in] c The factor.
 * @param[in] b The right-hand side.
 * @param[out] x The solution.
 * @param[out] upper Scratch for the eliminated upper diagonal.
 * @return OK, or kNumerical for a pivot that is not positive and finite or
 *   a solution that is not finite.
 */
[[nodiscard]] inline Status SolveDirect(
    const SymmetricTridiagonalView& op, double c, const ArrayView<double, 1>& b,
    const ArrayView<double, 1>& x, const ArrayView<double, 1>& upper) noexcept {
  const extent_t n = x.size();
  for (index_t j = 0; j < n; ++j) {
    const double lower = j > 0 ? c * op.off_diagonal(j - 1) : 0.0;
    double pivot = 1.0 + (c * op.diagonal(j));
    double value = b(j);
    if (j > 0) {
      pivot -= lower * upper(j - 1);
      value -= lower * x(j - 1);
    }
    if (!(pivot > 0.0) || !std::isfinite(pivot)) {
      return Status(ErrorCode::kNumerical,
                    "a pivot is not positive and finite");
    }
    upper(j) = j + 1 < n ? (c * op.off_diagonal(j)) / pivot : 0.0;
    x(j) = value / pivot;
  }
  for (index_t j = n - 2; j >= 0; --j) {
    x(j) -= upper(j) * x(j + 1);
  }
  for (index_t j = 0; j < n; ++j) {
    if (!std::isfinite(x(j))) {
      return Status(ErrorCode::kNumerical, "a stage value is not finite");
    }
  }
  return Status::Ok();
}

/**
 * @brief The dot product of two vectors.
 * @param[in] a One vector.
 * @param[in] b The other, of the same size.
 * @return @f$a \cdot b@f$.
 */
[[nodiscard]] inline double InnerProduct(
    const ArrayView<double, 1>& a, const ArrayView<double, 1>& b) noexcept {
  double sum = 0.0;
  for (index_t j = 0; j < a.size(); ++j) {
    sum += a(j) * b(j);
  }
  return sum;
}

/**
 * @brief Conjugate gradients for @f$(I + cA) x = b@f$ from the given
 *   @f$x@f$ until the recomputed residual has norm at most the tolerance;
 *   when the recursive residual meets it but the recomputed one does not,
 *   the iteration restarts from the recomputed residual. Every (re)start
 *   takes at least one iteration. A (re)start whose
 *   @f$r \cdot r@f$ is not a normal positive double (it would underflow or
 *   overflow) fails, as does reaching the iteration limit.
 * @param[in] op The matrix.
 * @param[in] c The factor.
 * @param[in] b The right-hand side.
 * @param[in,out] x The initial guess; the solution.
 * @param[in] v The scratch vectors.
 * @param[in] solve The tolerance and the iteration limit.
 * @param[in,out] work Gains the iterations.
 * @return OK, or kNumerical when the limit is reached, a value is not
 *   finite or @f$r \cdot r@f$ is not representable.
 */
[[nodiscard]] inline Status SolveIterative(
    const SymmetricTridiagonalView& op, double c, const ArrayView<double, 1>& b,
    const ArrayView<double, 1>& x, const Vectors& v,
    const StageSolveOptions& solve, ImexWork& work) noexcept {
  const double tolerance = solve.residual_tolerance;
  const extent_t n = x.size();
  std::int64_t iterations = 0;
  double norm = Residual(op, c, b, x, v.residual);
  while (std::isfinite(norm) && norm > tolerance) {
    // A (re)start from the recomputed residual.
    double rr = InnerProduct(v.residual, v.residual);
    if (!(rr >= std::numeric_limits<double>::min()) || !std::isfinite(rr)) {
      return Status(ErrorCode::kNumerical,
                    "the conjugate-gradient iteration cannot represent its "
                    "residual");
    }
    for (index_t j = 0; j < n; ++j) {
      v.direction(j) = v.residual(j);
    }
    // At least one iteration per (re)start: the recomputed norm exceeds the
    // tolerance, even where sqrt(r . r) rounds to or below it.
    do {
      if (iterations == solve.max_iterations) {
        return Status(ErrorCode::kNumerical,
                      "the stage solve reached its iteration limit");
      }
      ++iterations;
      ++work.solver_iterations;
      Multiply(op, c, v.direction, v.product);
      const double alpha = rr / InnerProduct(v.direction, v.product);
      if (!std::isfinite(alpha)) {
        return Status(ErrorCode::kNumerical, "a stage solve is not finite");
      }
      for (index_t j = 0; j < n; ++j) {
        x(j) += alpha * v.direction(j);
        v.residual(j) -= alpha * v.product(j);
      }
      const double next = InnerProduct(v.residual, v.residual);
      const double beta = next / rr;
      for (index_t j = 0; j < n; ++j) {
        v.direction(j) = v.residual(j) + (beta * v.direction(j));
      }
      rr = next;
    } while (std::sqrt(rr) > tolerance);
    norm = Residual(op, c, b, x, v.residual);
  }
  if (!std::isfinite(norm)) {
    return Status(ErrorCode::kNumerical, "a stage residual is not finite");
  }
  return Status::Ok();
}

/**
 * @brief One implicit stage: solves @f$(I + cA) x = b@f$ with `x` holding
 *   the initial guess, and records the recomputed residual.
 * @param[in] op The matrix.
 * @param[in] c The factor.
 * @param[in] b The right-hand side.
 * @param[in,out] x The initial guess; the solution.
 * @param[in] v The scratch vectors.
 * @param[in] solve The options.
 * @param[in,out] work Gains the stage solve and its residual.
 * @return OK, or kNumerical for a failed solve or a residual above a
 *   positive tolerance.
 */
[[nodiscard]] inline Status SolveStage(const SymmetricTridiagonalView& op,
                                       double c, const ArrayView<double, 1>& b,
                                       const ArrayView<double, 1>& x,
                                       const Vectors& v,
                                       const StageSolveOptions& solve,
                                       ImexWork& work) noexcept {
  ++work.stage_solves;
  work.stage_unknowns += x.size();
  Status solved = solve.solver == StageSolver::kDirect
                      ? SolveDirect(op, c, b, x, v.residual)
                      : SolveIterative(op, c, b, x, v, solve, work);
  if (!solved.ok()) {
    return solved;
  }
  const double norm = Residual(op, c, b, x, v.residual);
  if (!std::isfinite(norm)) {
    return Status(ErrorCode::kNumerical, "a stage residual is not finite");
  }
  if (solve.residual_tolerance > 0.0 && norm > solve.residual_tolerance) {
    return Status(ErrorCode::kNumerical,
                  "a stage residual exceeds the tolerance");
  }
  work.residual_sum += norm;
  work.residual_max = std::max(work.residual_max, norm);
  return Status::Ok();
}

/**
 * @brief Evaluates the explicit term, or writes zeros for NoExplicitTerm.
 * @param[in,out] e The term.
 * @param[in] t The time.
 * @param[in] u The state.
 * @param[out] out @f$E(t, u)@f$.
 * @param[in,out] work Gains one evaluation.
 * @return The status of the term.
 */
template <ImexExplicitTerm E>
[[nodiscard]] Status Explicit(E& e, double t, const ArrayView<double, 1>& u,
                              const ArrayView<double, 1>& out,
                              ImexWork& work) noexcept {
  if constexpr (std::same_as<std::remove_cvref_t<E>, NoExplicitTerm>) {
    for (index_t j = 0; j < out.size(); ++j) {
      out(j) = 0.0;
    }
    return Status::Ok();
  } else {
    ++work.explicit_evaluations;
    return e(t, u, out);
  }
}

/**
 * @brief Evaluates the source.
 * @param[in,out] g The source.
 * @param[in] t The time.
 * @param[out] out @f$g(t)@f$.
 * @param[in,out] work Gains one evaluation.
 * @return The status of the source.
 */
template <ImexSource G>
[[nodiscard]] Status Source(G& g, double t, const ArrayView<double, 1>& out,
                            ImexWork& work) noexcept {
  ++work.source_evaluations;
  return g(t, out);
}

/**
 * @brief One IMEX Euler step of `u` from `t` to `next`.
 * @param[in] op The matrix.
 * @param[in,out] g The source.
 * @param[in,out] e The explicit term.
 * @param[in] t The time.
 * @param[in] next The end of the step, @f$t + \Delta t@f$.
 * @param[in] solve The stage solve options.
 * @param[in,out] u The state.
 * @param[in] v The scratch vectors.
 * @param[in,out] work Gains the work.
 * @return OK or the failure.
 */
template <ImexSource G, ImexExplicitTerm E>
[[nodiscard]] Status StepEuler(const SymmetricTridiagonalView& op, G& g, E& e,
                               double t, double next,
                               const StageSolveOptions& solve,
                               const ArrayView<double, 1>& u, const Vectors& v,
                               ImexWork& work) noexcept {
  const double dt = next - t;
  if (Status s = Explicit(e, t, u, v.explicit_first, work); !s.ok()) {
    return s;
  }
  if (Status s = Source(g, next, v.source, work); !s.ok()) {
    return s;
  }
  for (index_t j = 0; j < u.size(); ++j) {
    v.rhs(j) = u(j) + (dt * (v.source(j) + v.explicit_first(j)));
  }
  return SolveStage(op, dt, v.rhs, u, v, solve, work);
}

/**
 * @brief One ARS(2,2,2) step of `u` from `t` to `next`.
 * @param[in] op The matrix.
 * @param[in,out] g The source.
 * @param[in,out] e The explicit term.
 * @param[in] t The time.
 * @param[in] next The end of the step, @f$t + \Delta t@f$.
 * @param[in] solve The stage solve options.
 * @param[in,out] u The state.
 * @param[in] v The scratch vectors.
 * @param[in,out] work Gains the work.
 * @return OK or the failure.
 */
template <ImexSource G, ImexExplicitTerm E>
[[nodiscard]] Status StepArs222(const SymmetricTridiagonalView& op, G& g, E& e,
                                double t, double next,
                                const StageSolveOptions& solve,
                                const ArrayView<double, 1>& u, const Vectors& v,
                                ImexWork& work) noexcept {
  constexpr double kGamma = 1.0 - (1.0 / std::numbers::sqrt2);
  constexpr double kDelta = -1.0 / std::numbers::sqrt2;
  const extent_t n = u.size();
  const double dt = next - t;
  const double stage_time = t + (kGamma * dt);
  if (Status s = Explicit(e, t, u, v.explicit_first, work); !s.ok()) {
    return s;
  }
  if (Status s = Source(g, stage_time, v.source, work); !s.ok()) {
    return s;
  }
  for (index_t j = 0; j < n; ++j) {
    v.rhs(j) = u(j) + (kGamma * dt * (v.source(j) + v.explicit_first(j)));
    v.stage(j) = u(j);
  }
  if (Status s = SolveStage(op, kGamma * dt, v.rhs, v.stage, v, solve, work);
      !s.ok()) {
    return s;
  }
  ++work.operator_applications;
  Multiply(op, std::numeric_limits<double>::quiet_NaN(), v.stage,
           v.implicit_first);
  for (index_t j = 0; j < n; ++j) {
    v.implicit_first(j) = v.source(j) - v.implicit_first(j);
  }
  if (Status s = Explicit(e, stage_time, v.stage, v.explicit_second, work);
      !s.ok()) {
    return s;
  }
  if (Status s = Source(g, next, v.source, work); !s.ok()) {
    return s;
  }
  for (index_t j = 0; j < n; ++j) {
    v.rhs(j) =
        u(j) + (dt * (((1.0 - kGamma) * v.implicit_first(j)) +
                      (kGamma * v.source(j)) + (kDelta * v.explicit_first(j)) +
                      ((1.0 - kDelta) * v.explicit_second(j))));
    u(j) = v.stage(j);
  }
  return SolveStage(op, kGamma * dt, v.rhs, u, v, solve, work);
}

/**
 * @brief Splits the scratch into its vectors.
 * @param[in] scratch The scratch of kImexScratchVectors times @f$n@f$.
 * @param[in] n The size of a vector.
 * @return The vectors.
 */
[[nodiscard]] inline Vectors Split(const ArrayView<double, 1>& scratch,
                                   extent_t n) noexcept {
  std::array<ArrayView<double, 1>, kImexScratchVectors> parts{};
  const Extents<1> extents = *MakeExtents(n);
  for (std::size_t k = 0; k < parts.size(); ++k) {
    const std::array<index_t, 1> offset{static_cast<index_t>(k) * n};
    // The scratch was checked to hold every part.
    parts[k] = *Subview(scratch, offset, extents);
  }
  return {parts[0], parts[1], parts[2], parts[3], parts[4],
          parts[5], parts[6], parts[7], parts[8], parts[9]};
}

}  // namespace internal_kernels_time_imex

/**
 * @brief Integrates @f$u' = -A u + g(t) + E(t, u)@f$ from @f$t_0@f$ to
 *   @f$t_1@f$ in @f$N@f$ uniform steps of `method`.
 *
 * The step ends are @f$t_k = t_0 + (k/N)(t_1 - t_0)@f$, @f$t_N = t_1@f$
 * exactly, and step @f$k@f$ has @f$\Delta t = t_{k+1} - t_k@f$. Runs on
 * the calling thread. `u` holds @f$u(t_0)@f$ on entry and @f$u(t_1)@f$ on
 * success; on every failure it holds @f$u(t_0)@f$ again. `scratch` has
 * kImexScratchVectors times @f$n@f$ elements and is overwritten. All
 * vectors are in host memory, any stride; `u` and `scratch` share memory
 * with no other vector.
 * @param[in] method The method.
 * @param[in] op @f$A@f$: finite, each diagonal entry at least the sum of
 *   the magnitudes of the off-diagonal entries of its row, compared exactly
 *   (so @f$A@f$ is positive semidefinite).
 * @param[in,out] source @f$g@f$, an ImexSource.
 * @param[in,out] explicit_term @f$E@f$, an ImexExplicitTerm.
 * @param[in] t0 @f$t_0@f$.
 * @param[in] t1 @f$t_1 > t_0@f$, with @f$t_1 - t_0@f$ finite.
 * @param[in] steps @f$N@f$, 1 to @f$2^{53}@f$, with every step of positive
 *   length (@f$t_k > t_{k-1}@f$ as rounded).
 * @param[in] solve The stage solve options.
 * @param[in,out] u The state, @f$n \ge 1@f$ elements.
 * @param[out] scratch Working memory.
 * @param[in,out] work Gains the work of every step taken and, on a failed
 *   step, the work done in it and one failed step; unchanged when the
 *   checks refuse the call.
 * @retval ErrorCode::kOk `u` holds @f$u(t_1)@f$.
 * @retval ErrorCode::kInvalidArgument An invalid method, matrix, interval,
 *   number of steps (or a step of zero length) or solve options, an empty
 *   state, or vectors that share memory.
 * @retval ErrorCode::kShape A vector of the wrong size.
 * @retval ErrorCode::kMemoryAccess A vector not in host memory.
 * @retval ErrorCode::kNumerical A stage solve that fails (a pivot or value
 *   that is not finite, the iteration limit, a conjugate-gradient
 *   @f$r \cdot r@f$ that is not representable) or whose recomputed residual
 *   exceeds a positive tolerance.
 * @return Otherwise the status a failed evaluation of @f$g@f$ or @f$E@f$
 *   returned.
 * @note Not thread-safe for the same arguments; runs on the host only.
 * @ingroup imce_kernels
 */
template <ImexSource G, ImexExplicitTerm E>
[[nodiscard]] Status IntegrateImex(
    ImexMethod method, const SymmetricTridiagonalView& op, G&& source,
    E&& explicit_term, double t0, double t1, std::int64_t steps,
    const StageSolveOptions& solve, const ArrayView<double, 1>& u,
    const ArrayView<double, 1>& scratch, ImexWork& work) noexcept {
  namespace internal = internal_kernels_time_imex;
  if (!IsImexMethod(method)) {
    return Status(ErrorCode::kInvalidArgument, "the value names no method");
  }
  if (Status s = internal::CheckVectors(op, u, scratch); !s.ok()) {
    return s;
  }
  if (Status s = internal::CheckMatrix(op); !s.ok()) {
    return s;
  }
  if (Status s = internal::CheckSchedule(t0, t1, steps, solve); !s.ok()) {
    return s;
  }
  const internal::Vectors v = internal::Split(scratch, u.size());
  for (index_t j = 0; j < u.size(); ++j) {
    v.start(j) = u(j);
  }
  const auto count = static_cast<double>(steps);
  double t = t0;
  for (std::int64_t k = 1; k <= steps; ++k) {
    const double next = internal::StepEnd(t0, t1, k, steps, count);
    const Status status =
        method == ImexMethod::kImexEuler
            ? internal::StepEuler(op, source, explicit_term, t, next, solve, u,
                                  v, work)
            : internal::StepArs222(op, source, explicit_term, t, next, solve, u,
                                   v, work);
    if (!status.ok()) {
      ++work.failed_steps;
      for (index_t j = 0; j < u.size(); ++j) {
        u(j) = v.start(j);
      }
      return status;
    }
    ++work.steps;
    t = next;
  }
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_KERNELS_TIME_IMEX_H_
