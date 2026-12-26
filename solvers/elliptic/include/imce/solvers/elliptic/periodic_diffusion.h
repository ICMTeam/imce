// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief solvers.elliptic: the 1D heterogeneous diffusion problem
 *   @f$-(a u')' = f@f$ with Dirichlet values and a periodic coefficient,
 *   solved by a fine or a homogenised strategy, each reporting the error
 *   evidence of every quantity of interest.
 *
 * Written from docs/mathematics/benchmarks.md (section B) and
 * docs/mathematics/error-and-cost.md (E1-E5, M2).
 *
 * **Strategies.** Both use the conservative scheme of kernels.space
 * (SolveElliptic(), with its declared recovery of solution, gradient and
 * flux) on @f$N@f$, @f$2N@f$ and @f$4N@f$ uniform cells of the domain,
 * and deliver the observations of the finest mesh.
 * - **Fine** (EllipticStrategyKind::kFine): the scheme on the coefficient
 *   @f$a@f$ itself. It approximates @f$u_\varepsilon@f$.
 * - **Homogenised** (EllipticStrategyKind::kHomogenised): the scheme on the
 *   constant effective coefficient @f$a^*_M@f$ that EffectiveCoefficient()
 *   of kernels.multiscale computes from @f$M@f$ nodes of one period
 *   @f$[l, l + \varepsilon]@f$. It approximates the coarse model
 *   @f$u_0@f$, @f$-(a^* u_0')' = f@f$, and its outputs are those of the
 *   coarse model (@f$u_0'@f$ and @f$q_0 = a^* u_0'@f$, no corrector).
 *
 * **Quantities of interest** (ModelQuantity order): the solution at the
 * observation points (the linear interpolant of the node values), its
 * mean over the domain (the mean of that interpolant,
 * @f$\frac1N \sum_i (u_i + u_{i+1})/2@f$), the recovered gradient and the
 * recovered flux @f$q = a u'@f$ at the points (RecoverGradient() and
 * RecoverFlux(); for the homogenised strategy with @f$a^*_M@f$).
 *
 * **Evidence** per quantity (EllipticEvidence):
 * - the mesh-doubling assessment of the delivered observation
 *   (EstimateMeshDoubling(), design order 2, from the observations of the
 *   three meshes, each with the algebraic bound of
 *   BoundTridiagonalAlgebraicError() on the two-point system re-assembled
 *   here by the formulas of kernels.space with the same rule: @f$\beta@f$
 *   for the solution and the mean, the flux bound for the flux and the flux
 *   bound divided by the least coefficient for the gradient). It estimates
 *   the discretisation error against the exact solution of the model the
 *   strategy solves: @f$u_\varepsilon@f$ for the fine strategy, @f$u_0@f$
 *   (with @f$a^*_M@f$) for the homogenised one;
 * - for the homogenised strategy, the model-error bound of
 *   BoundPeriodicModelError() of the quantity, which bounds
 *   @f$u_\varepsilon - u_0@f$ under the hypotheses of the model
 *   (PeriodicDiffusionModel) and of the strategy (the accuracy
 *   @f$\delta^*@f$ of @f$1/a^*_M@f$), with
 *   @f$Q = \lvert a^*_M (u_r - u_l) \rvert / L + F L / 2@f$ as the bound
 *   of the coarse flux (@f$q_0' = -f@f$, so @f$q_0@f$ differs from its mean
 *   @f$a^* (u_r - u_l) / L@f$ by at most @f$F L / 2@f$ on the domain),
 *   rounded upward;
 * - the total: the estimate for the fine strategy; the model-error bound
 *   plus the estimate, rounded upward, for the homogenised one; none when
 *   the estimate is unavailable;
 * - the decision on the quantity's tolerance, when the context gives one:
 *   DecideTarget() for the fine strategy, DecideCoarseTarget() for the
 *   homogenised one, so a coarse result is met only with model-error
 *   evidence.
 *
 * An estimate is an estimate under the hypotheses of mesh doubling (E1),
 * not a bound; its effectivity on independent cases is what the tests of
 * this module report. The work is on the host only.
 * @ingroup imce_solvers
 */
#ifndef IMCE_SOLVERS_ELLIPTIC_PERIODIC_DIFFUSION_H_
#define IMCE_SOLVERS_ELLIPTIC_PERIODIC_DIFFUSION_H_

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/estimate/algebraic.h"
#include "imce/kernels/estimate/mesh_doubling.h"
#include "imce/kernels/estimate/model_error.h"
#include "imce/kernels/estimate/spatial_work.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/multiscale/effective.h"
#include "imce/kernels/multiscale/work.h"
#include "imce/kernels/quadrature/rule.h"
#include "imce/kernels/space/elliptic.h"
#include "imce/kernels/space/work.h"

namespace imce {

/**
 * @brief A coefficient or source function: called as `f(data, x)` with
 *   the data pointer of the model; must not throw.
 * @ingroup imce_solvers
 */
using DiffusionFunction = double (*)(const void* data, double x) noexcept;

/**
 * @brief The problem @f$-(a u')' = f@f$ on @f$[l, l + L]@f$ with
 *   @f$u(l) = u_l@f$, @f$u(l + L) = u_r@f$, and the hypotheses on its
 *   periodic coefficient that the homogenised strategy states as model
 *   error.
 *
 * Every number is in the numeric domain (zero or of magnitude in
 * @f$[2^{-500}, 2^{500}]@f$); Solve() refuses one outside it. The
 * hypotheses are the caller's statement; Solve() checks only their
 * consistency.
 * @ingroup imce_solvers
 */
struct PeriodicDiffusionModel {
  /// @f$l@f$, the lower end.
  double lower = 0.0;
  /// @f$l + L@f$, the upper end, above `lower`.
  double upper = 1.0;
  /// @f$u_l@f$.
  double left_value = 0.0;
  /// @f$u_r@f$.
  double right_value = 0.0;
  /// @f$a@f$; positive and finite on the domain.
  DiffusionFunction coefficient = nullptr;
  /// The data passed to `coefficient`.
  const void* coefficient_data = nullptr;
  /// @f$f@f$; finite on the domain.
  DiffusionFunction source = nullptr;
  /// The data passed to `source`.
  const void* source_data = nullptr;
  /// @f$a_{\min} > 0@f$: @f$a \ge a_{\min}@f$ on the domain (both
  /// strategies: it bounds the algebraic error of the fine gradient).
  double coefficient_min = std::numeric_limits<double>::quiet_NaN();
  /// @f$a_{\max} \ge a_{\min}@f$: @f$a \le a_{\max}@f$ (homogenised).
  double coefficient_max = std::numeric_limits<double>::quiet_NaN();
  /// @f$\varepsilon > 0@f$, the period of @f$a@f$ (homogenised).
  double period = std::numeric_limits<double>::quiet_NaN();
  /// Whether the domain is a whole number of periods (homogenised).
  bool whole_periods = false;
  /// @f$F \ge 0@f$: @f$|f| \le F@f$ on the domain (homogenised).
  double source_max = std::numeric_limits<double>::quiet_NaN();
};

/**
 * @brief The two strategies of Solve().
 * @ingroup imce_solvers
 */
enum class EllipticStrategyKind : std::uint8_t {
  /// The scheme on the coefficient itself.
  kFine,
  /// The scheme on the effective coefficient, with model-error evidence.
  kHomogenised,
};

/**
 * @brief The numerical strategy of Solve().
 * @ingroup imce_solvers
 */
struct EllipticStrategy {
  /// Fine or homogenised.
  EllipticStrategyKind kind = EllipticStrategyKind::kFine;
  /// @f$N@f$, 1 to kMaxEllipticCoarseCells: the meshes have @f$N@f$,
  /// @f$2N@f$ and @f$4N@f$ cells and the results are those of @f$4N@f$.
  std::int64_t coarse_cells = 0;
  /// The fewest coarse cells on which the caller states the data are
  /// resolved, at least 0 (MeshDoublingRequest::resolved_cells).
  std::int64_t resolved_cells = 0;
  /// Points of the Gauss–Legendre rule of the cells, 1 to
  /// kMaxQuadraturePoints (EllipticOptions::quadrature_points).
  int quadrature_points = 4;
  /// The largest accepted distance of the observed order from 2, not
  /// negative.
  double order_tolerance = 0.25;
  /// The floor of the finer difference of mesh doubling, not negative.
  double difference_floor = 0.0;
  /// The safety factor of mesh doubling, positive.
  double safety = 1.0;
  /// @f$M@f$, 1 to kMaxEllipticCoarseCells: the nodes of one period for
  /// @f$a^*_M@f$ (homogenised).
  std::int64_t period_nodes = 64;
  /// @f$\delta^* \ge 0@f$: the caller states that the mean of @f$1/a@f$
  /// over a period is within it of @f$1/a^*_M@f$ (homogenised).
  double inverse_mean_error = std::numeric_limits<double>::quiet_NaN();
};

/**
 * @brief The largest EllipticStrategy::coarse_cells and
 *   EllipticStrategy::period_nodes.
 * @ingroup imce_solvers
 */
inline constexpr std::int64_t kMaxEllipticCoarseCells = std::int64_t{1} << 28;

/**
 * @brief What Solve() observes.
 * @ingroup imce_solvers
 */
struct EllipticContext {
  /// @f$m \ge 1@f$ observation points in host memory, each in the domain
  /// (a documented precondition: a point outside it ends the solve with
  /// ErrorCode::kIndex).
  ArrayView<double, 1> points;
  /// The tolerance of each quantity of interest, in ModelQuantity order:
  /// NaN for none, otherwise positive and in the numeric domain.
  std::array<double, 4> tolerances = {std::numeric_limits<double>::quiet_NaN(),
                                      std::numeric_limits<double>::quiet_NaN(),
                                      std::numeric_limits<double>::quiet_NaN(),
                                      std::numeric_limits<double>::quiet_NaN()};
};

/**
 * @brief The error evidence of one quantity of interest.
 * @ingroup imce_solvers
 */
struct EllipticEvidence {
  /// The mesh-doubling assessment of the delivered observation.
  SpatialAssessment discretisation;
  /// The model-error bound (homogenised strategy only).
  std::optional<double> model_bound;
  /// The total evidence: the estimate (fine), or the bound plus the
  /// estimate rounded upward (homogenised); none without an estimate.
  std::optional<double> total;
  /// The decision on the context's tolerance, when it gives one.
  std::optional<TargetDecision> decision;
};

/**
 * @brief The results of Solve() and their work.
 *
 * The caller sets the three views, which share memory with neither each
 * other, the points nor this object; Solve() writes them and the other
 * results only on success. The work counts grow on success and on failure
 * after the checks (every cost counts, R10).
 * @ingroup imce_solvers
 */
struct EllipticSolution {
  /// @f$m@f$ values in host memory: the solution at the points.
  ArrayView<double, 1> solution;
  /// @f$m@f$ values: the recovered gradient at the points.
  ArrayView<double, 1> gradient;
  /// @f$m@f$ values: the recovered flux at the points.
  ArrayView<double, 1> flux;
  /// The mean of the solution over the domain.
  double mean = std::numeric_limits<double>::quiet_NaN();
  /// @f$4N@f$, the cells of the delivered results.
  std::int64_t cells = 0;
  /// @f$a^*_M@f$ (homogenised strategy; NaN for the fine one).
  double effective_coefficient = std::numeric_limits<double>::quiet_NaN();
  /// The model-error evidence (homogenised strategy; none for the fine
  /// one).
  ModelErrorAssessment model_error;
  /// The evidence of each quantity, in ModelQuantity order.
  std::array<EllipticEvidence, 4> evidence;
  /// The solves, their recoveries and the re-assembly of the systems.
  SpaceWork space_work;
  /// The effective coefficient.
  MultiscaleWork multiscale_work;
  /// The algebraic bounds, mesh doubling and model-error bound.
  SpatialEstimateWork estimate_work;
};

namespace internal_solvers_elliptic_diffusion {

/// The quantities of interest, in ModelQuantity order.
inline constexpr std::size_t kQuantities = 4;
/// The meshes of mesh doubling.
inline constexpr std::size_t kLevels = 3;
/// The design order of the scheme of kernels.space.
inline constexpr int kOrder = 2;
/// The least non-zero magnitude of the numeric domain (docs/OS.md,
/// "Numeric domain").
inline constexpr double kDomainMin = 0x1p-500;
/// The largest magnitude of the numeric domain.
inline constexpr double kDomainMax = 0x1p500;

/**
 * @brief Whether a number is in the numeric domain.
 * @param[in] value The number.
 * @return True for zero or a magnitude in [2^-500, 2^500].
 */
[[nodiscard]] inline bool InDomain(double value) noexcept {
  const double magnitude = std::fabs(value);
  return value == 0.0 || (magnitude >= kDomainMin && magnitude <= kDomainMax);
}

/**
 * @brief The next double toward @f$+\infty@f$.
 * @param[in] value A result rounded to nearest.
 * @return An upper bound of its exact value.
 */
[[nodiscard]] inline double Up(double value) noexcept {
  return std::nextafter(value, std::numeric_limits<double>::infinity());
}

/**
 * @brief The next double toward @f$-\infty@f$.
 * @param[in] value A result rounded to nearest.
 * @return A lower bound of its exact value.
 */
[[nodiscard]] inline double Down(double value) noexcept {
  return std::nextafter(value, -std::numeric_limits<double>::infinity());
}

/**
 * @brief Checks the numbers and functions of the model.
 * @param[in] model The model.
 * @param[in] homogenised Whether the homogenised hypotheses are needed.
 * @return OK, or kInvalidArgument.
 */
[[nodiscard]] inline Status CheckModel(const PeriodicDiffusionModel& model,
                                       bool homogenised) noexcept {
  const auto refuse = [](const char* message) {
    return Status(ErrorCode::kInvalidArgument, message);
  };
  if (model.coefficient == nullptr || model.source == nullptr) {
    return refuse("the coefficient and the source must be given");
  }
  if (!InDomain(model.lower) || !InDomain(model.upper) ||
      !(model.lower < model.upper) || !InDomain(model.upper - model.lower)) {
    return refuse(
        "the domain must have ends in the numeric domain and a "
        "positive length in it");
  }
  if (!InDomain(model.left_value) || !InDomain(model.right_value)) {
    return refuse("a Dirichlet value is outside the numeric domain");
  }
  if (!InDomain(model.coefficient_min) || !(model.coefficient_min > 0.0)) {
    return refuse(
        "the least coefficient must be positive and in the "
        "numeric domain");
  }
  if (!homogenised) {
    return Status::Ok();
  }
  if (!InDomain(model.coefficient_max) ||
      !(model.coefficient_max >= model.coefficient_min)) {
    return refuse(
        "the largest coefficient must be at least the least one "
        "and in the numeric domain");
  }
  if (!InDomain(model.period) || !(model.period > 0.0)) {
    return refuse("the period must be positive and in the numeric domain");
  }
  if (!InDomain(model.source_max) || !(model.source_max >= 0.0)) {
    return refuse(
        "the source bound must be non-negative and in the "
        "numeric domain");
  }
  return Status::Ok();
}

/**
 * @brief Checks the strategy.
 * @param[in] strategy The strategy.
 * @return OK, or kInvalidArgument.
 */
[[nodiscard]] inline Status CheckStrategy(
    const EllipticStrategy& strategy) noexcept {
  const auto refuse = [](const char* message) {
    return Status(ErrorCode::kInvalidArgument, message);
  };
  const bool homogenised = strategy.kind == EllipticStrategyKind::kHomogenised;
  if (!homogenised && strategy.kind != EllipticStrategyKind::kFine) {
    return refuse("the strategy kind is neither fine nor homogenised");
  }
  if (strategy.coarse_cells < 1 ||
      strategy.coarse_cells > kMaxEllipticCoarseCells) {
    return refuse("the coarse cells must be 1 to kMaxEllipticCoarseCells");
  }
  if (strategy.resolved_cells < 0) {
    return refuse("the resolved cells must not be negative");
  }
  if (strategy.quadrature_points < 1 ||
      strategy.quadrature_points > kMaxQuadraturePoints) {
    return refuse("the quadrature points must be 1 to kMaxQuadraturePoints");
  }
  for (const double value :
       {strategy.order_tolerance, strategy.difference_floor}) {
    if (!InDomain(value) || !(value >= 0.0)) {
      return refuse(
          "the order tolerance and the difference floor must be "
          "non-negative and in the numeric domain");
    }
  }
  if (!InDomain(strategy.safety) || !(strategy.safety > 0.0)) {
    return refuse(
        "the safety factor must be positive and in the numeric "
        "domain");
  }
  if (!homogenised) {
    return Status::Ok();
  }
  if (strategy.period_nodes < 1 ||
      strategy.period_nodes > kMaxEllipticCoarseCells) {
    return refuse("the period nodes must be 1 to kMaxEllipticCoarseCells");
  }
  if (!InDomain(strategy.inverse_mean_error) ||
      !(strategy.inverse_mean_error >= 0.0)) {
    return refuse(
        "the accuracy of the effective coefficient must be "
        "non-negative and in the numeric domain");
  }
  return Status::Ok();
}

/**
 * @brief Whether two ranges of bytes intersect.
 * @param[in] a The start of one range.
 * @param[in] a_bytes Its length.
 * @param[in] b The start of the other.
 * @param[in] b_bytes Its length.
 * @return True when both are non-empty and they intersect.
 */
[[nodiscard]] inline bool IntersectBytes(const void* a, std::size_t a_bytes,
                                         const void* b,
                                         std::size_t b_bytes) noexcept {
  if (a_bytes == 0 || b_bytes == 0) {
    return false;
  }
  // Compared as integers: the ranges may belong to different objects.
  const auto a_begin = reinterpret_cast<std::uintptr_t>(a);
  const auto b_begin = reinterpret_cast<std::uintptr_t>(b);
  return a_begin < b_begin + b_bytes && b_begin < a_begin + a_bytes;
}

/**
 * @brief The bytes a vector spans.
 * @param[in] values The vector.
 * @return @f$\text{span} \cdot \text{sizeof(double)}@f$.
 */
[[nodiscard]] inline std::size_t SpanBytes(
    const ArrayView<double, 1>& values) noexcept {
  return static_cast<std::size_t>(values.layout().required_span()) *
         sizeof(double);
}

/**
 * @brief Whether two vectors share memory.
 * @param[in] a One vector.
 * @param[in] b The other.
 * @return True when both are non-empty and their spans intersect.
 */
[[nodiscard]] inline bool Overlap(const ArrayView<double, 1>& a,
                                  const ArrayView<double, 1>& b) noexcept {
  return IntersectBytes(a.data(), SpanBytes(a), b.data(), SpanBytes(b));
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
                  "a result vector does not have the size of the points");
  }
  if (values.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "solvers.elliptic works in host memory");
  }
  return Status::Ok();
}

/**
 * @brief Checks the context and the views of the solution.
 * @param[in] context The points and tolerances.
 * @param[in] solution The views.
 * @return OK, kShape, kMemoryAccess or kInvalidArgument.
 */
[[nodiscard]] inline Status CheckViews(
    const EllipticContext& context, const EllipticSolution& solution) noexcept {
  const extent_t m = context.points.size();
  if (m < 1) {
    return Status(ErrorCode::kShape, "there is no observation point");
  }
  for (const ArrayView<double, 1>* view :
       {&context.points, &solution.solution, &solution.gradient,
        &solution.flux}) {
    if (Status checked = CheckVector(*view, m); !checked.ok()) {
      return checked;
    }
  }
  const std::array<const ArrayView<double, 1>*, 4> views = {
      &context.points, &solution.solution, &solution.gradient, &solution.flux};
  for (std::size_t i = 0; i < views.size(); ++i) {
    for (std::size_t j = i + 1; j < views.size(); ++j) {
      if (Overlap(*views[i], *views[j])) {
        return Status(ErrorCode::kInvalidArgument,
                      "the points and the result vectors share memory");
      }
    }
    // Solve() writes the work counts while it reads the points and writes
    // the other results after the vectors: no vector may lie in the
    // solution object itself.
    if (IntersectBytes(views[i]->data(), SpanBytes(*views[i]), &solution,
                       sizeof(EllipticSolution))) {
      return Status(ErrorCode::kInvalidArgument,
                    "a vector lies in the solution object");
    }
  }
  for (const double tolerance : context.tolerances) {
    if (!std::isnan(tolerance) &&
        (!InDomain(tolerance) || !(tolerance > 0.0))) {
      return Status(ErrorCode::kInvalidArgument,
                    "a tolerance must be NaN (none), or positive and in "
                    "the numeric domain");
    }
  }
  return Status::Ok();
}

/**
 * @brief The coefficient of the solves: @f$a@f$ (fine) or @f$a^*_M@f$
 *   (homogenised).
 */
struct Coefficient {
  const PeriodicDiffusionModel* model;  ///< The model.
  double effective;  ///< @f$a^*_M@f$, or NaN for the fine strategy.
  /**
   * @brief The value at a point.
   * @param[in] x The point.
   * @return @f$a(x)@f$ or @f$a^*_M@f$.
   */
  double operator()(const double& x) const noexcept {
    return std::isnan(effective)
               ? model->coefficient(model->coefficient_data, x)
               : effective;
  }
};

/**
 * @brief The source of the solves.
 */
struct Source {
  const PeriodicDiffusionModel* model;  ///< The model.
  /**
   * @brief The value at a point.
   * @param[in] x The point.
   * @return @f$f(x)@f$.
   */
  double operator()(const double& x) const noexcept {
    return model->source(model->source_data, x);
  }
};

/**
 * @brief A host vector of `size` elements.
 * @param[in] size The elements.
 * @return It, or the failure of its allocation.
 */
[[nodiscard]] inline Result<Array<double, 1>> HostVector(
    extent_t size) noexcept {
  const Result<Extents<1>> extents = MakeExtents(size);
  if (!extents.ok()) {
    return extents.status();
  }
  return CreateArray<double>(MemorySpace::kHost, *extents);
}

/**
 * @brief The observations of one mesh: the values of each quantity, and
 *   the algebraic bounds of the solve.
 */
struct LevelObservation {
  /// Per quantity, in ModelQuantity order (the mean has one value).
  std::array<Array<double, 1>, kQuantities> values;
  /// The algebraic bounds of the solve.
  TridiagonalAlgebraicBound algebraic;
};

/**
 * @brief Allocates the observations of one mesh.
 * @param[in] points @f$m@f$.
 * @param[out] made The observation.
 * @return OK, or the failure of an allocation.
 */
[[nodiscard]] inline Status AllocateObservation(
    extent_t points, LevelObservation& made) noexcept {
  for (std::size_t k = 0; k < kQuantities; ++k) {
    const extent_t size =
        (k == static_cast<std::size_t>(ModelQuantity::kMean)) ? 1 : points;
    Result<Array<double, 1>> vector = HostVector(size);
    if (!vector.ok()) {
      return vector.status();
    }
    made.values[k] = std::move(vector).value();
  }
  return Status::Ok();
}

/**
 * @brief The integral of `f` over [`from`, `to`] by `rule` mapped onto it
 *   (the formula of kernels.space).
 * @param[in] f The integrand.
 * @param[in] from The start.
 * @param[in] to The end.
 * @param[in] rule The rule on [-1, 1].
 * @param[in,out] calls Gains one per call of `f`.
 * @return The integral.
 */
template <class F>
[[nodiscard]] double Integrate(const F& f, double from, double to,
                               const QuadratureRule& rule,
                               std::int64_t& calls) noexcept {
  if (from == to) {
    return 0.0;
  }
  const double half = 0.5 * (to - from);
  const double middle = from + half;
  double sum = 0.0;
  for (int j = 0; j < rule.points(); ++j) {
    ++calls;
    sum += rule.weight(j) * f(middle + (half * rule.node(j)));
  }
  return half * sum;
}

/**
 * @brief Re-assembles the two-point system of SolveElliptic() on `mesh`
 *   by its documented formulas: the conductance
 *   @f$k_i = 1 / \int_{\text{cell } i} a^{-1}@f$ and the load
 *   @f$F_i = \int_{m_{i-1}}^{m_i} f@f$, each half cell by `rule`.
 * @param[in] mesh The bounded mesh.
 * @param[in] a The coefficient.
 * @param[in] f The source.
 * @param[in] rule The cell rule.
 * @param[out] conductances @f$N@f$ conductances.
 * @param[out] loads @f$N + 1@f$ values; elements 1 to @f$N - 1@f$ are the
 *   loads, the ends 0.
 * @param[in,out] work Gains the evaluations and the assembled cells.
 */
inline void Reassemble(const UniformMesh& mesh, const Coefficient& a,
                       const Source& f, const QuadratureRule& rule,
                       const ArrayView<double, 1>& conductances,
                       const ArrayView<double, 1>& loads,
                       SpaceWork& work) noexcept {
  const auto inverse = [&a](double x) { return 1.0 / a(x); };
  const extent_t cells = mesh.cells();
  loads(0) = 0.0;
  loads(cells) = 0.0;
  for (index_t i = 0; i < cells; ++i) {
    ++work.cells_assembled;
    conductances(i) = 1.0 / Integrate(inverse, mesh.Node(i), mesh.Node(i + 1),
                                      rule, work.coefficient_evaluations);
    if (i > 0) {
      loads(i) = Integrate(f, mesh.Centre(i - 1), mesh.Node(i), rule,
                           work.source_evaluations) +
                 Integrate(f, mesh.Node(i), mesh.Centre(i), rule,
                           work.source_evaluations);
    }
  }
}

/**
 * @brief Writes the observations of a solve at the points and its mean.
 * @param[in] mesh The mesh of the solve.
 * @param[in] u The node values.
 * @param[in] q The cell fluxes.
 * @param[in] a The coefficient.
 * @param[in] f The source.
 * @param[in] options The rule of the solve.
 * @param[in] points The observation points.
 * @param[out] made The observations.
 * @param[in,out] work Gains the evaluations of the recoveries.
 * @return OK, or the failure of a recovery (kIndex for a point outside
 *   the domain).
 */
[[nodiscard]] inline Status Observe(
    const UniformMesh& mesh, const ArrayView<double, 1>& u,
    const ArrayView<double, 1>& q, const Coefficient& a, const Source& f,
    const EllipticOptions& options, const ArrayView<double, 1>& points,
    LevelObservation& made, SpaceWork& work) noexcept {
  const auto at = [&made](ModelQuantity quantity) {
    return made.values[static_cast<std::size_t>(quantity)].view();
  };
  for (index_t j = 0; j < points.size(); ++j) {
    const double x = points(j);
    Status status =
        RecoverSolution(mesh, u, x, at(ModelQuantity::kSolution)(j));
    if (status.ok()) {
      status = RecoverGradient(mesh, q, a, f, options, x,
                               at(ModelQuantity::kGradient)(j), work);
    }
    if (status.ok()) {
      status = RecoverFlux(mesh, q, f, options, x, at(ModelQuantity::kFlux)(j),
                           work);
    }
    if (!status.ok()) {
      return status;
    }
  }
  double sum = 0.0;
  for (index_t i = 0; i < mesh.cells(); ++i) {
    sum += 0.5 * (u(i) + u(i + 1));
  }
  const double mean = sum / static_cast<double>(mesh.cells());
  if (!std::isfinite(mean)) {
    return Status(ErrorCode::kNumerical, "the mean is not finite");
  }
  at(ModelQuantity::kMean)(0) = mean;
  return Status::Ok();
}

/**
 * @brief Solves on one mesh, observes the solution and bounds its
 *   algebraic error.
 * @param[in] model The model.
 * @param[in] a The coefficient of the solve.
 * @param[in] options The rule.
 * @param[in] cells The cells of the mesh.
 * @param[in] points The observation points.
 * @param[out] made The observations and algebraic bounds.
 * @param[in,out] solution Its work counts grow.
 * @return OK, or the failure of an allocation, the solve, an observation
 *   or the bound.
 */
[[nodiscard]] inline Status SolveLevel(const PeriodicDiffusionModel& model,
                                       const Coefficient& a,
                                       const EllipticOptions& options,
                                       std::int64_t cells,
                                       const ArrayView<double, 1>& points,
                                       LevelObservation& made,
                                       EllipticSolution& solution) noexcept {
  const Result<UniformMesh> mesh =
      MakeUniformMesh(model.lower, model.upper, cells);
  if (!mesh.ok()) {
    return mesh.status();
  }
  std::array<Array<double, 1>, 5> memory;  // u, q, scratch, k, F
  const std::array<extent_t, 5> sizes = {cells + 1, cells, cells + 1, cells,
                                         cells + 1};
  for (std::size_t i = 0; i < memory.size(); ++i) {
    Result<Array<double, 1>> vector = HostVector(sizes[i]);
    if (!vector.ok()) {
      return vector.status();
    }
    memory[i] = std::move(vector).value();
  }
  const Source f{&model};
  Status status =
      SolveElliptic(*mesh, a, f, model.left_value, model.right_value, options,
                    memory[0].view(), memory[1].view(), memory[2].view(),
                    solution.space_work);
  if (status.ok()) {
    status = Observe(*mesh, memory[0].view(), memory[1].view(), a, f, options,
                     points, made, solution.space_work);
  }
  if (!status.ok()) {
    return status;
  }
  const Result<QuadratureRule> rule =
      MakeGaussLegendreRule(options.quadrature_points);
  if (!rule.ok()) {
    return rule.status();
  }
  Reassemble(*mesh, a, f, *rule, memory[3].view(), memory[4].view(),
             solution.space_work);
  return BoundTridiagonalAlgebraicError(memory[3].view(), memory[4].view(),
                                        memory[0].view(), made.algebraic,
                                        solution.estimate_work);
}

/**
 * @brief The observation operator of mesh doubling for one quantity: it
 *   replays the observations of the three solves.
 */
struct Replay {
  const std::array<LevelObservation, kLevels>* levels;  ///< The solves.
  std::size_t quantity;      ///< The quantity, in ModelQuantity order.
  std::int64_t coarse;       ///< @f$N@f$.
  double least_coefficient;  ///< The divisor of the gradient bound.

  /**
   * @brief The observation on `cells` cells.
   * @param[in] cells @f$N@f$, @f$2N@f$ or @f$4N@f$.
   * @param[out] out The observed values.
   * @param[out] algebraic The algebraic bound of the observation.
   * @return OK, or kInternal for other cells.
   */
  Status operator()(std::int64_t cells, const ObservationView& out,
                    double& algebraic) const noexcept {
    std::size_t level = kLevels;
    for (std::size_t l = 0; l < kLevels; ++l) {
      if (cells == (coarse << l)) {
        level = l;
      }
    }
    if (level == kLevels) {
      return Status(ErrorCode::kInternal, "a mesh that was not solved");
    }
    const LevelObservation& observed = (*levels)[level];
    const ArrayView<double, 1> values = observed.values[quantity].view();
    for (index_t j = 0; j < values.size(); ++j) {
      out(j) = values(j);
    }
    switch (static_cast<ModelQuantity>(quantity)) {
      case ModelQuantity::kSolution:
      case ModelQuantity::kMean:
        algebraic = observed.algebraic.solution;
        break;
      case ModelQuantity::kGradient:
        algebraic = Up(observed.algebraic.flux / least_coefficient);
        break;
      case ModelQuantity::kFlux:
        algebraic = observed.algebraic.flux;
        break;
    }
    return Status::Ok();
  }
};

/**
 * @brief The effective coefficient and the model-error evidence of the
 *   homogenised strategy.
 * @param[in] model The model.
 * @param[in] strategy The strategy.
 * @param[out] effective @f$a^*_M@f$.
 * @param[out] evidence The model-error bounds.
 * @param[in,out] solution Its work counts grow.
 * @return OK, or the failure of EffectiveCoefficient() or
 *   BoundPeriodicModelError() (kInvalidArgument when @f$a^*_M@f$ is
 *   outside @f$[a_{\min}, a_{\max}]@f$).
 */
[[nodiscard]] inline Status Homogenise(const PeriodicDiffusionModel& model,
                                       const EllipticStrategy& strategy,
                                       double& effective,
                                       ModelErrorAssessment& evidence,
                                       EllipticSolution& solution) noexcept {
  const Result<UniformMesh> period =
      MakeUniformMesh(model.lower, model.lower + model.period,
                      strategy.period_nodes, MeshBoundary::kPeriodic);
  if (!period.ok()) {
    return period.status();
  }
  const Coefficient fine{&model, std::numeric_limits<double>::quiet_NaN()};
  Status status =
      EffectiveCoefficient([&fine](double& y) { return fine(y); }, *period,
                           effective, solution.multiscale_work);
  if (!status.ok()) {
    return status;
  }
  // Q = |a* (u_r - u_l)| / L + F L / 2, rounded upward: L rounded down in
  // the quotient and up in the product.
  const double length = model.upper - model.lower;
  const double jump = Up(std::fabs(model.right_value - model.left_value));
  const double mean_flux = Up(Up(effective * jump) / Down(length));
  const double flux_max =
      Up(mean_flux + Up(0.5 * Up(model.source_max * Up(length))));
  PeriodicModelHypotheses hypotheses;
  hypotheses.lower = model.lower;
  hypotheses.upper = model.upper;
  hypotheses.period = model.period;
  hypotheses.whole_periods = model.whole_periods;
  hypotheses.coefficient_min = model.coefficient_min;
  hypotheses.coefficient_max = model.coefficient_max;
  hypotheses.effective = effective;
  hypotheses.inverse_mean_error = strategy.inverse_mean_error;
  hypotheses.source_max = model.source_max;
  hypotheses.flux_max = flux_max;
  return BoundPeriodicModelError(hypotheses, evidence, solution.estimate_work);
}

/**
 * @brief The mesh-doubling assessments of the four quantities.
 * @param[in] strategy The strategy.
 * @param[in] levels The observations of the three solves.
 * @param[in] least_coefficient The divisor of the gradient's algebraic
 *   bound.
 * @param[out] assessments One per quantity.
 * @param[in,out] work The estimate work.
 * @return OK, or the failure of a workspace or of an estimate.
 */
[[nodiscard]] inline Status Assess(
    const EllipticStrategy& strategy,
    const std::array<LevelObservation, kLevels>& levels,
    double least_coefficient,
    std::array<SpatialAssessment, kQuantities>& assessments,
    SpatialEstimateWork& work) noexcept {
  MeshDoublingRequest request;
  request.order = kOrder;
  request.coarse_cells = strategy.coarse_cells;
  request.resolved_cells = strategy.resolved_cells;
  request.order_tolerance = strategy.order_tolerance;
  request.difference_floor = strategy.difference_floor;
  request.safety = strategy.safety;
  for (std::size_t k = 0; k < kQuantities; ++k) {
    Result<MeshDoublingWorkspace> workspace =
        CreateMeshDoublingWorkspace(levels[0].values[k].view().size());
    if (!workspace.ok()) {
      return workspace.status();
    }
    Replay replay{&levels, k, strategy.coarse_cells, least_coefficient};
    if (Status status = EstimateMeshDoubling(request, replay, *workspace,
                                             assessments[k], work);
        !status.ok()) {
      return status;
    }
  }
  return Status::Ok();
}

/**
 * @brief The evidence of one quantity from its assessment.
 * @param[in] homogenised Whether the strategy is homogenised.
 * @param[in] model The model-error evidence (homogenised).
 * @param[in] quantity The quantity.
 * @param[in] assessment Its mesh-doubling assessment.
 * @param[in] tolerance Its tolerance, or NaN.
 * @return The evidence, or the failure of a decision.
 */
[[nodiscard]] inline Result<EllipticEvidence> Evidence(
    bool homogenised, const ModelErrorAssessment& model, ModelQuantity quantity,
    const SpatialAssessment& assessment, double tolerance) noexcept {
  EllipticEvidence made;
  made.discretisation = assessment;
  const std::optional<double> estimate = assessment.estimate();
  if (homogenised) {
    made.model_bound = model.bound(quantity);
    if (estimate.has_value() && made.model_bound.has_value()) {
      made.total = Up(*made.model_bound + *estimate);
    }
  } else {
    made.total = estimate;
  }
  if (!std::isnan(tolerance)) {
    const Result<TargetDecision> decision =
        homogenised ? DecideCoarseTarget(model, quantity, assessment, tolerance)
                    : DecideTarget(assessment, tolerance);
    if (!decision.ok()) {
      return decision.status();
    }
    made.decision = *decision;
  }
  return made;
}

/**
 * @brief Writes the results of the finest mesh and the evidence into the
 *   solution.
 * @param[in] finest The observations of @f$4N@f$ cells.
 * @param[in] evidence The evidence of each quantity.
 * @param[out] solution The solution.
 */
inline void Commit(const LevelObservation& finest,
                   const std::array<EllipticEvidence, kQuantities>& evidence,
                   EllipticSolution& solution) noexcept {
  const auto values = [&finest](ModelQuantity quantity) {
    return finest.values[static_cast<std::size_t>(quantity)].view();
  };
  for (index_t j = 0; j < solution.solution.size(); ++j) {
    solution.solution(j) = values(ModelQuantity::kSolution)(j);
    solution.gradient(j) = values(ModelQuantity::kGradient)(j);
    solution.flux(j) = values(ModelQuantity::kFlux)(j);
  }
  solution.mean = values(ModelQuantity::kMean)(0);
  solution.evidence = evidence;
}

}  // namespace internal_solvers_elliptic_diffusion

/**
 * @brief Solves the periodic diffusion problem by the strategy, observes
 *   every quantity of interest at the context's points and reports its
 *   evidence (see the file description).
 *
 * In order:
 * 1. Refusals, before any work, with the solution and its work unchanged:
 *    kInvalidArgument for a missing coefficient or source, a number of the
 *    model, strategy or context outside the numeric domain or its stated
 *    range (the homogenised hypotheses only for that strategy), a strategy
 *    kind that is neither, views that share memory or a view that lies in
 *    the solution object; kShape for no
 *    point or a result view whose size is not that of the points;
 *    kMemoryAccess for a view not in host memory.
 * 2. Homogenised: @f$a^*_M@f$ and the model-error evidence; their failure
 *    is returned (kNumerical from EffectiveCoefficient(), kInvalidArgument
 *    when @f$a^*_M@f$ is outside @f$[a_{\min}, a_{\max}]@f$).
 * 3. The solves on @f$N@f$, @f$2N@f$, @f$4N@f$ cells, each observed and
 *    its algebraic error bounded; the failure of an allocation
 *    (kAllocation), a solve (kNumerical), a recovery (kIndex for a point
 *    outside the domain) or a bound is returned.
 * 4. The mesh-doubling assessment of each quantity (available or
 *    assessment_unavailable), its total evidence and decision.
 *
 * On failure after the checks the results are unchanged and the work done
 * is counted.
 * @param[in] model The problem and its hypotheses.
 * @param[in] strategy Fine or homogenised, the meshes and the estimate.
 * @param[in] context The observation points and tolerances.
 * @param[in,out] solution The result views on entry; the results and the
 *   work.
 * @return OK, or the failure.
 * @note Not thread-safe for one solution; runs on the host only.
 * @ingroup imce_solvers
 */
[[nodiscard]] inline Status Solve(const PeriodicDiffusionModel& model,
                                  const EllipticStrategy& strategy,
                                  const EllipticContext& context,
                                  EllipticSolution& solution) noexcept {
  namespace internal = internal_solvers_elliptic_diffusion;
  const bool homogenised = strategy.kind == EllipticStrategyKind::kHomogenised;
  Status status = internal::CheckStrategy(strategy);
  if (status.ok()) {
    status = internal::CheckModel(model, homogenised);
  }
  if (status.ok()) {
    status = internal::CheckViews(context, solution);
  }
  if (!status.ok()) {
    return status;
  }
  double effective = std::numeric_limits<double>::quiet_NaN();
  ModelErrorAssessment model_error;
  if (homogenised) {
    status =
        internal::Homogenise(model, strategy, effective, model_error, solution);
    if (!status.ok()) {
      return status;
    }
  }
  const internal::Coefficient a{&model, effective};
  EllipticOptions options;
  options.quadrature_points = strategy.quadrature_points;
  std::array<internal::LevelObservation, internal::kLevels> levels;
  for (std::size_t l = 0; l < internal::kLevels && status.ok(); ++l) {
    status = internal::AllocateObservation(context.points.size(), levels[l]);
    if (status.ok()) {
      status =
          internal::SolveLevel(model, a, options, strategy.coarse_cells << l,
                               context.points, levels[l], solution);
    }
  }
  std::array<SpatialAssessment, internal::kQuantities> assessments;
  if (status.ok()) {
    status = internal::Assess(strategy, levels,
                              homogenised ? effective : model.coefficient_min,
                              assessments, solution.estimate_work);
  }
  std::array<EllipticEvidence, internal::kQuantities> evidence;
  for (std::size_t k = 0; k < internal::kQuantities && status.ok(); ++k) {
    Result<EllipticEvidence> made = internal::Evidence(
        homogenised, model_error, static_cast<ModelQuantity>(k), assessments[k],
        context.tolerances[k]);
    status = made.status();
    if (made.ok()) {
      evidence[k] = *made;
    }
  }
  if (!status.ok()) {
    return status;
  }
  internal::Commit(levels[internal::kLevels - 1], evidence, solution);
  solution.cells = strategy.coarse_cells << (internal::kLevels - 1);
  solution.effective_coefficient = effective;
  solution.model_error = model_error;
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_SOLVERS_ELLIPTIC_PERIODIC_DIFFUSION_H_
