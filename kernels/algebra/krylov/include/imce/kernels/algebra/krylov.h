// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Krylov solvers of kernels.algebra: PCG, MINRES, SYMMLQ, GMRES(m),
 *   flexible GMRES, BiCGSTAB, BiCGSTAB(l), CGS and TFQMR for
 *   @f$A x = b@f$ with a LinearOperator, left and right preconditioning,
 *   relative and absolute criteria judged on the true residual, and
 *   breakdown reporting, in host or device memory.
 *
 * **Problem.** SolveKrylov() solves @f$A x = b@f$ for a square
 * LinearOperator @f$A@f$ of order @f$n@f$, starting from the @f$x@f$ it is
 * given. The criterion is the Euclidean norm of the **true residual**
 * @f$r = b - A x@f$, recomputed from @f$x@f$ with Apply():
 * @f[ \|r\|_2 \le \theta = \max(\tau_a, \tau_r \|b\|_2) @f]
 * with the absolute tolerance @f$\tau_a@f$ and the relative tolerance
 * @f$\tau_r@f$ of KrylovOptions. KrylovOptions::residual_norm chooses how
 * @f$\|b\|_2@f$ and @f$\|r\|_2@f$ are evaluated there: as the square
 * root of a sum of squares (KrylovResidualNorm::kEuclidean, the default),
 * or scaled by the largest magnitude as the stage residual of
 * kernels.time.semidiscrete evaluates it (KrylovResidualNorm::kScaled,
 * host memory only), so that the criterion decides as that code decides;
 * the two differ by rounding. Only that test reports
 * KrylovOutcome::kConverged; the recursive residual or the estimate a
 * method carries only decides when to recompute the true one.
 *
 * **Preconditioning.** KrylovOptions::left (@f$M_L@f$) and
 * KrylovOptions::right (@f$M_R@f$) are LinearOperator objects that apply
 * an approximate inverse: @f$z = M r@f$, with @f$M \approx A^{-1}@f$.
 * Either, both or none may be given.
 * - The non-symmetric methods (GMRES, BiCGSTAB, BiCGSTAB(l), CGS and
 *   TFQMR) are applied to @f$M_L A M_R y = M_L r_0@f$, @f$x = x_0 + M_R
 *   y@f$. Their recursive residual is @f$M_L r@f$ (the true residual when
 *   there is no left preconditioner).
 * - Flexible GMRES applies @f$M_R@f$ to each Arnoldi vector and keeps the
 *   results @f$z_j = M_R v_j@f$, so @f$M_R@f$ may change from one
 *   application to the next (for instance an inner iteration in a
 *   CallbackOperator); @f$M_L@f$, when given, is fixed. GMRES applies
 *   @f$M_R@f$ once to the combination @f$V y@f$ and needs a fixed one.
 * - PCG, MINRES and SYMMLQ take at most one preconditioner, on either
 *   side, which must be symmetric positive definite; with both given they
 *   refuse. For such an @f$M@f$ the left form (the method on @f$M A@f$ in
 *   the @f$M^{-1}@f$ inner product) and the right form (on @f$A M@f$ in
 *   the @f$M@f$ inner product) generate the same iterates @f$x_k@f$ in
 *   exact arithmetic: in both, the search directions are
 *   @f$M@f$-images of residuals and the recurrences reduce to the one
 *   preconditioned algorithm (for PCG, @f$q = M p@f$ in the right form
 *   turns its update into @f$x \mathrel{+}= \alpha q@f$,
 *   @f$r \mathrel{-}= \alpha A q@f$, @f$q = M r + \beta q@f$, the left
 *   form). Both sides therefore run that algorithm: PCG with
 *   @f$z = M r@f$, and MINRES and SYMMLQ on the preconditioned Lanczos
 *   process (as Paige and Saunders, 1975), whose estimates are in the norm
 *   @f$\sqrt{r^T M r}@f$.
 *
 * **Cycles and true-residual acceptance.** A solve runs in cycles. A
 * cycle starts from the current @f$x@f$ and its true residual
 * @f$r_0@f$, @f$\|r_0\|_2 > \theta@f$, and runs its method from zero
 * correction. It ends when the method's own residual measure @f$\rho_k@f$
 * (below) has fallen to @f$\rho_k \le (\theta / \|r_0\|_2)\,\rho_0@f$ (the
 * relative reduction the true residual needs), at a breakdown, when the
 * iteration limit is reached, or for GMRES and flexible GMRES after
 * @f$m@f$ Arnoldi steps (a restart). Then @f$x@f$ gains the cycle's
 * correction and the true residual is recomputed: when it meets
 * @f$\theta@f$ the solve has converged; otherwise a new cycle starts from
 * it (so a recursive residual that drifted from the true one is replaced
 * by the true one), unless it ended at a breakdown, the limit, or with a
 * true residual no smaller than at the start of the cycle (stagnation).
 * The residual measures @f$\rho_k@f$ are:
 * - PCG: @f$\|r_k\|_2@f$ of the recursive residual;
 * - MINRES: the norm @f$\bar\phi_k@f$ of the preconditioned residual
 *   estimate, @f$\sqrt{r_k^T M r_k}@f$ in exact arithmetic;
 * - SYMMLQ: the same norm of the residual of the conjugate-gradient point,
 *   @f$\beta_{k+1} |\xi_k|@f$; a cycle that meets its target or ends
 *   the Lanczos process (@f$\beta_{k+1} = 0@f$) ends at that point (the
 *   transfer of Paige and Saunders), and one that ends at the iteration
 *   limit or a breakdown at the SYMMLQ point;
 * - GMRES and flexible GMRES: the least-squares residual @f$|g_{k+1}|@f$
 *   of the Hessenberg problem;
 * - BiCGSTAB, BiCGSTAB(l) and CGS: the Euclidean norm of the recursive
 *   residual @f$s = M_L r@f$ (BiCGSTAB also after its half step);
 * - TFQMR: the bound @f$\tau_{k}\sqrt{k + 1}@f$ of the quasi-residual.
 *
 * **Iterations.** KrylovReport::iterations counts, summed over the
 * cycles: one per application of @f$A@f$ inside a cycle for PCG, MINRES,
 * SYMMLQ, GMRES and flexible GMRES; one per half step of TFQMR (which
 * applies @f$A@f$ once at the start of a cycle and once after each half
 * step that does not end it); one
 * per step of BiCGSTAB (two applications, or one when it ends at its half
 * step) and of CGS (two applications); one per outer step of BiCGSTAB(l)
 * (its @f$l@f$ BiCG steps and the minimal-residual part, @f$2l@f$
 * applications). A cycle never starts a new iteration once
 * KrylovOptions::max_iterations have been taken. KrylovReport also counts
 * every application of @f$A@f$ (the true residuals included) and of the
 * preconditioners.
 *
 * **Outcomes.** SolveKrylov() returns OK exactly when the true residual
 * met @f$\theta@f$ (KrylovOutcome::kConverged, also at once for
 * @f$\|r_0\|_2 \le \theta@f$, @f$n = 0@f$ included). Otherwise it returns
 * ErrorCode::kNumerical with KrylovReport::outcome
 * - KrylovOutcome::kIterationLimit: the limit was reached;
 * - KrylovOutcome::kBreakdown: a quantity the method divides by vanished,
 *   or one was not finite; KrylovReport::breakdown names which (a
 *   breakdown after which the true residual meets @f$\theta@f$ is
 *   reported as convergence);
 * - KrylovOutcome::kStagnation: a cycle ended without making the true
 *   residual smaller.
 * In each of these cases @f$x@f$ holds the last iterate (the start plus the
 * corrections of the cycles), and KrylovReport::residual_norm is the norm
 * of its true residual. A failure of an operator (its Status) or of an
 * allocation or the device is returned unchanged; @f$x@f$ and the report
 * are then unspecified.
 *
 * **Breakdowns** (KrylovBreakdown), each an exact test on the computed
 * value:
 * - kNotPositiveDefinite: PCG found @f$p^T A p \le 0@f$;
 * - kPreconditionerNotPositiveDefinite: PCG found @f$r^T M r \le 0@f$
 *   for @f$r \ne 0@f$, or MINRES or SYMMLQ @f$r_0^T M r_0 \le 0@f$ at
 *   the start of a cycle or @f$r^T M r < 0@f$ later;
 * - kBiorthogonality: @f$\hat r^T r = 0@f$ in BiCGSTAB, BiCGSTAB(l), CGS
 *   or TFQMR (the shadow residual @f$\hat r@f$ is the first
 *   @f$M_L r_0@f$ of the cycle);
 * - kPivot: @f$\hat r^T v = 0@f$ for the new direction @f$v = B p@f$ in
 *   the same methods;
 * - kStabilisation: the minimal-residual step of BiCGSTAB has
 *   @f$t^T s = 0@f$ or @f$t^T t = 0@f$ (@f$\omega = 0@f$), or that of
 *   BiCGSTAB(l) a vanishing @f$\sigma_j = r_j^T r_j@f$ or
 *   @f$\omega = \gamma_l = 0@f$;
 * - kSingular: GMRES or flexible GMRES met a zero diagonal of the
 *   triangular factor (a singular Hessenberg problem), MINRES a zero
 *   @f$\gamma_k@f$, SYMMLQ a singular @f$T_k@f$ with @f$\beta_{k+1} = 0@f$,
 *   or a non-symmetric method a zero @f$M_L r_0@f$ for @f$r_0 \ne 0@f$;
 * - kNotFinite: a scalar the method formed (an inner product, a norm or a
 *   coefficient) or a true-residual norm is not finite.
 * A Lanczos or Arnoldi vector of norm 0 (@f$\beta_{k+1} = 0@f$ or
 * @f$h_{k+1,k} = 0@f$, an invariant subspace) is not a breakdown: the
 * cycle ends there and its correction is judged by the true residual.
 *
 * **Checks.** Before any work, changing neither @f$x@f$ nor the report and
 * calling no operator, SolveKrylov() refuses:
 * - with ErrorCode::kInvalidArgument a KrylovMethod or a
 *   KrylovResidualNorm outside its enumerators; a tolerance negative or outside
 * the numeric domain (finite and zero or of magnitude in @f$[2^{-500},
 * 2^{500}]@f$, in double); a negative KrylovOptions::max_iterations; a restart
 * outside 1 to kMaxKrylovRestart for GMRES and flexible GMRES; an @f$l@f$
 *   outside 1 to kMaxBicgstabL for BiCGSTAB(l); two preconditioners for
 *   PCG, MINRES or SYMMLQ; @f$x@f$ and @f$b@f$ whose memory spans overlap;
 *   an @f$x@f$ whose span overlaps memory @f$A@f$ or a preconditioner
 *   reads (LinearOperator::SharesMemoryWith()); and an @f$x@f$ whose span
 *   overlaps the KrylovReport;
 * - with ErrorCode::kShape an @f$A@f$ or a preconditioner that is not
 *   square of order @f$n@f$, and @f$b@f$ or @f$x@f$ of another extent;
 * - with ErrorCode::kMemoryAccess @f$b@f$, @f$x@f$ or a preconditioner in
 *   another space than @f$A@f$, and KrylovResidualNorm::kScaled for an
 *   @f$A@f$ that is not in host memory.
 *
 * **Numeric domain.** The tolerances are scalar parameters and are
 * checked as above. The elements of @f$b@f$, @f$x@f$ and of the operators
 * are a precondition and are not scanned: outside the domain the result is
 * unspecified but memory-safe. No intermediate is scaled: where one
 * overflows or underflows (an inner product of large vectors, for
 * instance) the result is unspecified but memory-safe, and a non-finite
 * scalar is reported as KrylovBreakdown::kNotFinite.
 *
 * **Arithmetic and spaces.** Vectors are of the operator's scalar type
 * `T` (`float` or `double`) in the operator's space; inner products and
 * norms are summed in `double` (ParallelReduce(), whose order of
 * additions on the device is unspecified, so device and host iterates
 * differ by rounding), and every scalar coefficient is formed in `double`
 * and rounded to `T` where it scales a vector. The small dense problems
 * (Hessenberg matrices, rotations, the minimal-residual coefficients of
 * BiCGSTAB(l)) are solved on the host. Temporaries are allocated per call:
 * @f$O(m n)@f$ elements for GMRES(m) (twice for flexible GMRES),
 * @f$O(l n)@f$ for BiCGSTAB(l) and a fixed number of vectors otherwise.
 * Device work goes through ParallelFor() and ParallelReduce(), so a device
 * solve needs this header compiled by the device compiler, and a program
 * must not link translation units of both kinds that instantiate
 * SolveKrylov() (see linear_operator.h); compiled otherwise, device work
 * returns ErrorCode::kUnavailable.
 *
 * **Accuracy.** Convergence is reported only on the recomputed true
 * residual, whose evaluation rounds as Apply() rounds it; the solution's
 * error is then bounded by @f$\|A^{-1}\|_2\|r\|_2@f$ for the exact
 * residual @f$r@f$ of the returned @f$x@f$. Nothing is claimed about the
 * number of iterations.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_KRYLOV_H_
#define IMCE_KERNELS_ALGEBRA_KRYLOV_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"
#include "imce/kernels/algebra/linear_operator.h"

namespace imce {

/**
 * @brief The Krylov methods of SolveKrylov().
 * @ingroup imce_kernels
 */
enum class KrylovMethod : std::uint8_t {
  /// Preconditioned conjugate gradients (symmetric positive definite
  /// @f$A@f$ and @f$M@f$).
  kPcg,
  /// MINRES (symmetric @f$A@f$, symmetric positive definite @f$M@f$).
  kMinres,
  /// SYMMLQ (symmetric @f$A@f$, symmetric positive definite @f$M@f$).
  kSymmlq,
  /// Restarted GMRES(m) with modified Gram-Schmidt Arnoldi.
  kGmres,
  /// Flexible GMRES(m): a right preconditioner that may vary.
  kFlexibleGmres,
  /// BiCGSTAB (van der Vorst).
  kBicgstab,
  /// BiCGSTAB(l) (Sleijpen and Fokkema).
  kBicgstabL,
  /// Conjugate gradients squared (Sonneveld).
  kCgs,
  /// Transpose-free QMR (Freund).
  kTfqmr,
};

/**
 * @brief How a solve ended.
 * @ingroup imce_kernels
 */
enum class KrylovOutcome : std::uint8_t {
  /// No solve has written the report.
  kNotRun,
  /// The true residual met the threshold.
  kConverged,
  /// KrylovOptions::max_iterations were taken.
  kIterationLimit,
  /// The method broke down (KrylovReport::breakdown).
  kBreakdown,
  /// A cycle did not make the true residual smaller.
  kStagnation,
};

/**
 * @brief What broke down (see the file).
 * @ingroup imce_kernels
 */
enum class KrylovBreakdown : std::uint8_t {
  /// No breakdown.
  kNone,
  /// PCG: @f$p^T A p \le 0@f$.
  kNotPositiveDefinite,
  /// PCG: @f$r^T M r \le 0@f$; MINRES, SYMMLQ: @f$r^T M r < 0@f$.
  kPreconditionerNotPositiveDefinite,
  /// @f$\hat r^T r = 0@f$.
  kBiorthogonality,
  /// @f$\hat r^T v = 0@f$.
  kPivot,
  /// A vanishing minimal-residual step of BiCGSTAB or BiCGSTAB(l).
  kStabilisation,
  /// A singular projected problem, or @f$M_L r_0 = 0@f$.
  kSingular,
  /// A scalar or a residual norm that is not finite.
  kNotFinite,
};

/**
 * @brief The norm in which SolveKrylov() measures @f$b@f$ and the true
 *   residual for its criterion (see the file).
 * @ingroup imce_kernels
 */
enum class KrylovResidualNorm : std::uint8_t {
  /// @f$\sqrt{\sum_j r_j^2}@f$, the squares summed in `double`
  /// (ParallelReduce()).
  kEuclidean,
  /// @f$m \sqrt{\sum_j (r_j/m)^2}@f$ with @f$m = \max_j |r_j|@f$ (0 for
  /// @f$m = 0@f$, NaN when an element is not finite), in `double`, the
  /// terms added in index order: the evaluation of the stage residual of
  /// kernels.time.semidiscrete (`Residual()` of imex.h), so that a solve
  /// accepts exactly where that stage accepts. Host memory only.
  kScaled,
};

/// @brief The largest restart length of GMRES and flexible GMRES.
/// @ingroup imce_kernels
inline constexpr std::int64_t kMaxKrylovRestart = 4096;

/// @brief The largest @f$l@f$ of BiCGSTAB(l).
/// @ingroup imce_kernels
inline constexpr std::int64_t kMaxBicgstabL = 16;

/**
 * @brief The options of SolveKrylov().
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct KrylovOptions {
  /// The method.
  KrylovMethod method = KrylovMethod::kGmres;
  /// The left preconditioner @f$M_L \approx A^{-1}@f$, or null; not owned.
  const LinearOperator<T>* left = nullptr;
  /// The right preconditioner @f$M_R \approx A^{-1}@f$, or null; not
  /// owned.
  const LinearOperator<T>* right = nullptr;
  /// @f$\tau_r@f$: the threshold is at least @f$\tau_r \|b\|_2@f$.
  double relative_tolerance = 1e-8;
  /// @f$\tau_a@f$: the threshold is at least @f$\tau_a@f$.
  double absolute_tolerance = 0.0;
  /// The norm of @f$b@f$ and of the true residual in the criterion.
  KrylovResidualNorm residual_norm = KrylovResidualNorm::kEuclidean;
  /// The most iterations, summed over the cycles; 0 only judges the start.
  std::int64_t max_iterations = 1000;
  /// The restart length @f$m@f$ of GMRES and flexible GMRES.
  std::int64_t restart = 30;
  /// The @f$l@f$ of BiCGSTAB(l).
  std::int64_t l = 2;
};

/**
 * @brief What SolveKrylov() did; written only after its checks.
 * @ingroup imce_kernels
 */
struct KrylovReport {
  /// How the solve ended.
  KrylovOutcome outcome = KrylovOutcome::kNotRun;
  /// What broke down, for KrylovOutcome::kBreakdown.
  KrylovBreakdown breakdown = KrylovBreakdown::kNone;
  /// Iterations, summed over the cycles (see the file).
  std::int64_t iterations = 0;
  /// Cycles started.
  std::int64_t cycles = 0;
  /// Applications of @f$A@f$, the true residuals included.
  std::int64_t operator_applications = 0;
  /// Applications of the preconditioners.
  std::int64_t preconditioner_applications = 0;
  /// @f$\theta = \max(\tau_a, \tau_r \|b\|_2)@f$.
  double threshold = std::numeric_limits<double>::quiet_NaN();
  /// @f$\|b - A x_0\|_2@f$ at the start.
  double initial_residual_norm = std::numeric_limits<double>::quiet_NaN();
  /// @f$\|b - A x\|_2@f$ of the returned @f$x@f$, recomputed.
  double residual_norm = std::numeric_limits<double>::quiet_NaN();
};

namespace internal_krylov {

/**
 * @brief How a cycle ended.
 * @ingroup imce_kernels
 */
enum class Ended : std::uint8_t {
  /// The residual measure met the cycle's target.
  kTarget,
  /// GMRES took its @f$m@f$ steps.
  kRestart,
  /// The iteration limit was reached.
  kLimit,
  /// A breakdown (Cycle::breakdown).
  kBreakdown,
};

/**
 * @brief The end of a cycle.
 * @ingroup imce_kernels
 */
struct Cycle {
  /// How it ended.
  Ended ended = Ended::kTarget;
  /// What broke down, for Ended::kBreakdown.
  KrylovBreakdown breakdown = KrylovBreakdown::kNone;
};

/**
 * @brief Whether a scalar is finite.
 * @param[in] value The scalar.
 * @return `true` when finite.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool Finite(double value) noexcept {
  return std::isfinite(value);
}

/**
 * @brief The state shared by the methods of one solve.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct Context {
  /// @f$A@f$.
  const LinearOperator<T>* a = nullptr;
  /// @f$M_L@f$, or null.
  const LinearOperator<T>* left = nullptr;
  /// @f$M_R@f$, or null.
  const LinearOperator<T>* right = nullptr;
  /// The space of every vector.
  MemorySpace space = MemorySpace::kHost;
  /// @f$n@f$.
  index_t n = 0;
  /// The iteration limit.
  std::int64_t max_iterations = 0;
  /// The restart length @f$m \le n@f$ of GMRES, or @f$l@f$.
  index_t parameter = 0;
  /// The report, whose counters grow.
  KrylovReport* report = nullptr;
  /// The norm of the criterion.
  KrylovResidualNorm norm = KrylovResidualNorm::kEuclidean;

  /**
   * @brief Whether the iteration limit is reached.
   * @return `true` when no iteration may start.
   * @ingroup imce_kernels
   */
  [[nodiscard]] bool AtLimit() const noexcept {
    return report->iterations >= max_iterations;
  }

  /**
   * @brief Starts an iteration when the limit allows it.
   * @return `true` when one was started (and counted).
   * @ingroup imce_kernels
   */
  [[nodiscard]] bool Iterate() const noexcept {
    if (AtLimit()) {
      return false;
    }
    ++report->iterations;
    return true;
  }
};

/**
 * @brief A vector of @f$n@f$ elements in `space`.
 * @tparam T An OperatorScalar.
 * @param[in] space The space.
 * @param[in] n The extent.
 * @return The array, or the failure of the allocation.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Array<T, 1>> Vector(MemorySpace space,
                                         index_t n) noexcept {
  return internal_linear_operator::Temporary<T>(space, n);
}

/**
 * @brief The number of scratch vectors of a solve.
 * @ingroup imce_kernels
 */
inline constexpr int kScratch = 12;

/**
 * @brief The vectors of one solve.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct Work {
  /// The true residual.
  Array<T, 1> r;
  /// The correction of a cycle.
  Array<T, 1> e;
  /// Scratch vectors; 3 and 4 are the scratch of Ops::B().
  Array<T, 1> v[kScratch];
  /// The Krylov basis of GMRES or the vectors of BiCGSTAB(l).
  Array<T, 1> basis;
  /// The preconditioned vectors of flexible GMRES.
  Array<T, 1> flexible;
  /// Host memory of the small dense problems.
  Array<double, 1> host;

  /**
   * @brief Scratch vector `k`.
   * @param[in] k The index, below kScratch.
   * @return Its view.
   * @ingroup imce_kernels
   */
  [[nodiscard]] ArrayView<T, 1> s(int k) const noexcept { return v[k].view(); }

  /**
   * @brief Column `j` of `block`, stored as columns of @f$n@f$ elements.
   * @param[in] block `basis` or `flexible`.
   * @param[in] n @f$n@f$.
   * @param[in] j The column, inside the block.
   * @return Its view.
   * @ingroup imce_kernels
   */
  [[nodiscard]] static ArrayView<T, 1> Column(const Array<T, 1>& block,
                                              index_t n, index_t j) noexcept {
    const index_t offset[1] = {j * n};
    Result<Extents<1>> extents = MakeExtents(n);
    if (!extents.ok()) {
      return ArrayView<T, 1>();
    }
    Result<ArrayView<T, 1>> column =
        Subview(block.view(), std::span<const index_t, 1>(offset), *extents);
    return column.ok() ? *column : ArrayView<T, 1>();
  }
};

/**
 * @brief The vector operations of a cycle with a sticky outcome: after the
 *   first failure (a Status) or breakdown, every operation does nothing
 *   (and a scalar reads 0) until Finishing() lets the vector operations
 *   that form the correction run again after a breakdown; End() reports
 *   the first. A scalar that is not finite is the breakdown
 *   KrylovBreakdown::kNotFinite.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class Ops {
 public:
  /**
   * @brief Operations in the context's space.
   * @param[in] c The context.
   * @param[in] w The vectors (scratch 3 and 4 for B()).
   * @ingroup imce_kernels
   */
  Ops(const Context<T>& c, const Work<T>& w) noexcept : c_(&c), w_(&w) {}

  /**
   * @brief Whether a failure or a breakdown has occurred.
   * @return `true` when one has.
   * @ingroup imce_kernels
   */
  [[nodiscard]] bool bad() const noexcept {
    return !status_.ok() || broke_ != KrylovBreakdown::kNone;
  }

  /**
   * @brief Records a breakdown, unless one or a failure came first.
   * @param[in] what The breakdown.
   * @ingroup imce_kernels
   */
  void Break(KrylovBreakdown what) noexcept {
    if (!bad()) {
      broke_ = what;
    }
  }

  /**
   * @brief Checks a scalar: not finite is KrylovBreakdown::kNotFinite.
   * @param[in] value The scalar.
   * @return `value`.
   * @ingroup imce_kernels
   */
  [[nodiscard]] double Check(double value) noexcept {
    if (!Finite(value)) {
      Break(KrylovBreakdown::kNotFinite);
    }
    return value;
  }

  /**
   * @brief Lets the vector operations run again after a breakdown (not
   *   after a failure), to form the correction.
   * @ingroup imce_kernels
   */
  void Finishing() noexcept { finishing_ = true; }

  /**
   * @brief @f$y \leftarrow \alpha x + \beta y@f$, without reading @f$y@f$
   *   for @f$\beta = 0@f$; the coefficients are rounded to `T`.
   * @param[in] alpha @f$\alpha@f$.
   * @param[in] x @f$x@f$.
   * @param[in] beta @f$\beta@f$.
   * @param[in,out] y @f$y@f$, of the extent of @f$x@f$.
   * @ingroup imce_kernels
   */
  void Update(double alpha, ReadOnlyArrayView<T, 1> x, double beta,
              ArrayView<T, 1> y) noexcept {
    if (Skip()) {
      return;
    }
    const T a = static_cast<T>(alpha);
    const T b = static_cast<T>(beta);
    Fail(internal_linear_operator::Finish(
        ParallelFor(c_->space, y.extent(0), {y.elements()},
                    [=] IMCE_HOST_DEVICE(index_t i) {
                      const T scaled = b == T{0} ? T{0} : b * y(i);
                      y(i) = (a * x(i)) + scaled;
                    }),
        c_->space));
  }

  /**
   * @brief @f$y \leftarrow x@f$.
   * @param[in] x @f$x@f$.
   * @param[out] y @f$y@f$.
   * @ingroup imce_kernels
   */
  void Assign(ReadOnlyArrayView<T, 1> x, ArrayView<T, 1> y) noexcept {
    Update(1.0, x, 0.0, y);
  }

  /**
   * @brief @f$y \leftarrow 0@f$.
   * @param[out] y @f$y@f$.
   * @ingroup imce_kernels
   */
  void Zero(ArrayView<T, 1> y) noexcept {
    if (Skip()) {
      return;
    }
    Fail(internal_linear_operator::Finish(
        ParallelFor(c_->space, y.extent(0), {y.elements()},
                    [=] IMCE_HOST_DEVICE(index_t i) { y(i) = T{0}; }),
        c_->space));
  }

  /**
   * @brief The inner product @f$x^T y@f$, summed in `double`.
   * @param[in] x @f$x@f$.
   * @param[in] y @f$y@f$.
   * @return The sum, checked; 0 after a failure or breakdown.
   * @ingroup imce_kernels
   */
  [[nodiscard]] double Dot(ReadOnlyArrayView<T, 1> x,
                           ReadOnlyArrayView<T, 1> y) noexcept {
    if (bad()) {
      return 0.0;
    }
    Result<double> sum = ParallelReduce(
        c_->space, x.extent(0), {}, [=] IMCE_HOST_DEVICE(index_t i) -> double {
          return static_cast<double>(x(i)) * static_cast<double>(y(i));
        });
    if (!sum.ok()) {
      Fail(sum.status());
      return 0.0;
    }
    return Check(*sum);
  }

  /**
   * @brief The Euclidean norm @f$\sqrt{x^T x}@f$.
   * @param[in] x @f$x@f$.
   * @return The norm, checked; 0 after a failure or breakdown.
   * @ingroup imce_kernels
   */
  [[nodiscard]] double Norm(ReadOnlyArrayView<T, 1> x) noexcept {
    return std::sqrt(Dot(x, x));
  }

  /**
   * @brief @f$w = A v@f$, counted.
   * @param[in] v @f$v@f$.
   * @param[out] w @f$w@f$, distinct from @f$v@f$.
   * @ingroup imce_kernels
   */
  void A(ReadOnlyArrayView<T, 1> v, ArrayView<T, 1> w) noexcept {
    if (Skip()) {
      return;
    }
    ++c_->report->operator_applications;
    Fail(c_->a->Apply(Transpose::kNo, T{1}, v, T{0}, w));
  }

  /**
   * @brief @f$w = M v@f$ (counted), or @f$w = v@f$ when `m` is null.
   * @param[in] m @f$M@f$, or null.
   * @param[in] v @f$v@f$.
   * @param[out] w @f$w@f$, distinct from @f$v@f$.
   * @ingroup imce_kernels
   */
  void M(const LinearOperator<T>* m, ReadOnlyArrayView<T, 1> v,
         ArrayView<T, 1> w) noexcept {
    if (m == nullptr) {
      Assign(v, w);
      return;
    }
    if (Skip()) {
      return;
    }
    ++c_->report->preconditioner_applications;
    Fail(m->Apply(Transpose::kNo, T{1}, v, T{0}, w));
  }

  /**
   * @brief The preconditioned operator @f$w = M_L A M_R v@f$ (each
   *   preconditioner left out when null), with scratch vectors 3 and 4.
   * @param[in] v @f$v@f$, not scratch 3 or 4.
   * @param[out] w @f$w@f$, distinct from @f$v@f$ and the scratch.
   * @ingroup imce_kernels
   */
  void B(ReadOnlyArrayView<T, 1> v, ArrayView<T, 1> w) noexcept {
    ReadOnlyArrayView<T, 1> in = v;
    if (c_->right != nullptr) {
      M(c_->right, v, w_->s(3));
      in = w_->s(3);
    }
    if (c_->left == nullptr) {
      A(in, w);
      return;
    }
    A(in, w_->s(4));
    M(c_->left, w_->s(4), w);
  }

  /**
   * @brief The end of the cycle: the first failure, else the first
   *   breakdown, else `ended`.
   * @param[in] ended How it ended otherwise.
   * @return The cycle, or the failure.
   * @ingroup imce_kernels
   */
  [[nodiscard]] Result<Cycle> End(Ended ended) const noexcept {
    if (!status_.ok()) {
      return status_;
    }
    if (broke_ != KrylovBreakdown::kNone) {
      return Cycle{Ended::kBreakdown, broke_};
    }
    return Cycle{ended, KrylovBreakdown::kNone};
  }

 private:
  [[nodiscard]] bool Skip() const noexcept {
    return !status_.ok() || (broke_ != KrylovBreakdown::kNone && !finishing_);
  }

  void Fail(const Status& status) noexcept {
    if (status_.ok() && !status.ok()) {
      status_ = status;
    }
  }

  const Context<T>* c_;
  const Work<T>* w_;
  Status status_ = Status::Ok();
  KrylovBreakdown broke_ = KrylovBreakdown::kNone;
  bool finishing_ = false;
};

/**
 * @brief PCG: one cycle from @f$r_0@f$ (in `w.r`) with target
 *   @f$\eta \|r_0\|_2@f$ on the recursive residual; the correction goes to
 *   `w.e`.
 * @tparam T An OperatorScalar.
 * @param[in] c The context.
 * @param[in] w The vectors.
 * @param[in] eta @f$\eta = \theta / \|r_0\|_2@f$.
 * @return How it ended, or a failure.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Cycle> Pcg(const Context<T>& c, const Work<T>& w,
                                double eta) noexcept {
  Ops<T> o(c, w);
  const LinearOperator<T>* m = c.left != nullptr ? c.left : c.right;
  const ArrayView<T, 1> r = w.s(0);
  const ArrayView<T, 1> z = w.s(1);
  const ArrayView<T, 1> p = w.s(2);
  const ArrayView<T, 1> q = w.s(5);
  o.Assign(w.r.view(), r);
  o.M(m, r, z);
  o.Assign(z, p);
  const double target = eta * o.Norm(r);
  double g = o.Dot(r, z);
  if (!(g > 0.0)) {
    o.Break(KrylovBreakdown::kPreconditionerNotPositiveDefinite);
  }
  while (!o.bad() && c.Iterate()) {
    o.A(p, q);
    const double delta = o.Dot(p, q);
    if (!(delta > 0.0)) {
      o.Break(KrylovBreakdown::kNotPositiveDefinite);
    }
    const double alpha = o.bad() ? 0.0 : o.Check(g / delta);
    o.Update(alpha, p, 1.0, w.e.view());
    o.Update(-alpha, q, 1.0, r);
    const double rho = o.Norm(r);
    if (!o.bad() && rho <= target) {
      return o.End(Ended::kTarget);
    }
    o.M(m, r, z);
    const double next = o.Dot(r, z);
    if (!(next > 0.0)) {
      o.Break(KrylovBreakdown::kPreconditionerNotPositiveDefinite);
    }
    const double beta = o.bad() ? 0.0 : o.Check(next / g);
    g = next;
    o.Update(1.0, z, beta, p);
  }
  return o.End(Ended::kLimit);
}

/**
 * @brief The preconditioned Lanczos process of MINRES and SYMMLQ (as in
 *   Paige and Saunders): from @f$r_1@f$, @f$r_2@f$ and @f$y = M r_2@f$
 *   with @f$\beta = \sqrt{r_2^T y}@f$, a step forms @f$v = y/\beta@f$,
 *   @f$\alpha = v^T A v@f$ and the next @f$r_1, r_2, y, \beta@f$; a
 *   negative @f$r_2^T y@f$ is
 *   KrylovBreakdown::kPreconditionerNotPositiveDefinite.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct Lanczos {
  /// The operations.
  Ops<T>* o = nullptr;
  /// The preconditioner, or null.
  const LinearOperator<T>* m = nullptr;
  /// The previous residual-space vector.
  ArrayView<T, 1> r1;
  /// The current residual-space vector.
  ArrayView<T, 1> r2;
  /// @f$y = M r_2@f$.
  ArrayView<T, 1> y;
  /// The Lanczos vector @f$v_k@f$ (solution space).
  ArrayView<T, 1> v;
  /// The previous @f$\beta@f$ (0 before the first step).
  double old_beta = 0.0;
  /// The current @f$\beta@f$.
  double beta = 0.0;
  /// The last @f$\alpha@f$.
  double alpha = 0.0;

  /**
   * @brief Sets @f$\beta@f$ from @f$r_2^T y@f$.
   * @ingroup imce_kernels
   */
  void SetBeta() noexcept {
    const double b2 = o->Dot(r2, y);
    if (b2 < 0.0) {
      o->Break(KrylovBreakdown::kPreconditionerNotPositiveDefinite);
    }
    beta = b2 > 0.0 ? std::sqrt(b2) : 0.0;
  }

  /**
   * @brief Starts from @f$r_0@f$.
   * @param[in] r0 @f$r_0@f$.
   * @return @f$\beta_1 = \sqrt{r_0^T M r_0}@f$.
   * @ingroup imce_kernels
   */
  [[nodiscard]] double Start(ReadOnlyArrayView<T, 1> r0) noexcept {
    o->Assign(r0, r1);
    o->Assign(r0, r2);
    o->M(m, r0, y);
    SetBeta();
    old_beta = 0.0;
    return beta;
  }

  /**
   * @brief One step: @f$v_k@f$, @f$\alpha_k@f$ and @f$\beta_{k+1}@f$
   *   (`beta`, with @f$\beta_k@f$ in `old_beta`); needs @f$\beta > 0@f$.
   * @ingroup imce_kernels
   */
  void Step() noexcept {
    o->Update(1.0 / beta, y, 0.0, v);
    o->A(v, y);
    if (old_beta > 0.0) {
      o->Update(-(beta / old_beta), r1, 1.0, y);
    }
    alpha = o->Dot(v, y);
    o->Update(-(alpha / beta), r2, 1.0, y);
    o->Assign(r2, r1);
    o->Assign(y, r2);
    o->M(m, r2, y);
    old_beta = beta;
    SetBeta();
  }
};

/**
 * @brief The rotations of the tridiagonal @f$T_k@f$ shared by MINRES and
 *   SYMMLQ: Givens rotations @f$G_k@f$ with @f$c_0 = -1@f$, @f$s_0 = 0@f$,
 *   for row @f$k@f$ the entries @f$\varepsilon_k, \delta_k@f$ and
 *   @f$\bar\gamma_k@f$ after @f$G_{k-1}@f$, and @f$\gamma_k =
 *   \sqrt{\bar\gamma_k^2 + \beta_{k+1}^2}@f$.
 * @ingroup imce_kernels
 */
struct Rotations {
  /// @f$c_{k-1}@f$.
  double cs = -1.0;
  /// @f$s_{k-1}@f$.
  double sn = 0.0;
  /// The entry @f$(k, k-1)@f$ before @f$G_{k-1}@f$.
  double dbar = 0.0;
  /// @f$\varepsilon_{k+1}@f$ (after Next()).
  double epsln = 0.0;
  /// @f$\varepsilon_k@f$ (after Next()).
  double oldeps = 0.0;
  /// @f$\delta_k@f$ (after Next()).
  double delta = 0.0;
  /// @f$\bar\gamma_k@f$ (after Next()).
  double gbar = 0.0;

  /**
   * @brief Applies @f$G_{k-1}@f$ to rows @f$k@f$ and @f$k + 1@f$.
   * @param[in] alpha @f$\alpha_k@f$.
   * @param[in] beta @f$\beta_{k+1}@f$.
   * @ingroup imce_kernels
   */
  void Next(double alpha, double beta) noexcept {
    oldeps = epsln;
    delta = (cs * dbar) + (sn * alpha);
    gbar = (sn * dbar) - (cs * alpha);
    epsln = sn * beta;
    dbar = -cs * beta;
  }
};

/**
 * @brief MINRES: one cycle from @f$r_0@f$ (in `w.r`) with target
 *   @f$\eta \beta_1@f$ on @f$\bar\phi_k@f$; the correction goes to `w.e`.
 * @tparam T An OperatorScalar.
 * @param[in] c The context.
 * @param[in] w The vectors.
 * @param[in] eta @f$\eta@f$.
 * @return How it ended, or a failure.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Cycle> Minres(const Context<T>& c, const Work<T>& w,
                                   double eta) noexcept {
  Ops<T> o(c, w);
  Lanczos<T> lz{
      &o, c.left != nullptr ? c.left : c.right, w.s(0), w.s(1), w.s(2), w.s(5)};
  const ArrayView<T, 1> w1 = w.s(6);
  const ArrayView<T, 1> w2 = w.s(7);
  const ArrayView<T, 1> wk = w.s(8);
  const double beta1 = lz.Start(w.r.view());
  if (!(beta1 > 0.0)) {
    o.Break(KrylovBreakdown::kPreconditionerNotPositiveDefinite);
  }
  o.Zero(w2);
  o.Zero(wk);
  const double target = eta * beta1;
  Rotations g;
  double phibar = beta1;
  while (!o.bad() && c.Iterate()) {
    lz.Step();
    g.Next(lz.alpha, lz.beta);
    const double gamma = o.Check(std::hypot(g.gbar, lz.beta));
    if (!(gamma > 0.0)) {
      o.Break(KrylovBreakdown::kSingular);
    }
    if (o.bad()) {
      break;
    }
    g.cs = g.gbar / gamma;
    g.sn = lz.beta / gamma;
    const double phi = g.cs * phibar;
    phibar = g.sn * phibar;
    // w2 = w_{k-2} and wk = w_{k-1} on entry: shift them to w1 and w2 and
    // form w_k = (v_k - eps_k w_{k-2} - delta_k w_{k-1}) / gamma_k in wk.
    o.Assign(w2, w1);
    o.Assign(wk, w2);
    o.Update(1.0 / gamma, lz.v, 0.0, wk);
    o.Update(-g.oldeps / gamma, w1, 1.0, wk);
    o.Update(-g.delta / gamma, w2, 1.0, wk);
    o.Update(phi, wk, 1.0, w.e.view());
    if (!o.bad() &&
        (std::fabs(o.Check(phibar)) <= target || !(lz.beta > 0.0))) {
      return o.End(Ended::kTarget);
    }
  }
  return o.End(Ended::kLimit);
}

/**
 * @brief SYMMLQ: one cycle from @f$r_0@f$ (in `w.r`) with target
 *   @f$\eta \beta_1@f$ on the residual norm @f$\beta_{k+1} |s_{k-1}
 *   z_{k-1} - c_{k-1} \bar z_k|@f$ of the conjugate-gradient point; the
 *   correction (that point, or the SYMMLQ point at the limit) goes to
 *   `w.e`.
 * @tparam T An OperatorScalar.
 * @param[in] c The context.
 * @param[in] w The vectors.
 * @param[in] eta @f$\eta@f$.
 * @return How it ended, or a failure.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Cycle> Symmlq(const Context<T>& c, const Work<T>& w,
                                   double eta) noexcept {
  Ops<T> o(c, w);
  Lanczos<T> lz{
      &o, c.left != nullptr ? c.left : c.right, w.s(0), w.s(1), w.s(2), w.s(5)};
  const ArrayView<T, 1> wbar = w.s(6);
  const ArrayView<T, 1> vnext = w.s(7);
  const ArrayView<T, 1> e = w.e.view();
  const double beta1 = lz.Start(w.r.view());
  if (!(beta1 > 0.0)) {
    o.Break(KrylovBreakdown::kPreconditionerNotPositiveDefinite);
  }
  const double target = eta * beta1;
  Rotations g;
  double z1 = 0.0;  // z_{k-1}
  double z2 = 0.0;  // z_{k-2}
  bool first = true;
  while (!o.bad() && c.Iterate()) {
    lz.Step();
    if (first) {
      o.Assign(lz.v, wbar);  // the first column of V Q^T
    }
    g.Next(lz.alpha, lz.beta);
    const double numerator =
        o.Check((first ? beta1 : 0.0) - (g.delta * z1) - (g.oldeps * z2));
    first = false;
    if (o.bad()) {
      break;
    }
    if (g.gbar != 0.0) {
      const double zbar = o.Check(numerator / g.gbar);
      const double rho =
          o.Check(lz.beta * std::fabs((g.sn * z1) - (g.cs * zbar)));
      if (!o.bad() && (rho <= target || !(lz.beta > 0.0))) {
        o.Update(zbar, wbar, 1.0, e);  // the conjugate-gradient point
        return o.End(Ended::kTarget);
      }
    } else if (!(lz.beta > 0.0)) {
      o.Break(KrylovBreakdown::kSingular);
    }
    // beta_{k+1} > 0: G_k, z_k and x^L_k = x^L_{k-1} + z_k w_k with
    // w_k = c_k wbar_k + s_k v_{k+1}, wbar_{k+1} = s_k wbar_k - c_k v_{k+1}.
    const double gamma = o.Check(std::hypot(g.gbar, lz.beta));
    if (o.bad()) {
      break;
    }
    g.cs = g.gbar / gamma;
    g.sn = lz.beta / gamma;
    const double z = numerator / gamma;
    o.Update(1.0 / lz.beta, lz.y, 0.0, vnext);
    o.Update(z * g.cs, wbar, 1.0, e);
    o.Update(z * g.sn, vnext, 1.0, e);
    o.Update(-g.cs, vnext, g.sn, wbar);
    z2 = z1;
    z1 = z;
  }
  return o.End(Ended::kLimit);
}

/**
 * @brief Starts a cycle of a non-symmetric method: @f$s = M_L r_0@f$;
 *   @f$\rho_0 = \|s\|_2 = 0@f$ is KrylovBreakdown::kSingular.
 * @tparam T An OperatorScalar.
 * @param[in,out] o The operations.
 * @param[in] c The context.
 * @param[in] w The vectors (@f$r_0@f$ in `w.r`).
 * @param[out] s0 @f$s@f$.
 * @return @f$\rho_0@f$.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] double StartB(Ops<T>& o, const Context<T>& c, const Work<T>& w,
                            ArrayView<T, 1> s0) noexcept {
  o.M(c.left, w.r.view(), s0);
  const double rho0 = o.Norm(s0);
  if (!(rho0 > 0.0)) {
    o.Break(KrylovBreakdown::kSingular);
  }
  return rho0;
}

/**
 * @brief Ends a cycle of a non-symmetric method: @f$e = M_R y@f$, also
 *   after a breakdown.
 * @tparam T An OperatorScalar.
 * @param[in,out] o The operations.
 * @param[in] c The context.
 * @param[in] w The vectors.
 * @param[in] y @f$y@f$.
 * @param[in] ended How the cycle ended otherwise.
 * @return The cycle, or the failure.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Cycle> FinishB(Ops<T>& o, const Context<T>& c,
                                    const Work<T>& w, ReadOnlyArrayView<T, 1> y,
                                    Ended ended) noexcept {
  o.Finishing();
  o.M(c.right, y, w.e.view());
  return o.End(ended);
}

/**
 * @brief The small problem of a GMRES cycle in host memory: the
 *   Hessenberg matrix @f$H@f$ (@f$(m + 1) \times m@f$, by columns), the
 *   rotations, @f$g@f$ and @f$y@f$.
 * @ingroup imce_kernels
 */
struct Hessenberg {
  /// The memory, of HostSize() elements.
  ArrayView<double, 1> host;
  /// @f$m@f$.
  index_t m = 0;

  /**
   * @brief The elements needed for @f$m@f$.
   * @param[in] m @f$m@f$.
   * @return @f$(m + 1) m + 4 m + 1@f$.
   * @ingroup imce_kernels
   */
  [[nodiscard]] static index_t HostSize(index_t m) noexcept {
    return ((m + 1) * m) + (4 * m) + 1;
  }
  /**
   * @brief @f$H_{ij}@f$.
   * @param[in] i The row.
   * @param[in] j The column.
   * @return The element.
   * @ingroup imce_kernels
   */
  [[nodiscard]] double& h(index_t i, index_t j) const noexcept {
    return host((j * (m + 1)) + i);
  }
  /**
   * @brief @f$c_j@f$.
   * @param[in] j The rotation.
   * @return The element.
   * @ingroup imce_kernels
   */
  [[nodiscard]] double& cs(index_t j) const noexcept {
    return host(((m + 1) * m) + j);
  }
  /**
   * @brief @f$s_j@f$.
   * @param[in] j The rotation.
   * @return The element.
   * @ingroup imce_kernels
   */
  [[nodiscard]] double& sn(index_t j) const noexcept {
    return host(((m + 1) * m) + m + j);
  }
  /**
   * @brief @f$g_j@f$, @f$0 \le j \le m@f$.
   * @param[in] j The index.
   * @return The element.
   * @ingroup imce_kernels
   */
  [[nodiscard]] double& g(index_t j) const noexcept {
    return host(((m + 1) * m) + (2 * m) + j);
  }
  /**
   * @brief @f$y_j@f$.
   * @param[in] j The index.
   * @return The element.
   * @ingroup imce_kernels
   */
  [[nodiscard]] double& y(index_t j) const noexcept {
    return host(((m + 1) * m) + (3 * m) + 1 + j);
  }

  /**
   * @brief Applies the earlier rotations to column @f$j@f$ and forms
   *   @f$G_j@f$ from @f$H_{jj}@f$ and @f$h_{j+1,j}@f$.
   * @param[in] j The column.
   * @param[in] next @f$h_{j+1,j}@f$.
   * @return @f$\sqrt{H_{jj}^2 + h_{j+1,j}^2}@f$ (0: singular).
   * @ingroup imce_kernels
   */
  [[nodiscard]] double Rotate(index_t j, double next) const noexcept {
    for (index_t i = 0; i < j; ++i) {
      const double a = h(i, j);
      const double b = h(i + 1, j);
      h(i, j) = (cs(i) * a) + (sn(i) * b);
      h(i + 1, j) = (-sn(i) * a) + (cs(i) * b);
    }
    const double r = std::hypot(h(j, j), next);
    if (r > 0.0 && Finite(r)) {
      cs(j) = h(j, j) / r;
      sn(j) = next / r;
      h(j, j) = r;
      g(j + 1) = -sn(j) * g(j);
      g(j) = cs(j) * g(j);
    }
    return r;
  }

  /**
   * @brief Solves @f$R y = g@f$ over the first @f$k@f$ columns.
   * @param[in] k The columns.
   * @return Whether every @f$y_i@f$ is finite.
   * @ingroup imce_kernels
   */
  [[nodiscard]] bool Solve(index_t k) const noexcept {
    for (index_t i = k - 1; i >= 0; --i) {
      double sum = g(i);
      for (index_t l = i + 1; l < k; ++l) {
        sum -= h(i, l) * y(l);
      }
      y(i) = sum / h(i, i);
      if (!Finite(y(i))) {
        return false;
      }
    }
    return true;
  }
};

/**
 * @brief One Arnoldi step of GMRES: @f$w = M_L A M_R v_j@f$ (flexible:
 *   @f$z_j = M_R v_j@f$ kept, @f$w = M_L A z_j@f$), orthogonalised
 *   against @f$v_0 \ldots v_j@f$ by modified Gram-Schmidt into column
 *   @f$j@f$ of @f$H@f$.
 * @tparam T An OperatorScalar.
 * @param[in,out] o The operations.
 * @param[in] c The context.
 * @param[in] w The vectors.
 * @param[in] hs The small problem.
 * @param[in] j The step.
 * @param[in] flexible Whether flexible.
 * @return @f$h_{j+1,j} = \|w\|_2@f$ (the vector in scratch 0).
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] double Arnoldi(Ops<T>& o, const Context<T>& c, const Work<T>& w,
                             const Hessenberg& hs, index_t j,
                             bool flexible) noexcept {
  const ArrayView<T, 1> vec = w.s(0);
  const ArrayView<T, 1> vj = Work<T>::Column(w.basis, c.n, j);
  if (flexible) {
    const ArrayView<T, 1> zj = Work<T>::Column(w.flexible, c.n, j);
    o.M(c.right, vj, zj);
    if (c.left == nullptr) {
      o.A(zj, vec);
    } else {
      o.A(zj, w.s(4));
      o.M(c.left, w.s(4), vec);
    }
  } else {
    o.B(vj, vec);
  }
  for (index_t i = 0; i <= j; ++i) {
    const ArrayView<T, 1> vi = Work<T>::Column(w.basis, c.n, i);
    hs.h(i, j) = o.Dot(vec, vi);
    o.Update(-hs.h(i, j), vi, 1.0, vec);
  }
  return o.Norm(vec);
}

/**
 * @brief GMRES(m) or flexible GMRES(m): one cycle of at most @f$m@f$
 *   Arnoldi steps on @f$M_L A M_R@f$ with Givens rotations and target
 *   @f$\eta \|M_L r_0\|_2@f$ on @f$|g_{k+1}|@f$; the correction
 *   @f$M_R V y@f$ (flexible: @f$Z y@f$) goes to `w.e`.
 * @tparam T An OperatorScalar.
 * @param[in] c The context (`parameter` is @f$m@f$).
 * @param[in] w The vectors (`basis` holds @f$m + 1@f$ columns, `flexible`
 *   @f$m@f$ for flexible GMRES, `host` the small problem).
 * @param[in] eta @f$\eta@f$.
 * @param[in] flexible Whether flexible.
 * @return How it ended, or a failure.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Cycle> Gmres(const Context<T>& c, const Work<T>& w,
                                  double eta, bool flexible) noexcept {
  Ops<T> o(c, w);
  const index_t m = c.parameter;
  const Hessenberg hs{w.host.view(), m};
  for (index_t i = 0; i < hs.host.extent(0); ++i) {
    hs.host(i) = 0.0;
  }
  const ArrayView<T, 1> v0 = Work<T>::Column(w.basis, c.n, 0);
  const double beta = StartB<T>(o, c, w, v0);
  o.Update(o.bad() ? 0.0 : 1.0 / beta, v0, 0.0, w.s(0));
  o.Assign(w.s(0), v0);
  hs.g(0) = beta;
  const double target = eta * beta;
  index_t k = 0;
  Ended ended = Ended::kRestart;
  for (index_t j = 0; j < m && !o.bad(); ++j) {
    if (!c.Iterate()) {
      ended = Ended::kLimit;
      break;
    }
    const double next = Arnoldi<T>(o, c, w, hs, j, flexible);
    if (o.bad()) {
      break;
    }
    const double r = o.Check(hs.Rotate(j, next));
    if (!(r > 0.0)) {
      o.Break(KrylovBreakdown::kSingular);
      break;
    }
    k = j + 1;
    if (!(next > 0.0) || std::fabs(hs.g(j + 1)) <= target) {
      ended = Ended::kTarget;
      break;
    }
    if (j + 1 < m) {
      o.Update(1.0 / next, w.s(0), 0.0, Work<T>::Column(w.basis, c.n, j + 1));
    }
  }
  if (!hs.Solve(k)) {
    o.Break(KrylovBreakdown::kNotFinite);
    k = 0;
  }
  // The correction from the k columns formed (none after a failure).
  o.Finishing();
  const ArrayView<T, 1> comb = flexible ? w.e.view() : w.s(2);
  o.Zero(comb);
  for (index_t i = 0; i < k; ++i) {
    o.Update(hs.y(i), Work<T>::Column(flexible ? w.flexible : w.basis, c.n, i),
             1.0, comb);
  }
  if (flexible) {
    return o.End(ended);
  }
  return FinishB<T>(o, c, w, comb, ended);
}

/**
 * @brief BiCGSTAB: one cycle on @f$M_L A M_R y = M_L r_0@f$ with target
 *   @f$\eta \|M_L r_0\|_2@f$ (checked also after the half step); the
 *   correction goes to `w.e`.
 * @tparam T An OperatorScalar.
 * @param[in] c The context.
 * @param[in] w The vectors.
 * @param[in] eta @f$\eta@f$.
 * @return How it ended, or a failure.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Cycle> Bicgstab(const Context<T>& c, const Work<T>& w,
                                     double eta) noexcept {
  Ops<T> o(c, w);
  const ArrayView<T, 1> r = w.s(0);
  const ArrayView<T, 1> rhat = w.s(1);
  const ArrayView<T, 1> y = w.s(2);
  const ArrayView<T, 1> p = w.s(5);
  const ArrayView<T, 1> v = w.s(6);
  const ArrayView<T, 1> t = w.s(7);
  o.Zero(y);  // before StartB: a breakdown there must find no stale y
  const double target = eta * StartB<T>(o, c, w, r);
  o.Assign(r, rhat);
  o.Zero(p);
  o.Zero(v);
  double rho_prev = 1.0;
  double alpha = 1.0;
  double omega = 1.0;
  while (!o.bad() && c.Iterate()) {
    const double rho = o.Dot(rhat, r);
    if (rho == 0.0) {
      o.Break(KrylovBreakdown::kBiorthogonality);
    }
    const double beta =
        o.bad() ? 0.0 : o.Check((rho / rho_prev) * (alpha / omega));
    o.Update(-omega, v, 1.0, p);
    o.Update(1.0, r, beta, p);
    o.B(p, v);
    const double sigma = o.Dot(rhat, v);
    if (sigma == 0.0) {
      o.Break(KrylovBreakdown::kPivot);
    }
    alpha = o.bad() ? 0.0 : o.Check(rho / sigma);
    o.Update(-alpha, v, 1.0, r);
    o.Update(alpha, p, 1.0, y);
    const double half = o.Norm(r);
    if (!o.bad() && half <= target) {
      return FinishB<T>(o, c, w, y, Ended::kTarget);
    }
    o.B(r, t);
    const double tt = o.Dot(t, t);
    const double ts = o.Dot(t, r);
    if (tt == 0.0 || ts == 0.0) {
      o.Break(KrylovBreakdown::kStabilisation);
    }
    omega = o.bad() ? 1.0 : o.Check(ts / tt);
    o.Update(omega, r, 1.0, y);
    o.Update(-omega, t, 1.0, r);
    const double norm = o.Norm(r);
    if (!o.bad() && norm <= target) {
      return FinishB<T>(o, c, w, y, Ended::kTarget);
    }
    rho_prev = rho;
  }
  return FinishB<T>(o, c, w, y, Ended::kLimit);
}

/**
 * @brief The state of a BiCGSTAB(l) cycle: @f$r_0 \ldots r_l@f$ and
 *   @f$u_0 \ldots u_l@f$ (columns of `w.basis`), @f$\hat r@f$, @f$y@f$, the
 *   scalars and the minimal-residual problem in host memory.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct BicgstabLState {
  /// The operations.
  Ops<T>* o = nullptr;
  /// The context.
  const Context<T>* c = nullptr;
  /// The vectors.
  const Work<T>* w = nullptr;
  /// @f$l@f$.
  index_t l = 0;
  /// @f$\rho_0@f$.
  double rho0 = 1.0;
  /// @f$\alpha@f$.
  double alpha = 0.0;
  /// @f$\omega@f$.
  double omega = 1.0;

  /**
   * @brief The elements of `w.host` needed for @f$l@f$.
   * @param[in] l @f$l@f$.
   * @return @f$(l + 1)^2 + 4 (l + 1)@f$.
   * @ingroup imce_kernels
   */
  [[nodiscard]] static index_t HostSize(index_t l) noexcept {
    return ((l + 1) * (l + 1)) + (4 * (l + 1));
  }
  /**
   * @brief @f$r_j@f$.
   * @param[in] j The index.
   * @return Its view.
   * @ingroup imce_kernels
   */
  [[nodiscard]] ArrayView<T, 1> r(index_t j) const noexcept {
    return Work<T>::Column(w->basis, c->n, j);
  }
  /**
   * @brief @f$u_j@f$.
   * @param[in] j The index.
   * @return Its view.
   * @ingroup imce_kernels
   */
  [[nodiscard]] ArrayView<T, 1> u(index_t j) const noexcept {
    return Work<T>::Column(w->basis, c->n, l + 1 + j);
  }
  /**
   * @brief Element `k` of the host memory.
   * @param[in] k The index.
   * @return The element.
   * @ingroup imce_kernels
   */
  [[nodiscard]] double& at(index_t k) const noexcept {
    return w->host.view()(k);
  }
  /**
   * @brief @f$\tau_{ij}@f$.
   * @param[in] i The row.
   * @param[in] j The column.
   * @return The element.
   * @ingroup imce_kernels
   */
  [[nodiscard]] double& tau(index_t i, index_t j) const noexcept {
    return at((i * (l + 1)) + j);
  }
  /**
   * @brief @f$\sigma_j@f$, @f$\gamma'_j@f$, @f$\gamma_j@f$ or
   *   @f$\gamma''_j@f$ (`which` 0 to 3).
   * @param[in] which The array.
   * @param[in] j The index.
   * @return The element.
   * @ingroup imce_kernels
   */
  [[nodiscard]] double& coef(int which, index_t j) const noexcept {
    return at(((l + 1) * (l + 1)) + (which * (l + 1)) + j);
  }

  /**
   * @brief The BiCG part of an outer step: @f$l@f$ BiCG steps that extend
   *   @f$r_0 \ldots r_l@f$ and @f$u_0 \ldots u_l@f$ and update @f$y@f$.
   * @ingroup imce_kernels
   */
  void Bicg() noexcept {
    const ArrayView<T, 1> rhat = w->s(1);
    rho0 = -omega * rho0;
    for (index_t j = 0; j < l && !o->bad(); ++j) {
      const double rho1 = o->Dot(rhat, r(j));
      if (rho0 == 0.0) {
        o->Break(KrylovBreakdown::kBiorthogonality);
      }
      const double beta = o->bad() ? 0.0 : o->Check(alpha * (rho1 / rho0));
      rho0 = rho1;
      for (index_t i = 0; i <= j; ++i) {
        o->Update(1.0, r(i), -beta, u(i));
      }
      o->B(u(j), u(j + 1));
      const double gamma = o->Dot(u(j + 1), rhat);
      if (gamma == 0.0) {
        o->Break(KrylovBreakdown::kPivot);
      }
      alpha = o->bad() ? 0.0 : o->Check(rho0 / gamma);
      for (index_t i = 0; i <= j; ++i) {
        o->Update(-alpha, u(i + 1), 1.0, r(i));
      }
      o->B(r(j), r(j + 1));
      o->Update(alpha, u(0), 1.0, w->s(2));
    }
  }

  /**
   * @brief The minimal-residual part (modified Gram-Schmidt on
   *   @f$r_1 \ldots r_l@f$) and its coefficients @f$\gamma'@f$,
   *   @f$\gamma@f$ and @f$\gamma''@f$; @f$\omega = \gamma_l@f$.
   * @ingroup imce_kernels
   */
  void MinimalResidual() noexcept {
    for (index_t j = 1; j <= l && !o->bad(); ++j) {
      for (index_t i = 1; i < j && !o->bad(); ++i) {
        tau(i, j) = o->Check(o->Dot(r(j), r(i)) / coef(0, i));
        o->Update(-tau(i, j), r(i), 1.0, r(j));
      }
      coef(0, j) = o->Dot(r(j), r(j));
      const double d0 = o->Dot(r(0), r(j));
      if (coef(0, j) == 0.0) {
        o->Break(KrylovBreakdown::kStabilisation);
      }
      coef(1, j) = o->bad() ? 0.0 : o->Check(d0 / coef(0, j));
    }
    if (o->bad()) {
      return;
    }
    coef(2, l) = coef(1, l);
    omega = coef(2, l);
    for (index_t j = l - 1; j >= 1; --j) {
      double sum = coef(1, j);
      for (index_t i = j + 1; i <= l; ++i) {
        sum -= tau(j, i) * coef(2, i);
      }
      coef(2, j) = o->Check(sum);
    }
    for (index_t j = 1; j < l; ++j) {
      double sum = coef(2, j + 1);
      for (index_t i = j + 1; i < l; ++i) {
        sum += tau(j, i) * coef(2, i + 1);
      }
      coef(3, j) = o->Check(sum);
    }
  }

  /**
   * @brief The update of @f$y@f$, @f$r_0@f$ and @f$u_0@f$ by the
   *   minimal-residual coefficients.
   * @ingroup imce_kernels
   */
  void Combine() noexcept {
    o->Update(coef(2, 1), r(0), 1.0, w->s(2));
    o->Update(-coef(1, l), r(l), 1.0, r(0));
    o->Update(-coef(2, l), u(l), 1.0, u(0));
    for (index_t j = 1; j < l; ++j) {
      o->Update(-coef(2, j), u(j), 1.0, u(0));
      o->Update(coef(3, j), r(j), 1.0, w->s(2));
      o->Update(-coef(1, j), r(j), 1.0, r(0));
    }
  }
};

/**
 * @brief BiCGSTAB(l): one cycle of outer steps (Sleijpen and Fokkema,
 *   1993) on @f$M_L A M_R y = M_L r_0@f$ with target
 *   @f$\eta \|M_L r_0\|_2@f$ on @f$\|r_0\|_2@f$ after each outer step; an
 *   @f$\omega = 0@f$ after an outer step is KrylovBreakdown::kStabilisation;
 *   the correction goes to `w.e`.
 * @tparam T An OperatorScalar.
 * @param[in] c The context (`parameter` is @f$l@f$).
 * @param[in] w The vectors (`basis` holds @f$2(l + 1)@f$ columns, `host`
 *   the minimal-residual problem).
 * @param[in] eta @f$\eta@f$.
 * @return How it ended, or a failure.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Cycle> BicgstabL(const Context<T>& c, const Work<T>& w,
                                      double eta) noexcept {
  Ops<T> o(c, w);
  BicgstabLState<T> st{&o, &c, &w, c.parameter};
  o.Zero(w.s(2));  // before StartB: a breakdown there must find no stale y
  const double target = eta * StartB<T>(o, c, w, st.r(0));
  o.Assign(st.r(0), w.s(1));
  o.Zero(st.u(0));
  while (!o.bad() && c.Iterate()) {
    st.Bicg();
    st.MinimalResidual();
    st.Combine();
    const double norm = o.Norm(st.r(0));
    if (!o.bad() && norm <= target) {
      return FinishB<T>(o, c, w, w.s(2), Ended::kTarget);
    }
    if (st.omega == 0.0) {
      o.Break(KrylovBreakdown::kStabilisation);
    }
  }
  return FinishB<T>(o, c, w, w.s(2), Ended::kLimit);
}

/**
 * @brief CGS: one cycle on @f$M_L A M_R y = M_L r_0@f$ with target
 *   @f$\eta \|M_L r_0\|_2@f$; the correction goes to `w.e`.
 * @tparam T An OperatorScalar.
 * @param[in] c The context.
 * @param[in] w The vectors.
 * @param[in] eta @f$\eta@f$.
 * @return How it ended, or a failure.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Cycle> Cgs(const Context<T>& c, const Work<T>& w,
                                double eta) noexcept {
  Ops<T> o(c, w);
  const ArrayView<T, 1> r = w.s(0);
  const ArrayView<T, 1> rhat = w.s(1);
  const ArrayView<T, 1> y = w.s(2);
  const ArrayView<T, 1> u = w.s(5);
  const ArrayView<T, 1> p = w.s(6);
  const ArrayView<T, 1> q = w.s(7);
  const ArrayView<T, 1> v = w.s(8);
  o.Zero(y);  // before StartB: a breakdown there must find no stale y
  const double target = eta * StartB<T>(o, c, w, r);
  o.Assign(r, rhat);
  o.Zero(p);
  o.Zero(q);
  double rho_prev = 0.0;
  bool first = true;
  while (!o.bad() && c.Iterate()) {
    const double rho = o.Dot(rhat, r);
    if (rho == 0.0) {
      o.Break(KrylovBreakdown::kBiorthogonality);
    }
    const double beta = first || o.bad() ? 0.0 : o.Check(rho / rho_prev);
    first = false;
    // u = r + beta q; p = u + beta (q + beta p).
    o.Assign(r, u);
    o.Update(beta, q, 1.0, u);
    o.Update(1.0, q, beta, p);
    o.Update(1.0, u, beta, p);
    o.B(p, v);
    const double sigma = o.Dot(rhat, v);
    if (sigma == 0.0) {
      o.Break(KrylovBreakdown::kPivot);
    }
    const double alpha = o.bad() ? 0.0 : o.Check(rho / sigma);
    // q = u - alpha v; u <- u + q; y += alpha u; r -= alpha B u.
    o.Assign(u, q);
    o.Update(-alpha, v, 1.0, q);
    o.Update(1.0, q, 1.0, u);
    o.Update(alpha, u, 1.0, y);
    o.B(u, v);
    o.Update(-alpha, v, 1.0, r);
    const double norm = o.Norm(r);
    if (!o.bad() && norm <= target) {
      return FinishB<T>(o, c, w, y, Ended::kTarget);
    }
    rho_prev = rho;
  }
  return FinishB<T>(o, c, w, y, Ended::kLimit);
}

/**
 * @brief The state of a TFQMR cycle (Freund, 1993; Saad, Algorithm 7.8).
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct TfqmrState {
  /// The operations.
  Ops<T>* o = nullptr;
  /// The vectors.
  const Work<T>* w = nullptr;
  /// @f$\tau@f$.
  double tau = 0.0;
  /// @f$\theta@f$.
  double theta = 0.0;
  /// @f$\eta@f$ of the method.
  double eta = 0.0;
  /// @f$\alpha@f$.
  double alpha = 0.0;
  /// @f$\rho@f$.
  double rho = 0.0;

  /**
   * @brief Scratch vector `k` (0 w, 1 rhat, 2 y, 5 u, 6 u_next, 7 v,
   *   8 A u, 9 d, 10 the previous A u).
   * @param[in] k The index.
   * @return Its view.
   * @ingroup imce_kernels
   */
  [[nodiscard]] ArrayView<T, 1> s(int k) const noexcept { return w->s(k); }

  /**
   * @brief The start of an even half step: @f$\alpha = \rho / v^T \hat
   *   r@f$ and @f$u_{m+1} = u_m - \alpha v@f$.
   * @ingroup imce_kernels
   */
  void Even() noexcept {
    const double sigma = o->Dot(s(7), s(1));
    if (sigma == 0.0) {
      o->Break(KrylovBreakdown::kPivot);
    }
    alpha = o->bad() ? 0.0 : o->Check(rho / sigma);
    o->Assign(s(5), s(6));
    o->Update(-alpha, s(7), 1.0, s(6));
  }

  /**
   * @brief The common part: @f$w \mathrel{-}= \alpha A u_m@f$, @f$d =
   *   u_m + (\theta^2/\alpha)\eta d@f$, the quasi-minimal-residual
   *   scalars and @f$y \mathrel{+}= \eta d@f$.
   * @param[in] m The half step.
   * @return The bound @f$\tau \sqrt{m + 2}@f$ of the residual.
   * @ingroup imce_kernels
   */
  [[nodiscard]] double Common(std::int64_t m) noexcept {
    o->Update(-alpha, s(8), 1.0, s(0));
    o->Update(1.0, s(5), o->bad() ? 0.0 : (theta * theta / alpha) * eta, s(9));
    theta = o->Check(o->Norm(s(0)) / tau);
    const double cm = 1.0 / std::sqrt(1.0 + (theta * theta));
    tau = o->Check(tau * theta * cm);
    eta = o->Check(cm * cm * alpha);
    o->Update(eta, s(9), 1.0, s(2));
    return o->Check(tau * std::sqrt(static_cast<double>(m) + 2.0));
  }

  /**
   * @brief The end of a half step: for an even one @f$u = u_{m+1}@f$ and
   *   @f$A u@f$; for an odd one @f$\rho_{m+1} = w^T \hat r@f$,
   *   @f$u_{m+1} = w + \beta u_m@f$ and @f$v = A u_{m+1} + \beta (A u_m +
   *   \beta v)@f$.
   * @param[in] even Whether the half step is even.
   * @ingroup imce_kernels
   */
  void Advance(bool even) noexcept {
    if (even) {
      o->Assign(s(6), s(5));
      o->B(s(5), s(8));
      return;
    }
    const double rho_new = o->Dot(s(0), s(1));
    if (rho == 0.0 || rho_new == 0.0) {
      o->Break(KrylovBreakdown::kBiorthogonality);
    }
    const double beta = o->bad() ? 0.0 : o->Check(rho_new / rho);
    rho = rho_new;
    o->Assign(s(8), s(10));
    o->Update(1.0, s(0), beta, s(5));
    o->B(s(5), s(8));
    o->Update(1.0, s(10), beta, s(7));
    o->Update(1.0, s(8), beta, s(7));
  }
};

/**
 * @brief TFQMR: one cycle of half steps on @f$M_L A M_R y = M_L r_0@f$
 *   with target @f$\eta \|M_L r_0\|_2@f$ on the bound
 *   @f$\tau_{k}\sqrt{k + 1}@f$; the correction goes to `w.e`.
 * @tparam T An OperatorScalar.
 * @param[in] c The context.
 * @param[in] w The vectors.
 * @param[in] eta @f$\eta@f$.
 * @return How it ended, or a failure.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Cycle> Tfqmr(const Context<T>& c, const Work<T>& w,
                                  double eta) noexcept {
  Ops<T> o(c, w);
  TfqmrState<T> st{&o, &w};
  o.Zero(w.s(2));  // before StartB: a breakdown there must find no stale y
  st.tau = StartB<T>(o, c, w, w.s(0));
  const double target = eta * st.tau;
  o.Assign(w.s(0), w.s(1));
  o.Assign(w.s(0), w.s(5));
  o.Zero(w.s(9));
  o.B(w.s(5), w.s(8));
  o.Assign(w.s(8), w.s(7));
  st.rho = o.Dot(w.s(1), w.s(0));
  for (std::int64_t m = 0; !o.bad() && c.Iterate(); ++m) {
    const bool even = (m % 2) == 0;
    if (even) {
      st.Even();
    }
    const double bound = st.Common(m);
    if (!o.bad() && bound <= target) {
      return FinishB<T>(o, c, w, w.s(2), Ended::kTarget);
    }
    if (c.AtLimit()) {
      break;  // no application of A for a half step that cannot start
    }
    st.Advance(even);
  }
  return FinishB<T>(o, c, w, w.s(2), Ended::kLimit);
}

/**
 * @brief Refuses a tolerance that is negative or outside the numeric
 *   domain.
 * @param[in] value The tolerance.
 * @return OK, or ErrorCode::kInvalidArgument.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckTolerance(double value) noexcept {
  if (!InOperatorDomain(value) || value < 0.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "a tolerance is negative or outside the numeric domain");
  }
  return Status::Ok();
}

/**
 * @brief Whether the method is PCG, MINRES or SYMMLQ.
 * @param[in] method The method.
 * @return `true` for a symmetric method.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool Symmetric(KrylovMethod method) noexcept {
  return method == KrylovMethod::kPcg || method == KrylovMethod::kMinres ||
         method == KrylovMethod::kSymmlq;
}

/**
 * @brief Whether the method is GMRES or flexible GMRES.
 * @param[in] method The method.
 * @return `true` for either.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool IsGmres(KrylovMethod method) noexcept {
  return method == KrylovMethod::kGmres ||
         method == KrylovMethod::kFlexibleGmres;
}

/**
 * @brief The checks of the options (see the file), in that order.
 * @tparam T An OperatorScalar.
 * @param[in] options The options.
 * @return OK or the refusal.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Status CheckOptions(const KrylovOptions<T>& options) noexcept {
  const KrylovMethod method = options.method;
  if (static_cast<int>(method) > static_cast<int>(KrylovMethod::kTfqmr)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a KrylovMethod outside its enumerators");
  }
  if (static_cast<int>(options.residual_norm) >
      static_cast<int>(KrylovResidualNorm::kScaled)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a KrylovResidualNorm outside its enumerators");
  }
  if (Status relative = CheckTolerance(options.relative_tolerance);
      !relative.ok()) {
    return relative;
  }
  if (Status absolute = CheckTolerance(options.absolute_tolerance);
      !absolute.ok()) {
    return absolute;
  }
  if (options.max_iterations < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the iteration limit is negative");
  }
  if (IsGmres(method) &&
      (options.restart < 1 || options.restart > kMaxKrylovRestart)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the restart length is outside 1 to kMaxKrylovRestart");
  }
  if (method == KrylovMethod::kBicgstabL &&
      (options.l < 1 || options.l > kMaxBicgstabL)) {
    return Status(ErrorCode::kInvalidArgument,
                  "l is outside 1 to kMaxBicgstabL");
  }
  if (Symmetric(method) && options.left != nullptr &&
      options.right != nullptr) {
    return Status(ErrorCode::kInvalidArgument,
                  "PCG, MINRES and SYMMLQ take at most one preconditioner");
  }
  return Status::Ok();
}

/**
 * @brief The checks of the operators and vectors (see the file), in that
 *   order.
 * @tparam T An OperatorScalar.
 * @param[in] a @f$A@f$.
 * @param[in] b @f$b@f$.
 * @param[in] x @f$x@f$.
 * @param[in] options The options.
 * @return OK or the refusal.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Status CheckOperands(const LinearOperator<T>& a,
                                   const ReadOnlyArrayView<T, 1>& b,
                                   const ArrayView<T, 1>& x,
                                   const KrylovOptions<T>& options) noexcept {
  const index_t n = a.rows();
  if (a.cols() != n || b.extent(0) != n || x.extent(0) != n) {
    return Status(ErrorCode::kShape,
                  "A must be square and b and x of its order");
  }
  const LinearOperator<T>* const ms[2] = {options.left, options.right};
  for (const LinearOperator<T>* m : ms) {
    if (m != nullptr && (m->rows() != n || m->cols() != n)) {
      return Status(ErrorCode::kShape,
                    "a preconditioner must be square of the order of A");
    }
  }
  if (b.space() != a.space() || x.space() != a.space()) {
    return Status(ErrorCode::kMemoryAccess,
                  "b and x must be in the space of A");
  }
  for (const LinearOperator<T>* m : ms) {
    if (m != nullptr && m->space() != a.space()) {
      return Status(ErrorCode::kMemoryAccess,
                    "a preconditioner must be in the space of A");
    }
  }
  if (options.residual_norm == KrylovResidualNorm::kScaled &&
      a.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "the scaled residual norm is evaluated in host memory only");
  }
  if (internal_linear_operator::Overlap(x, b)) {
    return Status(ErrorCode::kInvalidArgument, "x and b must not share memory");
  }
  bool shared = a.SharesMemoryWith(x);
  for (const LinearOperator<T>* m : ms) {
    shared = shared || (m != nullptr && m->SharesMemoryWith(x));
  }
  if (shared) {
    return Status(ErrorCode::kInvalidArgument,
                  "x must not share memory with what an operator reads");
  }
  return Status::Ok();
}

/**
 * @brief Whether the memory span of `x` overlaps `report`.
 * @tparam T An OperatorScalar.
 * @param[in] x @f$x@f$.
 * @param[in] report The report.
 * @return `true` when they share a byte.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] bool OverlapsReport(const ArrayView<T, 1>& x,
                                  const KrylovReport& report) noexcept {
  const index_t span = x.layout().required_span();
  if (span == 0) {
    return false;
  }
  const auto* first = static_cast<const void*>(x.data());
  const auto* end = static_cast<const void*>(x.data() + span);
  const auto* report_first = static_cast<const void*>(&report);
  const auto* report_end = static_cast<const void*>(&report + 1);
  const std::less<> less;
  return less(first, report_end) && less(report_first, end);
}

/**
 * @brief Allocates the vectors of the method other than `w.r`.
 * @tparam T An OperatorScalar.
 * @param[in] c The context (`parameter` set).
 * @param[in] method The method.
 * @param[in,out] w The vectors.
 * @return OK, or the failure of an allocation (ErrorCode::kAllocation
 *   also when a block would not fit index_t).
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Status Allocate(const Context<T>& c, KrylovMethod method,
                              Work<T>& w) noexcept {
  const index_t n = c.n;
  const index_t p = c.parameter;
  index_t columns = 0;
  index_t host = 0;
  if (IsGmres(method)) {
    columns = p + 1;
    host = Hessenberg::HostSize(p);
  } else if (method == KrylovMethod::kBicgstabL) {
    columns = 2 * (p + 1);
    host = BicgstabLState<T>::HostSize(p);
  }
  if (columns > 0 && n > std::numeric_limits<index_t>::max() / (columns + 1)) {
    return Status(ErrorCode::kAllocation,
                  "the Krylov vectors do not fit index_t");
  }
  const index_t flexible = method == KrylovMethod::kFlexibleGmres ? p * n : 0;
  Result<Array<T, 1>> e = Vector<T>(c.space, n);
  Result<Array<T, 1>> basis = Vector<T>(c.space, columns * n);
  Result<Array<T, 1>> z = Vector<T>(c.space, flexible);
  Result<Array<double, 1>> h =
      internal_linear_operator::Temporary<double>(MemorySpace::kHost, host);
  for (const Status* s :
       {&e.status(), &basis.status(), &z.status(), &h.status()}) {
    if (!s->ok()) {
      return *s;
    }
  }
  w.e = std::move(e).value();
  w.basis = std::move(basis).value();
  w.flexible = std::move(z).value();
  w.host = std::move(h).value();
  for (Array<T, 1>& v : w.v) {
    Result<Array<T, 1>> made = Vector<T>(c.space, n);
    if (!made.ok()) {
      return made.status();
    }
    v = std::move(made).value();
  }
  return Status::Ok();
}

/**
 * @brief One cycle of the method.
 * @tparam T An OperatorScalar.
 * @param[in] method The method.
 * @param[in] c The context.
 * @param[in] w The vectors.
 * @param[in] eta @f$\eta@f$.
 * @return How it ended, or a failure.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Cycle> RunCycle(KrylovMethod method, const Context<T>& c,
                                     const Work<T>& w, double eta) noexcept {
  switch (method) {
    case KrylovMethod::kPcg:
      return Pcg<T>(c, w, eta);
    case KrylovMethod::kMinres:
      return Minres<T>(c, w, eta);
    case KrylovMethod::kSymmlq:
      return Symmlq<T>(c, w, eta);
    case KrylovMethod::kGmres:
      return Gmres<T>(c, w, eta, false);
    case KrylovMethod::kFlexibleGmres:
      return Gmres<T>(c, w, eta, true);
    case KrylovMethod::kBicgstab:
      return Bicgstab<T>(c, w, eta);
    case KrylovMethod::kBicgstabL:
      return BicgstabL<T>(c, w, eta);
    case KrylovMethod::kCgs:
      return Cgs<T>(c, w, eta);
    case KrylovMethod::kTfqmr:
      return Tfqmr<T>(c, w, eta);
  }
  return Status(ErrorCode::kInvalidArgument,
                "a KrylovMethod outside its enumerators");
}

/**
 * @brief Ends a solve.
 * @param[in,out] report The report.
 * @param[in] outcome How it ended.
 * @param[in] breakdown What broke down, or kNone.
 * @return OK for KrylovOutcome::kConverged, else ErrorCode::kNumerical.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status Conclude(KrylovReport& report,
                                     KrylovOutcome outcome,
                                     KrylovBreakdown breakdown) noexcept {
  report.outcome = outcome;
  report.breakdown = breakdown;
  switch (outcome) {
    case KrylovOutcome::kConverged:
      return Status::Ok();
    case KrylovOutcome::kIterationLimit:
      return Status(ErrorCode::kNumerical,
                    "the Krylov solve reached its iteration limit");
    case KrylovOutcome::kStagnation:
      return Status(ErrorCode::kNumerical, "the Krylov solve stagnated");
    default:
      return Status(ErrorCode::kNumerical, "the Krylov solve broke down");
  }
}

/**
 * @brief The norm of `v` in the context's KrylovResidualNorm.
 * @tparam T An OperatorScalar.
 * @param[in] c The context.
 * @param[in] v The vector, in the context's space (the host for
 *   KrylovResidualNorm::kScaled).
 * @return The norm (not checked), or the failure of the reduction.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<double> Measure(const Context<T>& c,
                                     ReadOnlyArrayView<T, 1> v) noexcept {
  if (c.norm == KrylovResidualNorm::kScaled) {
    // On the host (checked), as Residual() of imex.h evaluates it.
    double largest = 0.0;
    for (index_t j = 0; j < v.extent(0); ++j) {
      const auto e = static_cast<double>(v(j));
      largest = std::max(largest, std::abs(e));
      if (!std::isfinite(e)) {
        return std::numeric_limits<double>::quiet_NaN();
      }
    }
    if (largest == 0.0) {
      return 0.0;
    }
    double sum = 0.0;
    for (index_t j = 0; j < v.extent(0); ++j) {
      const double scaled = static_cast<double>(v(j)) / largest;
      sum += scaled * scaled;
    }
    return largest * std::sqrt(sum);
  }
  Result<double> sum = ParallelReduce(
      c.space, v.extent(0), {}, [=] IMCE_HOST_DEVICE(index_t i) -> double {
        return static_cast<double>(v(i)) * static_cast<double>(v(i));
      });
  if (!sum.ok()) {
    return sum.status();
  }
  return std::sqrt(*sum);
}

/**
 * @brief The true residual @f$r = b - A x@f$ (into `w.r`) and its
 *   norm (Measure()), with @f$A@f$ counted.
 * @tparam T An OperatorScalar.
 * @param[in] c The context.
 * @param[in] w The vectors.
 * @param[in] b @f$b@f$.
 * @param[in] x @f$x@f$.
 * @return The norm (not checked), or a failure.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<double> TrueResidual(const Context<T>& c, const Work<T>& w,
                                          ReadOnlyArrayView<T, 1> b,
                                          ReadOnlyArrayView<T, 1> x) noexcept {
  Ops<T> o(c, w);
  o.Assign(b, w.r.view());
  Result<Cycle> copied = o.End(Ended::kTarget);
  if (!copied.ok()) {
    return copied.status();
  }
  ++c.report->operator_applications;
  Status applied = c.a->Apply(Transpose::kNo, T{-1}, x, T{1}, w.r.view());
  if (!applied.ok()) {
    return applied;
  }
  return Measure<T>(c, w.r.view());
}

/**
 * @brief The cycles of a solve, from the true residual of norm `norm`.
 * @tparam T An OperatorScalar.
 * @param[in] method The method.
 * @param[in] c The context.
 * @param[in,out] w The vectors (`w.r` allocated).
 * @param[in] b @f$b@f$.
 * @param[in,out] x @f$x@f$.
 * @param[in] norm @f$\|b - A x\|_2@f$.
 * @return As SolveKrylov().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Status Cycles(KrylovMethod method, const Context<T>& c,
                            Work<T>& w, ReadOnlyArrayView<T, 1> b,
                            ArrayView<T, 1> x, double norm) noexcept {
  KrylovReport& report = *c.report;
  bool allocated = false;
  while (true) {
    if (!Finite(norm) || !Finite(report.threshold)) {
      return Conclude(report, KrylovOutcome::kBreakdown,
                      KrylovBreakdown::kNotFinite);
    }
    if (norm <= report.threshold) {
      return Conclude(report, KrylovOutcome::kConverged,
                      KrylovBreakdown::kNone);
    }
    if (c.AtLimit()) {
      return Conclude(report, KrylovOutcome::kIterationLimit,
                      KrylovBreakdown::kNone);
    }
    if (!allocated) {
      Status made = Allocate<T>(c, method, w);
      if (!made.ok()) {
        return made;
      }
      allocated = true;
    }
    ++report.cycles;
    Ops<T> o(c, w);
    o.Zero(w.e.view());
    Result<Cycle> zeroed = o.End(Ended::kTarget);
    Result<Cycle> cycle =
        zeroed.ok() ? RunCycle<T>(method, c, w, report.threshold / norm)
                    : std::move(zeroed);
    if (cycle.ok()) {
      o.Update(1.0, w.e.view(), 1.0, x);
      Result<Cycle> added = o.End(Ended::kTarget);
      if (!added.ok()) {
        return added.status();
      }
    }
    Result<double> next = cycle.ok() ? TrueResidual<T>(c, w, b, x)
                                     : Result<double>(cycle.status());
    if (!next.ok()) {
      return next.status();
    }
    report.residual_norm = *next;
    if (Finite(*next) && *next > report.threshold) {
      if (cycle->ended == Ended::kBreakdown) {
        return Conclude(report, KrylovOutcome::kBreakdown, cycle->breakdown);
      }
      if (cycle->ended == Ended::kLimit || c.AtLimit()) {
        return Conclude(report, KrylovOutcome::kIterationLimit,
                        KrylovBreakdown::kNone);
      }
      if (!(*next < norm)) {
        return Conclude(report, KrylovOutcome::kStagnation,
                        KrylovBreakdown::kNone);
      }
    }
    norm = *next;
  }
}

}  // namespace internal_krylov

/**
 * @brief Solves @f$A x = b@f$ with a Krylov method (see the file).
 * @tparam T An OperatorScalar.
 * @param[in] a @f$A@f$, square of order @f$n@f$.
 * @param[in] b @f$b@f$, of @f$n@f$ elements in the space of @f$A@f$.
 * @param[in,out] x The initial guess; the last iterate.
 * @param[in] options The method, preconditioners, criteria and limits.
 * @param[out] report What the solve did; unchanged on a refusal.
 * @retval ErrorCode::kOk The true residual met the threshold.
 * @retval ErrorCode::kNumerical The iteration limit, a breakdown or
 *   stagnation (KrylovReport::outcome).
 * @retval ErrorCode::kInvalidArgument A refused option or memory overlap.
 * @retval ErrorCode::kShape Operators or vectors of other extents.
 * @retval ErrorCode::kMemoryAccess Vectors or preconditioners in another
 *   space.
 * @return Otherwise the failure of an operator, an allocation or the
 *   device, unchanged.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Status SolveKrylov(const LinearOperator<T>& a,
                                 const ReadOnlyArrayView<T, 1>& b,
                                 const ArrayView<T, 1>& x,
                                 const KrylovOptions<T>& options,
                                 KrylovReport& report) noexcept {
  if (Status checked = internal_krylov::CheckOptions<T>(options);
      !checked.ok()) {
    return checked;
  }
  if (Status checked = internal_krylov::CheckOperands<T>(a, b, x, options);
      !checked.ok()) {
    return checked;
  }
  if (internal_krylov::OverlapsReport<T>(x, report)) {
    return Status(ErrorCode::kInvalidArgument,
                  "x must not share memory with the report");
  }
  const index_t n = a.rows();
  const KrylovMethod method = options.method;
  index_t parameter = 0;
  if (internal_krylov::IsGmres(method)) {
    parameter = options.restart < n ? options.restart : n;
  } else if (method == KrylovMethod::kBicgstabL) {
    parameter = options.l;
  }
  KrylovReport local;
  const internal_krylov::Context<T> c{&a,
                                      options.left,
                                      options.right,
                                      a.space(),
                                      n,
                                      options.max_iterations,
                                      parameter,
                                      &local,
                                      options.residual_norm};
  internal_krylov::Work<T> w;
  Result<Array<T, 1>> r = internal_krylov::Vector<T>(c.space, n);
  if (!r.ok()) {
    report = local;
    return r.status();
  }
  w.r = std::move(r).value();
  internal_krylov::Ops<T> o(c, w);
  Result<double> measured_b = internal_krylov::Measure<T>(c, b);
  if (!measured_b.ok()) {
    report = local;
    return measured_b.status();
  }
  const double bnorm = *measured_b;
  const double relative = options.relative_tolerance * bnorm;
  local.threshold = relative > options.absolute_tolerance
                        ? relative
                        : options.absolute_tolerance;
  Result<internal_krylov::Cycle> measured =
      o.End(internal_krylov::Ended::kTarget);
  Result<double> norm = measured.ok()
                            ? internal_krylov::TrueResidual<T>(c, w, b, x)
                            : Result<double>(measured.status());
  if (!norm.ok()) {
    report = local;
    return norm.status();
  }
  local.initial_residual_norm = *norm;
  local.residual_norm = *norm;
  const Status solved = internal_krylov::Cycles<T>(method, c, w, b, x, *norm);
  report = local;
  return solved;
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_KRYLOV_H_
