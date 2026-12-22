// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Mesh doubling on the observation operator: an estimate of the
 *   spatial discretisation and algebraic error of the finest of three
 *   uniform meshes, or assessment_unavailable; and the control of that
 *   error by refinement up to a budget of cells.
 * Written from docs/mathematics/error-and-cost.md (rules E1-E5, M2). A
 * discretisation of design order @f$p@f$ is solved on @f$N@f$, @f$2N@f$
 * and @f$4N@f$ uniform cells, and each solution is observed: the
 * observation operator @f$O@f$ of the quantity of interest maps a solution
 * to @f$m@f$ values (values at observation points, a mean, recovered
 * gradients or fluxes, interpolation included). The estimator acts on
 * these observations (E2). With the pointwise differences
 * @f[
 *   d_1 = \max_i |O_N(u)_i - O_{2N}(u)_i|, \qquad
 *   d_2 = \max_i |O_{2N}(u)_i - O_{4N}(u)_i|,
 * @f]
 * the observed order is @f$\hat p = \log_2 d_1 - \log_2 d_2@f$.
 *
 * Applicability (E1): the estimate assumes the asymptotic regime of a
 * discretisation of known order on meshes that resolve the data. It is
 * assessment_unavailable, with no number, when the order is below 1, when
 * the coarse mesh has fewer cells than the caller states the data need
 * (MeshDoublingRequest::resolved_cells), when an observation or the
 * algebraic bound of an observation is not finite (or the bound is
 * negative), when @f$d_1@f$ or @f$d_2@f$ is zero, when @f$d_2@f$ is at
 * most a stated floor of noise, or when
 * @f$|\hat p - p|@f$ exceeds the stated tolerance: the observed
 * convergence is not that of the design order, so the asymptotic
 * hypothesis is not supported by the observations.
 *
 * Algebraic error: the callback reports with each observation a bound
 * @f$\alpha \ge 0@f$ of the algebraic error of that observation (the
 * difference from the observation of the exact discrete solution; for
 * example from BoundTridiagonalAlgebraicError()). Otherwise, with
 * @f$\alpha_{2N}, \alpha_{4N}@f$ the bounds of the two finer meshes,
 * @f[
 *   \eta_h = s\,\frac{d_2 + \alpha_{2N} + \alpha_{4N}}{2^p - 1}, \qquad
 *   \eta = \eta_h + \alpha_{4N},
 * @f]
 * an estimate of the error @f$\max_i |O_{4N}(u)_i - O(u_\text{exact})_i|@f$
 * of the finest observation: the discretisation part from the difference
 * of the exact discrete solutions (which differs from @f$d_2@f$ by at most
 * @f$\alpha_{2N} + \alpha_{4N}@f$) and the algebraic part of the finest
 * solution. The safety factor @f$s > 0@f$ is set on a calibration set
 * disjoint from the cases it is used on (E3). Each operation is rounded
 * upward, so @f$\eta_h@f$ and @f$\eta@f$ are never below their exact
 * values. A number is an estimate under these hypotheses, not a bound: its
 * effectivity is measured per quantity on independent cases (E3), and it
 * says nothing about other quantities of interest (E5).
 *
 * The observation operator reports failure by its Status and does not
 * throw: the concept MeshObservationOperator requires it to be
 * nothrow-invocable with the cells as a prvalue std::int64_t, the output
 * as a const lvalue view and the algebraic bound as a double lvalue.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ESTIMATE_MESH_DOUBLING_H_
#define IMCE_KERNELS_ESTIMATE_MESH_DOUBLING_H_

#include <array>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array.h"
#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/metering/work.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/estimate/spatial_work.h"
#include "imce/kernels/estimate/step_doubling.h"

namespace imce {

/**
 * @brief A mesh observation operator: `observe(cells, out, algebraic)`
 *   solves on `cells` uniform cells, writes the @f$m@f$ observed values of
 *   that solution to `out` (host memory), sets `algebraic` to a bound of
 *   their algebraic error (0 for an exact solve) and returns OK, or returns
 *   the failure.
 * It must be nothrow-invocable with exactly the argument types the
 * estimator passes: the cells as a prvalue std::int64_t, the output as a
 * const lvalue ObservationView and the bound as a double lvalue.
 * @ingroup imce_kernels
 */
template <typename F>
concept MeshObservationOperator =
    std::is_nothrow_invocable_v<F&, std::int64_t, const ObservationView&,
                                double&> &&
    std::same_as<
        std::invoke_result_t<F&, std::int64_t, const ObservationView&, double&>,
        Status>;

/**
 * @brief Why a spatial assessment carries no number.
 * @ingroup imce_kernels
 */
enum class SpatialUnavailableReason : std::uint8_t {
  /// The assessment is available (it has a number).
  kNone,
  /// Nothing was assessed (a default-constructed assessment).
  kNotAssessed,
  /// No design order @f$p \ge 1@f$ is stated.
  kNoOrder,
  /// The coarse mesh has fewer cells than the data need.
  kUnresolved,
  /// An observed value is not finite.
  kNonFiniteObservation,
  /// An algebraic bound is negative or not finite.
  kInvalidAlgebraicBound,
  /// A difference is zero, or the observed order is not within the
  /// tolerance of the design order.
  kNotAsymptotic,
  /// The finer difference @f$d_2@f$ is at most the stated floor (the
  /// differences are at the level of rounding or reference noise).
  kBelowFloor,
  /// A difference or the estimate is not finite.
  kNonFiniteEstimate,
};

/**
 * @brief The result of a mesh-doubling estimate: a number, or
 *   assessment_unavailable with its reason and no number.
 * Made by Available() or Unavailable(); default-constructed, it is
 * unavailable with SpatialUnavailableReason::kNotAssessed.
 * @ingroup imce_kernels
 */
class SpatialAssessment {
 public:
  SpatialAssessment() noexcept = default;

  /**
   * @brief An available assessment.
   * @param[in] cells @f$4N@f$, the cells of the assessed observation.
   * @param[in] observed_order @f$\hat p@f$.
   * @param[in] difference @f$d_2@f$.
   * @param[in] discretisation @f$\eta_h@f$.
   * @param[in] algebraic @f$\alpha_{4N}@f$.
   * @param[in] estimate @f$\eta@f$.
   * @return It.
   */
  [[nodiscard]] static SpatialAssessment Available(
      std::int64_t cells, double observed_order, double difference,
      double discretisation, double algebraic, double estimate) noexcept {
    SpatialAssessment made;
    made.reason_ = SpatialUnavailableReason::kNone;
    made.cells_ = cells;
    made.observed_order_ = observed_order;
    made.difference_ = difference;
    made.discretisation_ = discretisation;
    made.algebraic_ = algebraic;
    made.estimate_ = estimate;
    return made;
  }

  /**
   * @brief assessment_unavailable.
   * @param[in] reason Why; not SpatialUnavailableReason::kNone.
   * @param[in] cells The cells of the observation it would have assessed.
   * @return It, with no number.
   */
  [[nodiscard]] static SpatialAssessment Unavailable(
      SpatialUnavailableReason reason, std::int64_t cells) noexcept {
    SpatialAssessment made;
    made.reason_ = (reason == SpatialUnavailableReason::kNone)
                       ? SpatialUnavailableReason::kNotAssessed
                       : reason;
    made.cells_ = cells;
    return made;
  }

  /// @brief Whether it has a number. @return True when available.
  [[nodiscard]] bool available() const noexcept {
    return reason_ == SpatialUnavailableReason::kNone;
  }
  /// @brief Why it has no number. @return kNone when available.
  [[nodiscard]] SpatialUnavailableReason reason() const noexcept {
    return reason_;
  }
  /// @brief The cells of the assessed observation. @return @f$4N@f$ (0
  ///   when nothing was assessed).
  [[nodiscard]] std::int64_t cells() const noexcept { return cells_; }
  /// @brief The estimate @f$\eta@f$. @return It, or nothing when
  ///   unavailable.
  [[nodiscard]] std::optional<double> estimate() const noexcept {
    return Value(estimate_);
  }
  /// @brief The discretisation part @f$\eta_h@f$. @return It, or nothing.
  [[nodiscard]] std::optional<double> discretisation() const noexcept {
    return Value(discretisation_);
  }
  /// @brief The algebraic part @f$\alpha_{4N}@f$. @return It, or nothing.
  [[nodiscard]] std::optional<double> algebraic() const noexcept {
    return Value(algebraic_);
  }
  /// @brief The difference @f$d_2@f$. @return It, or nothing.
  [[nodiscard]] std::optional<double> difference() const noexcept {
    return Value(difference_);
  }
  /// @brief The observed order @f$\hat p@f$. @return It, or nothing.
  [[nodiscard]] std::optional<double> observed_order() const noexcept {
    return Value(observed_order_);
  }

 private:
  [[nodiscard]] std::optional<double> Value(double value) const noexcept {
    return available() ? std::optional<double>(value) : std::nullopt;
  }

  std::int64_t cells_ = 0;
  double observed_order_ = 0.0;
  double difference_ = 0.0;
  double discretisation_ = 0.0;
  double algebraic_ = 0.0;
  double estimate_ = 0.0;
  SpatialUnavailableReason reason_ = SpatialUnavailableReason::kNotAssessed;
};

/**
 * @brief The inputs of one mesh-doubling estimate.
 * @ingroup imce_kernels
 */
struct MeshDoublingRequest {
  /// The design order @f$p@f$ of the discretisation; below 1 means no
  /// stated order (the estimator is then inapplicable). At most 52.
  int order = 0;
  /// @f$N \ge 1@f$, the cells of the coarse mesh; the others take
  /// @f$2N@f$ and @f$4N@f$.
  std::int64_t coarse_cells = 0;
  /// The fewest cells on which the caller states the data (coefficient,
  /// source, observation points) are resolved, at least 0; a coarse mesh
  /// with fewer cells is outside the asymptotic hypothesis.
  std::int64_t resolved_cells = 0;
  /// The largest accepted @f$|\hat p - p|@f$, finite and not negative.
  double order_tolerance = 0.25;
  /// The floor of @f$d_2@f$, finite and not negative: a difference at or
  /// below it is noise (rounding of the solves), not the discretisation
  /// error, and gives kBelowFloor.
  double difference_floor = 0.0;
  /// The safety factor @f$s@f$, finite and positive.
  double safety = 1.0;
};

class MeshDoublingWorkspace;

namespace internal_estimate_mesh_doubling {
struct MeshDoublingWorkspaceAccess;
}  // namespace internal_estimate_mesh_doubling

/**
 * @brief The memory of a mesh-doubling estimate for observations of
 *   @f$m@f$ values: three observations, in host memory.
 * Move-only. Made by CreateMeshDoublingWorkspace(). A default-constructed
 * or moved-from workspace holds no memory and the estimators refuse it.
 * The views of level() refer to its memory: they are valid while the
 * workspace lives and is not moved from or assigned to.
 * @ingroup imce_kernels
 */
class MeshDoublingWorkspace {
 public:
  MeshDoublingWorkspace() noexcept = default;

  /// @brief @f$m@f$. @return The number of observed values.
  [[nodiscard]] extent_t values() const noexcept { return levels_[0].size(); }
  /// @brief Whether it holds memory. @return False when default-constructed
  ///   or moved from.
  [[nodiscard]] bool holds_memory() const noexcept {
    return levels_[0].size() > 0 && levels_[1].size() == levels_[0].size() &&
           levels_[2].size() == levels_[0].size();
  }
  /**
   * @brief One of the three observations.
   * @param[in] i 0, 1 or 2.
   * @return A view of @f$m@f$ values; an empty view for another `i`.
   */
  [[nodiscard]] ObservationView level(int i) const noexcept {
    if (i < 0 || i > 2) {
      return {};
    }
    return levels_[static_cast<std::size_t>(i)].view();
  }

 private:
  friend struct internal_estimate_mesh_doubling::MeshDoublingWorkspaceAccess;

  std::array<Array<double, 1>, 3> levels_;
};

/**
 * @brief The outcome of ControlMeshDoubling().
 * @ingroup imce_kernels
 */
enum class ControlOutcome : std::uint8_t {
  /// An available estimate is at most the tolerance.
  kMet,
  /// The budget of cells ended with an available estimate above the
  /// tolerance.
  kNotMet,
  /// The budget of cells ended without an available estimate.
  kUnavailable,
};

/**
 * @brief The inputs of ControlMeshDoubling().
 * @ingroup imce_kernels
 */
struct MeshControlRequest {
  /// The estimate on each level; `coarse_cells` is the first coarse mesh.
  /// Every other member, `difference_floor` included, is used unchanged
  /// on every level.
  MeshDoublingRequest estimate;
  /// The tolerance of the estimate @f$\eta@f$, finite and positive.
  double tolerance = 0.0;
  /// The most cells of any mesh solved, at least
  /// @f$4\,@f$`estimate.coarse_cells`.
  std::int64_t max_cells = 0;
};

/**
 * @brief The result of ControlMeshDoubling().
 * @ingroup imce_kernels
 */
struct MeshControlResult {
  /// Met, not met or unavailable.
  ControlOutcome outcome = ControlOutcome::kUnavailable;
  /// The last assessment made (its cells are those of the finest mesh
  /// assessed, or of the mesh it would have assessed).
  SpatialAssessment assessment;
};

namespace internal_estimate_mesh_doubling {

/**
 * @brief Allocates the members of a MeshDoublingWorkspace for
 *   CreateMeshDoublingWorkspace().
 * @ingroup imce_kernels
 */
struct MeshDoublingWorkspaceAccess {
  /**
   * @brief Allocates the three observations of `made` in host memory.
   * @param[out] made A default-constructed workspace.
   * @param[in] values The extents of an observation, @f$m@f$.
   * @return OK, or the failure of an allocation.
   */
  static Status Allocate(MeshDoublingWorkspace& made,
                         const Extents<1>& values) noexcept {
    for (Array<double, 1>& member : made.levels_) {
      Result<Array<double, 1>> array =
          CreateArray<double>(MemorySpace::kHost, values);
      if (!array.ok()) {
        return array.status();
      }
      member = std::move(array).value();
    }
    return Status::Ok();
  }
};

/// The largest order accepted: @f$2^p - 1@f$ is exact for @f$p \le 52@f$.
inline constexpr int kLargestOrder = 52;

/**
 * @brief The next double above a value: an upper bound of an exact result
 *   that was rounded to nearest.
 * @param[in] value A rounded result.
 * @return The next double toward @f$+\infty@f$.
 */
[[nodiscard]] inline double Up(double value) noexcept {
  return std::nextafter(value, std::numeric_limits<double>::infinity());
}

/**
 * @brief Whether a count has room for an amount.
 * @param[in] count The count.
 * @param[in] amount What would be added.
 * @return True when AddCount() would succeed.
 */
[[nodiscard]] constexpr bool HasRoom(std::uint64_t count,
                                     std::uint64_t amount) noexcept {
  return amount <= std::numeric_limits<std::uint64_t>::max() - count;
}

/**
 * @brief Checks the estimate fields of a request.
 * @param[in] request The request.
 * @param[in] workspace The workspace.
 * @return OK, or kInvalidArgument.
 */
[[nodiscard]] inline Status CheckRequest(
    const MeshDoublingRequest& request,
    const MeshDoublingWorkspace& workspace) noexcept {
  if (!workspace.holds_memory()) {
    return Status(ErrorCode::kInvalidArgument,
                  "the mesh-doubling workspace holds no memory");
  }
  if (request.coarse_cells < 1 ||
      request.coarse_cells > std::numeric_limits<std::int64_t>::max() / 4) {
    return Status(ErrorCode::kInvalidArgument,
                  "the coarse cells must be at least 1 and four times them "
                  "must not overflow");
  }
  if (request.resolved_cells < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the resolved cells must not be negative");
  }
  if (request.order > kLargestOrder) {
    return Status(ErrorCode::kInvalidArgument, "the order must be at most 52");
  }
  if (!std::isfinite(request.order_tolerance) ||
      request.order_tolerance < 0.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the order tolerance must be finite and not negative");
  }
  if (!std::isfinite(request.difference_floor) ||
      request.difference_floor < 0.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the difference floor must be finite and not negative");
  }
  if (!std::isfinite(request.safety) || !(request.safety > 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the safety factor must be finite and positive");
  }
  return Status::Ok();
}

/**
 * @brief Records an unavailable assessment.
 * @param[in] reason Why.
 * @param[in] cells The cells it would have assessed.
 * @param[out] assessment Set to assessment_unavailable.
 * @param[in,out] work Its unavailable count is increased.
 * @return OK, or kOverflow with `assessment` unchanged.
 */
[[nodiscard]] inline Status Unavailable(SpatialUnavailableReason reason,
                                        std::int64_t cells,
                                        SpatialAssessment& assessment,
                                        SpatialEstimateWork& work) noexcept {
  const Status status = AddCount(work.unavailable, 1);
  if (status.ok()) {
    assessment = SpatialAssessment::Unavailable(reason, cells);
  }
  return status;
}

/**
 * @brief The cells as the observation operator receives them: a prvalue
 *   std::int64_t, the type the concept MeshObservationOperator checks.
 * @param[in] cells The cells.
 * @return A copy of them.
 */
[[nodiscard]] constexpr std::int64_t Prvalue(std::int64_t cells) noexcept {
  return cells;
}

/**
 * @brief Observes one mesh and charges it.
 * @param[in] observe The observation operator.
 * @param[in] cells The cells.
 * @param[in] out Where the observation goes.
 * @param[out] algebraic The algebraic bound the callback reports.
 * @param[in,out] work The calls (always) and the values (on success).
 * @return OK, or the failure of the observation or of a count.
 */
template <typename Observe>
[[nodiscard]] Status ObserveCharged(Observe& observe, std::int64_t cells,
                                    const ObservationView& out,
                                    double& algebraic,
                                    SpatialEstimateWork& work) noexcept {
  Status status = AddCount(work.observations, 1);
  if (!status.ok()) {
    return status;
  }
  algebraic = std::numeric_limits<double>::quiet_NaN();
  status = observe(Prvalue(cells), std::as_const(out), algebraic);
  if (!status.ok()) {
    return status;
  }
  return AddCount(work.observed_values, static_cast<std::uint64_t>(out.size()));
}

/**
 * @brief The pointwise maximum difference of two observations.
 * @param[in] a One observation.
 * @param[in] b The other, of the same size.
 * @return @f$\max_i |a_i - b_i|@f$; not finite when a difference is not.
 */
[[nodiscard]] inline double Difference(const ObservationView& a,
                                       const ObservationView& b) noexcept {
  double difference = 0.0;
  for (extent_t i = 0; i < a.size(); ++i) {
    const double term = std::fabs(a(i) - b(i));
    if (!(term <= difference)) {
      difference = term;  // NaN propagates
    }
  }
  return difference;
}

/**
 * @brief The three observations of one assessment and their algebraic
 *   bounds, coarse to fine.
 */
struct Levels {
  /// The observations @f$O_N, O_{2N}, O_{4N}@f$.
  std::array<ObservationView, 3> values;
  /// Their algebraic bounds @f$\alpha_N, \alpha_{2N}, \alpha_{4N}@f$.
  std::array<double, 3> algebraic{};
};

/**
 * @brief Whether every observation is finite and every bound finite and
 *   not negative.
 * @param[in] levels The observations.
 * @return kNone, kNonFiniteObservation or kInvalidAlgebraicBound.
 */
[[nodiscard]] inline SpatialUnavailableReason CheckLevels(
    const Levels& levels) noexcept {
  for (const ObservationView& values : levels.values) {
    for (extent_t i = 0; i < values.size(); ++i) {
      if (!std::isfinite(values(i))) {
        return SpatialUnavailableReason::kNonFiniteObservation;
      }
    }
  }
  for (const double bound : levels.algebraic) {
    if (!std::isfinite(bound) || bound < 0.0) {
      return SpatialUnavailableReason::kInvalidAlgebraicBound;
    }
  }
  return SpatialUnavailableReason::kNone;
}

/**
 * @brief The assessment of three observations (steps 4 and 5 of
 *   EstimateMeshDoubling()).
 * @param[in] request The order, tolerance and safety factor.
 * @param[in] levels The observations.
 * @param[in] cells @f$4N@f$.
 * @param[out] assessment The result.
 * @param[in,out] work One assessment or one unavailable.
 * @return OK, or kOverflow with `assessment` unchanged.
 */
[[nodiscard]] inline Status Assess(const MeshDoublingRequest& request,
                                   const Levels& levels, std::int64_t cells,
                                   SpatialAssessment& assessment,
                                   SpatialEstimateWork& work) noexcept {
  using Reason = SpatialUnavailableReason;
  if (const Reason reason = CheckLevels(levels); reason != Reason::kNone) {
    return Unavailable(reason, cells, assessment, work);
  }
  const double first = Difference(levels.values[0], levels.values[1]);
  const double second = Difference(levels.values[1], levels.values[2]);
  if (!std::isfinite(first) || !std::isfinite(second)) {
    return Unavailable(Reason::kNonFiniteEstimate, cells, assessment, work);
  }
  if (!(first > 0.0) || !(second > 0.0)) {
    return Unavailable(Reason::kNotAsymptotic, cells, assessment, work);
  }
  if (!(second > request.difference_floor)) {
    return Unavailable(Reason::kBelowFloor, cells, assessment, work);
  }
  const double observed = std::log2(first) - std::log2(second);
  if (!(std::fabs(observed - request.order) <= request.order_tolerance)) {
    return Unavailable(Reason::kNotAsymptotic, cells, assessment, work);
  }
  const double fine = levels.algebraic[2];
  const double divisor = std::ldexp(1.0, request.order) - 1.0;  // exact
  const double numerator = Up(Up(second + levels.algebraic[1]) + fine);
  const double discretisation = Up(Up(request.safety * numerator) / divisor);
  const double estimate = Up(discretisation + fine);
  if (!std::isfinite(estimate)) {
    return Unavailable(Reason::kNonFiniteEstimate, cells, assessment, work);
  }
  const Status status = AddCount(work.assessments, 1);
  if (status.ok()) {
    assessment = SpatialAssessment::Available(cells, observed, second,
                                              discretisation, fine, estimate);
  }
  return status;
}

/**
 * @brief Observes the meshes @f$N@f$, @f$2N@f$ and @f$4N@f$ into the
 *   three observations of `workspace`.
 * @param[in] coarse @f$N@f$.
 * @param[in] observe The observation operator.
 * @param[in] workspace Holds the observations.
 * @param[out] levels The views and their algebraic bounds.
 * @param[in,out] work The calls and values.
 * @return OK, or the first failure.
 */
template <typename Observe>
[[nodiscard]] Status ObserveLevels(std::int64_t coarse, Observe& observe,
                                   const MeshDoublingWorkspace& workspace,
                                   Levels& levels,
                                   SpatialEstimateWork& work) noexcept {
  std::int64_t cells = coarse;
  for (std::size_t i = 0; i < 3; ++i) {
    levels.values[i] = workspace.level(static_cast<int>(i));
    const Status status = ObserveCharged(observe, cells, levels.values[i],
                                         levels.algebraic[i], work);
    if (!status.ok()) {
      return status;
    }
    cells *= 2;
  }
  return Status::Ok();
}

}  // namespace internal_estimate_mesh_doubling

/**
 * @brief Allocates a MeshDoublingWorkspace.
 * @param[in] values @f$m \ge 1@f$, the number of observed values.
 * @return The workspace.
 * @retval ErrorCode::kShape `values` is below 1.
 * @retval ErrorCode::kAllocation memory could not be allocated.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<MeshDoublingWorkspace> CreateMeshDoublingWorkspace(
    extent_t values) noexcept {
  if (values < 1) {
    return Status(ErrorCode::kShape, "an observation has at least one value");
  }
  const Result<Extents<1>> extents = MakeExtents(values);
  if (!extents.ok()) {
    return extents.status();
  }
  MeshDoublingWorkspace made;
  const Status status =
      internal_estimate_mesh_doubling::MeshDoublingWorkspaceAccess::Allocate(
          made, *extents);
  if (!status.ok()) {
    return status;
  }
  return made;
}

/**
 * @brief Estimates the spatial discretisation and algebraic error of the
 *   finest of three meshes by mesh doubling on the observation operator,
 *   or returns assessment_unavailable.
 *
 * In order:
 * 1. Refusals, before any observation, with `assessment` and `work`
 *    unchanged: kInvalidArgument for a workspace without memory, coarse
 *    cells below 1 or whose fourfold overflows, negative resolved cells,
 *    an order above 52, an order tolerance or difference floor that is
 *    not finite and not negative, or a safety factor that is not finite
 *    and positive;
 *    kOverflow when a work count could overflow.
 * 2. Applicability (E1), before any observation: an order below 1 gives
 *    assessment_unavailable kNoOrder, and coarse cells below
 *    `resolved_cells` give kUnresolved, with OK.
 * 3. `observe(N, ...)`, `observe(2N, ...)`, `observe(4N, ...)`, in that
 *    order, into `workspace.level(0)`, `level(1)` and `level(2)`. A
 *    failing call's Status is returned with `assessment` unchanged (the
 *    calls made are charged).
 * 4. A non-finite observed value gives kNonFiniteObservation; then a
 *    negative or non-finite algebraic bound gives kInvalidAlgebraicBound;
 *    then a non-finite @f$d_1@f$ or @f$d_2@f$ gives kNonFiniteEstimate;
 *    then a zero difference gives kNotAsymptotic; then @f$d_2@f$ at most
 *    `difference_floor` gives kBelowFloor; then @f$|\hat p - p|@f$ above
 *    the tolerance gives kNotAsymptotic.
 * 5. Otherwise the assessment carries @f$\hat p@f$, @f$d_2@f$,
 *    @f$\eta_h@f$, @f$\alpha_{4N}@f$ and @f$\eta@f$, or kNonFiniteEstimate
 *    when @f$\eta@f$ is not finite.
 *
 * The request is copied on entry. The callback must not move, replace or
 * destroy `workspace`.
 *
 * Work: one observation per call made, @f$m@f$ observed values per
 * successful call, and one assessment or one unavailable per result.
 * @tparam Observe A MeshObservationOperator.
 * @param[in] requested The order, cells, resolution, tolerance and safety.
 * @param[in] observe The observation operator.
 * @param[in] workspace Holds the three observations.
 * @param[out] assessment The result, when OK is returned.
 * @param[in,out] work The work charged.
 * @return OK with the assessment (available or not), or the refusal or the
 *   observation's failure.
 * @note Not thread-safe for one workspace; runs on the host only.
 * @ingroup imce_kernels
 */
template <typename Observe>
  requires MeshObservationOperator<Observe>
[[nodiscard]] Status EstimateMeshDoubling(
    const MeshDoublingRequest& requested, Observe& observe,
    const MeshDoublingWorkspace& workspace, SpatialAssessment& assessment,
    SpatialEstimateWork& work) noexcept {
  namespace internal = internal_estimate_mesh_doubling;
  const MeshDoublingRequest request = requested;
  Status status = internal::CheckRequest(request, workspace);
  if (!status.ok()) {
    return status;
  }
  const auto values = static_cast<std::uint64_t>(workspace.values());
  if (!internal::HasRoom(work.observations, 3) ||
      values > std::numeric_limits<std::uint64_t>::max() / 3 ||
      !internal::HasRoom(work.observed_values, 3 * values) ||
      !internal::HasRoom(work.assessments, 1) ||
      !internal::HasRoom(work.unavailable, 1)) {
    return Status(ErrorCode::kOverflow, "the work counts would overflow");
  }
  const std::int64_t cells = 4 * request.coarse_cells;
  if (request.order < 1) {
    return internal::Unavailable(SpatialUnavailableReason::kNoOrder, cells,
                                 assessment, work);
  }
  if (request.coarse_cells < request.resolved_cells) {
    return internal::Unavailable(SpatialUnavailableReason::kUnresolved, cells,
                                 assessment, work);
  }
  internal::Levels levels;
  status = internal::ObserveLevels(request.coarse_cells, observe, workspace,
                                   levels, work);
  if (!status.ok()) {
    return status;
  }
  return internal::Assess(request, levels, cells, assessment, work);
}

namespace internal_estimate_mesh_doubling {

/**
 * @brief Checks the control fields of a request.
 * @param[in] request The request.
 * @return OK, or kInvalidArgument.
 */
[[nodiscard]] inline Status CheckControl(
    const MeshControlRequest& request) noexcept {
  if (!std::isfinite(request.tolerance) || !(request.tolerance > 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the tolerance must be finite and positive");
  }
  if (request.max_cells / 4 < request.estimate.coarse_cells) {
    return Status(ErrorCode::kInvalidArgument,
                  "the budget of cells must allow four times the first "
                  "coarse cells");
  }
  return Status::Ok();
}

/**
 * @brief The refinement of ControlMeshDoubling() from a resolved coarse
 *   mesh (step 4).
 * @param[in] request The estimate, tolerance and budget.
 * @param[in] first The first coarse mesh @f$N@f$, with @f$4N@f$ within
 *   the budget.
 * @param[in] observe The observation operator.
 * @param[in] workspace Holds the three observations of a level.
 * @param[out] made The outcome and the last assessment.
 * @param[in,out] work The work charged.
 * @return OK, or the failure of an observation or a count.
 */
template <typename Observe>
[[nodiscard]] Status RunControl(const MeshControlRequest& request,
                                std::int64_t first, Observe& observe,
                                const MeshDoublingWorkspace& workspace,
                                MeshControlResult& made,
                                SpatialEstimateWork& work) noexcept {
  std::int64_t coarse = first;
  Levels levels;
  Status status = ObserveLevels(coarse, observe, workspace, levels, work);
  while (status.ok()) {
    status =
        Assess(request.estimate, levels, 4 * coarse, made.assessment, work);
    if (!status.ok()) {
      break;
    }
    const bool available = made.assessment.available();
    if (available &&
        made.assessment.estimate().value_or(
            std::numeric_limits<double>::infinity()) <= request.tolerance) {
      made.outcome = ControlOutcome::kMet;
      break;
    }
    if (coarse > request.max_cells / 8) {
      made.outcome =
          available ? ControlOutcome::kNotMet : ControlOutcome::kUnavailable;
      break;
    }
    // The coarse observation is replaced by the next finer mesh.
    const ObservationView reused = levels.values[0];
    levels.values = {levels.values[1], levels.values[2], reused};
    levels.algebraic = {levels.algebraic[1], levels.algebraic[2], 0.0};
    coarse *= 2;
    status = ObserveCharged(observe, 4 * coarse, levels.values[2],
                            levels.algebraic[2], work);
  }
  return status;
}

}  // namespace internal_estimate_mesh_doubling

/**
 * @brief Controls the spatial discretisation and algebraic error of a
 *   quantity of interest: refines by doubling until a mesh-doubling
 *   estimate is at most the tolerance or the budget of cells ends.
 *
 * In order:
 * 1. Refusals, with `result` and `work` unchanged: those of
 *    EstimateMeshDoubling() for `request.estimate`, and kInvalidArgument
 *    for a tolerance that is not finite and positive or a budget below
 *    four times the first coarse cells.
 * 2. An order below 1 gives kUnavailable with a kNoOrder assessment and no
 *    observation.
 * 3. The coarse mesh @f$N@f$ starts at `estimate.coarse_cells` and doubles
 *    without observing while it is below `resolved_cells`; if then
 *    @f$4N@f$ exceeds the budget, the result is kUnavailable with a
 *    kUnresolved assessment and no observation.
 * 4. Otherwise @f$N@f$, @f$2N@f$ and @f$4N@f$ are observed and assessed as
 *    by EstimateMeshDoubling(). An available estimate at most the
 *    tolerance gives kMet. Otherwise, while @f$8N@f$ is within the budget,
 *    only @f$8N@f$ is observed, the two finer observations of the last
 *    level are kept, and the level @f$(2N, 4N, 8N)@f$ is assessed. When the
 *    budget ends the result is kNotMet if the last assessment is available
 *    and kUnavailable if not.
 *
 * A failing observation, or a count that would overflow, returns its
 * Status with `result` unchanged (the work done is charged).
 *
 * Work: as EstimateMeshDoubling() for every observation and assessment.
 * @tparam Observe A MeshObservationOperator.
 * @param[in] requested The estimate, tolerance and budget.
 * @param[in] observe The observation operator.
 * @param[in] workspace Holds the three observations of a level.
 * @param[out] result The outcome and the last assessment, when OK is
 *   returned.
 * @param[in,out] work The work charged.
 * @return OK with the result, or the refusal or the observation's failure.
 * @note Not thread-safe for one workspace; runs on the host only.
 * @ingroup imce_kernels
 */
template <typename Observe>
  requires MeshObservationOperator<Observe>
[[nodiscard]] Status ControlMeshDoubling(const MeshControlRequest& requested,
                                         Observe& observe,
                                         const MeshDoublingWorkspace& workspace,
                                         MeshControlResult& result,
                                         SpatialEstimateWork& work) noexcept {
  namespace internal = internal_estimate_mesh_doubling;
  using Reason = SpatialUnavailableReason;
  const MeshControlRequest request = requested;
  Status status = internal::CheckRequest(request.estimate, workspace);
  if (status.ok()) {
    status = internal::CheckControl(request);
  }
  if (!status.ok()) {
    return status;
  }
  std::int64_t coarse = request.estimate.coarse_cells;
  MeshControlResult made;
  if (request.estimate.order < 1) {
    status = internal::Unavailable(Reason::kNoOrder, 4 * coarse,
                                   made.assessment, work);
  } else {
    while (coarse < request.estimate.resolved_cells &&
           coarse <= request.max_cells / 8) {
      coarse *= 2;
    }
    if (coarse < request.estimate.resolved_cells) {
      status = internal::Unavailable(Reason::kUnresolved, 4 * coarse,
                                     made.assessment, work);
    } else {
      status =
          internal::RunControl(request, coarse, observe, workspace, made, work);
    }
  }
  if (status.ok()) {
    result = made;
  }
  return status;
}

}  // namespace imce

#endif  // IMCE_KERNELS_ESTIMATE_MESH_DOUBLING_H_
