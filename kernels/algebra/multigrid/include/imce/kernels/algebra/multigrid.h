// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Multigrid of kernels.algebra: the hierarchy, its smoothers, the V,
 *   W and F cycles, full multigrid, the cycle as a preconditioner, and the
 *   geometric setup on tensor grids. The algebraic setups are in
 *   algebraic_multigrid.h.
 *
 * **Hierarchy.** A Multigrid of a square matrix @f$A_0 = A@f$ of order
 * @f$n_0@f$ holds levels @f$0, \dots, L-1@f$ (level 0 the finest): on each
 * level @f$l@f$ a sparse matrix @f$A_l@f$ of order @f$n_l@f$, and on every
 * level but the coarsest a prolongation @f$P_l@f$ (@f$n_l \times
 * n_{l+1}@f$), a restriction @f$R_l@f$ (@f$n_{l+1} \times n_l@f$) and the
 * Galerkin coarse matrix @f$A_{l+1} = R_l (A_l P_l)@f$, formed by two
 * products of SparseMultiply() (foundation.sparse) that drop entries whose
 * value is exactly zero. The coarsest matrix is factored by a dense
 * Cholesky factorisation of the symmetric matrix its lower triangle
 * defines. The setups decide @f$P_l@f$ and @f$R_l@f$:
 *
 * - MakeGeometricMultigrid() (this file): @f$d@f$-linear interpolation on
 *   a tensor grid with zero boundary values, @f$R_l = 2^{-d} P_l^T@f$ (full
 *   weighting);
 * - MakeAlgebraicMultigrid() (algebraic_multigrid.h): smoothed aggregation
 *   or classical (Ruge–Stüben) coarsening with direct interpolation,
 *   @f$R_l = P_l^T@f$.
 *
 * A level is coarsened while its order exceeds
 * MultigridOptions::max_coarse_order and fewer than
 * MultigridOptions::max_levels levels exist (and, on a grid, while the
 * grid can be coarsened).
 *
 * **Matrix class.** The methods are made for symmetric positive definite
 * matrices (the setups state their classes). Every level's matrix must
 * store a positive diagonal entry in every row; otherwise the setup returns
 * ErrorCode::kNumerical with MultigridFailure::kNonPositiveDiagonal, the
 * level and the first such row. The coarsest matrix must be positive
 * definite and not nearly singular: a Cholesky pivot @f$d_k \le 4 n u\,
 * a_{kk}@f$ (@f$n@f$ the coarsest order, @f$u@f$ the unit roundoff of
 * `T`, @f$a_{kk}@f$ the diagonal entry) gives MultigridFailure::
 * kSingularCoarse with the level and @f$k@f$. A coarsest order above
 * kMaxMultigridCoarseOrder gives MultigridFailure::kCoarseTooLarge.
 * Symmetry itself is a precondition, not checked.
 *
 * **Cycles.** One cycle at level @f$l@f$ with right-hand side
 * @f$b_l@f$ and iterate @f$x_l@f$: on the coarsest level @f$x_l =
 * A_l^{-1} b_l@f$ by the factorisation; otherwise
 * MultigridOptions::pre_smoothing smoothing steps, the residual
 * @f$r_l = b_l - A_l x_l@f$, @f$b_{l+1} = R_l r_l@f$, @f$x_{l+1} = 0@f$,
 * the coarse correction, @f$x_l \leftarrow x_l + P_l x_{l+1}@f$ and
 * MultigridOptions::post_smoothing smoothing steps. The coarse correction
 * is one exact solve when level @f$l+1@f$ is the coarsest; otherwise one
 * V-cycle at level @f$l+1@f$ (MultigridCycle::kV), two W-cycles
 * (MultigridCycle::kW; the second continues from the first), or an
 * F-cycle followed by a V-cycle (MultigridCycle::kF). The smoothers are
 * weighted Jacobi, @f$x \leftarrow x + \omega D^{-1}(b - A x)@f$, and
 * Gauss–Seidel, @f$x_i \leftarrow (b_i - \sum_{j \ne i} a_{ij} x_j) /
 * a_{ii}@f$ for @f$i@f$ increasing before the coarse correction and
 * decreasing after it. With equal pre- and post-smoothing, V- and W-cycles
 * from a zero iterate apply a symmetric matrix when every @f$A_l@f$ is
 * symmetric and @f$R_l@f$ is a positive multiple of @f$P_l^T@f$ (in exact
 * arithmetic); the F-cycle on four or more levels in general does not (it
 * composes two different coarse iterations). Symmetry is not enough for
 * the conjugate gradient method: the matrix is also positive definite
 * when every @f$A_l@f$ is symmetric positive definite and the smoothing
 * iteration converges in the energy norm of its level, which Gauss–Seidel
 * does on every such matrix and weighted Jacobi exactly when
 * @f$\omega\, \rho(D_l^{-1} A_l) < 2@f$ on every level; otherwise the
 * cycle can be indefinite.
 *
 * **Solves.** SolveMultigrid() repeats cycles on level 0 from the given
 * @f$x@f$ until the true residual @f$\|b - A x\|_2@f$ is at most
 * @f$\max(\tau_a, \tau_r \|b\|_2)@f$; SolveFullMultigrid() runs full
 * multigrid (nested iteration); MakeMultigridPreconditioner() makes one
 * cycle from a zero iterate a Preconditioner (precondition.h) for the
 * Krylov solvers.
 *
 * **Memory, failures and domain.** `T` is `float` or `double`; matrices
 * and vectors are in host memory (a matrix elsewhere is refused with
 * ErrorCode::kMemoryAccess). A routine first checks its arguments and
 * refuses with ErrorCode::kInvalidArgument, ErrorCode::kShape or
 * ErrorCode::kMemoryAccess, writing nothing (its report included). Scalar
 * options must be zero or in the numeric domain of the operator interface
 * (InOperatorDomain() for `double`) and inside the ranges the options
 * state. The matrix and vector elements are a precondition, not scanned:
 * outside the domain, or where an intermediate overflows or underflows,
 * the result is unspecified but memory-safe (docs/OS.md, Numeric domain).
 * Allocation failures of the internal storage (std::vector) terminate,
 * as for the sparse direct solver; other storage failures are returned
 * as their status.
 *
 * **Storage.** matrix(), prolongation() and restriction() return the
 * hierarchy's own matrices. CsrMatrix lets its values be written, but a
 * hierarchy's must not be: the stored diagonals and the coarsest
 * factorisation would no longer match them, and every later result is
 * unspecified. The solves refuse a @f$b@f$ or @f$x@f$ that overlaps this
 * storage or their report, and the preconditioner an output that overlaps
 * it (SharesMemoryWith()).
 *
 * **Determinism.** Every setup, cycle and solve is sequential and takes
 * the entries in their stored order: the same input gives the same bits.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ALGEBRA_MULTIGRID_H_
#define IMCE_KERNELS_ALGEBRA_MULTIGRID_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <utility>
#include <vector>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/scalars/read_only_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/sparse/sparse_blas.h"
#include "imce/foundation/sparse/sparse_formats.h"
#include "imce/kernels/algebra/linear_operator.h"
#include "imce/kernels/algebra/precondition.h"

namespace imce {

/// The largest number of levels of a hierarchy.
/// @ingroup imce_kernels
inline constexpr std::int64_t kMaxMultigridLevels = 32;

/// The largest order of the coarsest matrix, which is factored densely.
/// @ingroup imce_kernels
inline constexpr index_t kMaxMultigridCoarseOrder = 4096;

/// The largest number of pre- or post-smoothing steps, and of cycles per
/// level of full multigrid.
/// @ingroup imce_kernels
inline constexpr std::int64_t kMaxMultigridSteps = 64;

/// The largest number of cycles of SolveMultigrid().
/// @ingroup imce_kernels
inline constexpr std::int64_t kMaxMultigridCycles = 1000000;

/**
 * @brief The cycle type (see the file).
 * @ingroup imce_kernels
 */
enum class MultigridCycle : std::uint8_t {
  /// One coarse cycle per level.
  kV = 0,
  /// Two coarse cycles per level.
  kW = 1,
  /// An F-cycle then a V-cycle on the next level.
  kF = 2,
};

/**
 * @brief The smoother (see the file).
 * @ingroup imce_kernels
 */
enum class MultigridSmoother : std::uint8_t {
  /// Weighted Jacobi with MultigridOptions::jacobi_weight.
  kJacobi = 0,
  /// Gauss–Seidel, forward before and backward after the coarse correction.
  kGaussSeidel = 1,
};

/**
 * @brief Why a hierarchy could not be made.
 * @ingroup imce_kernels
 */
enum class MultigridFailure : std::uint8_t {
  /// The hierarchy was made.
  kNone = 0,
  /// A level's matrix has a diagonal entry that is not positive or not
  /// stored (MultigridReport::row is the first such row).
  kNonPositiveDiagonal = 1,
  /// The coarsest matrix is not positive definite or is nearly singular: a
  /// Cholesky pivot @f$d_k \le 4 n u\, a_{kk}@f$ (MultigridReport::row is
  /// @f$k@f$).
  kSingularCoarse = 2,
  /// The coarsest matrix's order exceeds kMaxMultigridCoarseOrder.
  kCoarseTooLarge = 3,
  /// An algebraic coarsening selected no coarse unknown.
  kEmptyCoarseLevel = 4,
  /// An algebraic coarsening kept more than
  /// AlgebraicMultigridOptions::stall_ratio times the unknowns.
  kCoarseningStalled = 5,
};

/**
 * @brief The options of the hierarchy and its cycles.
 * @ingroup imce_kernels
 */
struct MultigridOptions {
  /// The smoother.
  MultigridSmoother smoother = MultigridSmoother::kGaussSeidel;
  /// The weight @f$\omega@f$ of weighted Jacobi, @f$0 < \omega \le 1@f$.
  double jacobi_weight = 2.0 / 3.0;
  /// Smoothing steps before the coarse correction, 0 to
  /// kMaxMultigridSteps.
  std::int64_t pre_smoothing = 1;
  /// Smoothing steps after the coarse correction, 0 to kMaxMultigridSteps;
  /// pre- and post-smoothing together at least 1.
  std::int64_t post_smoothing = 1;
  /// The largest number of levels, 1 to kMaxMultigridLevels.
  std::int64_t max_levels = kMaxMultigridLevels;
  /// A level of at most this order is the coarsest, 1 to
  /// kMaxMultigridCoarseOrder.
  index_t max_coarse_order = 64;
};

/**
 * @brief What a setup did, written only after its checks.
 * @ingroup imce_kernels
 */
struct MultigridReport {
  /// MultigridFailure::kNone, or why the hierarchy could not be made.
  MultigridFailure failure = MultigridFailure::kNone;
  /// The level of a failure, or @f$-1@f$.
  std::int64_t level = -1;
  /// The row of a failure (see MultigridFailure), or @f$-1@f$.
  index_t row = -1;
  /// The levels @f$L@f$ (0 on a failure).
  std::int64_t levels = 0;
  /// @f$\sum_l n_l@f$ (0 on a failure).
  index_t unknowns = 0;
  /// The stored entries of all @f$A_l@f$ (0 on a failure).
  index_t entries = 0;
  /// The stored entries of all @f$P_l@f$ and @f$R_l@f$ (0 on a failure).
  index_t transfer_entries = 0;
  /// The grid complexity @f$\sum_l n_l / n_0@f$ (0 on a failure or for
  /// @f$n_0 = 0@f$).
  double grid_complexity = 0.0;
  /// The operator complexity @f$\sum_l \mathrm{nnz}(A_l) /
  /// \mathrm{nnz}(A_0)@f$ (0 on a failure or when @f$A_0@f$ stores
  /// nothing).
  double operator_complexity = 0.0;
};

/**
 * @brief How a solve ended.
 * @ingroup imce_kernels
 */
enum class MultigridOutcome : std::uint8_t {
  /// Nothing was done (a refusal).
  kNotRun = 0,
  /// SolveMultigrid(): the residual reached the threshold.
  kConverged = 1,
  /// SolveMultigrid(): the threshold was not reached within the cycles.
  kMaxCycles = 2,
  /// A residual norm was not finite.
  kNotFinite = 3,
  /// SolveFullMultigrid() ran to its end.
  kCompleted = 4,
};

/**
 * @brief The options of SolveMultigrid().
 * @ingroup imce_kernels
 */
struct MultigridSolveOptions {
  /// The cycle.
  MultigridCycle cycle = MultigridCycle::kV;
  /// @f$\tau_r \ge 0@f$.
  double relative_tolerance = 1e-8;
  /// @f$\tau_a \ge 0@f$.
  double absolute_tolerance = 0.0;
  /// The largest number of cycles, 0 to kMaxMultigridCycles.
  std::int64_t max_cycles = 100;
};

/**
 * @brief The options of SolveFullMultigrid().
 * @ingroup imce_kernels
 */
struct FullMultigridOptions {
  /// The cycle run on each level after the interpolation.
  MultigridCycle cycle = MultigridCycle::kV;
  /// Cycles on each level, 1 to kMaxMultigridSteps.
  std::int64_t cycles_per_level = 1;
};

/**
 * @brief What a solve did, written only after its checks.
 * @ingroup imce_kernels
 */
struct MultigridSolveReport {
  /// How it ended.
  MultigridOutcome outcome = MultigridOutcome::kNotRun;
  /// SolveMultigrid(): the cycles run; SolveFullMultigrid(): the cycles
  /// run on level 0.
  std::int64_t cycles = 0;
  /// SolveMultigrid(): @f$\max(\tau_a, \tau_r \|b\|_2)@f$; NaN for
  /// SolveFullMultigrid().
  double threshold = std::numeric_limits<double>::quiet_NaN();
  /// SolveMultigrid(): @f$\|b - A x\|_2@f$ at the given @f$x@f$ and after
  /// each cycle; SolveFullMultigrid(): the one at the result. Evaluated
  /// in `double`.
  std::vector<double> residual_norms;
  /// The visits of each level: cycles entered there, or coarsest solves.
  std::array<std::int64_t, kMaxMultigridLevels> visits{};
};

template <OperatorScalar T>
class Multigrid;

namespace internal_multigrid {

/**
 * @brief One level of a hierarchy.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
struct Level {
  /// @f$A_l@f$.
  CsrMatrix<T> a;
  /// @f$P_l@f$ (0 by 0 on the coarsest level).
  CsrMatrix<T> p;
  /// @f$R_l@f$ (0 by 0 on the coarsest level).
  CsrMatrix<T> r;
  /// The diagonal entries of @f$A_l@f$.
  std::vector<T> diagonal;
};

/**
 * @brief Whether a double option is zero or in the numeric domain and in
 *   @f$[\mathrm{low}, \mathrm{high}]@f$, with the lower end excluded when
 *   `open_low`, the upper when `open_high`.
 * @param[in] v The option.
 * @param[in] low The lower end.
 * @param[in] high The upper end.
 * @param[in] open_low Whether the lower end is excluded.
 * @param[in] open_high Whether the upper end is excluded.
 * @return Whether it is accepted.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool InRange(double v, double low, double high,
                                  bool open_low, bool open_high) noexcept {
  if (!InOperatorDomain(v)) {
    return false;
  }
  const bool above = open_low ? v > low : v >= low;
  const bool below = open_high ? v < high : v <= high;
  return above && below;
}

/**
 * @brief Refuses options outside their ranges.
 * @param[in] o The options.
 * @return OK or ErrorCode::kInvalidArgument.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckOptions(const MultigridOptions& o) noexcept {
  const auto bad = [](const char* what) {
    return Status(ErrorCode::kInvalidArgument, what);
  };
  if (o.smoother != MultigridSmoother::kJacobi &&
      o.smoother != MultigridSmoother::kGaussSeidel) {
    return bad("a MultigridSmoother outside its enumerators");
  }
  if (!InRange(o.jacobi_weight, 0.0, 1.0, true, false)) {
    return bad("the Jacobi weight must be in (0, 1]");
  }
  if (o.pre_smoothing < 0 || o.pre_smoothing > kMaxMultigridSteps ||
      o.post_smoothing < 0 || o.post_smoothing > kMaxMultigridSteps ||
      o.pre_smoothing + o.post_smoothing < 1) {
    return bad("smoothing steps must be 0 to 64 and at least 1 in total");
  }
  if (o.max_levels < 1 || o.max_levels > kMaxMultigridLevels) {
    return bad("max_levels must be 1 to 32");
  }
  if (o.max_coarse_order < 1 || o.max_coarse_order > kMaxMultigridCoarseOrder) {
    return bad("max_coarse_order must be 1 to 4096");
  }
  return Status::Ok();
}

/**
 * @brief Whether a MultigridCycle is one of its enumerators.
 * @param[in] c The cycle.
 * @return Whether it is valid.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool ValidCycle(MultigridCycle c) noexcept {
  return c == MultigridCycle::kV || c == MultigridCycle::kW ||
         c == MultigridCycle::kF;
}

/**
 * @brief A host CSR matrix from three vectors.
 * @tparam T An OperatorScalar.
 * @param[in] rows The rows.
 * @param[in] cols The columns.
 * @param[in] offsets The @f$\mathrm{rows} + 1@f$ offsets.
 * @param[in] columns The column of each entry.
 * @param[in] values The value of each entry.
 * @return The matrix, or the failure of an allocation or of MakeCsr().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<CsrMatrix<T>> HostCsr(
    index_t rows, index_t cols, const std::vector<index_t>& offsets,
    const std::vector<index_t>& columns,
    const std::vector<T>& values) noexcept {
  Result<Array<index_t, 1>> o = internal_precondition::HostArray<index_t>(
      static_cast<index_t>(offsets.size()));
  Result<Array<index_t, 1>> c = internal_precondition::HostArray<index_t>(
      static_cast<index_t>(columns.size()));
  Result<Array<T, 1>> v =
      internal_precondition::HostArray<T>(static_cast<index_t>(values.size()));
  if (!o.ok()) {
    return o.status();
  }
  if (!c.ok()) {
    return c.status();
  }
  if (!v.ok()) {
    return v.status();
  }
  for (std::size_t k = 0; k < offsets.size(); ++k) {
    o->view().data()[k] = offsets[k];
  }
  for (std::size_t k = 0; k < columns.size(); ++k) {
    c->view().data()[k] = columns[k];
    v->view().data()[k] = values[k];
  }
  return MakeCsr<T>(rows, cols, *o, *c, *v);
}

/**
 * @brief A copy of a host CSR matrix (a 0 by 0 matrix for one that stores
 *   no array).
 * @tparam T An OperatorScalar.
 * @param[in] a The matrix, in host memory.
 * @return The copy, or a failure of HostCsr().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<CsrMatrix<T>> Copy(const CsrMatrix<T>& a) noexcept {
  const internal_precondition::HostCsr<T> m = internal_precondition::Raw(a);
  const auto n = static_cast<std::size_t>(m.n);
  const auto nnz = static_cast<std::size_t>(m.offsets[m.n]);
  std::vector<index_t> offsets(m.offsets, m.offsets + n + 1);
  std::vector<index_t> columns(m.columns, m.columns + nnz);
  std::vector<T> values(m.values, m.values + nnz);
  return HostCsr<T>(m.n, a.cols(), offsets, columns, values);
}

/**
 * @brief The diagonal of a level's matrix, or the first row whose
 *   diagonal entry is not positive or not stored.
 * @tparam T An OperatorScalar.
 * @param[in] a The square matrix.
 * @param[out] diagonal Its diagonal on success.
 * @return @f$-1@f$, or the first failing row.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] index_t PositiveDiagonal(const CsrMatrix<T>& a,
                                       std::vector<T>& diagonal) noexcept {
  const internal_precondition::HostCsr<T> m = internal_precondition::Raw(a);
  diagonal.assign(static_cast<std::size_t>(m.n), T{0});
  for (index_t i = 0; i < m.n; ++i) {
    const index_t k = internal_precondition::FindDiagonal(m, i);
    if (k < 0 || !(m.values[k] > T{0})) {
      return i;
    }
    diagonal[static_cast<std::size_t>(i)] = m.values[k];
  }
  return -1;
}

/**
 * @brief The dense Cholesky factor @f$L@f$ (row major, lower triangle) of
 *   the symmetric matrix the lower triangle of `a` defines.
 * @tparam T An OperatorScalar.
 * @param[in] a The square matrix.
 * @param[out] factor @f$L@f$ on success.
 * @return @f$-1@f$, or the first @f$k@f$ with @f$d_k \le 4 n u\,
 *   a_{kk}@f$ (or not a number).
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] index_t Cholesky(const CsrMatrix<T>& a,
                               std::vector<T>& factor) noexcept {
  const internal_precondition::HostCsr<T> m = internal_precondition::Raw(a);
  const auto n = static_cast<std::size_t>(m.n);
  factor.assign(n * n, T{0});
  for (index_t i = 0; i < m.n; ++i) {
    for (index_t k = m.offsets[i]; k < m.offsets[i + 1]; ++k) {
      if (m.columns[k] <= i) {
        factor[(static_cast<std::size_t>(i) * n) +
               static_cast<std::size_t>(m.columns[k])] = m.values[k];
      }
    }
  }
  const T bound =
      T{4} * static_cast<T>(m.n) * (std::numeric_limits<T>::epsilon() / T{2});
  for (std::size_t k = 0; k < n; ++k) {
    T d = factor[(k * n) + k];
    const T original = d;
    for (std::size_t j = 0; j < k; ++j) {
      d -= factor[(k * n) + j] * factor[(k * n) + j];
    }
    if (!(d > bound * original)) {
      return static_cast<index_t>(k);
    }
    const T pivot = std::sqrt(d);
    factor[(k * n) + k] = pivot;
    for (std::size_t i = k + 1; i < n; ++i) {
      T s = factor[(i * n) + k];
      for (std::size_t j = 0; j < k; ++j) {
        s -= factor[(i * n) + j] * factor[(k * n) + j];
      }
      factor[(i * n) + k] = s / pivot;
    }
  }
  return -1;
}

/**
 * @brief Writes a failure into the report and returns its status.
 * @param[out] report The report, or null.
 * @param[in] failure The failure.
 * @param[in] level The level.
 * @param[in] row The row, or @f$-1@f$.
 * @param[in] message The message.
 * @return ErrorCode::kNumerical with `message`.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status Failed(MultigridReport* report,
                                   MultigridFailure failure, std::int64_t level,
                                   index_t row, const char* message) noexcept {
  if (report != nullptr) {
    *report = MultigridReport{};
    report->failure = failure;
    report->level = level;
    report->row = row;
  }
  return Status(ErrorCode::kNumerical, message);
}

/**
 * @brief The result of one coarsening step of a setup.
 * @ingroup imce_kernels
 */
struct Coarsened {
  /// The level cannot be coarsened (it becomes the coarsest).
  bool stop = false;
  /// A failure of the coarsening, or MultigridFailure::kNone.
  MultigridFailure failure = MultigridFailure::kNone;
};

/**
 * @brief Gives the setups access to the private parts of Multigrid.
 * @ingroup imce_kernels
 */
struct Access {
  /**
   * @brief Makes a hierarchy from its levels and coarsest factor.
   * @tparam T An OperatorScalar.
   * @param[in] levels The levels.
   * @param[in] factor The Cholesky factor of the coarsest matrix.
   * @param[in] options The options.
   * @return The hierarchy.
   * @ingroup imce_kernels
   */
  template <OperatorScalar T>
  [[nodiscard]] static Multigrid<T> Make(
      std::vector<Level<T>>&& levels, std::vector<T>&& factor,
      const MultigridOptions& options) noexcept {
    Multigrid<T> m;
    m.levels_ = std::move(levels);
    m.factor_ = std::move(factor);
    m.options_ = options;
    return m;
  }
  /**
   * @brief The levels of a hierarchy.
   * @tparam T An OperatorScalar.
   * @param[in] m The hierarchy.
   * @return Its levels.
   * @ingroup imce_kernels
   */
  template <OperatorScalar T>
  [[nodiscard]] static const std::vector<Level<T>>& Levels(
      const Multigrid<T>& m) noexcept {
    return m.levels_;
  }
  /**
   * @brief The Cholesky factor of the coarsest matrix.
   * @tparam T An OperatorScalar.
   * @param[in] m The hierarchy.
   * @return The factor.
   * @ingroup imce_kernels
   */
  template <OperatorScalar T>
  [[nodiscard]] static const std::vector<T>& Factor(
      const Multigrid<T>& m) noexcept {
    return m.factor_;
  }
};

/**
 * @brief Writes the report of a made hierarchy.
 * @tparam T An OperatorScalar.
 * @param[in] levels The levels.
 * @param[out] report The report, or null.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
void Succeeded(const std::vector<Level<T>>& levels,
               MultigridReport* report) noexcept {
  if (report == nullptr) {
    return;
  }
  MultigridReport r;
  r.levels = static_cast<std::int64_t>(levels.size());
  for (const Level<T>& lv : levels) {
    r.unknowns += lv.a.rows();
    r.entries += lv.a.entries();
    r.transfer_entries += lv.p.entries() + lv.r.entries();
  }
  const index_t n0 = levels.front().a.rows();
  const index_t nnz0 = levels.front().a.entries();
  r.grid_complexity =
      n0 == 0 ? 0.0 : static_cast<double>(r.unknowns) / static_cast<double>(n0);
  r.operator_complexity =
      nnz0 == 0 ? 0.0
                : static_cast<double>(r.entries) / static_cast<double>(nnz0);
  *report = r;
}

/**
 * @brief Builds a hierarchy: copies @f$A@f$, then checks each level's
 *   diagonal and, while the level is to be coarsened, asks `coarsen` for
 *   @f$P_l@f$ and @f$R_l@f$ and forms @f$A_{l+1} = R_l (A_l P_l)@f$;
 *   finally factors the coarsest matrix.
 * @tparam T An OperatorScalar.
 * @tparam Coarsen `Status(std::int64_t level, const CsrMatrix<T>& a,
 *   CsrMatrix<T>& p, CsrMatrix<T>& r, Coarsened& c, index_t& row)`.
 * @param[in] a @f$A@f$, checked by the caller.
 * @param[in] options The options, checked by the caller.
 * @param[out] report The report, or null.
 * @param[in] coarsen The coarsening.
 * @return The hierarchy, ErrorCode::kNumerical with the report naming the
 *   failure, or the failure of an allocation or a sparse product.
 * @ingroup imce_kernels
 */
template <OperatorScalar T, class Coarsen>
[[nodiscard]] Result<Multigrid<T>> Build(const CsrMatrix<T>& a,
                                         const MultigridOptions& options,
                                         MultigridReport* report,
                                         Coarsen&& coarsen) noexcept {
  std::vector<Level<T>> levels;
  Result<CsrMatrix<T>> first = Copy(a);
  if (!first.ok()) {
    return first.status();
  }
  levels.push_back(Level<T>{std::move(first).value(), {}, {}, {}});
  while (true) {
    const auto l = static_cast<std::int64_t>(levels.size()) - 1;
    Level<T>& lv = levels.back();
    const index_t bad = PositiveDiagonal(lv.a, lv.diagonal);
    if (bad >= 0) {
      return Failed(report, MultigridFailure::kNonPositiveDiagonal, l, bad,
                    "a level's matrix has a diagonal entry that is not "
                    "positive or not stored");
    }
    if (lv.a.rows() <= options.max_coarse_order ||
        l + 1 == options.max_levels) {
      break;
    }
    Coarsened c;
    index_t row = -1;
    Status made = coarsen(l, lv.a, lv.p, lv.r, c, row);
    if (!made.ok()) {
      return made;
    }
    if (c.failure != MultigridFailure::kNone) {
      return Failed(report, c.failure, l, row,
                    "the algebraic coarsening failed");
    }
    if (c.stop) {
      break;
    }
    Result<CsrMatrix<T>> ap = SparseMultiply(lv.a, lv.p, ExplicitZeros::kDrop);
    if (!ap.ok()) {
      return ap.status();
    }
    Result<CsrMatrix<T>> coarse =
        SparseMultiply(lv.r, *ap, ExplicitZeros::kDrop);
    if (!coarse.ok()) {
      return coarse.status();
    }
    levels.push_back(Level<T>{std::move(coarse).value(), {}, {}, {}});
  }
  const auto last = static_cast<std::int64_t>(levels.size()) - 1;
  if (levels.back().a.rows() > kMaxMultigridCoarseOrder) {
    return Failed(report, MultigridFailure::kCoarseTooLarge, last, -1,
                  "the coarsest matrix is larger than 4096");
  }
  std::vector<T> factor;
  const index_t pivot = Cholesky(levels.back().a, factor);
  if (pivot >= 0) {
    return Failed(report, MultigridFailure::kSingularCoarse, last, pivot,
                  "the coarsest matrix is not positive definite or nearly "
                  "singular");
  }
  Succeeded(levels, report);
  return Access::Make<T>(std::move(levels), std::move(factor), options);
}

}  // namespace internal_multigrid

/**
 * @brief A multigrid hierarchy (see the file); made by
 *   MakeGeometricMultigrid() or MakeAlgebraicMultigrid(). Move-only; a
 *   default-constructed hierarchy has no level.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class Multigrid {
 public:
  /**
   * @brief A hierarchy without levels.
   * @ingroup imce_kernels
   */
  Multigrid() noexcept = default;
  /**
   * @brief Moves a hierarchy.
   * @param[in] other The source, left without levels.
   * @ingroup imce_kernels
   */
  Multigrid(Multigrid&& other) noexcept = default;
  /**
   * @brief Moves a hierarchy.
   * @param[in] other The source, left without levels.
   * @return This hierarchy.
   * @ingroup imce_kernels
   */
  Multigrid& operator=(Multigrid&& other) noexcept = default;
  Multigrid(const Multigrid&) = delete;
  Multigrid& operator=(const Multigrid&) = delete;
  ~Multigrid() = default;

  /**
   * @brief The number of levels @f$L@f$.
   * @return @f$L@f$ (0 for a default-constructed hierarchy).
   * @ingroup imce_kernels
   */
  [[nodiscard]] std::int64_t levels() const noexcept {
    return static_cast<std::int64_t>(levels_.size());
  }
  /**
   * @brief @f$A_l@f$.
   * @param[in] l The level; a 0 by 0 matrix outside @f$[0, L)@f$.
   * @return The matrix.
   * @ingroup imce_kernels
   */
  [[nodiscard]] const CsrMatrix<T>& matrix(std::int64_t l) const noexcept {
    return l >= 0 && l < levels() ? levels_[static_cast<std::size_t>(l)].a
                                  : Empty();
  }
  /**
   * @brief @f$P_l@f$.
   * @param[in] l The level; a 0 by 0 matrix outside @f$[0, L-1)@f$.
   * @return The matrix.
   * @ingroup imce_kernels
   */
  [[nodiscard]] const CsrMatrix<T>& prolongation(
      std::int64_t l) const noexcept {
    return l >= 0 && l < levels() ? levels_[static_cast<std::size_t>(l)].p
                                  : Empty();
  }
  /**
   * @brief @f$R_l@f$.
   * @param[in] l The level; a 0 by 0 matrix outside @f$[0, L-1)@f$.
   * @return The matrix.
   * @ingroup imce_kernels
   */
  [[nodiscard]] const CsrMatrix<T>& restriction(std::int64_t l) const noexcept {
    return l >= 0 && l < levels() ? levels_[static_cast<std::size_t>(l)].r
                                  : Empty();
  }
  /**
   * @brief The options the hierarchy was made with.
   * @return The options.
   * @ingroup imce_kernels
   */
  [[nodiscard]] const MultigridOptions& options() const noexcept {
    return options_;
  }

 private:
  friend struct internal_multigrid::Access;

  [[nodiscard]] static const CsrMatrix<T>& Empty() noexcept {
    static const CsrMatrix<T> empty;
    return empty;
  }

  std::vector<internal_multigrid::Level<T>> levels_;
  std::vector<T> factor_;
  MultigridOptions options_;
};

namespace internal_multigrid {

/**
 * @brief Runs cycles on a hierarchy with per-level vectors.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class Cycler {
 public:
  /**
   * @brief Allocates the vectors of every level.
   * @param[in] m The hierarchy, with at least one level.
   * @param[in,out] visits The visit counts to add to, or null.
   * @ingroup imce_kernels
   */
  Cycler(const Multigrid<T>& m,
         std::array<std::int64_t, kMaxMultigridLevels>* visits) noexcept
      : levels_(Access::Levels(m)),
        factor_(Access::Factor(m)),
        options_(m.options()),
        visits_(visits) {
    for (const Level<T>& lv : levels_) {
      const auto n = static_cast<std::size_t>(lv.a.rows());
      b_.emplace_back(n, T{0});
      x_.emplace_back(n, T{0});
      r_.emplace_back(n, T{0});
    }
  }

  /**
   * @brief The right-hand side of a level.
   * @param[in] l The level.
   * @return Its vector.
   * @ingroup imce_kernels
   */
  std::vector<T>& b(std::size_t l) noexcept { return b_[l]; }
  /**
   * @brief The iterate of a level.
   * @param[in] l The level.
   * @return Its vector.
   * @ingroup imce_kernels
   */
  std::vector<T>& x(std::size_t l) noexcept { return x_[l]; }

  /**
   * @brief One cycle of the given kind at level `l` (see the file).
   * @param[in] l The level.
   * @param[in] kind The cycle.
   * @ingroup imce_kernels
   */
  void Run(std::size_t l, MultigridCycle kind) noexcept {
    Visit(l);
    if (l + 1 == levels_.size()) {
      CoarseSolve();
      return;
    }
    Smooth(l, options_.pre_smoothing, true);
    Residual(l);
    Multiply(levels_[l].r, r_[l], b_[l + 1], false);
    std::fill(x_[l + 1].begin(), x_[l + 1].end(), T{0});
    if (l + 2 == levels_.size() || kind == MultigridCycle::kV) {
      Run(l + 1, MultigridCycle::kV);
    } else if (kind == MultigridCycle::kW) {
      Run(l + 1, MultigridCycle::kW);
      Run(l + 1, MultigridCycle::kW);
    } else {
      Run(l + 1, MultigridCycle::kF);
      Run(l + 1, MultigridCycle::kV);
    }
    Multiply(levels_[l].p, x_[l + 1], x_[l], true);
    Smooth(l, options_.post_smoothing, false);
  }

  /**
   * @brief Restricts the right-hand side of level `l` to level `l + 1`.
   * @param[in] l The level, not the coarsest.
   * @ingroup imce_kernels
   */
  void RestrictRightHandSide(std::size_t l) noexcept {
    Multiply(levels_[l].r, b_[l], b_[l + 1], false);
  }

  /**
   * @brief Sets the iterate of level `l` to @f$P_l x_{l+1}@f$.
   * @param[in] l The level, not the coarsest.
   * @ingroup imce_kernels
   */
  void Interpolate(std::size_t l) noexcept {
    Multiply(levels_[l].p, x_[l + 1], x_[l], false);
  }

  /**
   * @brief Solves on the coarsest level, counted as a visit.
   * @ingroup imce_kernels
   */
  void SolveCoarsest() noexcept {
    Visit(levels_.size() - 1);
    CoarseSolve();
  }

 private:
  void Visit(std::size_t l) noexcept {
    if (visits_ != nullptr) {
      ++(*visits_)[l];
    }
  }

  // y = M x (add: y += M x).
  static void Multiply(const CsrMatrix<T>& m, const std::vector<T>& x,
                       std::vector<T>& y, bool add) noexcept {
    const internal_precondition::HostCsr<T> a = internal_precondition::Raw(m);
    for (index_t i = 0; i < a.n; ++i) {
      T s{0};
      for (index_t k = a.offsets[i]; k < a.offsets[i + 1]; ++k) {
        s += a.values[k] * x[static_cast<std::size_t>(a.columns[k])];
      }
      y[static_cast<std::size_t>(i)] =
          add ? y[static_cast<std::size_t>(i)] + s : s;
    }
  }

  void Residual(std::size_t l) noexcept {
    Multiply(levels_[l].a, x_[l], r_[l], false);
    for (std::size_t i = 0; i < r_[l].size(); ++i) {
      r_[l][i] = b_[l][i] - r_[l][i];
    }
  }

  void Smooth(std::size_t l, std::int64_t steps, bool forward) noexcept {
    for (std::int64_t s = 0; s < steps; ++s) {
      if (options_.smoother == MultigridSmoother::kJacobi) {
        Jacobi(l);
      } else {
        GaussSeidel(l, forward);
      }
    }
  }

  void Jacobi(std::size_t l) noexcept {
    Residual(l);
    const auto w = static_cast<T>(options_.jacobi_weight);
    const std::vector<T>& d = levels_[l].diagonal;
    for (std::size_t i = 0; i < x_[l].size(); ++i) {
      x_[l][i] += w * (r_[l][i] / d[i]);
    }
  }

  void GaussSeidel(std::size_t l, bool forward) noexcept {
    const internal_precondition::HostCsr<T> a =
        internal_precondition::Raw(levels_[l].a);
    std::vector<T>& x = x_[l];
    const std::vector<T>& b = b_[l];
    const std::vector<T>& d = levels_[l].diagonal;
    for (index_t step = 0; step < a.n; ++step) {
      const index_t i = forward ? step : a.n - 1 - step;
      T s = b[static_cast<std::size_t>(i)];
      for (index_t k = a.offsets[i]; k < a.offsets[i + 1]; ++k) {
        if (a.columns[k] != i) {
          s -= a.values[k] * x[static_cast<std::size_t>(a.columns[k])];
        }
      }
      x[static_cast<std::size_t>(i)] = s / d[static_cast<std::size_t>(i)];
    }
  }

  void CoarseSolve() noexcept {
    const std::size_t l = levels_.size() - 1;
    const std::size_t n = x_[l].size();
    std::vector<T>& x = x_[l];
    const std::vector<T>& b = b_[l];
    for (std::size_t i = 0; i < n; ++i) {
      T s = b[i];
      for (std::size_t j = 0; j < i; ++j) {
        s -= factor_[(i * n) + j] * x[j];
      }
      x[i] = s / factor_[(i * n) + i];
    }
    for (std::size_t step = 0; step < n; ++step) {
      const std::size_t i = n - 1 - step;
      T s = x[i];
      for (std::size_t j = i + 1; j < n; ++j) {
        s -= factor_[(j * n) + i] * x[j];
      }
      x[i] = s / factor_[(i * n) + i];
    }
  }

  const std::vector<Level<T>>& levels_;
  const std::vector<T>& factor_;
  MultigridOptions options_;
  std::array<std::int64_t, kMaxMultigridLevels>* visits_;
  std::vector<std::vector<T>> b_;
  std::vector<std::vector<T>> x_;
  std::vector<std::vector<T>> r_;
};

/**
 * @brief @f$\|b - A x\|_2@f$, accumulated in `double`.
 * @tparam T An OperatorScalar.
 * @param[in] a @f$A@f$.
 * @param[in] b @f$b@f$.
 * @param[in] x @f$x@f$.
 * @return The norm.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] double ResidualNorm(const CsrMatrix<T>& a,
                                  const std::vector<T>& b,
                                  const std::vector<T>& x) noexcept {
  const internal_precondition::HostCsr<T> m = internal_precondition::Raw(a);
  double sum = 0.0;
  for (index_t i = 0; i < m.n; ++i) {
    double s = static_cast<double>(b[static_cast<std::size_t>(i)]);
    for (index_t k = m.offsets[i]; k < m.offsets[i + 1]; ++k) {
      s -= static_cast<double>(m.values[k]) *
           static_cast<double>(x[static_cast<std::size_t>(m.columns[k])]);
    }
    sum += s * s;
  }
  return std::sqrt(sum);
}

/**
 * @brief Whether the memory span of a view shares an address with the
 *   bytes @f$[\mathrm{first}, \mathrm{end})@f$.
 * @tparam View A view type with data() and layout().
 * @param[in] v The view.
 * @param[in] first The first byte.
 * @param[in] end One past the last byte.
 * @return `true` when both are non-empty and overlap.
 * @ingroup imce_kernels
 */
template <class View>
[[nodiscard]] bool OverlapsBytes(const View& v, const void* first,
                                 const void* end) noexcept {
  const index_t span = v.layout().required_span();
  const std::less<> less;
  if (span == 0 || !less(first, end)) {
    return false;
  }
  const auto* begin = static_cast<const void*>(v.data());
  const auto* last = static_cast<const void*>(v.data() + span);
  return less(begin, end) && less(first, last);
}

/**
 * @brief Whether the memory span of a view overlaps the storage of a
 *   hierarchy that its accessors expose (the row offsets, column indices
 *   and values of every @f$A_l@f$, @f$P_l@f$ and @f$R_l@f$).
 * @tparam T An OperatorScalar.
 * @tparam View A view type with data() and layout().
 * @param[in] m The hierarchy.
 * @param[in] v The view.
 * @return `true` on an overlap.
 * @ingroup imce_kernels
 */
template <OperatorScalar T, class View>
[[nodiscard]] bool SharesHierarchy(const Multigrid<T>& m,
                                   const View& v) noexcept {
  for (std::int64_t l = 0; l < m.levels(); ++l) {
    for (const CsrMatrix<T>* c :
         {&m.matrix(l), &m.prolongation(l), &m.restriction(l)}) {
      if (internal_linear_operator::Overlap(v, c->row_offsets()) ||
          internal_linear_operator::Overlap(v, c->col_indices()) ||
          internal_linear_operator::Overlap(v, c->values())) {
        return true;
      }
    }
  }
  return false;
}

/**
 * @brief Whether the memory span of a view overlaps a solve report: the
 *   report object or the allocated storage of its residual norms.
 * @tparam View A view type with data() and layout().
 * @param[in] report The report.
 * @param[in] v The view.
 * @return `true` on an overlap.
 * @ingroup imce_kernels
 */
template <class View>
[[nodiscard]] bool SharesReport(const MultigridSolveReport& report,
                                const View& v) noexcept {
  const double* norms = report.residual_norms.data();
  return OverlapsBytes(v, &report, &report + 1) ||
         (norms != nullptr &&
          OverlapsBytes(v, norms, norms + report.residual_norms.capacity()));
}

/**
 * @brief Refuses the vectors of a solve: a hierarchy without levels, a
 *   @f$b@f$ or @f$x@f$ of another extent than @f$n_0@f$, outside host
 *   memory, overlapping each other, the report or the hierarchy's storage.
 * @tparam T An OperatorScalar.
 * @param[in] m The hierarchy.
 * @param[in] b @f$b@f$.
 * @param[in] x @f$x@f$.
 * @param[in] report The report of the solve.
 * @return OK, ErrorCode::kInvalidArgument, ErrorCode::kShape or
 *   ErrorCode::kMemoryAccess.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Status CheckVectors(const Multigrid<T>& m,
                                  const ReadOnlyArrayView<T, 1>& b,
                                  const ArrayView<T, 1>& x,
                                  const MultigridSolveReport& report) noexcept {
  if (m.levels() == 0) {
    return Status(ErrorCode::kInvalidArgument, "a hierarchy without levels");
  }
  const index_t n = m.matrix(0).rows();
  if (b.extent(0) != n || x.extent(0) != n) {
    return Status(ErrorCode::kShape, "b and x need the order of the matrix");
  }
  if (b.space() != MemorySpace::kHost || x.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess, "b and x must be in host memory");
  }
  if (internal_linear_operator::Overlap(b, x)) {
    return Status(ErrorCode::kInvalidArgument, "b and x must not share memory");
  }
  if (SharesReport(report, b) || SharesReport(report, x)) {
    return Status(ErrorCode::kInvalidArgument,
                  "b and x must not share memory with the report");
  }
  if (SharesHierarchy(m, b) || SharesHierarchy(m, x)) {
    return Status(ErrorCode::kInvalidArgument,
                  "b and x must not share memory with the hierarchy");
  }
  return Status::Ok();
}

/**
 * @brief Copies a view into a vector.
 * @tparam T An OperatorScalar.
 * @tparam View A view type of `T`.
 * @param[in] v The view.
 * @param[out] out The vector, of its extent.
 * @ingroup imce_kernels
 */
template <OperatorScalar T, class View>
void Gather(const View& v, std::vector<T>& out) noexcept {
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = v(static_cast<index_t>(i));
  }
}

}  // namespace internal_multigrid

/**
 * @brief Solves @f$A x = b@f$ by cycles on level 0 from the given @f$x@f$
 *   (see the file).
 *
 * After the checks it resets the report, sets MultigridSolveReport::
 * threshold to @f$\max(\tau_a, \tau_r \|b\|_2)@f$ and records the true
 * residual norm before the first cycle and after each cycle. It stops,
 * returning OK with MultigridOutcome::kConverged, at the first of these
 * norms at most the threshold (before any cycle included); with
 * ErrorCode::kNumerical and MultigridOutcome::kNotFinite at the first norm
 * that is not finite; with ErrorCode::kNumerical and
 * MultigridOutcome::kMaxCycles after MultigridSolveOptions::max_cycles
 * cycles. @f$x@f$ holds the last iterate in every case.
 * @tparam T An OperatorScalar.
 * @param[in] m The hierarchy of @f$A@f$.
 * @param[in] b @f$b@f$, of @f$n_0@f$ elements in host memory.
 * @param[in,out] x The initial iterate, then the last; @f$n_0@f$ elements
 *   in host memory, not overlapping @f$b@f$. Neither @f$b@f$ nor @f$x@f$
 *   may overlap the report (the object or its residual norms) or the
 *   hierarchy's storage.
 * @param[in] options The options.
 * @param[out] report The report.
 * @return OK, ErrorCode::kNumerical, or a refusal: ErrorCode::
 *   kInvalidArgument for a hierarchy without levels, a cycle outside its
 *   enumerators, a tolerance negative or outside the numeric domain,
 *   max_cycles outside 0 to kMaxMultigridCycles, or vectors overlapping
 *   each other, the report or the hierarchy's storage;
 *   ErrorCode::kShape or ErrorCode::kMemoryAccess for @f$b@f$ or @f$x@f$.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Status SolveMultigrid(const Multigrid<T>& m,
                                    const ReadOnlyArrayView<T, 1>& b,
                                    const ArrayView<T, 1>& x,
                                    const MultigridSolveOptions& options,
                                    MultigridSolveReport& report) noexcept {
  if (!internal_multigrid::ValidCycle(options.cycle) ||
      !InOperatorDomain(options.relative_tolerance) ||
      options.relative_tolerance < 0.0 ||
      !InOperatorDomain(options.absolute_tolerance) ||
      options.absolute_tolerance < 0.0 || options.max_cycles < 0 ||
      options.max_cycles > kMaxMultigridCycles) {
    return Status(ErrorCode::kInvalidArgument,
                  "a multigrid solve option is outside its range");
  }
  Status checked = internal_multigrid::CheckVectors(m, b, x, report);
  if (!checked.ok()) {
    return checked;
  }
  report = MultigridSolveReport{};
  internal_multigrid::Cycler<T> cycler(m, &report.visits);
  internal_multigrid::Gather(b, cycler.b(0));
  internal_multigrid::Gather(x, cycler.x(0));
  double b_norm = 0.0;
  for (const T v : cycler.b(0)) {
    b_norm += static_cast<double>(v) * static_cast<double>(v);
  }
  report.threshold = std::max(options.absolute_tolerance,
                              options.relative_tolerance * std::sqrt(b_norm));
  const CsrMatrix<T>& a = m.matrix(0);
  Status status = Status::Ok();
  while (true) {
    const double norm =
        internal_multigrid::ResidualNorm(a, cycler.b(0), cycler.x(0));
    report.residual_norms.push_back(norm);
    if (!std::isfinite(norm)) {
      report.outcome = MultigridOutcome::kNotFinite;
      status = Status(ErrorCode::kNumerical, "a residual is not finite");
      break;
    }
    if (norm <= report.threshold) {
      report.outcome = MultigridOutcome::kConverged;
      break;
    }
    if (report.cycles == options.max_cycles) {
      report.outcome = MultigridOutcome::kMaxCycles;
      status = Status(ErrorCode::kNumerical,
                      "the residual did not reach the threshold");
      break;
    }
    cycler.Run(0, options.cycle);
    ++report.cycles;
  }
  for (std::size_t i = 0; i < cycler.x(0).size(); ++i) {
    x(static_cast<index_t>(i)) = cycler.x(0)[i];
  }
  return status;
}

/**
 * @brief Full multigrid (nested iteration): @f$b_0 = b@f$, @f$b_{l+1} =
 *   R_l b_l@f$; @f$x_{L-1} = A_{L-1}^{-1} b_{L-1}@f$; then for @f$l = L-2,
 *   \dots, 0@f$: @f$x_l = P_l x_{l+1}@f$ followed by
 *   FullMultigridOptions::cycles_per_level cycles at level @f$l@f$ with
 *   @f$b_l@f$. @f$x@f$ is written, not read.
 *
 * After the checks it resets the report and records the true residual
 * norm of the result (MultigridOutcome::kCompleted, or
 * MultigridOutcome::kNotFinite with ErrorCode::kNumerical when it is not
 * finite) and the visits (the first coarsest solve included).
 * @tparam T An OperatorScalar.
 * @param[in] m The hierarchy of @f$A@f$.
 * @param[in] b @f$b@f$, of @f$n_0@f$ elements in host memory.
 * @param[out] x The result, @f$n_0@f$ elements in host memory, not
 *   overlapping @f$b@f$. Neither @f$b@f$ nor @f$x@f$ may overlap the
 *   report (the object or its residual norms) or the hierarchy's storage.
 * @param[in] options The options.
 * @param[out] report The report.
 * @return OK, ErrorCode::kNumerical, or a refusal: ErrorCode::
 *   kInvalidArgument for a hierarchy without levels, a cycle outside its
 *   enumerators, cycles_per_level outside 1 to kMaxMultigridSteps, or
 *   vectors overlapping each other, the report or the hierarchy's storage;
 * ErrorCode::kShape or ErrorCode::kMemoryAccess for
 *   @f$b@f$ or @f$x@f$.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Status SolveFullMultigrid(const Multigrid<T>& m,
                                        const ReadOnlyArrayView<T, 1>& b,
                                        const ArrayView<T, 1>& x,
                                        const FullMultigridOptions& options,
                                        MultigridSolveReport& report) noexcept {
  if (!internal_multigrid::ValidCycle(options.cycle) ||
      options.cycles_per_level < 1 ||
      options.cycles_per_level > kMaxMultigridSteps) {
    return Status(ErrorCode::kInvalidArgument,
                  "a full multigrid option is outside its range");
  }
  Status checked = internal_multigrid::CheckVectors(m, b, x, report);
  if (!checked.ok()) {
    return checked;
  }
  report = MultigridSolveReport{};
  internal_multigrid::Cycler<T> cycler(m, &report.visits);
  internal_multigrid::Gather(b, cycler.b(0));
  const auto levels = static_cast<std::size_t>(m.levels());
  for (std::size_t l = 0; l + 1 < levels; ++l) {
    cycler.RestrictRightHandSide(l);
  }
  cycler.SolveCoarsest();
  for (std::size_t step = 1; step < levels; ++step) {
    const std::size_t l = levels - 1 - step;
    cycler.Interpolate(l);
    for (std::int64_t c = 0; c < options.cycles_per_level; ++c) {
      cycler.Run(l, options.cycle);
    }
  }
  report.cycles = levels > 1 ? options.cycles_per_level : 0;
  const double norm =
      internal_multigrid::ResidualNorm(m.matrix(0), cycler.b(0), cycler.x(0));
  report.residual_norms.push_back(norm);
  for (std::size_t i = 0; i < cycler.x(0).size(); ++i) {
    x(static_cast<index_t>(i)) = cycler.x(0)[i];
  }
  if (!std::isfinite(norm)) {
    report.outcome = MultigridOutcome::kNotFinite;
    return Status(ErrorCode::kNumerical, "the residual is not finite");
  }
  report.outcome = MultigridOutcome::kCompleted;
  return Status::Ok();
}

/**
 * @brief One cycle from a zero iterate as a preconditioner: @f$z = M x@f$
 *   is the level-0 iterate after one cycle with right-hand side @f$x@f$
 *   from @f$x_0 = 0@f$ (see the file and precondition.h for Apply()).
 *   It holds a pointer to its hierarchy, which must outlive it and not
 *   move.
 * @tparam T An OperatorScalar.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
class MultigridPreconditioner final : public Preconditioner<T> {
 public:
  /**
   * @brief Moves the preconditioner.
   * @param[in] other The source.
   * @ingroup imce_kernels
   */
  MultigridPreconditioner(MultigridPreconditioner&& other) noexcept = default;
  /**
   * @brief Moves the preconditioner.
   * @param[in] other The source.
   * @return This preconditioner.
   * @ingroup imce_kernels
   */
  MultigridPreconditioner& operator=(MultigridPreconditioner&& other) noexcept =
      default;
  MultigridPreconditioner(const MultigridPreconditioner&) = delete;
  MultigridPreconditioner& operator=(const MultigridPreconditioner&) = delete;
  /**
   * @brief Destroys the preconditioner (not its hierarchy).
   * @ingroup imce_kernels
   */
  ~MultigridPreconditioner() override = default;

 protected:
  /**
   * @brief @f$z = M x@f$: one cycle from a zero iterate.
   * @param[in] x @f$x@f$.
   * @param[out] z @f$z@f$.
   * @return OK.
   * @ingroup imce_kernels
   */
  [[nodiscard]] Status Solve(const T* x, T* z) const noexcept override {
    internal_multigrid::Cycler<T> cycler(*m_, nullptr);
    std::vector<T>& b = cycler.b(0);
    for (std::size_t i = 0; i < b.size(); ++i) {
      b[i] = x[i];
    }
    cycler.Run(0, cycle_);
    const std::vector<T>& y = cycler.x(0);
    for (std::size_t i = 0; i < y.size(); ++i) {
      z[i] = y[i];
    }
    return Status::Ok();
  }

  /**
   * @brief Whether `v` overlaps the hierarchy's storage (see
   *   SharesMemoryWith() in linear_operator.h): Apply() and Diagonal()
   *   refuse such an output.
   * @param[in] v The view.
   * @return `true` on an overlap.
   * @ingroup imce_kernels
   */
  [[nodiscard]] bool SharesMemoryChecked(
      const ArrayView<T, 1>& v) const noexcept override {
    return internal_multigrid::SharesHierarchy(*m_, v);
  }

 private:
  MultigridPreconditioner(const Multigrid<T>* m, MultigridCycle cycle) noexcept
      : Preconditioner<T>(m->matrix(0).rows()), m_(m), cycle_(cycle) {}

  template <OperatorScalar U>
  friend Result<MultigridPreconditioner<U>> MakeMultigridPreconditioner(
      const Multigrid<U>& m, MultigridCycle cycle) noexcept;

  const Multigrid<T>* m_;
  MultigridCycle cycle_;
};

/**
 * @brief Makes one cycle of `cycle` from a zero iterate a preconditioner of
 *   @f$A_0@f$.
 * @tparam T An OperatorScalar.
 * @param[in] m The hierarchy; it must outlive the preconditioner and not
 *   move.
 * @param[in] cycle The cycle.
 * @return The preconditioner, or ErrorCode::kInvalidArgument for a
 *   hierarchy without levels or a cycle outside its enumerators.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<MultigridPreconditioner<T>> MakeMultigridPreconditioner(
    const Multigrid<T>& m, MultigridCycle cycle) noexcept {
  if (m.levels() == 0 || !internal_multigrid::ValidCycle(cycle)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a preconditioner needs a hierarchy and a valid cycle");
  }
  return MultigridPreconditioner<T>(&m, cycle);
}

/**
 * @brief A tensor grid of interior points with zero (Dirichlet) boundary
 *   values: @f$N_0 \times \dots \times N_{d-1}@f$ points, numbered
 *   lexicographically with direction 0 fastest, unknown @f$i = i_0 + N_0
 *   (i_1 + N_1 i_2)@f$. Point @f$i_k@f$ of direction @f$k@f$ lies at
 *   @f$(i_k + 1) h_k@f$, @f$h_k = 1/(N_k + 1)@f$.
 * @ingroup imce_kernels
 */
struct MultigridGrid {
  /// The dimension @f$d@f$, 1 to 3.
  std::int64_t dimension = 1;
  /// @f$N_k \ge 1@f$ for @f$k < d@f$; the others are not read.
  std::array<std::int64_t, 3> points{1, 1, 1};
};

namespace internal_multigrid {

/**
 * @brief The prolongation of a tensor grid to its coarse grid (every
 *   @f$N_k@f$ odd, @f$N_k^c = (N_k - 1)/2@f$): fine point @f$2c+1@f$ takes
 *   coarse point @f$c@f$ with weight 1, fine point @f$2c@f$ takes coarse
 *   points @f$c-1@f$ and @f$c@f$ (those that exist) with weight
 *   @f$1/2@f$ each, in each direction, and the tensor product of these
 *   weights in @f$d@f$ directions.
 * @tparam T An OperatorScalar.
 * @param[in] g The fine grid.
 * @return @f$P@f$, or a failure of HostCsr().
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<CsrMatrix<T>> GridProlongation(
    const MultigridGrid& g) noexcept {
  std::array<std::int64_t, 3> fine{1, 1, 1};
  std::array<std::int64_t, 3> coarse{1, 1, 1};
  for (std::int64_t k = 0; k < g.dimension; ++k) {
    fine[static_cast<std::size_t>(k)] = g.points[static_cast<std::size_t>(k)];
    coarse[static_cast<std::size_t>(k)] =
        (g.points[static_cast<std::size_t>(k)] - 1) / 2;
  }
  const index_t rows = fine[0] * fine[1] * fine[2];
  const index_t cols = coarse[0] * coarse[1] * coarse[2];
  // The 1D row of fine point i: (coarse index, weight) pairs, at most two.
  struct Row1 {
    std::int64_t count = 0;
    std::array<std::int64_t, 2> c{};
    std::array<T, 2> w{};
  };
  const auto row1 = [&](std::size_t k, std::int64_t i) {
    Row1 r;
    if (k >= static_cast<std::size_t>(g.dimension)) {
      r.count = 1;
      r.w[0] = T{1};
      return r;
    }
    if (i % 2 == 1) {
      r.count = 1;
      r.c[0] = (i - 1) / 2;
      r.w[0] = T{1};
      return r;
    }
    const std::int64_t c = i / 2;
    if (c - 1 >= 0) {
      r.c[static_cast<std::size_t>(r.count)] = c - 1;
      r.w[static_cast<std::size_t>(r.count++)] = T{0.5};
    }
    if (c < coarse[k]) {
      r.c[static_cast<std::size_t>(r.count)] = c;
      r.w[static_cast<std::size_t>(r.count++)] = T{0.5};
    }
    return r;
  };
  std::vector<index_t> offsets{0};
  std::vector<index_t> columns;
  std::vector<T> values;
  for (std::int64_t i2 = 0; i2 < fine[2]; ++i2) {
    for (std::int64_t i1 = 0; i1 < fine[1]; ++i1) {
      for (std::int64_t i0 = 0; i0 < fine[0]; ++i0) {
        const Row1 r0 = row1(0, i0);
        const Row1 r1 = row1(1, i1);
        const Row1 r2 = row1(2, i2);
        for (std::int64_t a2 = 0; a2 < r2.count; ++a2) {
          for (std::int64_t a1 = 0; a1 < r1.count; ++a1) {
            for (std::int64_t a0 = 0; a0 < r0.count; ++a0) {
              const auto s0 = static_cast<std::size_t>(a0);
              const auto s1 = static_cast<std::size_t>(a1);
              const auto s2 = static_cast<std::size_t>(a2);
              columns.push_back(
                  r0.c[s0] + (coarse[0] * (r1.c[s1] + (coarse[1] * r2.c[s2]))));
              values.push_back(r0.w[s0] * r1.w[s1] * r2.w[s2]);
            }
          }
        }
        offsets.push_back(static_cast<index_t>(columns.size()));
      }
    }
  }
  return HostCsr<T>(rows, cols, offsets, columns, values);
}

/**
 * @brief Whether a grid can be coarsened: every @f$N_k@f$ (@f$k < d@f$)
 *   odd and at least 3.
 * @param[in] g The grid.
 * @return Whether it can.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool Coarsenable(const MultigridGrid& g) noexcept {
  for (std::int64_t k = 0; k < g.dimension; ++k) {
    const std::int64_t n = g.points[static_cast<std::size_t>(k)];
    if (n < 3 || n % 2 == 0) {
      return false;
    }
  }
  return true;
}

/**
 * @brief Refuses a grid: a dimension outside 1 to 3 or a point count below
 *   1 (ErrorCode::kInvalidArgument), or a point product other than the
 *   order (ErrorCode::kShape).
 * @param[in] g The grid.
 * @param[in] order The order of the matrix.
 * @return OK or the refusal.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status CheckGrid(const MultigridGrid& g,
                                      index_t order) noexcept {
  if (g.dimension < 1 || g.dimension > 3) {
    return Status(ErrorCode::kInvalidArgument,
                  "a tensor grid has dimension 1 to 3");
  }
  index_t product = 1;
  for (std::int64_t k = 0; k < g.dimension; ++k) {
    const std::int64_t n = g.points[static_cast<std::size_t>(k)];
    if (n < 1) {
      return Status(ErrorCode::kInvalidArgument,
                    "a tensor grid has at least one point per direction");
    }
    if (__builtin_mul_overflow(product, n, &product)) {
      return Status(ErrorCode::kShape,
                    "the grid's points do not match the matrix");
    }
  }
  if (product != order) {
    return Status(ErrorCode::kShape,
                  "the grid's points do not match the matrix");
  }
  return Status::Ok();
}

}  // namespace internal_multigrid

/**
 * @brief Makes the geometric hierarchy of a matrix on a tensor grid (see
 *   the file and MultigridGrid).
 *
 * The grid is coarsened in every direction at once while every @f$N_k@f$
 * is odd and at least 3 (@f$N_k^c = (N_k - 1)/2@f$, coarse point @f$c@f$
 * at fine point @f$2c+1@f$), the level's order exceeds
 * MultigridOptions::max_coarse_order and fewer than
 * MultigridOptions::max_levels levels exist. @f$P_l@f$ is @f$d@f$-linear
 * interpolation with zero boundary values (internal_multigrid::
 * GridProlongation()), @f$R_l = 2^{-d} P_l^T@f$ (full weighting) and
 * @f$A_{l+1} = R_l (A_l P_l)@f$. The class claimed is that of symmetric
 * positive definite matrices of second-order elliptic operators
 * discretised on the grid (for example the 3-, 5- and 7-point Laplacians
 * and diffusion operators with positive coefficients).
 * @tparam T An OperatorScalar.
 * @param[in] a The square matrix on the grid, in host memory; copied.
 * @param[in] grid The grid.
 * @param[in] options The options.
 * @param[out] report The report, or null.
 * @return The hierarchy; ErrorCode::kNumerical with the report naming the
 *   failure (kNonPositiveDiagonal, kSingularCoarse, kCoarseTooLarge); or a
 *   refusal, writing nothing: ErrorCode::kMemoryAccess for a matrix outside
 *   host memory, ErrorCode::kShape for a matrix that is not square or a
 *   grid whose points are not its order, ErrorCode::kInvalidArgument for
 *   options or a grid outside their ranges.
 * @ingroup imce_kernels
 */
template <OperatorScalar T>
[[nodiscard]] Result<Multigrid<T>> MakeGeometricMultigrid(
    const CsrMatrix<T>& a, const MultigridGrid& grid,
    const MultigridOptions& options, MultigridReport* report) noexcept {
  Status checked = internal_precondition::CheckMatrix(a);
  if (checked.ok()) {
    checked = internal_multigrid::CheckOptions(options);
  }
  if (checked.ok()) {
    checked = internal_multigrid::CheckGrid(grid, a.rows());
  }
  if (!checked.ok()) {
    return checked;
  }
  MultigridGrid g = grid;
  const T scale = std::ldexp(T{1}, -static_cast<int>(grid.dimension));
  auto coarsen = [&](std::int64_t /*level*/, const CsrMatrix<T>& /*a*/,
                     CsrMatrix<T>& p, CsrMatrix<T>& r,
                     internal_multigrid::Coarsened& c,
                     index_t& /*row*/) -> Status {
    if (!internal_multigrid::Coarsenable(g)) {
      c.stop = true;
      return Status::Ok();
    }
    Result<CsrMatrix<T>> made = internal_multigrid::GridProlongation<T>(g);
    if (!made.ok()) {
      return made.status();
    }
    Result<CsrMatrix<T>> transposed = SparseTranspose(*made);
    if (!transposed.ok()) {
      return transposed.status();
    }
    T* const v = transposed->values().data();
    for (index_t k = 0; k < transposed->entries(); ++k) {
      v[k] *= scale;
    }
    p = std::move(made).value();
    r = std::move(transposed).value();
    for (std::int64_t k = 0; k < g.dimension; ++k) {
      auto& n = g.points[static_cast<std::size_t>(k)];
      n = (n - 1) / 2;
    }
    return Status::Ok();
  };
  return internal_multigrid::Build(a, options, report, coarsen);
}

}  // namespace imce

#endif  // IMCE_KERNELS_ALGEBRA_MULTIGRID_H_
