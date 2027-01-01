// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Large eigenproblems of kernels.algebra: power and inverse
 *   iteration, thick-restart Lanczos, implicitly restarted Arnoldi and
 *   LOBPCG for a few eigenpairs of a LinearOperator, standard and
 *   generalised, with acceptance on the true residual of each returned
 *   pair.
 *
 * **Problems.** SolveEigen() computes EigenOptions::count eigenpairs
 * @f$(\lambda, x)@f$ of
 * - EigenProblem::kSymmetric: @f$A x = \lambda x@f$ with @f$A@f$
 *   symmetric, or @f$A x = \lambda B x@f$ with @f$A@f$ symmetric and
 *   @f$B@f$ (EigenOptions::b) symmetric positive definite; the
 *   eigenvalues are real;
 * - EigenProblem::kNonsymmetric: @f$A x = \lambda x@f$ with @f$A@f$
 *   general real, or @f$A x = \lambda B x@f$ with @f$B@f$ symmetric
 *   positive definite; eigenvalues are real or come in complex conjugate
 *   pairs.
 * Symmetry and definiteness are a precondition and are not checked.
 * The scalars are real (`float` or `double`):
 * complex Hermitian operators are not supported. The operators and every
 * vector are in host memory; any other space is refused with
 * ErrorCode::kMemoryAccess.
 *
 * **Methods** (EigenMethod) and the eigenvalues they look for
 * (EigenWhich):
 * - kPower: power iteration on @f$A@f$ (on @f$B^{-1}A@f$ with @f$B@f$),
 *   EigenWhich::kLargestMagnitude, one pair;
 * - kInverse: inverse iteration with the fixed shift @f$\sigma@f$
 *   (EigenOptions::shift) on @f$(A - \sigma B)^{-1} B@f$ (@f$B = I@f$ when
 *   not given), EigenWhich::kNearestShift, one pair;
 * - kLanczos: thick-restart Lanczos (Wu and Simon, 2000) with full
 *   reorthogonalisation in the @f$B@f$ inner product, for
 *   EigenProblem::kSymmetric, every EigenWhich;
 * - kArnoldi: implicitly restarted Arnoldi (Sorensen, 1992) on
 *   @f$A@f$ (on @f$B^{-1}A@f$ with @f$B@f$) with exact shifts applied by
 *   implicit single- and double-shift QR steps, full reorthogonalisation
 *   in the @f$B@f$ inner product, for EigenProblem::kNonsymmetric, every
 *   EigenWhich;
 * - kLobpcg: the locally optimal block preconditioned conjugate gradient
 *   method (Knyazev, 2001) on a block of EigenOptions::count vectors, with
 *   an optional symmetric positive definite preconditioner
 *   (EigenOptions::preconditioner, @f$T \approx A^{-1}@f$), for
 *   EigenProblem::kSymmetric, EigenWhich::kSmallestReal or kLargestReal.
 * EigenWhich::kNearestShift makes Lanczos and Arnoldi work on the
 * shift-and-invert operator @f$(A - \sigma B)^{-1} B@f$, whose eigenvalues
 * @f$1 / (\lambda - \sigma)@f$ of largest magnitude are those nearest
 * @f$\sigma@f$. Lanczos and Arnoldi choose the wanted Ritz values
 * @f$\theta@f$ of the operator in the order below of the eigenvalues
 * they stand for: @f$\theta@f$ itself, or @f$\sigma + 1/\theta@f$ for
 * shift and invert (@f$\theta = 0@f$ the least wanted). Any other
 * combination is refused with ErrorCode::kInvalidArgument.
 *
 * **Inner solves.** Where an operator must be inverted, each application
 * is a solve by SolveKrylov() (krylov.h) from @f$x = 0@f$: PCG with
 * @f$B@f$, MINRES with @f$A - \sigma B@f$ for a symmetric problem and
 * GMRES(@f$\min(m_i, n)@f$), @f$m_i@f$ = EigenOptions::inner_restart, for
 * a non-symmetric one, with the relative tolerance
 * EigenOptions::inner_tolerance and at most
 * EigenOptions::inner_max_iterations iterations; @f$\sigma@f$ is rounded to
 * `T`. An inner solve that SolveKrylov() reports with
 * ErrorCode::kNumerical ends the call with EigenOutcome::kInnerSolve and
 * EigenReport::inner_outcome and inner_breakdown naming why; a failure
 * of @f$A@f$ or @f$B@f$ inside an inner solve is returned unchanged
 * instead (the first one, kept by the wrapper the inner solve applies),
 * whatever its code. This is how a
 * shift at or numerically at an eigenvalue (a singular or numerically
 * singular @f$A - \sigma B@f$) and a @f$B@f$ that PCG finds not positive
 * definite are reported. A shift near an eigenvalue whose shifted solves
 * still meet their tolerance is not an error: inverse iteration then
 * converges fast.
 *
 * **Acceptance.** Every candidate pair is assessed the same way, whatever
 * the method:
 * 1. its vector is normalised: @f$x^T B x = 1@f$ with @f$B@f$, otherwise
 *    @f$\|x\|_2 = 1@f$ (for a complex vector @f$x = x_r + i x_i@f$,
 *    @f$x^H B x = x_r^T B x_r + x_i^T B x_i = 1@f$), the scale formed in
 *    `double` and the vector rounded to `T`;
 * 2. its sign is fixed. For a real vector this is a rounded comparison in
 *    `double`, not an exact property: with the elements of the rounded
 *    vector converted to `double` (exactly), @f$M = \max_i |x_i|@f$ and the
 *    threshold @f$t = \mathrm{fl}(M \cdot (1 - 2^{-10}))@f$ (one `double`
 *    multiplication, round to nearest), the element of least index with
 *    @f$|x_i| \ge t@f$ is made positive (the vector is negated when it is
 *    negative). An element just below @f$(1 - 2^{-10}) M@f$ can meet
 *    @f$t@f$. A complex vector is multiplied by a unit number that makes
 *    one element real and positive (its imaginary part there set to 0);
 *    the rounding of this multiplication to `T` changes each modulus by
 *    less than a relative @f$2^{-20}@f$, so what is guaranteed is only a
 *    property of the returned vector: that element is real and positive,
 *    its modulus at least @f$(1 - 2^{-10})(1 - 2^{-20}) M@f$, and every
 *    earlier modulus below @f$(1 - 2^{-10})(1 + 2^{-20}) M@f$ (@f$M@f$ of
 *    the returned vector);
 * 3. @f$\lambda@f$ is the Rayleigh quotient @f$x^H A x / x^H B x@f$ of
 *    that rounded vector, evaluated from Apply() in `double`;
 * 4. its residual @f$\rho = \|A x - \lambda B x\|_2@f$ is evaluated in
 *    `double` from @f$A x@f$ and @f$B x@f$ computed by Apply() on the
 *    returned vector, and the pair is converged exactly when
 *    @f[ \rho \le \max(\tau_a, \tau_r |\lambda| \|B x\|_2) @f]
 *    (@f$\|x\|_2@f$ without @f$B@f$), @f$\tau_r@f$ and @f$\tau_a@f$ the
 *    relative and absolute tolerances of EigenOptions.
 * Arnoldi works with conjugate groups: a single real Ritz value, or a
 * complex conjugate pair of Ritz values as GeneralEigenvalues() returns
 * them (adjacent, positive imaginary part first). Both members of a
 * selected pair are assessed: the member listed first (positive imaginary
 * part of the Ritz value) by steps 1 to 4, the other as its conjugate
 * vector (already normalised and rotated) by steps 3 and 4. The returned
 * values, vectors and residuals are those of this assessment.
 * Only it reports convergence: estimates a method carries only decide when
 * to assess.
 *
 * **Order.** The returned pairs are sorted, the first the most wanted:
 * kLargestMagnitude by decreasing @f$|\lambda|@f$, kLargestReal by
 * decreasing @f$\mathrm{Re}\,\lambda@f$, kSmallestReal by increasing
 * @f$\mathrm{Re}\,\lambda@f$, kNearestShift by increasing
 * @f$|\lambda - \sigma|@f$; equal keys by decreasing real part
 * (kNearestShift and kSmallestReal: increasing), then decreasing
 * @f$|\mathrm{Im}\,\lambda|@f$, then decreasing imaginary part, so a
 * conjugate pair (equal key and real part) is adjacent with the positive
 * imaginary part first. Arnoldi sorts its assessed conjugate groups as
 * units by the first member (the one with the positive assessed imaginary
 * part), so both members of a pair stay adjacent, that member first, even
 * when rounding gives them different keys; only then is the list cut to
 * @f$k@f$, so when the last returned slot falls inside a conjugate pair
 * only its first member is returned.
 *
 * **Restarts, invariant subspaces and deflation.**
 * - Lanczos and Arnoldi build a basis of @f$m@f$ vectors
 *   (EigenOptions::subspace, by default @f$\min(n, \max(2k+1, 20))@f$ for
 *   Lanczos and @f$\min(n, \max(2k+2, 20))@f$ for Arnoldi, @f$k@f$ the
 *   count), assess the @f$k@f$ most wanted Ritz pairs, and restart when
 *   they have not all converged: Lanczos keeps the @f$k + \lfloor (m -
 *   k)/2 \rfloor@f$ most wanted Ritz vectors (at most @f$m - 1@f$) and
 *   the last basis vector; Arnoldi orders its conjugate groups by the
 *   mapped eigenvalue of their first member, selects the most wanted
 *   groups that cover @f$k@f$ slots (@f$k + 1@f$ values when the last is
 *   a pair), assesses all of them, applies the values of the other
 *   groups as shifts (one per pair) and keeps as many vectors as it
 *   selected values. EigenOptions::max_iterations is the
 *   most restarts. kMaxEigenSubspace bounds an explicit
 *   EigenOptions::subspace; the default can exceed it for @f$k > 511@f$.
 * - A new basis vector whose @f$B@f$-norm after orthogonalisation is at
 *   most @f$\min(n u, 1/16)@f$ (@f$u@f$ the unit roundoff of `T`) times
 *   its norm before (an invariant subspace) is not a failure: it is
 *   replaced, with coupling 0, by the first of three deterministic
 *   pseudo-random vectors and then the coordinate vectors @f$e_0, e_1,
 *   \dots@f$ that passes the same test after orthogonalisation against the
 *   basis, so the process continues (a start vector that fails it, a zero
 *   one included, is replaced the same way); when the basis already spans
 *   the whole space (or its complement of the deflated vectors), or none
 *   of these vectors passes, the process stops there and its Ritz pairs
 *   are assessed.
 * - Lanczos with EigenOptions::deflation_check (the default) verifies the
 *   result against missed copies of multiple eigenvalues, which a single
 *   start vector cannot see: once the @f$k@f$ pairs have converged it runs
 *   Lanczos again for one pair on the operator deflated by them (every
 *   vector orthogonalised against them in the @f$B@f$ inner product), from
 *   a new start vector. When the pair found has converged and is more
 *   wanted than the least wanted kept pair by more than the sum of their
 *   estimates @f$\rho / \|Bx\|_2@f$ (in the key of the order above), it
 *   replaces that pair and the check is repeated; otherwise the checks
 *   end. A check that does not converge within max_iterations restarts
 *   also ends them. At most @f$k + 1@f$ checks run, and only while
 *   @f$k < n@f$.
 * - LOBPCG drops from its search basis a direction whose @f$B@f$-norm after
 *   orthogonalisation against the basis is at most @f$\sqrt{u}@f$ times its
 *   norm before, and leaves the converged columns out of the residual
 *   block (soft locking). EigenOptions::max_iterations is the most
 *   iterations of power iteration, inverse iteration and LOBPCG.
 *
 * **Start vectors.** EigenOptions::start, when given, is the start vector
 * (the first column of LOBPCG's block); otherwise, and for every further
 * vector a method needs, the vectors are a fixed pseudo-random sequence
 * with elements in @f$[-1, 1)@f$, so a call is deterministic. Power and
 * inverse iteration converge to the pair the components of their start
 * select.
 *
 * **Outcomes.** SolveEigen() returns OK exactly when every returned pair
 * converged (EigenOutcome::kConverged). Otherwise it returns
 * ErrorCode::kNumerical with EigenReport::outcome
 * - EigenOutcome::kNotConverged: the iteration or restart limit was
 *   reached, or a Lanczos or Arnoldi basis spanned the space (or no new
 *   vector was found) without every pair meeting its criterion, or fewer
 *   than @f$k@f$ pairs were found: the outputs hold the most wanted pairs
 *   found, each assessed as above (slots without a pair hold NaN, their
 *   imaginary parts 0), and EigenReport::converged counts those that met
 *   their criterion;
 * - EigenOutcome::kInnerSolve: an inner solve failed (above);
 * - EigenOutcome::kNotFinite: a scalar the method formed (a norm, an inner
 *   product, a Rayleigh quotient, a projected matrix, a residual) is not
 *   finite;
 * - EigenOutcome::kIndefinite: @f$x^T B x \le 0@f$ was found for a vector
 *   @f$x \ne 0@f$;
 * - EigenOutcome::kZeroVector: an iterate of power or inverse iteration
 *   (the start vector, or the result of an inner solve) is exactly zero.
 * For the last four the outputs are unspecified. A failure of an operator
 * (its Status), of a dense routine of foundation.linalg or of an inner
 * solve other than ErrorCode::kNumerical is returned unchanged; the outputs
 * and the report are then unspecified.
 *
 * **Checks.** Before any work, writing neither the outputs nor the report
 * and calling no operator, SolveEigen() refuses:
 * - with ErrorCode::kInvalidArgument: an EigenMethod, EigenProblem or
 *   EigenWhich outside its enumerators; a combination the list above does
 *   not have; a count other than 1 for power and inverse iteration; a
 *   count below 1 or above @f$n@f$; a subspace other than 0 outside
 *   @f$[k + 1, \mathrm{kMaxEigenSubspace}]@f$ for Lanczos or
 *   @f$[k + 2, \mathrm{kMaxEigenSubspace}]@f$ for Arnoldi; a tolerance or
 *   inner tolerance negative or outside the numeric domain; a shift
 *   outside the numeric domain of `T`; a negative max_iterations or
 *   inner_max_iterations; an inner_restart outside 1 to kMaxKrylovRestart;
 *   a preconditioner for a method other than LOBPCG; vectors not stored by
 *   columns (stride 1 down a column, leading dimension at least @f$n@f$);
 *   outputs whose memory spans overlap each other, the start vector, the
 *   report, or memory an operator reads
 *   (LinearOperator::SharesMemoryWith());
 * - with ErrorCode::kShape: an @f$A@f$, @f$B@f$ or preconditioner that is
 *   not square of order @f$n@f$; a start vector of another extent; a
 *   EigenOutputs::values or residuals of other than @f$k@f$ elements or
 *   vectors other than @f$n \times k@f$; for EigenProblem::kNonsymmetric
 *   values_imag of other than @f$k@f$ elements or vectors_imag other than
 *   @f$n \times k@f$; for EigenProblem::kSymmetric values_imag or
 *   vectors_imag that neither have no elements (extent 0, or
 *   @f$n \times 0@f$, @f$0 \times k@f$ and @f$0 \times 0@f$ for
 *   vectors_imag) nor are of those extents (then they are set to 0);
 * - with ErrorCode::kMemoryAccess: an operator, the start vector or an
 *   output outside host memory.
 *
 * **Numeric domain.** The tolerances and the shift are scalar parameters
 * and are checked as above (InOperatorDomain()). The elements of the
 * operators and of the start vector are a precondition and are not
 * scanned. No intermediate is scaled: where one overflows or underflows the
 * result is unspecified but memory-safe, and a non-finite scalar is
 * reported as EigenOutcome::kNotFinite.
 *
 * **Arithmetic.** Vectors are of the operator's scalar type `T`; inner
 * products, norms and the small dense problems (the projected matrices,
 * their eigenvalues by SymmetricEigen() and GeneralEigenvalues() of
 * foundation.linalg, the shifted QR steps and the Ritz vectors of the
 * Hessenberg matrix by inverse iteration in complex arithmetic) are in
 * `double`. The temporaries (@f$O(m n)@f$ elements, @f$O(k n)@f$ for
 * LOBPCG) are held in `std::vector`; a failure to allocate them
 * terminates.
 *
 * **Accuracy.** A converged pair has a small residual; how close
 * @f$\lambda@f$ is to an eigenvalue follows from it and the problem: for a
 * symmetric standard problem some eigenvalue lies within @f$\rho@f$ of
 * @f$\lambda@f$, for a symmetric generalised one (symmetric @f$A@f$,
 * symmetric positive definite @f$B@f$) within
 * @f$\rho / \sqrt{\lambda_{\min}(B)}@f$, for a non-symmetric one whose
 * @f$B^{-1} A = V D V^{-1}@f$ is diagonalisable within
 * @f$\kappa_2(V) \|B^{-1}\|_2 \rho / \|x\|_2@f$ (Bauer–Fike;
 * @f$B = I@f$ for a standard problem). Nothing is claimed for a defective
 * pencil, nor about the number of iterations.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_EIGEN_H_
#define IMCE_KERNELS_ALGEBRA_EIGEN_H_

#include <algorithm>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <utility>
#include <vector>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/linalg/blas_options.h"
#include "imce/foundation/linalg/dense_factor.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/algebra/krylov.h"
#include "imce/kernels/algebra/linear_operator.h"

namespace imce {

/**
 * @brief The methods of SolveEigen().
 * @ingroup imce_kernels
 */
enum class EigenMethod : std::uint8_t {
  kPower,    ///< Power iteration.
  kInverse,  ///< Inverse iteration with a fixed shift.
  kLanczos,  ///< Thick-restart Lanczos (symmetric problems).
  kArnoldi,  ///< Implicitly restarted Arnoldi (non-symmetric problems).
  kLobpcg,   ///< LOBPCG (symmetric problems).
};

/**
 * @brief The problem classes of SolveEigen().
 * @ingroup imce_kernels
 */
enum class EigenProblem : std::uint8_t {
  kSymmetric,     ///< Symmetric @f$A@f$, optionally SPD @f$B@f$.
  kNonsymmetric,  ///< General real @f$A@f$, optionally SPD @f$B@f$.
};

/**
 * @brief Which eigenvalues SolveEigen() looks for.
 * @ingroup imce_kernels
 */
enum class EigenWhich : std::uint8_t {
  kLargestMagnitude,  ///< Largest @f$|\lambda|@f$.
  kLargestReal,       ///< Largest real part.
  kSmallestReal,      ///< Smallest real part.
  kNearestShift,      ///< Nearest the shift @f$\sigma@f$.
};

/**
 * @brief How SolveEigen() ended.
 * @ingroup imce_kernels
 */
enum class EigenOutcome : std::uint8_t {
  kNotRun,        ///< The call was refused, or has not ended.
  kConverged,     ///< Every returned pair met its criterion.
  kNotConverged,  ///< The iteration or restart limit was reached.
  kInnerSolve,    ///< An inner solve failed.
  kNotFinite,     ///< A scalar the method formed is not finite.
  kIndefinite,    ///< @f$x^T B x \le 0@f$ for some @f$x \ne 0@f$.
  kZeroVector,    ///< An iterate of power or inverse iteration is zero.
};

/// The largest subspace of Lanczos and Arnoldi.
/// @ingroup imce_kernels
inline constexpr std::int64_t kMaxEigenSubspace = 1024;

/**
 * @brief The options of SolveEigen().
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct EigenOptions {
  /// The method.
  EigenMethod method = EigenMethod::kLanczos;
  /// The problem class.
  EigenProblem problem = EigenProblem::kSymmetric;
  /// Which eigenvalues are wanted.
  EigenWhich which = EigenWhich::kLargestReal;
  /// @f$B@f$ of a generalised problem, or null; not owned.
  const LinearOperator<T>* b = nullptr;
  /// The shift @f$\sigma@f$ of kInverse and EigenWhich::kNearestShift.
  double shift = 0.0;
  /// The number @f$k@f$ of pairs.
  index_t count = 1;
  /// The basis size @f$m@f$ of Lanczos and Arnoldi; 0 for the default.
  std::int64_t subspace = 0;
  /// @f$\tau_r@f$ of the acceptance criterion.
  double relative_tolerance = std::same_as<T, float> ? 1e-4 : 1e-8;
  /// @f$\tau_a@f$ of the acceptance criterion.
  double absolute_tolerance = 0.0;
  /// The most iterations (power, inverse, LOBPCG) or restarts (Lanczos,
  /// Arnoldi); 0 only assesses the start (the first basis).
  std::int64_t max_iterations = 1000;
  /// Whether Lanczos checks for missed copies of multiple eigenvalues.
  bool deflation_check = true;
  /// LOBPCG's preconditioner @f$T \approx A^{-1}@f$, or null; not owned.
  const LinearOperator<T>* preconditioner = nullptr;
  /// The start vector, or null; not owned.
  const ReadOnlyArrayView<T, 1>* start = nullptr;
  /// The relative tolerance of the inner solves. The float default 1e-4
  /// is not reachable for every operator: it can lie at the residual
  /// floor of @f$A - \sigma B@f$ in float rounding. An inner solve that
  /// does not meet it fails as described under "Inner solves" (the call
  /// ends with EigenOutcome::kInnerSolve); pairs are never reported as
  /// converged from it.
  double inner_tolerance = std::same_as<T, float> ? 1e-4 : 1e-12;
  /// The most iterations of an inner solve.
  std::int64_t inner_max_iterations = 10000;
  /// The restart length of an inner GMRES solve.
  std::int64_t inner_restart = 50;
};

/**
 * @brief Where SolveEigen() writes the pairs, all in host memory.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct EigenOutputs {
  /// Real parts of the eigenvalues, @f$k@f$ elements.
  ArrayView<double, 1> values;
  /// Imaginary parts, @f$k@f$ elements (empty allowed when symmetric).
  ArrayView<double, 1> values_imag;
  /// Real parts of the vectors, @f$n \times k@f$, stored by columns.
  ArrayView<T, 2> vectors;
  /// Imaginary parts, @f$n \times k@f$ (empty allowed when symmetric).
  ArrayView<T, 2> vectors_imag;
  /// The residual @f$\rho@f$ of each pair, @f$k@f$ elements.
  ArrayView<double, 1> residuals;
};

/**
 * @brief What SolveEigen() did; written only after its checks.
 * @ingroup imce_kernels
 */
struct EigenReport {
  /// How the call ended.
  EigenOutcome outcome = EigenOutcome::kNotRun;
  /// The returned pairs that met their criterion.
  index_t converged = 0;
  /// Iterations (power, inverse, LOBPCG) or applications of the
  /// (transformed) operator to basis vectors (Lanczos, Arnoldi).
  std::int64_t iterations = 0;
  /// Restarts of Lanczos and Arnoldi, the deflation checks included.
  std::int64_t restarts = 0;
  /// Deflation checks of Lanczos.
  std::int64_t deflation_checks = 0;
  /// Calls of Apply() on @f$A@f$, those inside inner solves included.
  std::int64_t operator_applications = 0;
  /// Calls of Apply() on @f$B@f$, those inside inner solves included.
  std::int64_t b_applications = 0;
  /// Calls of Apply() on the preconditioner.
  std::int64_t preconditioner_applications = 0;
  /// Inner solves.
  std::int64_t inner_solves = 0;
  /// Iterations of the inner solves, summed.
  std::int64_t inner_iterations = 0;
  /// The outcome of the last inner solve.
  KrylovOutcome inner_outcome = KrylovOutcome::kNotRun;
  /// The breakdown of the last inner solve.
  KrylovBreakdown inner_breakdown = KrylovBreakdown::kNone;
};

namespace internal_eigen {

/**
 * @brief The operator @f$A - \sigma B@f$ (@f$B = I@f$ when null) of the
 *   inner solves, counting the applications of @f$A@f$ and @f$B@f$ and
 *   keeping the first failure of either, so that it is returned unchanged.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class Shifted final : public LinearOperator<T> {
 public:
  /**
   * @brief The operator.
   * @param[in] a @f$A@f$, square, in host memory.
   * @param[in] b @f$B@f$ of the same order, or null.
   * @param[in] sigma @f$\sigma@f$.
   * @param[in,out] a_count Counts the applications of @f$A@f$.
   * @param[in,out] b_count Counts the applications of @f$B@f$.
   * @param[out] failure Receives the first failure of @f$A@f$ or @f$B@f$.
   * @ingroup imce_kernels
   */
  Shifted(const LinearOperator<T>& a, const LinearOperator<T>* b, T sigma,
          std::int64_t* a_count, std::int64_t* b_count,
          Status* failure) noexcept
      : LinearOperator<T>(a.rows(), a.cols(), MemorySpace::kHost),
        a_(&a),
        b_(b),
        sigma_(sigma),
        a_count_(a_count),
        b_count_(b_count),
        failure_(failure) {}

 private:
  [[nodiscard]] Status Keep(Status status) const noexcept {
    if (!status.ok() && failure_->ok()) {
      *failure_ = status;
    }
    return status;
  }

  [[nodiscard]] Status ApplyChecked(
      bool transpose, T alpha, const ReadOnlyArrayView<T, 1>& x, T beta,
      const ArrayView<T, 1>& y) const noexcept override {
    const Transpose op = transpose ? Transpose::kTranspose : Transpose::kNo;
    ++*a_count_;
    Status applied = a_->Apply(op, alpha, x, beta, y);
    if (!applied.ok() || sigma_ == T{0}) {
      return Keep(applied);
    }
    const T scale = -(alpha * sigma_);
    if (b_ == nullptr) {
      for (index_t i = 0; i < y.extent(0); ++i) {
        y(i) = y(i) + (scale * x(i));
      }
      return Status::Ok();
    }
    ++*b_count_;
    return Keep(b_->Apply(op, scale, x, T{1}, y));
  }

  [[nodiscard]] Status DiagonalChecked(
      const ArrayView<T, 1>& d) const noexcept override {
    Status own = a_->Diagonal(d);
    if (!own.ok()) {
      return Keep(own);
    }
    std::vector<T> bd(static_cast<std::size_t>(d.extent(0)), T{1});
    if (b_ != nullptr) {
      Result<Extents<1>> extents = MakeExtents(d.extent(0));
      Result<Layout<1>> layout = MakeLayout(*extents);
      Result<ArrayView<T, 1>> view = MakeArrayView(
          View<T>(bd.data(), d.extent(0), MemorySpace::kHost), *layout);
      Status diagonal = b_->Diagonal(*view);
      if (!diagonal.ok()) {
        return Keep(diagonal);
      }
    }
    for (index_t i = 0; i < d.extent(0); ++i) {
      d(i) = d(i) - (sigma_ * bd[static_cast<std::size_t>(i)]);
    }
    return Status::Ok();
  }

  [[nodiscard]] Status ScaleChecked(bool transpose,
                                    T alpha) const noexcept override {
    const Transpose op = transpose ? Transpose::kTranspose : Transpose::kNo;
    Status own = a_->CheckScale(op, alpha);
    if (!own.ok() || sigma_ == T{0}) {
      return own;
    }
    const T scale = -(alpha * sigma_);
    if (!InOperatorDomain(scale)) {
      return Status(ErrorCode::kInvalidArgument,
                    "alpha sigma is outside the numeric domain");
    }
    return b_ == nullptr ? Status::Ok() : b_->CheckScale(op, scale);
  }

  [[nodiscard]] bool SharesMemoryChecked(
      const ArrayView<T, 1>& v) const noexcept override {
    return a_->SharesMemoryWith(v) ||
           (b_ != nullptr && b_->SharesMemoryWith(v));
  }

  const LinearOperator<T>* a_;
  const LinearOperator<T>* b_;
  T sigma_;
  std::int64_t* a_count_;
  std::int64_t* b_count_;
  Status* failure_;
};

/**
 * @brief The conjugate groups of the eigenvalues @f$w_r + i w_i@f$ of a
 *   real matrix as GeneralEigenvalues() returns them: entry i with
 *   @f$w_i > 0@f$ followed by its exact conjugate forms a pair (size 2),
 *   every other entry a group of its own (size 1).
 * @param[in] wr The real parts (m entries).
 * @param[in] wi The imaginary parts (m entries).
 * @return The sizes of the groups, in order; they sum to m.
 * @ingroup imce_kernels
 */
inline std::vector<index_t> ConjugateGroups(const std::vector<double>& wr,
                                            const std::vector<double>& wi) {
  std::vector<index_t> sizes;
  const std::size_t m = wr.size();
  for (std::size_t i = 0; i < m;) {
    const bool pair =
        wi[i] > 0.0 && i + 1 < m && wr[i + 1] == wr[i] && wi[i + 1] == -wi[i];
    sizes.push_back(pair ? 2 : 1);
    i += pair ? 2U : 1U;
  }
  return sizes;
}

/**
 * @brief Stable sort of consecutive runs of `items` as units, each run
 *   placed by its first item.
 * @param[in,out] items The items, runs of the given sizes in order.
 * @param[in] sizes The run sizes (summing to the number of items).
 * @param[in] before The strict weak order of first items.
 * @ingroup imce_kernels
 */
template <class U, class Less>
void SortRuns(std::vector<U>& items, const std::vector<index_t>& sizes,
              Less before) {
  std::vector<std::pair<std::size_t, std::size_t>> runs;  // first, size
  runs.reserve(sizes.size());
  std::size_t first = 0;
  for (const index_t size : sizes) {
    runs.emplace_back(first, static_cast<std::size_t>(size));
    first += static_cast<std::size_t>(size);
  }
  std::stable_sort(runs.begin(), runs.end(),
                   [&items, &before](const auto& x, const auto& y) {
                     return before(items[x.first], items[y.first]);
                   });
  std::vector<U> sorted;
  sorted.reserve(items.size());
  for (const auto& [start, size] : runs) {
    for (std::size_t i = start; i < start + size; ++i) {
      sorted.push_back(std::move(items[i]));
    }
  }
  items = std::move(sorted);
}

/**
 * @brief LU factorisation with partial pivoting of a complex m x m matrix
 *   stored by columns, in place: whole rows are exchanged (the stored
 *   multipliers too), and a pivot of modulus below `tiny` is replaced by
 *   `tiny`.
 * @param[in,out] lu The matrix; on return L (unit, below the diagonal)
 *   and U.
 * @param[in] m The order.
 * @param[out] piv The row exchanged with row k at step k.
 * @param[in] tiny The smallest pivot modulus.
 * @ingroup imce_kernels
 */
inline void LuFactor(std::vector<std::complex<double>>& lu, index_t m,
                     std::vector<index_t>& piv, double tiny) noexcept {
  using C = std::complex<double>;
  const auto z = [](index_t i) { return static_cast<std::size_t>(i); };
  for (index_t k = 0; k < m; ++k) {
    index_t p = k;
    for (index_t i = k + 1; i < m; ++i) {
      if (std::abs(lu[z(i + (k * m))]) > std::abs(lu[z(p + (k * m))])) {
        p = i;
      }
    }
    piv[z(k)] = p;
    if (p != k) {
      for (index_t j = 0; j < m; ++j) {
        std::swap(lu[z(k + (j * m))], lu[z(p + (j * m))]);
      }
    }
    if (std::abs(lu[z(k + (k * m))]) < tiny) {
      lu[z(k + (k * m))] = C(tiny, 0.0);
    }
    const C pivot = lu[z(k + (k * m))];
    for (index_t i = k + 1; i < m; ++i) {
      const C f = lu[z(i + (k * m))] / pivot;
      lu[z(i + (k * m))] = f;
      for (index_t j = k + 1; j < m; ++j) {
        lu[z(i + (j * m))] -= f * lu[z(k + (j * m))];
      }
    }
  }
}

/**
 * @brief Solves with the factors of LuFactor() in place: the row
 *   exchanges are applied in full first (LuFactor() exchanges whole rows),
 *   then the forward substitution with L and the back substitution with U.
 * @param[in] lu The factors.
 * @param[in] m The order.
 * @param[in] piv The row exchanges.
 * @param[in,out] y The right-hand side; on return the solution.
 * @ingroup imce_kernels
 */
inline void LuSolve(const std::vector<std::complex<double>>& lu, index_t m,
                    const std::vector<index_t>& piv,
                    std::vector<std::complex<double>>& y) noexcept {
  const auto z = [](index_t i) { return static_cast<std::size_t>(i); };
  for (index_t k = 0; k < m; ++k) {
    std::swap(y[z(k)], y[z(piv[z(k)])]);
  }
  for (index_t k = 0; k < m; ++k) {
    for (index_t i = k + 1; i < m; ++i) {
      y[z(i)] -= lu[z(i + (k * m))] * y[z(k)];
    }
  }
  for (index_t k = m - 1; k >= 0; --k) {
    for (index_t j = k + 1; j < m; ++j) {
      y[z(k)] -= lu[z(k + (j * m))] * y[z(j)];
    }
    y[z(k)] /= lu[z(k + (k * m))];
  }
}

/**
 * @brief One eigenpair candidate and its assessment.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct Pair {
  /// @f$\lambda@f$.
  std::complex<double> lambda;
  /// The real part of the vector.
  std::vector<T> xr;
  /// The imaginary part of the vector; empty for a real vector.
  std::vector<T> xi;
  /// @f$A x@f$ of a real vector, after the assessment.
  std::vector<T> ax;
  /// @f$B x@f$ (or @f$x@f$) of a real vector, after the assessment.
  std::vector<T> bx;
  /// @f$\rho@f$.
  double residual = std::numeric_limits<double>::quiet_NaN();
  /// @f$\|B x\|_2@f$ (or @f$\|x\|_2@f$).
  double scale = std::numeric_limits<double>::quiet_NaN();
  /// Whether @f$\rho@f$ met the criterion.
  bool converged = false;
  /// The conjugate pair this pair belongs to (the same value for both
  /// members, adjacent, the first returned first); -1 for none.
  index_t group = -1;
};

/**
 * @brief The work of SolveEigen() after its checks (see eigen.h).
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class Solver {
 public:
  /**
   * @brief A solver for checked arguments.
   * @param[in] a @f$A@f$.
   * @param[in] options The checked options.
   * @param[in,out] report The report being filled.
   * @ingroup imce_kernels
   */
  Solver(const LinearOperator<T>& a, const EigenOptions<T>& options,
         EigenReport& report) noexcept
      : a_(&a), o_(&options), r_(&report), n_(a.rows()) {}

  /**
   * @brief Runs the method and fills `pairs` with the pairs to return,
   *   most wanted first.
   * @param[out] pairs The pairs (count of them, or fewer only when the
   *   last slot fell inside a conjugate pair).
   * @return OK when they all converged; ErrorCode::kNumerical with the
   *   outcome in the report; or a failure returned unchanged.
   * @ingroup imce_kernels
   */
  [[nodiscard]] Status Run(std::vector<Pair<T>>& pairs) noexcept {
    switch (o_->method) {
      case EigenMethod::kPower:
      case EigenMethod::kInverse:
        return RunVector(pairs);
      case EigenMethod::kLanczos:
        return RunLanczos(pairs);
      case EigenMethod::kArnoldi:
        return RunArnoldi(pairs);
      case EigenMethod::kLobpcg:
        return RunLobpcg(pairs);
    }
    return Status(ErrorCode::kInvalidArgument, "an unknown method");
  }

  /**
   * @brief The checks of SolveEigen() (see eigen.h).
   * @param[in] a @f$A@f$.
   * @param[in] o The options.
   * @param[in] out The outputs.
   * @param[in] report The report (only its address is read).
   * @return OK, or the refusal.
   * @ingroup imce_kernels
   */
  [[nodiscard]] static Status Check(const LinearOperator<T>& a,
                                    const EigenOptions<T>& o,
                                    const EigenOutputs<T>& out,
                                    const EigenReport& report) noexcept {
    if (Status options = CheckOptions(o); !options.ok()) {
      return options;
    }
    if (Status operators = CheckOperators(a, o); !operators.ok()) {
      return operators;
    }
    if (Status outputs = CheckOutputs(a.rows(), o, out); !outputs.ok()) {
      return outputs;
    }
    return CheckOverlaps(a, o, out, report);
  }

  /**
   * @brief Writes the pairs to the outputs and counts the converged ones.
   * @param[in] pairs The pairs, most wanted first.
   * @param[out] out The checked outputs.
   * @ingroup imce_kernels
   */
  void Write(const std::vector<Pair<T>>& pairs,
             const EigenOutputs<T>& out) const noexcept {
    const index_t k = o_->count;
    const bool values_imag = out.values_imag.extent(0) != 0;
    const bool vectors_imag = !Empty(out.vectors_imag);
    r_->converged = 0;
    for (index_t j = 0; j < k; ++j) {
      const bool have = Z(j) < pairs.size();
      const double nan = std::numeric_limits<double>::quiet_NaN();
      out.values(j) = have ? pairs[Z(j)].lambda.real() : nan;
      out.residuals(j) = have ? pairs[Z(j)].residual : nan;
      if (values_imag) {
        out.values_imag(j) = have ? pairs[Z(j)].lambda.imag() : 0.0;
      }
      for (index_t i = 0; i < n_; ++i) {
        out.vectors(i, j) =
            have ? pairs[Z(j)].xr[Z(i)] : std::numeric_limits<T>::quiet_NaN();
        if (vectors_imag) {
          const bool complex = have && !pairs[Z(j)].xi.empty();
          out.vectors_imag(i, j) = complex ? pairs[Z(j)].xi[Z(i)] : T{0};
        }
      }
      if (have && pairs[Z(j)].converged) {
        ++r_->converged;
      }
    }
  }

 private:
  using C = std::complex<double>;

  // ------------------------------------------------------------ checks

  [[nodiscard]] static bool Tolerance(double t) noexcept {
    return t >= 0.0 && InOperatorDomain(t);
  }

  [[nodiscard]] static Status Invalid(const char* what) noexcept {
    return Status(ErrorCode::kInvalidArgument, what);
  }

  [[nodiscard]] static Status CheckScalars(const EigenOptions<T>& o) noexcept {
    if (!Tolerance(o.relative_tolerance) || !Tolerance(o.absolute_tolerance) ||
        !Tolerance(o.inner_tolerance)) {
      return Invalid("a tolerance is negative or outside the numeric domain");
    }
    const T shift = static_cast<T>(o.shift);
    if (!InOperatorDomain(o.shift) || !InOperatorDomain(shift) ||
        (shift == T{0}) != (o.shift == 0.0)) {
      return Invalid("the shift is outside the numeric domain");
    }
    if (o.max_iterations < 0 || o.inner_max_iterations < 0) {
      return Invalid("an iteration limit is negative");
    }
    if (o.inner_restart < 1 || o.inner_restart > kMaxKrylovRestart) {
      return Invalid("inner_restart is outside 1 to kMaxKrylovRestart");
    }
    return Status::Ok();
  }

  [[nodiscard]] static Status CheckMethod(const EigenOptions<T>& o) noexcept {
    const bool symmetric = o.problem == EigenProblem::kSymmetric;
    switch (o.method) {
      case EigenMethod::kPower:
        if (o.which != EigenWhich::kLargestMagnitude || o.count != 1) {
          return Invalid("power iteration finds one kLargestMagnitude pair");
        }
        break;
      case EigenMethod::kInverse:
        if (o.which != EigenWhich::kNearestShift || o.count != 1) {
          return Invalid("inverse iteration finds one kNearestShift pair");
        }
        break;
      case EigenMethod::kLanczos:
        if (!symmetric) {
          return Invalid("Lanczos solves symmetric problems; use Arnoldi");
        }
        break;
      case EigenMethod::kArnoldi:
        if (symmetric) {
          return Invalid("Arnoldi solves non-symmetric problems; use Lanczos");
        }
        break;
      case EigenMethod::kLobpcg:
        if (!symmetric || (o.which != EigenWhich::kSmallestReal &&
                           o.which != EigenWhich::kLargestReal)) {
          return Invalid(
              "LOBPCG finds the smallest or largest of a symmetric problem");
        }
        break;
    }
    if (o.preconditioner != nullptr && o.method != EigenMethod::kLobpcg) {
      return Invalid("only LOBPCG takes a preconditioner");
    }
    return Status::Ok();
  }

  [[nodiscard]] static Status CheckOptions(const EigenOptions<T>& o) noexcept {
    if (o.method > EigenMethod::kLobpcg ||
        o.problem > EigenProblem::kNonsymmetric ||
        o.which > EigenWhich::kNearestShift) {
      return Invalid("an option outside its enumerators");
    }
    if (Status scalars = CheckScalars(o); !scalars.ok()) {
      return scalars;
    }
    if (o.count < 1) {
      return Invalid("count is below 1");
    }
    // count > kMaxEigenSubspace leaves no valid explicit subspace (and the
    // sum below cannot overflow).
    const std::int64_t extra = o.method == EigenMethod::kArnoldi ? 2 : 1;
    const std::int64_t least =
        o.count > kMaxEigenSubspace ? kMaxEigenSubspace + 1 : o.count + extra;
    const bool basis =
        o.method == EigenMethod::kLanczos || o.method == EigenMethod::kArnoldi;
    if (o.subspace < 0 || o.subspace > kMaxEigenSubspace ||
        (basis && o.subspace != 0 && o.subspace < least)) {
      return Invalid("the subspace is outside its range");
    }
    if (Status method = CheckMethod(o); !method.ok()) {
      return method;
    }
    return Status::Ok();
  }

  [[nodiscard]] static Status CheckSquare(const LinearOperator<T>* m,
                                          index_t n) noexcept {
    if (m == nullptr) {
      return Status::Ok();
    }
    if (m->rows() != n || m->cols() != n) {
      return Status(ErrorCode::kShape, "an operator is not square of order n");
    }
    if (m->space() != MemorySpace::kHost) {
      return Status(ErrorCode::kMemoryAccess, "an operator is not on the host");
    }
    return Status::Ok();
  }

  [[nodiscard]] static Status CheckOperators(
      const LinearOperator<T>& a, const EigenOptions<T>& o) noexcept {
    const index_t n = a.rows();
    if (Status own = CheckSquare(&a, n); !own.ok()) {
      return own;
    }
    if (o.count > n) {
      return Invalid("count exceeds the order");
    }
    if (Status b = CheckSquare(o.b, n); !b.ok()) {
      return b;
    }
    if (Status t = CheckSquare(o.preconditioner, n); !t.ok()) {
      return t;
    }
    if (o.start != nullptr) {
      if (o.start->extent(0) != n) {
        return Status(ErrorCode::kShape, "the start vector is not of order n");
      }
      if (o.start->space() != MemorySpace::kHost) {
        return Status(ErrorCode::kMemoryAccess,
                      "the start vector is not on the host");
      }
    }
    return Status::Ok();
  }

  // No elements (n x 0, 0 x k or 0 x 0).
  [[nodiscard]] static bool Empty(const ArrayView<T, 2>& v) noexcept {
    return v.extent(0) == 0 || v.extent(1) == 0;
  }

  [[nodiscard]] static bool ByColumns(const ArrayView<T, 2>& v) noexcept {
    return (v.extent(0) <= 1 || v.layout().stride(0) == 1) &&
           (v.extent(1) <= 1 || v.layout().stride(1) >= v.extent(0));
  }

  [[nodiscard]] static Status CheckOutputs(
      index_t n, const EigenOptions<T>& o,
      const EigenOutputs<T>& out) noexcept {
    const index_t k = o.count;
    const bool symmetric = o.problem == EigenProblem::kSymmetric;
    const bool imag_empty = out.values_imag.extent(0) == 0;
    const bool vimag_empty = Empty(out.vectors_imag);
    if (out.values.extent(0) != k || out.residuals.extent(0) != k ||
        out.vectors.extent(0) != n || out.vectors.extent(1) != k ||
        ((!symmetric || !imag_empty) && out.values_imag.extent(0) != k) ||
        ((!symmetric || !vimag_empty) && (out.vectors_imag.extent(0) != n ||
                                          out.vectors_imag.extent(1) != k))) {
      return Status(ErrorCode::kShape, "an output is not of its extents");
    }
    if (out.values.space() != MemorySpace::kHost ||
        out.values_imag.space() != MemorySpace::kHost ||
        out.vectors.space() != MemorySpace::kHost ||
        out.vectors_imag.space() != MemorySpace::kHost ||
        out.residuals.space() != MemorySpace::kHost) {
      return Status(ErrorCode::kMemoryAccess, "an output is not on the host");
    }
    if (!ByColumns(out.vectors) || !ByColumns(out.vectors_imag)) {
      return Invalid("vectors must be stored by columns");
    }
    return Status::Ok();
  }

  // A memory span as bytes [first, last).
  struct Span {
    const unsigned char* first = nullptr;
    const unsigned char* last = nullptr;
    [[nodiscard]] bool Empty() const noexcept { return first == last; }
    [[nodiscard]] bool Overlaps(const Span& o) const noexcept {
      const std::less<> less;
      return !Empty() && !o.Empty() && less(first, o.last) &&
             less(o.first, last);
    }
  };

  template <class V>
  [[nodiscard]] static Span SpanOf(const V& v) noexcept {
    const index_t count = v.layout().required_span();
    if (count == 0) {
      return Span{};
    }
    const auto* first = reinterpret_cast<const unsigned char*>(v.data());
    return Span{first,
                first + (count * static_cast<index_t>(sizeof(*v.data())))};
  }

  [[nodiscard]] static bool ReadBy(const LinearOperator<T>* m,
                                   const Span& s) noexcept {
    if (m == nullptr || s.Empty()) {
      return false;
    }
    const auto bytes = static_cast<index_t>(s.last - s.first);
    const index_t elements = (bytes + static_cast<index_t>(sizeof(T)) - 1) /
                             static_cast<index_t>(sizeof(T));
    // Only the addresses are compared; nothing is read through the view.
    T* first = reinterpret_cast<T*>(const_cast<unsigned char*>(s.first));
    return m->SharesMemoryWith(Host(first, elements));
  }

  [[nodiscard]] static Status CheckOverlaps(
      const LinearOperator<T>& a, const EigenOptions<T>& o,
      const EigenOutputs<T>& out, const EigenReport& report) noexcept {
    const Span spans[5] = {SpanOf(out.values), SpanOf(out.values_imag),
                           SpanOf(out.vectors), SpanOf(out.vectors_imag),
                           SpanOf(out.residuals)};
    const auto* r = reinterpret_cast<const unsigned char*>(&report);
    const Span rs{r, r + sizeof(EigenReport)};
    const Span start = o.start == nullptr ? Span{} : SpanOf(*o.start);
    for (int i = 0; i < 5; ++i) {
      for (int j = i + 1; j < 5; ++j) {
        if (spans[i].Overlaps(spans[j])) {
          return Invalid("outputs share memory");
        }
      }
      if (spans[i].Overlaps(rs) || spans[i].Overlaps(start)) {
        return Invalid("an output shares memory with the report or the start");
      }
      if (ReadBy(&a, spans[i]) || ReadBy(o.b, spans[i]) ||
          ReadBy(o.preconditioner, spans[i])) {
        return Invalid("an output shares memory an operator reads");
      }
    }
    return Status::Ok();
  }

  // ------------------------------------------------------------ basics

  [[nodiscard]] static std::size_t Z(index_t i) noexcept {
    return static_cast<std::size_t>(i);
  }

  template <class U>
  [[nodiscard]] static ArrayView<U, 1> Host(U* data, index_t n) noexcept {
    Result<Extents<1>> extents = MakeExtents(n);
    Result<Layout<1>> layout = MakeLayout(*extents);
    Result<ArrayView<U, 1>> view = MakeArrayView(
        View<U>(n == 0 ? nullptr : data, n, MemorySpace::kHost), *layout);
    return *view;
  }

  [[nodiscard]] static double Dot(const T* x, const T* y, index_t n) noexcept {
    double s = 0.0;
    for (index_t i = 0; i < n; ++i) {
      s += static_cast<double>(x[i]) * static_cast<double>(y[i]);
    }
    return s;
  }

  [[nodiscard]] static double Uniform(std::uint64_t stream,
                                      std::uint64_t index) noexcept {
    std::uint64_t z = 0x243F6A8885A308D3ULL + (stream * 0x9E3779B97F4A7C15ULL) +
                      (index * 0xD1B54A32D192ED03ULL);
    z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
    z ^= z >> 31U;
    return (static_cast<double>(z >> 11U) * 0x1p-52) - 1.0;
  }

  void Random(T* x) noexcept {
    const std::uint64_t stream = stream_++;
    for (index_t i = 0; i < n_; ++i) {
      x[i] = static_cast<T>(Uniform(stream, static_cast<std::uint64_t>(i)));
    }
  }

  void Start(T* x) noexcept {
    if (o_->start != nullptr && !start_used_) {
      start_used_ = true;
      for (index_t i = 0; i < n_; ++i) {
        x[i] = (*o_->start)(i);
      }
      return;
    }
    Random(x);
  }

  [[nodiscard]] bool Generalised() const noexcept { return o_->b != nullptr; }
  [[nodiscard]] bool ShiftInvert() const noexcept {
    return o_->method == EigenMethod::kInverse ||
           o_->which == EigenWhich::kNearestShift;
  }
  [[nodiscard]] static double Unit() noexcept {
    return std::numeric_limits<T>::epsilon() / 2.0;
  }
  // The invariance threshold min(n u, 1/16) of eigen.h.
  [[nodiscard]] double Invariance() const noexcept {
    return std::min(static_cast<double>(n_) * Unit(), 0x1p-4);
  }

  [[nodiscard]] Status Fail(EigenOutcome outcome, const char* what) noexcept {
    r_->outcome = outcome;
    return Status(ErrorCode::kNumerical, what);
  }
  [[nodiscard]] Status NotFinite() noexcept {
    return Fail(EigenOutcome::kNotFinite, "a scalar is not finite");
  }

  [[nodiscard]] Status ApplyA(const T* x, T* y) noexcept {
    ++r_->operator_applications;
    return a_->Apply(Transpose::kNo, T{1}, Host(const_cast<T*>(x), n_), T{0},
                     Host(y, n_));
  }

  [[nodiscard]] Status ApplyB(const T* x, T* y) noexcept {
    if (!Generalised()) {
      std::copy(x, x + n_, y);
      return Status::Ok();
    }
    ++r_->b_applications;
    return o_->b->Apply(Transpose::kNo, T{1}, Host(const_cast<T*>(x), n_), T{0},
                        Host(y, n_));
  }

  // y = M^{-1} rhs by SolveKrylov(), M wrapped in a Shifted that keeps
  // the first failure of an operator, which is returned unchanged.
  [[nodiscard]] Status Inner(const LinearOperator<T>& m, KrylovMethod method,
                             const Status& failure, const T* rhs,
                             T* y) noexcept {
    KrylovOptions<T> ko;
    ko.method = method;
    ko.relative_tolerance = o_->inner_tolerance;
    ko.absolute_tolerance = 0.0;
    ko.max_iterations = o_->inner_max_iterations;
    ko.restart = std::min<std::int64_t>(o_->inner_restart, n_);
    std::fill(y, y + n_, T{0});
    KrylovReport kr;
    Status solved = SolveKrylov(m, AsReadOnly(Host(const_cast<T*>(rhs), n_)),
                                Host(y, n_), ko, kr);
    ++r_->inner_solves;
    if (!failure.ok()) {
      return failure;
    }
    r_->inner_iterations += kr.iterations;
    r_->inner_outcome = kr.outcome;
    r_->inner_breakdown = kr.breakdown;
    if (solved.code() == ErrorCode::kNumerical) {
      return Fail(EigenOutcome::kInnerSolve, "an inner solve failed");
    }
    return solved;
  }

  // y = (A - sigma B)^{-1} rhs.
  [[nodiscard]] Status SolveShifted(const T* rhs, T* y) noexcept {
    Status failure = Status::Ok();
    const Shifted<T> shifted(*a_, o_->b, static_cast<T>(o_->shift),
                             &r_->operator_applications, &r_->b_applications,
                             &failure);
    const KrylovMethod method = o_->problem == EigenProblem::kSymmetric
                                    ? KrylovMethod::kMinres
                                    : KrylovMethod::kGmres;
    return Inner(shifted, method, failure, rhs, y);
  }

  // y = B^{-1} rhs by PCG.
  [[nodiscard]] Status SolveB(const T* rhs, T* y) noexcept {
    Status failure = Status::Ok();
    const Shifted<T> b(*o_->b, nullptr, T{0}, &r_->b_applications, nullptr,
                       &failure);
    return Inner(b, KrylovMethod::kPcg, failure, rhs, y);
  }

  // y = op(x): A x, B^{-1} A x or (A - sigma B)^{-1} B x.
  [[nodiscard]] Status Op(const T* x, T* y) noexcept {
    scratch_.resize(Z(n_));
    if (ShiftInvert()) {
      if (!Generalised()) {
        return SolveShifted(x, y);
      }
      Status bx = ApplyB(x, scratch_.data());
      return bx.ok() ? SolveShifted(scratch_.data(), y) : bx;
    }
    if (!Generalised()) {
      return ApplyA(x, y);
    }
    Status ax = ApplyA(x, scratch_.data());
    return ax.ok() ? SolveB(scratch_.data(), y) : ax;
  }

  // ------------------------------------------------------------ order

  // The key of `which` (larger is more wanted) and its tie-breaks.
  [[nodiscard]] static bool Before(EigenWhich which, double sigma, C a,
                                   C b) noexcept {
    double ka = 0.0;
    double kb = 0.0;
    bool real_up = false;
    switch (which) {
      case EigenWhich::kLargestMagnitude:
        ka = std::abs(a);
        kb = std::abs(b);
        break;
      case EigenWhich::kLargestReal:
        ka = a.real();
        kb = b.real();
        break;
      case EigenWhich::kSmallestReal:
        ka = -a.real();
        kb = -b.real();
        real_up = true;
        break;
      case EigenWhich::kNearestShift:
        ka = -std::abs(a - sigma);
        kb = -std::abs(b - sigma);
        real_up = true;
        break;
    }
    if (ka != kb) {
      return ka > kb;
    }
    if (a.real() != b.real()) {
      return real_up ? a.real() < b.real() : a.real() > b.real();
    }
    if (std::fabs(a.imag()) != std::fabs(b.imag())) {
      return std::fabs(a.imag()) > std::fabs(b.imag());
    }
    return a.imag() > b.imag();
  }

  [[nodiscard]] static double Key(EigenWhich which, double sigma,
                                  C a) noexcept {
    switch (which) {
      case EigenWhich::kLargestMagnitude:
        return std::abs(a);
      case EigenWhich::kLargestReal:
        return a.real();
      case EigenWhich::kSmallestReal:
        return -a.real();
      case EigenWhich::kNearestShift:
        return -std::abs(a - sigma);
    }
    return 0.0;
  }

  // The eigenvalue lambda = sigma + 1/theta (shift and invert; infinite
  // for theta = 0) or lambda = theta a Ritz value theta of the operator
  // stands for; exact conjugates for conjugate values.
  [[nodiscard]] C Mapped(C theta) const noexcept {
    if (!ShiftInvert()) {
      return theta;
    }
    if (theta == C(0.0, 0.0)) {
      return {std::numeric_limits<double>::infinity(), 0.0};
    }
    if (theta.imag() < 0.0) {
      return std::conj(Mapped(std::conj(theta)));
    }
    return C(o_->shift, 0.0) + (C(1.0, 0.0) / theta);
  }

  // Sorts the pairs in the order of eigen.h, a conjugate pair as a unit
  // by its first member (positive imaginary part), and keeps the first
  // count of them (dropping the second member of a pair the last slot
  // falls inside).
  void Sort(std::vector<Pair<T>>& pairs) const noexcept {
    std::vector<index_t> sizes;
    for (std::size_t i = 0; i < pairs.size();) {
      const bool two = pairs[i].group >= 0 && i + 1 < pairs.size() &&
                       pairs[i + 1].group == pairs[i].group;
      sizes.push_back(two ? 2 : 1);
      i += two ? 2U : 1U;
    }
    const EigenWhich which = o_->which;
    const double sigma = o_->shift;
    internal_eigen::SortRuns(
        pairs, sizes, [which, sigma](const Pair<T>& x, const Pair<T>& y) {
          return Before(which, sigma, x.lambda, y.lambda);
        });
    if (pairs.size() > Z(o_->count)) {
      pairs.resize(Z(o_->count));
    }
  }

  // ------------------------------------------------------------ assessment

  [[nodiscard]] index_t SignIndex(const Pair<T>& p) const noexcept {
    const bool complex = !p.xi.empty();
    double largest = 0.0;
    for (index_t i = 0; i < n_; ++i) {
      const double m = complex ? std::hypot(static_cast<double>(p.xr[Z(i)]),
                                            static_cast<double>(p.xi[Z(i)]))
                               : std::fabs(static_cast<double>(p.xr[Z(i)]));
      largest = std::max(largest, m);
    }
    const double bar = largest * (1.0 - 0x1p-10);
    for (index_t i = 0; i < n_; ++i) {
      const double m = complex ? std::hypot(static_cast<double>(p.xr[Z(i)]),
                                            static_cast<double>(p.xi[Z(i)]))
                               : std::fabs(static_cast<double>(p.xr[Z(i)]));
      if (m >= bar) {
        return i;
      }
    }
    return 0;
  }

  [[nodiscard]] double Threshold(C lambda, double scale) const noexcept {
    const double relative = o_->relative_tolerance * std::abs(lambda) * scale;
    return std::max(o_->absolute_tolerance, relative);
  }

  // Normalises a real vector (x^T B x = 1 or ||x||_2 = 1) and fixes its
  // sign; leaves B x in p.bx.
  [[nodiscard]] Status Normalise(Pair<T>& p) noexcept {
    p.bx.resize(Z(n_));
    Status bx = ApplyB(p.xr.data(), p.bx.data());
    if (!bx.ok()) {
      return bx;
    }
    const double s = Dot(p.xr.data(), p.bx.data(), n_);
    if (!std::isfinite(s)) {
      return NotFinite();
    }
    if (!(s > 0.0)) {
      const bool zero =
          std::all_of(p.xr.begin(), p.xr.end(), [](T e) { return e == T{0}; });
      return zero ? Fail(EigenOutcome::kZeroVector, "an iterate is zero")
                  : Fail(EigenOutcome::kIndefinite, "x^T B x <= 0");
    }
    const double scale = 1.0 / std::sqrt(s);
    for (T& e : p.xr) {
      e = static_cast<T>(static_cast<double>(e) * scale);
    }
    const index_t k = SignIndex(p);
    if (p.xr[Z(k)] < T{0}) {
      for (T& e : p.xr) {
        e = -e;
      }
    }
    return ApplyB(p.xr.data(), p.bx.data());
  }

  // The assessment of eigen.h for a real vector.
  [[nodiscard]] Status AssessReal(Pair<T>& p) noexcept {
    Status normalised = Normalise(p);
    if (!normalised.ok()) {
      return normalised;
    }
    p.ax.resize(Z(n_));
    Status ax = ApplyA(p.xr.data(), p.ax.data());
    if (!ax.ok()) {
      return ax;
    }
    const double xbx = Dot(p.xr.data(), p.bx.data(), n_);
    const double lambda = Dot(p.xr.data(), p.ax.data(), n_) / xbx;
    double rr = 0.0;
    double bb = 0.0;
    for (index_t i = 0; i < n_; ++i) {
      const double bxi = static_cast<double>(p.bx[Z(i)]);
      const double ri = static_cast<double>(p.ax[Z(i)]) - (lambda * bxi);
      rr += ri * ri;
      bb += bxi * bxi;
    }
    p.lambda = C(lambda, 0.0);
    p.residual = std::sqrt(rr);
    p.scale = std::sqrt(bb);
    if (!std::isfinite(lambda) || !std::isfinite(p.residual) ||
        !std::isfinite(p.scale)) {
      return NotFinite();
    }
    p.converged = p.residual <= Threshold(p.lambda, p.scale);
    return Status::Ok();
  }

  // x^H B x = x_r^T B x_r + x_i^T B x_i (B symmetric) of a complex vector,
  // leaving B x_r and B x_i in br and bi.
  [[nodiscard]] Result<double> ComplexBNorm2(const Pair<T>& p,
                                             std::vector<T>& br,
                                             std::vector<T>& bi) noexcept {
    br.resize(Z(n_));
    bi.resize(Z(n_));
    Status applied = ApplyB(p.xr.data(), br.data());
    if (applied.ok()) {
      applied = ApplyB(p.xi.data(), bi.data());
    }
    if (!applied.ok()) {
      return applied;
    }
    return Dot(p.xr.data(), br.data(), n_) + Dot(p.xi.data(), bi.data(), n_);
  }

  // Normalises a complex vector and rotates it (eigen.h, steps 1 and 2).
  [[nodiscard]] Status NormaliseComplex(Pair<T>& p) noexcept {
    std::vector<T> br;
    std::vector<T> bi;
    Result<double> s = ComplexBNorm2(p, br, bi);
    if (!s.ok()) {
      return s.status();
    }
    if (!std::isfinite(*s)) {
      return NotFinite();
    }
    if (!(*s > 0.0)) {
      const auto zero = [](T e) { return e == T{0}; };
      return std::all_of(p.xr.begin(), p.xr.end(), zero) &&
                     std::all_of(p.xi.begin(), p.xi.end(), zero)
                 ? Fail(EigenOutcome::kZeroVector, "a vector is zero")
                 : Fail(EigenOutcome::kIndefinite, "x^H B x <= 0");
    }
    const double scale = 1.0 / std::sqrt(*s);
    for (index_t i = 0; i < n_; ++i) {
      p.xr[Z(i)] = static_cast<T>(static_cast<double>(p.xr[Z(i)]) * scale);
      p.xi[Z(i)] = static_cast<T>(static_cast<double>(p.xi[Z(i)]) * scale);
    }
    const index_t k = SignIndex(p);
    const C zk(static_cast<double>(p.xr[Z(k)]),
               static_cast<double>(p.xi[Z(k)]));
    const C unit = std::conj(zk) / std::abs(zk);
    for (index_t i = 0; i < n_; ++i) {
      const C zi =
          C(static_cast<double>(p.xr[Z(i)]), static_cast<double>(p.xi[Z(i)])) *
          unit;
      p.xr[Z(i)] = static_cast<T>(zi.real());
      p.xi[Z(i)] = static_cast<T>(zi.imag());
    }
    p.xi[Z(k)] = T{0};
    return Status::Ok();
  }

  // The assessment of eigen.h for a complex vector; `normalise` false for
  // the conjugate of an assessed vector, which is normalised already.
  [[nodiscard]] Status AssessComplex(Pair<T>& p, bool normalise) noexcept {
    if (normalise) {
      if (Status normalised = NormaliseComplex(p); !normalised.ok()) {
        return normalised;
      }
    }
    std::vector<T> ar(Z(n_));
    std::vector<T> ai(Z(n_));
    Status applied = ApplyA(p.xr.data(), ar.data());
    if (applied.ok()) {
      applied = ApplyA(p.xi.data(), ai.data());
    }
    if (!applied.ok()) {
      return applied;
    }
    std::vector<T> br;
    std::vector<T> bi;
    Result<double> xbx = ComplexBNorm2(p, br, bi);
    if (!xbx.ok()) {
      return xbx.status();
    }
    const double re =
        (Dot(p.xr.data(), ar.data(), n_) + Dot(p.xi.data(), ai.data(), n_)) /
        *xbx;
    const double im =
        (Dot(p.xr.data(), ai.data(), n_) - Dot(p.xi.data(), ar.data(), n_)) /
        *xbx;
    double rr = 0.0;
    double bb = 0.0;
    for (index_t i = 0; i < n_; ++i) {
      const double xr = static_cast<double>(br[Z(i)]);
      const double xi = static_cast<double>(bi[Z(i)]);
      const double r1 = static_cast<double>(ar[Z(i)]) - ((re * xr) - (im * xi));
      const double r2 = static_cast<double>(ai[Z(i)]) - ((re * xi) + (im * xr));
      rr += (r1 * r1) + (r2 * r2);
      bb += (xr * xr) + (xi * xi);
    }
    p.lambda = C(re, im);
    p.residual = std::sqrt(rr);
    p.scale = std::sqrt(bb);
    if (!std::isfinite(re) || !std::isfinite(im) ||
        !std::isfinite(p.residual) || !std::isfinite(p.scale)) {
      return NotFinite();
    }
    p.converged = p.residual <= Threshold(p.lambda, p.scale);
    return Status::Ok();
  }

  [[nodiscard]] Status Assess(Pair<T>& p) noexcept {
    return p.xi.empty() ? AssessReal(p) : AssessComplex(p, true);
  }

  [[nodiscard]] static bool AllConverged(
      const std::vector<Pair<T>>& pairs) noexcept {
    return std::all_of(pairs.begin(), pairs.end(),
                       [](const Pair<T>& p) { return p.converged; });
  }

  // Every one of the count pairs found and converged.
  [[nodiscard]] bool Complete(
      const std::vector<Pair<T>>& pairs) const noexcept {
    return pairs.size() == Z(o_->count) && AllConverged(pairs);
  }

  [[nodiscard]] Status Done(std::vector<Pair<T>>& pairs) noexcept {
    Sort(pairs);
    if (Complete(pairs)) {
      r_->outcome = EigenOutcome::kConverged;
      return Status::Ok();
    }
    return Fail(EigenOutcome::kNotConverged,
                "not every pair converged within the limit");
  }

  // ------------------------------------------------------------ power, inverse

  [[nodiscard]] Status RunVector(std::vector<Pair<T>>& pairs) noexcept {
    pairs.assign(1, Pair<T>{});
    Pair<T>& p = pairs[0];
    p.xr.resize(Z(n_));
    Start(p.xr.data());
    std::vector<T> y(Z(n_));
    for (std::int64_t it = 0;; ++it) {
      Status assessed = AssessReal(p);
      if (!assessed.ok()) {
        return assessed;
      }
      if (p.converged || it == o_->max_iterations) {
        return Done(pairs);
      }
      Status stepped = Status::Ok();
      if (o_->method == EigenMethod::kInverse) {
        stepped = SolveShifted(p.bx.data(), y.data());
      } else if (Generalised()) {
        stepped = SolveB(p.ax.data(), y.data());
      } else {
        y = p.ax;
      }
      if (!stepped.ok()) {
        return stepped;
      }
      ++r_->iterations;
      p.xr = y;
    }
  }

  // ------------------------------------------------------------ bases

  // Columns of n elements and, with B, their images under B.
  struct Basis {
    std::vector<T> v;
    std::vector<T> bv;
    index_t n = 0;
    index_t cols = 0;
    bool generalised = false;

    void Resize(index_t n_rows, index_t columns, bool with_b) {
      n = n_rows;
      cols = columns;
      generalised = with_b;
      v.assign(static_cast<std::size_t>(n * columns), T{0});
      bv.assign(with_b ? static_cast<std::size_t>(n * columns) : 0U, T{0});
    }
    [[nodiscard]] T* Col(index_t j) noexcept {
      return v.data() + static_cast<std::ptrdiff_t>(j * n);
    }
    [[nodiscard]] const T* Col(index_t j) const noexcept {
      return v.data() + static_cast<std::ptrdiff_t>(j * n);
    }
    [[nodiscard]] T* BCol(index_t j) noexcept {
      return generalised ? bv.data() + static_cast<std::ptrdiff_t>(j * n)
                         : Col(j);
    }
    [[nodiscard]] const T* BCol(index_t j) const noexcept {
      return generalised ? bv.data() + static_cast<std::ptrdiff_t>(j * n)
                         : Col(j);
    }
  };

  // Two passes of classical Gram-Schmidt of w against columns [0, count) of
  // `q` in the B inner product; adds the coefficients to h (when given).
  void Orthogonalise(const Basis& q, index_t count, T* w,
                     double* h) const noexcept {
    std::vector<double> c(Z(count));
    for (int pass = 0; pass < 2; ++pass) {
      for (index_t i = 0; i < count; ++i) {
        c[Z(i)] = Dot(q.BCol(i), w, n_);
      }
      for (index_t i = 0; i < count; ++i) {
        const T* qi = q.Col(i);
        const double ci = c[Z(i)];
        for (index_t e = 0; e < n_; ++e) {
          w[e] = static_cast<T>(static_cast<double>(w[e]) -
                                (ci * static_cast<double>(qi[e])));
        }
        if (h != nullptr) {
          h[i] += ci;
        }
      }
    }
  }

  // ||w||_B, leaving B w in bw.
  [[nodiscard]] Result<double> BNorm(const T* w, T* bw) noexcept {
    Status applied = ApplyB(w, bw);
    if (!applied.ok()) {
      return applied;
    }
    const double s = Dot(w, bw, n_);
    if (!std::isfinite(s)) {
      return NotFinite();
    }
    if (s < 0.0) {
      return Fail(EigenOutcome::kIndefinite, "x^T B x < 0");
    }
    return std::sqrt(s);
  }

  // Makes column j of `v` a new vector orthogonal to `locked` and columns
  // [0, j) of `v`, of unit B-norm: `first` takes the start vector, then
  // three pseudo-random ones, then the coordinate vectors e_0, e_1, ...
  // Returns false when none of them leaves more than the invariance
  // threshold of its norm (the space is exhausted).
  [[nodiscard]] Result<bool> NewVector(const Basis& locked, index_t nl,
                                       Basis& v, index_t j,
                                       bool first) noexcept {
    const index_t randoms = first ? 4 : 3;  // the start, then three
    for (index_t attempt = 0; attempt < randoms + n_; ++attempt) {
      T* w = v.Col(j);
      if (first && attempt == 0) {
        Start(w);
      } else if (attempt < randoms) {
        Random(w);
      } else {
        std::fill(w, w + n_, T{0});
        w[attempt - randoms] = T{1};
      }
      Result<double> before = BNorm(w, v.BCol(j));
      if (!before.ok()) {
        return before.status();
      }
      Orthogonalise(locked, nl, w, nullptr);
      Orthogonalise(v, j, w, nullptr);
      Result<double> after = BNorm(w, v.BCol(j));
      if (!after.ok()) {
        return after.status();
      }
      if (*after > Invariance() * *before) {
        Scale(v, j, 1.0 / *after);
        return true;
      }
    }
    return false;
  }

  void Scale(Basis& v, index_t j, double s) const noexcept {
    T* w = v.Col(j);
    T* bw = v.BCol(j);
    for (index_t e = 0; e < n_; ++e) {
      w[e] = static_cast<T>(static_cast<double>(w[e]) * s);
    }
    if (v.generalised) {
      for (index_t e = 0; e < n_; ++e) {
        bw[e] = static_cast<T>(static_cast<double>(bw[e]) * s);
      }
    }
  }

  // One step of the Krylov process: column j + 1 of `v` from op(v_j),
  // orthogonalised against `locked` and columns [0, j]; h[0..j] receives
  // the coefficients and *coupling the norm (0 at an invariant subspace).
  // Returns false when the space is exhausted.
  [[nodiscard]] Result<bool> Step(const Basis& locked, index_t nl, Basis& v,
                                  index_t j, double* h,
                                  double* coupling) noexcept {
    T* w = v.Col(j + 1);
    ++r_->iterations;
    Status applied = Op(v.Col(j), w);
    if (!applied.ok()) {
      return applied;
    }
    Result<double> before = BNorm(w, v.BCol(j + 1));
    if (!before.ok()) {
      return before.status();
    }
    std::fill(h, h + j + 1, 0.0);
    Orthogonalise(locked, nl, w, nullptr);
    Orthogonalise(v, j + 1, w, h);
    Result<double> after = BNorm(w, v.BCol(j + 1));
    if (!after.ok()) {
      return after.status();
    }
    for (index_t i = 0; i <= j; ++i) {
      if (!std::isfinite(h[i])) {
        return NotFinite();
      }
    }
    if (*after > Invariance() * *before) {
      *coupling = *after;
      Scale(v, j + 1, 1.0 / *after);
      return true;
    }
    *coupling = 0.0;
    if (j + 1 + nl >= n_) {
      return false;
    }
    return NewVector(locked, nl, v, j + 1, false);
  }

  // x = V[:, 0:m] z (double accumulation), rounded to T.
  void Combine(const Basis& v, index_t m, const double* z,
               T* x) const noexcept {
    for (index_t e = 0; e < n_; ++e) {
      double s = 0.0;
      for (index_t j = 0; j < m; ++j) {
        s += static_cast<double>(v.Col(j)[e]) * z[j];
      }
      x[e] = static_cast<T>(s);
    }
  }

  void CombineB(const Basis& v, index_t m, const double* z,
                T* x) const noexcept {
    for (index_t e = 0; e < n_; ++e) {
      double s = 0.0;
      for (index_t j = 0; j < m; ++j) {
        s += static_cast<double>(v.BCol(j)[e]) * z[j];
      }
      x[e] = static_cast<T>(s);
    }
  }

  [[nodiscard]] index_t Subspace(index_t k, index_t free, index_t extra,
                                 index_t fallback) const noexcept {
    const index_t asked = o_->subspace == 0
                              ? std::max<index_t>((2 * k) + extra, fallback)
                              : static_cast<index_t>(o_->subspace);
    return std::min(asked, free);
  }

  // ------------------------------------------------------------ Lanczos

  struct Lanczos {
    Basis v;
    std::vector<double> g;  // m x m, by columns
    index_t m = 0;          // basis size
    index_t used = 0;       // columns of g formed
    double beta = 0.0;      // coupling of v_used
    bool exhausted = false;
  };

  // Extends the factorisation from column j0 to m.
  [[nodiscard]] Status ExtendLanczos(const Basis& locked, index_t nl,
                                     Lanczos& l, index_t j0) noexcept {
    std::vector<double> h(Z(l.m));
    for (index_t j = j0; j < l.m; ++j) {
      double coupling = 0.0;
      Result<bool> more = Step(locked, nl, l.v, j, h.data(), &coupling);
      if (!more.ok()) {
        return more.status();
      }
      for (index_t i = 0; i <= j; ++i) {
        l.g[Z(i + (j * l.m))] = h[Z(i)];
        l.g[Z(j + (i * l.m))] = h[Z(i)];
      }
      l.used = j + 1;
      l.beta = coupling;
      if (!*more) {
        l.exhausted = true;
        return Status::Ok();
      }
    }
    return Status::Ok();
  }

  // The eigenvalues (increasing) and vectors of the projected matrix and
  // the order of the wanted ones.
  [[nodiscard]] Status Ritz(const Lanczos& l, std::vector<double>& theta,
                            std::vector<double>& zv,
                            std::vector<index_t>& order) noexcept {
    const index_t m = l.used;
    zv.assign(Z(m * m), 0.0);
    theta.assign(Z(m), 0.0);
    for (index_t j = 0; j < m; ++j) {
      for (index_t i = j; i < m; ++i) {
        zv[Z(i + (j * m))] = l.g[Z(i + (j * l.m))];
      }
    }
    for (double e : zv) {
      if (!std::isfinite(e)) {
        return NotFinite();
      }
    }
    Result<Extents<2>> extents = MakeExtents(m, m);
    Result<Layout<2>> layout = MakeLayout(*extents);
    Result<ArrayView<double, 2>> zview = MakeArrayView(
        View<double>(zv.data(), m * m, MemorySpace::kHost), *layout);
    Status solved = SymmetricEigen<double>(EigenVectors::kYes, *zview,
                                           Host<double>(theta.data(), m));
    if (!solved.ok()) {
      return solved;
    }
    order.resize(Z(m));
    for (index_t i = 0; i < m; ++i) {
      order[Z(i)] = i;
    }
    std::vector<C> lambda(Z(m));
    for (index_t i = 0; i < m; ++i) {
      lambda[Z(i)] = Mapped(C(theta[Z(i)], 0.0));
    }
    const EigenWhich which = o_->which;
    const double sigma = o_->shift;
    std::stable_sort(order.begin(), order.end(),
                     [&lambda, which, sigma](index_t x, index_t y) {
                       return Before(which, sigma, lambda[Z(x)], lambda[Z(y)]);
                     });
    return Status::Ok();
  }

  // The k most wanted Ritz pairs, assessed.
  [[nodiscard]] Status LanczosPairs(const Lanczos& l, index_t k,
                                    const std::vector<double>& zv,
                                    const std::vector<index_t>& order,
                                    std::vector<Pair<T>>& pairs) noexcept {
    pairs.assign(Z(k), Pair<T>{});
    for (index_t i = 0; i < k; ++i) {
      Pair<T>& p = pairs[Z(i)];
      p.xr.resize(Z(n_));
      Combine(l.v, l.used, zv.data() + (order[Z(i)] * l.used), p.xr.data());
      Status assessed = AssessReal(p);
      if (!assessed.ok()) {
        return assessed;
      }
    }
    return Status::Ok();
  }

  // The thick restart: keeps `keep` Ritz vectors and the last vector.
  void ThickRestart(Lanczos& l, index_t keep, const std::vector<double>& theta,
                    const std::vector<double>& zv,
                    const std::vector<index_t>& order) const noexcept {
    const index_t m = l.used;
    Basis fresh;
    fresh.Resize(n_, l.m + 1, l.v.generalised);
    for (index_t i = 0; i < keep; ++i) {
      const double* z = zv.data() + (order[Z(i)] * m);
      Combine(l.v, m, z, fresh.Col(i));
      if (l.v.generalised) {
        CombineB(l.v, m, z, fresh.BCol(i));
      }
    }
    std::copy(l.v.Col(m), l.v.Col(m) + n_, fresh.Col(keep));
    if (l.v.generalised) {
      std::copy(l.v.BCol(m), l.v.BCol(m) + n_, fresh.BCol(keep));
    }
    std::fill(l.g.begin(), l.g.end(), 0.0);
    for (index_t i = 0; i < keep; ++i) {
      const double s = l.beta * zv[Z((m - 1) + (order[Z(i)] * m))];
      l.g[Z(i + (i * l.m))] = theta[Z(order[Z(i)])];
      l.g[Z(keep + (i * l.m))] = s;
      l.g[Z(i + (keep * l.m))] = s;
    }
    l.v = std::move(fresh);
  }

  // Lanczos for k pairs on the operator deflated by `locked`.
  [[nodiscard]] Status Lanczos1(const Basis& locked, index_t nl, index_t k,
                                std::vector<Pair<T>>& pairs) noexcept {
    Lanczos l;
    l.m = Subspace(k, n_ - nl, 1, 20);
    l.v.Resize(n_, l.m + 1, Generalised());
    l.g.assign(Z(l.m * l.m), 0.0);
    Result<bool> started = NewVector(locked, nl, l.v, 0, nl == 0);
    if (!started.ok()) {
      return started.status();
    }
    if (!*started) {
      pairs.clear();
      return Status::Ok();
    }
    index_t j0 = 0;
    std::vector<double> theta;
    std::vector<double> zv;
    std::vector<index_t> order;
    for (std::int64_t restart = 0;; ++restart) {
      Status extended = ExtendLanczos(locked, nl, l, j0);
      if (!extended.ok()) {
        return extended;
      }
      Status ritz = Ritz(l, theta, zv, order);
      if (!ritz.ok()) {
        return ritz;
      }
      Status assessed = LanczosPairs(l, std::min(k, l.used), zv, order, pairs);
      if (!assessed.ok()) {
        return assessed;
      }
      if ((pairs.size() == Z(k) && AllConverged(pairs)) ||
          restart == o_->max_iterations || l.exhausted) {
        return Status::Ok();
      }
      const index_t keep = std::min(l.used - 1, k + ((l.used - k) / 2));
      ThickRestart(l, keep, theta, zv, order);
      j0 = keep;
      ++r_->restarts;
    }
  }

  // Copies the vectors of `pairs` (and B times them) into a basis.
  [[nodiscard]] Basis Lock(const std::vector<Pair<T>>& pairs) const noexcept {
    Basis q;
    q.Resize(n_, static_cast<index_t>(pairs.size()), Generalised());
    for (std::size_t i = 0; i < pairs.size(); ++i) {
      std::copy(pairs[i].xr.begin(), pairs[i].xr.end(),
                q.Col(static_cast<index_t>(i)));
      if (q.generalised) {
        std::copy(pairs[i].bx.begin(), pairs[i].bx.end(),
                  q.BCol(static_cast<index_t>(i)));
      }
    }
    return q;
  }

  // The deflation checks of eigen.h.
  [[nodiscard]] Status Deflate(std::vector<Pair<T>>& pairs) noexcept {
    const index_t k = o_->count;
    for (index_t check = 0; check <= k && k < n_; ++check) {
      Sort(pairs);
      const Basis locked = Lock(pairs);
      std::vector<Pair<T>> found;
      ++r_->deflation_checks;
      Status run = Lanczos1(locked, k, 1, found);
      if (!run.ok()) {
        return run;
      }
      if (found.empty() || !found[0].converged) {
        return Status::Ok();
      }
      const Pair<T>& mu = found[0];
      const Pair<T>& worst = pairs.back();
      const double margin =
          (mu.residual / mu.scale) + (worst.residual / worst.scale);
      const double gain = Key(o_->which, o_->shift, mu.lambda) -
                          Key(o_->which, o_->shift, worst.lambda);
      if (!(gain > margin)) {
        return Status::Ok();
      }
      pairs.back() = mu;
    }
    return Status::Ok();
  }

  [[nodiscard]] Status RunLanczos(std::vector<Pair<T>>& pairs) noexcept {
    const Basis none;
    Status run = Lanczos1(none, 0, o_->count, pairs);
    if (!run.ok()) {
      return run;
    }
    if (Complete(pairs) && o_->deflation_check) {
      Status checked = Deflate(pairs);
      if (!checked.ok()) {
        return checked;
      }
    }
    return Done(pairs);
  }

  // ------------------------------------------------------------ Arnoldi

  struct Arnoldi {
    Basis v;
    std::vector<double> h;  // (m + 1) x m, by columns, ld = m + 1
    index_t m = 0;
    index_t used = 0;
    bool exhausted = false;
    [[nodiscard]] double& H(index_t i, index_t j) noexcept {
      return h[static_cast<std::size_t>(i + (j * (m + 1)))];
    }
  };

  // A Ritz value theta of the operator and the eigenvalue it stands for;
  // `second` marks the second member of a conjugate pair, which follows
  // its first.
  struct Value {
    C theta;
    C lambda;
    bool second = false;
  };

  [[nodiscard]] Status ExtendArnoldi(Arnoldi& a, index_t j0) noexcept {
    const Basis none;
    std::vector<double> h(Z(a.m));
    for (index_t j = j0; j < a.m; ++j) {
      double coupling = 0.0;
      Result<bool> more = Step(none, 0, a.v, j, h.data(), &coupling);
      if (!more.ok()) {
        return more.status();
      }
      for (index_t i = 0; i <= j; ++i) {
        a.H(i, j) = h[Z(i)];
      }
      a.H(j + 1, j) = coupling;
      a.used = j + 1;
      if (!*more) {
        a.exhausted = true;
        return Status::Ok();
      }
    }
    return Status::Ok();
  }

  // The eigenvalues of H[0:m, 0:m] in conjugate groups (a pair as found
  // by GeneralEigenvalues(), positive imaginary part first; its members
  // stand for eigenvalues of equal key and real part), the groups most
  // wanted first by the eigenvalues their first members stand for.
  [[nodiscard]] Status HessenbergValues(Arnoldi& a,
                                        std::vector<Value>& theta) noexcept {
    const index_t m = a.used;
    std::vector<double> copy(Z(m * m));
    for (index_t j = 0; j < m; ++j) {
      for (index_t i = 0; i < m; ++i) {
        copy[Z(i + (j * m))] = a.H(i, j);
        if (!std::isfinite(a.H(i, j))) {
          return NotFinite();
        }
      }
    }
    std::vector<double> wr(Z(m));
    std::vector<double> wi(Z(m));
    Result<Extents<2>> extents = MakeExtents(m, m);
    Result<Layout<2>> layout = MakeLayout(*extents);
    Result<ArrayView<double, 2>> view = MakeArrayView(
        View<double>(copy.data(), m * m, MemorySpace::kHost), *layout);
    Status solved = GeneralEigenvalues<double>(
        *view, Host<double>(wr.data(), m), Host<double>(wi.data(), m));
    if (!solved.ok()) {
      return solved;
    }
    const std::vector<index_t> sizes = internal_eigen::ConjugateGroups(wr, wi);
    theta.clear();
    std::size_t i = 0;
    for (const index_t size : sizes) {
      const C t(wr[i], wi[i]);
      theta.push_back(Value{t, Mapped(t)});
      if (size == 2) {
        theta.push_back(Value{std::conj(t), Mapped(std::conj(t)), true});
      }
      i += static_cast<std::size_t>(size);
    }
    const EigenWhich which = o_->which;
    const double sigma = o_->shift;
    internal_eigen::SortRuns(theta, sizes,
                             [which, sigma](const Value& x, const Value& y) {
                               return Before(which, sigma, x.lambda, y.lambda);
                             });
    return Status::Ok();
  }

  // A unit eigenvector of H[0:m, 0:m] for theta: two steps of inverse
  // iteration with LU (partial pivoting) of H - theta I in complex
  // arithmetic, a pivot below u max(||H||_F, |theta|) replaced by it (by 1
  // for H = 0 and theta = 0).
  [[nodiscard]] std::vector<C> HessenbergVector(Arnoldi& a,
                                                C theta) const noexcept {
    const index_t m = a.used;
    std::vector<C> lu(Z(m * m));
    double norm = 0.0;
    for (index_t j = 0; j < m; ++j) {
      for (index_t i = 0; i < m; ++i) {
        lu[Z(i + (j * m))] = C(a.H(i, j), 0.0) - (i == j ? theta : C(0.0));
        norm += a.H(i, j) * a.H(i, j);
      }
    }
    const double size = std::max(std::sqrt(norm), std::abs(theta));
    const double tiny = size > 0.0 ? size * 0x1p-53 : 1.0;
    std::vector<index_t> piv(Z(m));
    LuFactor(lu, m, piv, tiny);
    std::vector<C> y(Z(m), C(1.0, 0.0));
    for (int step = 0; step < 2; ++step) {
      LuSolve(lu, m, piv, y);
      double s = 0.0;
      for (const C& e : y) {
        s += std::norm(e);
      }
      const double scale = 1.0 / std::sqrt(s);
      for (C& e : y) {
        e *= scale;
      }
    }
    return y;
  }

  // The conjugate of an assessed complex pair, assessed (its vector is
  // already normalised and rotated).
  [[nodiscard]] Status Conjugate(const Pair<T>& p, Pair<T>& q) noexcept {
    q.xr = p.xr;
    q.xi = p.xi;
    for (T& e : q.xi) {
      e = e == T{0} ? T{0} : -e;  // the exact conjugate, no negative zero
    }
    return AssessComplex(q, false);
  }

  // The Ritz pairs of the most wanted groups that cover count slots
  // (count + 1 when the last group is a conjugate pair), each assessed:
  // the second member of a pair is the conjugate of the first, assessed
  // by applying the operators to it, and the member whose assessed
  // eigenvalue has the positive imaginary part comes first.
  [[nodiscard]] Status ArnoldiPairs(Arnoldi& a, const std::vector<Value>& theta,
                                    std::vector<Pair<T>>& pairs) noexcept {
    pairs.clear();
    const index_t kk = Kept(theta);
    for (index_t i = 0; i < kk; ++i) {
      const Value& t = theta[Z(i)];
      const std::vector<C> y = HessenbergVector(a, t.theta);
      Pair<T> p;
      p.xr.resize(Z(n_));
      std::vector<double> yr(Z(a.used));
      std::vector<double> yi(Z(a.used));
      for (index_t j = 0; j < a.used; ++j) {
        yr[Z(j)] = y[Z(j)].real();
        yi[Z(j)] = y[Z(j)].imag();
      }
      Combine(a.v, a.used, yr.data(), p.xr.data());
      if (t.theta.imag() != 0.0) {
        p.xi.resize(Z(n_));
        Combine(a.v, a.used, yi.data(), p.xi.data());
      }
      Status assessed = Assess(p);
      if (!assessed.ok()) {
        return assessed;
      }
      const bool pair = !p.xi.empty() && i + 1 < kk && theta[Z(i + 1)].second;
      if (!pair) {
        pairs.push_back(std::move(p));
        continue;
      }
      Pair<T> partner;
      Status conjugate = Conjugate(p, partner);
      if (!conjugate.ok()) {
        return conjugate;
      }
      p.group = i;
      partner.group = i;
      if (p.lambda.imag() < 0.0) {
        std::swap(p, partner);
      }
      pairs.push_back(std::move(p));
      pairs.push_back(std::move(partner));
      ++i;
    }
    return Status::Ok();
  }

  // One implicit single-shift QR step with shift mu on the unreduced
  // block H[lo:hi, lo:hi] of H[0:m, 0:m], accumulated into q (m x m).
  static void ShiftReal(Arnoldi& a, index_t m, index_t lo, index_t hi,
                        double mu, std::vector<double>& q) noexcept {
    double x = a.H(lo, lo) - mu;
    double y = a.H(lo + 1, lo);
    for (index_t k = lo; k < hi; ++k) {
      const double r = std::hypot(x, y);
      const double c = r == 0.0 ? 1.0 : x / r;
      const double s = r == 0.0 ? 0.0 : y / r;
      Rotate(a, m, k, c, s, q);
      if (k + 1 < hi) {
        x = a.H(k + 1, k);
        y = a.H(k + 2, k);
      }
    }
  }

  // H <- G H G^T on rows/columns k, k + 1 with G = [c s; -s c]; q <- q G^T.
  static void Rotate(Arnoldi& a, index_t m, index_t k, double c, double s,
                     std::vector<double>& q) noexcept {
    for (index_t j = std::max<index_t>(0, k - 1); j < m; ++j) {
      const double u = a.H(k, j);
      const double v = a.H(k + 1, j);
      a.H(k, j) = (c * u) + (s * v);
      a.H(k + 1, j) = (-s * u) + (c * v);
    }
    for (index_t i = 0; i < std::min(k + 3, m); ++i) {
      const double u = a.H(i, k);
      const double v = a.H(i, k + 1);
      a.H(i, k) = (c * u) + (s * v);
      a.H(i, k + 1) = (-s * u) + (c * v);
    }
    for (index_t i = 0; i < m; ++i) {
      const double u = q[Z(i + (k * m))];
      const double v = q[Z(i + ((k + 1) * m))];
      q[Z(i + (k * m))] = (c * u) + (s * v);
      q[Z(i + ((k + 1) * m))] = (-s * u) + (c * v);
    }
  }

  // H <- P H P, q <- q P for the Householder reflector P = I - 2 u u^T /
  // u^T u acting on rows/columns k .. k + 2 (r = 3) or k .. k + 1 (r = 2).
  static void Reflect(Arnoldi& a, index_t m, index_t k, index_t r,
                      const double* x, std::vector<double>& q) noexcept {
    double norm = 0.0;
    for (index_t i = 0; i < r; ++i) {
      norm += x[i] * x[i];
    }
    norm = std::sqrt(norm);
    if (norm == 0.0) {
      return;
    }
    double u[3] = {x[0], x[1], r == 3 ? x[2] : 0.0};
    u[0] += x[0] >= 0.0 ? norm : -norm;
    double uu = 0.0;
    for (index_t i = 0; i < r; ++i) {
      uu += u[i] * u[i];
    }
    const double f = 2.0 / uu;
    for (index_t j = std::max<index_t>(0, k - 1); j < m; ++j) {
      double d = 0.0;
      for (index_t i = 0; i < r; ++i) {
        d += u[i] * a.H(k + i, j);
      }
      for (index_t i = 0; i < r; ++i) {
        a.H(k + i, j) -= f * d * u[i];
      }
    }
    for (index_t i = 0; i < std::min(k + r + 1, m); ++i) {
      double d = 0.0;
      for (index_t j = 0; j < r; ++j) {
        d += a.H(i, k + j) * u[j];
      }
      for (index_t j = 0; j < r; ++j) {
        a.H(i, k + j) -= f * d * u[j];
      }
    }
    for (index_t i = 0; i < m; ++i) {
      double d = 0.0;
      for (index_t j = 0; j < r; ++j) {
        d += q[Z(i + ((k + j) * m))] * u[j];
      }
      for (index_t j = 0; j < r; ++j) {
        q[Z(i + ((k + j) * m))] -= f * d * u[j];
      }
    }
  }

  // One implicit double-shift (Francis) QR step with the shifts mu and
  // conj(mu) (s = 2 Re mu, t = |mu|^2) on the unreduced block
  // H[lo:hi, lo:hi].
  static void ShiftPair(Arnoldi& a, index_t m, index_t lo, index_t hi, double s,
                        double t, std::vector<double>& q) noexcept {
    double x[3] = {(a.H(lo, lo) * a.H(lo, lo)) +
                       (a.H(lo, lo + 1) * a.H(lo + 1, lo)) - (s * a.H(lo, lo)) +
                       t,
                   a.H(lo + 1, lo) * (a.H(lo, lo) + a.H(lo + 1, lo + 1) - s),
                   hi > lo + 1 ? a.H(lo + 1, lo) * a.H(lo + 2, lo + 1) : 0.0};
    for (index_t k = lo; k + 1 < hi; ++k) {
      Reflect(a, m, k, 3, x, q);
      x[0] = a.H(k + 1, k);
      x[1] = a.H(k + 2, k);
      x[2] = k + 2 < hi ? a.H(k + 3, k) : 0.0;
    }
    Reflect(a, m, hi - 1, 2, x, q);
  }

  // Applies one shift (a real one, or a pair with mu.imag() > 0) to every
  // unreduced diagonal block of H[0:m, 0:m] of order at least 2.
  static void Shift(Arnoldi& a, index_t m, C mu,
                    std::vector<double>& q) noexcept {
    index_t lo = 0;
    while (lo < m) {
      index_t hi = lo;
      while (hi + 1 < m && a.H(hi + 1, hi) != 0.0) {
        ++hi;
      }
      if (hi > lo) {
        if (mu.imag() > 0.0) {
          ShiftPair(a, m, lo, hi, 2.0 * mu.real(), std::norm(mu), q);
        } else {
          ShiftReal(a, m, lo, hi, mu.real(), q);
        }
      }
      lo = hi + 1;
    }
  }

  // Applies the unwanted values theta[kk..m) as shifts and restarts with
  // kk vectors (eigen.h).
  [[nodiscard]] Status ImplicitRestart(
      Arnoldi& a, index_t kk, const std::vector<Value>& theta) noexcept {
    const index_t m = a.used;
    const double beta = a.H(m, m - 1);
    std::vector<double> q(Z(m * m), 0.0);
    for (index_t i = 0; i < m; ++i) {
      q[Z(i + (i * m))] = 1.0;
    }
    for (index_t i = kk; i < m; ++i) {
      if (theta[Z(i)].theta.imag() >= 0.0) {
        Shift(a, m, theta[Z(i)].theta, q);
      }
    }
    for (index_t j = 0; j < m; ++j) {
      for (index_t i = j + 2; i <= m; ++i) {
        a.H(i, j) = 0.0;
      }
    }
    return Compress(a, kk, beta, q);
  }

  // V <- V Q[:, 0:kk] (and B V); the new residual vector f and
  // H[kk, kk - 1]. Marks the factorisation exhausted when no new vector is
  // found after an invariant subspace.
  [[nodiscard]] Status Compress(Arnoldi& a, index_t kk, double beta,
                                const std::vector<double>& q) noexcept {
    const index_t m = a.used;
    Basis fresh;
    fresh.Resize(n_, a.m + 1, a.v.generalised);
    for (index_t j = 0; j < kk; ++j) {
      Combine(a.v, m, q.data() + (j * m), fresh.Col(j));
      if (fresh.generalised) {
        CombineB(a.v, m, q.data() + (j * m), fresh.BCol(j));
      }
    }
    const double hk = a.H(kk, kk - 1);
    const double sk = beta * q[Z((m - 1) + ((kk - 1) * m))];
    T* f = fresh.Col(kk);
    for (index_t e = 0; e < n_; ++e) {
      double s = 0.0;
      for (index_t j = 0; j < m; ++j) {
        s += static_cast<double>(a.v.Col(j)[e]) * q[Z(j + (kk * m))];
      }
      f[e] =
          static_cast<T>((s * hk) + (static_cast<double>(a.v.Col(m)[e]) * sk));
    }
    for (index_t j = kk; j < a.m; ++j) {
      for (index_t i = 0; i <= a.m; ++i) {
        a.H(i, j) = 0.0;
      }
    }
    a.v = std::move(fresh);
    a.used = kk;
    Orthogonalise(a.v, kk, f, nullptr);
    Result<double> norm = BNorm(f, a.v.BCol(kk));
    if (!norm.ok()) {
      return norm.status();
    }
    if (*norm > Invariance() * (std::fabs(hk) + std::fabs(sk))) {
      a.H(kk, kk - 1) = *norm;
      Scale(a.v, kk, 1.0 / *norm);
      return Status::Ok();
    }
    a.H(kk, kk - 1) = 0.0;
    const Basis none;
    Result<bool> fresh_vector = NewVector(none, 0, a.v, kk, false);
    if (!fresh_vector.ok()) {
      return fresh_vector.status();
    }
    a.exhausted = !*fresh_vector;
    return Status::Ok();
  }

  // How many values the most wanted groups covering count slots hold:
  // count, or count + 1 to keep a conjugate pair whole.
  [[nodiscard]] index_t Kept(const std::vector<Value>& theta) const noexcept {
    const auto m = static_cast<index_t>(theta.size());
    index_t i = 0;
    while (i < m && i < o_->count) {
      i += (i + 1 < m && theta[Z(i + 1)].second) ? 2 : 1;
    }
    return i;
  }

  [[nodiscard]] Status RunArnoldi(std::vector<Pair<T>>& pairs) noexcept {
    Arnoldi a;
    a.m = Subspace(o_->count, n_, 2, 20);
    a.v.Resize(n_, a.m + 1, Generalised());
    a.h.assign(Z((a.m + 1) * a.m), 0.0);
    const Basis none;
    Result<bool> started = NewVector(none, 0, a.v, 0, true);
    if (!started.ok()) {
      return started.status();
    }
    if (!*started) {
      pairs.clear();
      return Done(pairs);
    }
    index_t j0 = 0;
    std::vector<Value> theta;
    for (std::int64_t restart = 0;; ++restart) {
      if (!a.exhausted) {
        Status extended = ExtendArnoldi(a, j0);
        if (!extended.ok()) {
          return extended;
        }
      }
      Status values = HessenbergValues(a, theta);
      if (!values.ok()) {
        return values;
      }
      Status assessed = ArnoldiPairs(a, theta, pairs);
      if (!assessed.ok()) {
        return assessed;
      }
      Sort(pairs);
      const index_t kk = Kept(theta);
      if (Complete(pairs) || restart == o_->max_iterations || a.exhausted ||
          kk >= a.used) {
        return Done(pairs);
      }
      Status restarted = ImplicitRestart(a, kk, theta);
      if (!restarted.ok()) {
        return restarted;
      }
      j0 = kk;
      ++r_->restarts;
    }
  }

  // ------------------------------------------------------------ LOBPCG

  // Appends column w (n elements) to s (orthogonalised against its
  // columns, B-normalised, B s in s.bv) unless it is dependent.
  [[nodiscard]] Result<bool> Append(Basis& s, index_t& cols,
                                    const T* w) noexcept {
    T* col = s.Col(cols);
    std::copy(w, w + n_, col);
    Result<double> before = BNorm(col, s.BCol(cols));
    if (!before.ok()) {
      return before.status();
    }
    if (!(*before > 0.0)) {
      return false;
    }
    Orthogonalise(s, cols, col, nullptr);
    Result<double> after = BNorm(col, s.BCol(cols));
    if (!after.ok()) {
      return after.status();
    }
    if (!(*after > std::sqrt(Unit()) * *before)) {
      return false;
    }
    Scale(s, cols, 1.0 / *after);
    ++cols;
    return true;
  }

  // The Rayleigh-Ritz step: X and P of the next iteration from the basis
  // s of d columns (X its first k), with sign sgn (-1 for the largest).
  [[nodiscard]] Status RayleighRitz(Basis& s, index_t d, index_t k, double sgn,
                                    std::vector<Pair<T>>& x, Basis& p,
                                    index_t& np) noexcept {
    std::vector<T> as(Z(n_ * d));
    for (index_t j = 0; j < d; ++j) {
      Status applied = ApplyA(s.Col(j), as.data() + (j * n_));
      if (!applied.ok()) {
        return applied;
      }
    }
    std::vector<double> g(Z(d * d));
    for (index_t j = 0; j < d; ++j) {
      for (index_t i = j; i < d; ++i) {
        g[Z(i + (j * d))] = sgn * Dot(s.Col(i), as.data() + (j * n_), n_);
        if (!std::isfinite(g[Z(i + (j * d))])) {
          return NotFinite();
        }
      }
    }
    std::vector<double> theta(Z(d));
    Result<Extents<2>> extents = MakeExtents(d, d);
    Result<Layout<2>> layout = MakeLayout(*extents);
    Result<ArrayView<double, 2>> gv = MakeArrayView(
        View<double>(g.data(), d * d, MemorySpace::kHost), *layout);
    Status solved = SymmetricEigen<double>(EigenVectors::kYes, *gv,
                                           Host<double>(theta.data(), d));
    if (!solved.ok()) {
      return solved;
    }
    np = 0;
    p.Resize(n_, k, false);
    std::vector<double> tail(Z(d), 0.0);
    for (index_t i = 0; i < k; ++i) {
      const double* z = g.data() + (i * d);
      Combine(s, d, z, x[Z(i)].xr.data());
      std::fill(tail.begin(), tail.end(), 0.0);
      std::copy(z + k, z + d, tail.begin() + k);
      if (d > k) {
        Combine(s, d, tail.data(), p.Col(np));
        ++np;
      }
    }
    return Status::Ok();
  }

  // The basis [X, W, P] of one LOBPCG iteration.
  [[nodiscard]] Status SearchBasis(std::vector<Pair<T>>& x, const Basis& p,
                                   index_t np, Basis& s, index_t& d) noexcept {
    const index_t k = o_->count;
    s.Resize(n_, 3 * k, Generalised());
    d = 0;
    std::vector<T> w(Z(n_));
    std::vector<T> tw(Z(n_));
    for (index_t i = 0; i < k; ++i) {
      Result<bool> added = Append(s, d, x[Z(i)].xr.data());
      if (!added.ok()) {
        return added.status();
      }
    }
    for (index_t i = 0; i < k; ++i) {
      const Pair<T>& xi = x[Z(i)];
      if (xi.converged) {
        continue;
      }
      const double lambda = xi.lambda.real();
      for (index_t e = 0; e < n_; ++e) {
        w[Z(e)] = static_cast<T>(static_cast<double>(xi.ax[Z(e)]) -
                                 (lambda * static_cast<double>(xi.bx[Z(e)])));
      }
      if (o_->preconditioner != nullptr) {
        ++r_->preconditioner_applications;
        Status applied =
            o_->preconditioner->Apply(Transpose::kNo, T{1}, Host(w.data(), n_),
                                      T{0}, Host(tw.data(), n_));
        if (!applied.ok()) {
          return applied;
        }
        w = tw;
      }
      Result<bool> added = Append(s, d, w.data());
      if (!added.ok()) {
        return added.status();
      }
      if (i < np) {
        Result<bool> padded = Append(s, d, p.Col(i));
        if (!padded.ok()) {
          return padded.status();
        }
      }
    }
    return Status::Ok();
  }

  [[nodiscard]] Status RunLobpcg(std::vector<Pair<T>>& pairs) noexcept {
    const index_t k = o_->count;
    const double sgn = o_->which == EigenWhich::kLargestReal ? -1.0 : 1.0;
    Basis s;
    s.Resize(n_, 3 * k, Generalised());
    index_t d = 0;
    std::vector<T> w(Z(n_));
    // The start, pseudo-random vectors, then the coordinate vectors.
    const index_t randoms = (3 * k) + 3;
    for (index_t attempt = 0; d < k && attempt < randoms + n_; ++attempt) {
      if (attempt < randoms) {
        Start(w.data());
      } else {
        std::fill(w.begin(), w.end(), T{0});
        w[Z(attempt - randoms)] = T{1};
      }
      Result<bool> added = Append(s, d, w.data());
      if (!added.ok()) {
        return added.status();
      }
    }
    // Fewer than k independent start vectors: the d pairs found are
    // returned, not converged as a whole.
    pairs.assign(Z(d), Pair<T>{});
    for (Pair<T>& p : pairs) {
      p.xr.resize(Z(n_));
    }
    Basis p;
    index_t np = 0;
    Status rr = RayleighRitz(s, d, d, sgn, pairs, p, np);
    if (!rr.ok()) {
      return rr;
    }
    if (d < k) {
      for (Pair<T>& x : pairs) {
        Status assessed = AssessReal(x);
        if (!assessed.ok()) {
          return assessed;
        }
      }
      return Done(pairs);
    }
    np = 0;
    for (std::int64_t it = 0;; ++it) {
      for (Pair<T>& x : pairs) {
        Status assessed = AssessReal(x);
        if (!assessed.ok()) {
          return assessed;
        }
      }
      if (AllConverged(pairs) || it == o_->max_iterations) {
        return Done(pairs);
      }
      Status basis = SearchBasis(pairs, p, np, s, d);
      if (!basis.ok()) {
        return basis;
      }
      Status step = RayleighRitz(s, d, k, sgn, pairs, p, np);
      if (!step.ok()) {
        return step;
      }
      ++r_->iterations;
    }
  }

  const LinearOperator<T>* a_;
  const EigenOptions<T>* o_;
  EigenReport* r_;
  index_t n_;
  std::uint64_t stream_ = 1;
  bool start_used_ = false;
  std::vector<T> scratch_;
};

}  // namespace internal_eigen

/**
 * @brief Computes EigenOptions::count eigenpairs of @f$A@f$ (or of
 *   @f$A x = \lambda B x@f$) with the method, problem class and wanted
 *   eigenvalues of `options` (see the file for the methods, the acceptance
 *   on the true residual, the order, the outcomes and the checks).
 * @tparam T An OperatorScalar.
 * @param[in] a @f$A@f$, square, in host memory.
 * @param[in] options The method, problem, wanted eigenvalues, criteria and
 *   limits.
 * @param[out] outputs Where the pairs are written (OK and
 *   EigenOutcome::kNotConverged); unchanged on a refusal.
 * @param[out] report What the call did; unchanged on a refusal.
 * @retval ErrorCode::kOk Every returned pair met its criterion.
 * @retval ErrorCode::kNumerical The limit was reached, an inner solve
 *   failed, a scalar was not finite, @f$B@f$ was found indefinite or an
 *   iterate was zero (EigenReport::outcome).
 * @retval ErrorCode::kInvalidArgument A refused option or memory overlap.
 * @retval ErrorCode::kShape Operators, start vector or outputs of other
 *   extents.
 * @retval ErrorCode::kMemoryAccess An operand outside host memory.
 * @return Otherwise the failure of an operator or a dense routine,
 *   unchanged.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Status SolveEigen(const LinearOperator<T>& a,
                                const EigenOptions<T>& options,
                                const EigenOutputs<T>& outputs,
                                EigenReport& report) noexcept {
  Status checked =
      internal_eigen::Solver<T>::Check(a, options, outputs, report);
  if (!checked.ok()) {
    return checked;
  }
  EigenReport local;
  internal_eigen::Solver<T> solver(a, options, local);
  std::vector<internal_eigen::Pair<T>> pairs;
  Status solved = solver.Run(pairs);
  if (solved.ok() || local.outcome == EigenOutcome::kNotConverged) {
    solver.Write(pairs, outputs);
  }
  report = local;
  return solved;
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_EIGEN_H_
