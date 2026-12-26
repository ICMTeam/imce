// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The coupled space-time estimate under independent refinement: the
 *   spatial, temporal and algebraic error of the finest of five
 *   observations, or assessment_unavailable; and the control of that error
 *   by refining space or time independently up to budgets.
 * Written from docs/mathematics/error-and-cost.md (rules E1-E5, M3 and
 * M4). An evolution problem is discretised in space with design order
 * @f$p@f$ on @f$N@f$ uniform cells and in time with design order @f$q@f$
 * on @f$M@f$ uniform steps. The observation operator @f$O_{N,M}@f$ of the
 * quantity of interest maps that solution to @f$m@f$ values (E2). The
 * estimate observes
 * @f[
 *   O_{N,4M},\ O_{2N,4M},\ O_{4N,4M} \quad\text{(space)}, \qquad
 *   O_{4N,M},\ O_{4N,2M},\ O_{4N,4M} \quad\text{(time)},
 * @f]
 * five solves, the finest observation @f$O_{4N,4M}@f$ shared. Each
 * sequence is assessed by EstimateMeshDoubling() of kernels.estimate.space:
 * the spatial sequence on the cells at @f$4M@f$ steps with order @f$p@f$,
 * the temporal one on the steps at @f$4N@f$ cells with order @f$q@f$ (the
 * steps take the place of the cells; the formula is the same). With
 * @f$\eta_h@f$ and @f$\eta_\tau@f$ their discretisation parts (each
 * @f$s (d_2 + \alpha + \alpha') / (2^r - 1)@f$ with the algebraic bounds
 * @f$\alpha, \alpha'@f$ of its two finer observations) and
 * @f$\alpha_{4N,4M}@f$ the algebraic bound of the finest observation,
 * @f[
 *   \eta = \eta_h + \eta_\tau + \alpha_{4N,4M},
 * @f]
 * each addition rounded upward, an estimate of the error
 * @f$\max_i |O_{4N,4M}(u)_i - O(u_\text{exact})_i|@f$ of the finest
 * observation.
 *
 * Hypothesis of independent refinement: the error of an observation is,
 * to leading order, the sum of a spatial part depending on the cells and a
 * temporal part depending on the steps,
 * @f$O_{N,M} - O \approx C_h N^{-p} + C_\tau M^{-q}@f$. Under it the
 * spatial differences at a fixed number of steps cancel the temporal part
 * and the temporal differences at fixed cells cancel the spatial part, so
 * each sequence sees one error source. Terms that couple the two (of order
 * @f$N^{-p} M^{-q}@f$) are not estimated; the effectivity on independent
 * cases (E3) shows whether they matter.
 *
 * Applicability (E1): the estimate is available only when both sequences
 * are; otherwise it is assessment_unavailable with the reasons of the
 * failing sequences (the SpatialUnavailableReason of each, the temporal
 * one read for steps) and no number.
 *
 * Control: ControlSpaceTime() refines independently. From the first
 * resolved @f$(N, M)@f$ it assesses, and while the estimate is above the
 * tolerance doubles @f$N@f$ when the spatial part is at least the temporal
 * part and @f$M@f$ otherwise (the unavailable sequence when one is
 * unavailable, both when both are), within budgets of cells and steps.
 *
 * The observation operator reports failure by its Status and does not
 * throw: the concept SpaceTimeObservationOperator requires it to be
 * nothrow-invocable with the cells and the steps as prvalue std::int64_t,
 * the output as a const lvalue view and the algebraic bound as a double
 * lvalue.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ESTIMATE_SPACETIME_H_
#define IMCE_KERNELS_ESTIMATE_SPACETIME_H_

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/metering/work.h"
#include "imce/kernels/estimate/mesh_doubling.h"
#include "imce/kernels/estimate/spatial_work.h"
#include "imce/kernels/estimate/step_doubling.h"

namespace imce {

/**
 * @brief A space-time observation operator: `observe(cells, steps, out,
 *   algebraic)` solves on `cells` uniform cells with `steps` uniform steps,
 *   writes the @f$m@f$ observed values of that solution to `out` (host
 *   memory), sets `algebraic` to a bound of their algebraic error (0 for
 *   exact solves) and returns OK, or returns the failure.
 * It must be nothrow-invocable with exactly the argument types the
 * estimator passes: the cells and the steps as prvalue std::int64_t, the
 * output as a const lvalue ObservationView and the bound as a double
 * lvalue.
 * @ingroup imce_kernels
 */
template <typename F>
concept SpaceTimeObservationOperator =
    std::is_nothrow_invocable_v<F&, std::int64_t, std::int64_t,
                                const ObservationView&, double&> &&
    std::same_as<std::invoke_result_t<F&, std::int64_t, std::int64_t,
                                      const ObservationView&, double&>,
                 Status>;

/**
 * @brief The inputs of one coupled space-time estimate.
 * @ingroup imce_kernels
 */
struct SpaceTimeRequest {
  /// The design order @f$p@f$ in space; below 1 means no stated order (the
  /// spatial sequence is then unavailable). At most 52.
  int space_order = 0;
  /// The design order @f$q@f$ in time; below 1 means no stated order. At
  /// most 52.
  int time_order = 0;
  /// @f$N \ge 1@f$, the coarse cells; at most @f$(2^{63} - 1)/8@f$, so
  /// that every size the estimators compute (up to @f$8N@f$) fits.
  std::int64_t coarse_cells = 0;
  /// @f$M \ge 1@f$, the coarse steps; at most @f$(2^{63} - 1)/8@f$.
  std::int64_t coarse_steps = 0;
  /// The fewest cells resolving the data, at least 0 (as
  /// MeshDoublingRequest::resolved_cells).
  std::int64_t resolved_cells = 0;
  /// The fewest steps resolving the data in time, at least 0.
  std::int64_t resolved_steps = 0;
  /// The largest accepted distance of each observed order from its design
  /// order, finite and not negative.
  double order_tolerance = 0.25;
  /// The floor of the finer spatial difference, finite and not negative.
  double space_floor = 0.0;
  /// The floor of the finer temporal difference, finite and not negative.
  double time_floor = 0.0;
  /// The safety factor @f$s@f$ of both sequences, finite and positive.
  double safety = 1.0;
};

/**
 * @brief The result of a coupled estimate: a number, or
 *   assessment_unavailable with the assessments of both sequences.
 * Made by Make(); default-constructed, it is unavailable with both
 * sequences not assessed.
 * @ingroup imce_kernels
 */
class SpaceTimeAssessment {
 public:
  SpaceTimeAssessment() noexcept = default;

  /**
   * @brief An assessment from its two sequences.
   * @param[in] space The spatial sequence (cells at @f$4M@f$ steps).
   * @param[in] time The temporal sequence (its cells are steps, at
   *   @f$4N@f$ cells).
   * @param[in] algebraic @f$\alpha_{4N,4M}@f$, used when both are
   *   available.
   * @return It: available with
   *   @f$\eta = \eta_h + \eta_\tau + \alpha_{4N,4M}@f$ rounded upward when
   *   both sequences are available, `algebraic` is finite and not negative
   *   and the sum is finite; unavailable otherwise.
   */
  [[nodiscard]] static SpaceTimeAssessment Make(const SpatialAssessment& space,
                                                const SpatialAssessment& time,
                                                double algebraic) noexcept {
    SpaceTimeAssessment made;
    made.space_ = space;
    made.time_ = time;
    if (space.available() && time.available() && std::isfinite(algebraic) &&
        algebraic >= 0.0) {
      const double sum = internal_estimate_mesh_doubling::Up(
          internal_estimate_mesh_doubling::Up(
              space.discretisation().value_or(0.0) +
              time.discretisation().value_or(0.0)) +
          algebraic);
      if (std::isfinite(sum)) {
        made.available_ = true;
        made.algebraic_ = algebraic;
        made.estimate_ = sum;
      }
    }
    return made;
  }

  /// @brief Whether it has a number. @return True when both sequences are
  ///   available and the sum is finite.
  [[nodiscard]] bool available() const noexcept { return available_; }
  /// @brief The spatial sequence. @return Its assessment (cells at
  ///   @f$4M@f$ steps).
  [[nodiscard]] const SpatialAssessment& space() const noexcept {
    return space_;
  }
  /// @brief The temporal sequence. @return Its assessment (its cells()
  ///   and orders are those of the steps, at @f$4N@f$ cells).
  [[nodiscard]] const SpatialAssessment& time() const noexcept { return time_; }
  /// @brief The cells of the assessed observation. @return @f$4N@f$.
  [[nodiscard]] std::int64_t cells() const noexcept { return space_.cells(); }
  /// @brief The steps of the assessed observation. @return @f$4M@f$.
  [[nodiscard]] std::int64_t steps() const noexcept { return time_.cells(); }
  /// @brief The estimate @f$\eta@f$. @return It, or nothing when
  ///   unavailable.
  [[nodiscard]] std::optional<double> estimate() const noexcept {
    return available_ ? std::optional<double>(estimate_) : std::nullopt;
  }
  /// @brief The spatial part @f$\eta_h@f$. @return It, or nothing.
  [[nodiscard]] std::optional<double> space_part() const noexcept {
    return available_ ? space_.discretisation() : std::nullopt;
  }
  /// @brief The temporal part @f$\eta_\tau@f$. @return It, or nothing.
  [[nodiscard]] std::optional<double> time_part() const noexcept {
    return available_ ? time_.discretisation() : std::nullopt;
  }
  /// @brief The algebraic part @f$\alpha_{4N,4M}@f$. @return It, or
  ///   nothing.
  [[nodiscard]] std::optional<double> algebraic() const noexcept {
    return available_ ? std::optional<double>(algebraic_) : std::nullopt;
  }

 private:
  SpatialAssessment space_;
  SpatialAssessment time_;
  double algebraic_ = 0.0;
  double estimate_ = 0.0;
  bool available_ = false;
};

/**
 * @brief Raw counts of the work of the coupled estimator; every count
 *   starts at zero and only grows (R10).
 * The work of the solves behind the observations is counted by the
 * observation operator, not here.
 * @note Not thread-safe: one SpaceTimeWork is updated by one thread at a
 *   time.
 * @ingroup imce_kernels
 */
struct SpaceTimeWork {
  /// The work of the spatial sequences (observations, values,
  /// assessments) as EstimateMeshDoubling() charges it.
  SpatialEstimateWork space;
  /// The work of the temporal sequences; the shared finest observation is
  /// counted here as an observation too.
  SpatialEstimateWork time;
  /// Calls of the caller's observation operator (one per solve), whether
  /// or not the call succeeded.
  std::uint64_t solves = 0;
  /// Observations of the temporal sequence served from the spatial one
  /// (the shared @f$O_{4N,4M}@f$) instead of a solve.
  std::uint64_t reused = 0;
  /// Coupled assessments returned with a number.
  std::uint64_t assessments = 0;
  /// Coupled assessments returned as assessment_unavailable.
  std::uint64_t unavailable = 0;
};

namespace internal_estimate_spacetime {
struct SpaceTimeWorkspaceAccess;
}  // namespace internal_estimate_spacetime

/**
 * @brief The memory of a coupled estimate for observations of @f$m@f$
 *   values: two mesh-doubling workspaces, in host memory.
 * Move-only. Made by CreateSpaceTimeWorkspace(); a default-constructed or
 * moved-from workspace holds no memory and the estimators refuse it.
 * @ingroup imce_kernels
 */
class SpaceTimeWorkspace {
 public:
  SpaceTimeWorkspace() noexcept = default;

  /// @brief @f$m@f$. @return The number of observed values.
  [[nodiscard]] extent_t values() const noexcept { return space_.values(); }
  /// @brief Whether it holds memory. @return False when default-constructed
  ///   or moved from.
  [[nodiscard]] bool holds_memory() const noexcept {
    return space_.holds_memory() && time_.holds_memory() &&
           space_.values() == time_.values();
  }
  /// @brief The spatial sequence's observations. @return Its workspace.
  [[nodiscard]] const MeshDoublingWorkspace& space() const noexcept {
    return space_;
  }
  /// @brief The temporal sequence's observations. @return Its workspace.
  [[nodiscard]] const MeshDoublingWorkspace& time() const noexcept {
    return time_;
  }

 private:
  friend struct internal_estimate_spacetime::SpaceTimeWorkspaceAccess;

  MeshDoublingWorkspace space_;
  MeshDoublingWorkspace time_;
};

namespace internal_estimate_spacetime {

/**
 * @brief Sets the members of a SpaceTimeWorkspace for
 *   CreateSpaceTimeWorkspace().
 * @ingroup imce_kernels
 */
struct SpaceTimeWorkspaceAccess {
  /**
   * @brief Moves two allocated workspaces into `made`.
   * @param[out] made A default-constructed workspace.
   * @param[in] space The spatial sequence's workspace.
   * @param[in] time The temporal sequence's workspace.
   */
  static void Set(SpaceTimeWorkspace& made, MeshDoublingWorkspace&& space,
                  MeshDoublingWorkspace&& time) noexcept {
    made.space_ = std::move(space);
    made.time_ = std::move(time);
  }
};

}  // namespace internal_estimate_spacetime

/**
 * @brief Allocates the memory of a coupled estimate.
 * @param[in] values @f$m \ge 1@f$, the observed values.
 * @return The workspace, or the refusal of CreateMeshDoublingWorkspace()
 *   (kShape for @f$m < 1@f$) or the failure of an allocation (kAllocation).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<SpaceTimeWorkspace> CreateSpaceTimeWorkspace(
    extent_t values) noexcept {
  Result<MeshDoublingWorkspace> space = CreateMeshDoublingWorkspace(values);
  if (!space.ok()) {
    return space.status();
  }
  Result<MeshDoublingWorkspace> time = CreateMeshDoublingWorkspace(values);
  if (!time.ok()) {
    return time.status();
  }
  SpaceTimeWorkspace made;
  internal_estimate_spacetime::SpaceTimeWorkspaceAccess::Set(
      made, std::move(space).value(), std::move(time).value());
  return made;
}

/**
 * @brief The outcome of ControlSpaceTime(): ControlOutcome of
 *   kernels.estimate.space (met, not met, unavailable).
 * @ingroup imce_kernels
 */
using SpaceTimeOutcome = ControlOutcome;

/**
 * @brief The inputs of ControlSpaceTime().
 * @ingroup imce_kernels
 */
struct SpaceTimeControlRequest {
  /// The estimate on each level; `coarse_cells` and `coarse_steps` are the
  /// first level. Every other member is used unchanged on every level.
  SpaceTimeRequest estimate;
  /// The tolerance of the estimate @f$\eta@f$, finite and positive.
  double tolerance = 0.0;
  /// The most cells of any solve, at least
  /// @f$4\,@f$`estimate.coarse_cells`.
  std::int64_t max_cells = 0;
  /// The most steps of any solve, at least
  /// @f$4\,@f$`estimate.coarse_steps`.
  std::int64_t max_steps = 0;
};

/**
 * @brief The result of ControlSpaceTime().
 * @ingroup imce_kernels
 */
struct SpaceTimeControlResult {
  /// Met, not met or unavailable.
  SpaceTimeOutcome outcome = SpaceTimeOutcome::kUnavailable;
  /// The last assessment made.
  SpaceTimeAssessment assessment;
  /// The levels assessed (each five solves).
  std::uint64_t levels = 0;
};

namespace internal_estimate_spacetime {

/// The largest coarse cells or steps: EstimateMeshDoubling() of
/// kernels.estimate.space computes up to eight times them.
inline constexpr std::int64_t kLargestCoarse =
    std::numeric_limits<std::int64_t>::max() / 8;

/**
 * @brief A size as a prvalue, the argument type
 *   SpaceTimeObservationOperator checks.
 * @param[in] size The cells or steps.
 * @return A copy of it.
 */
[[nodiscard]] constexpr std::int64_t Prvalue(std::int64_t size) noexcept {
  return size;
}

/**
 * @brief Checks a request.
 * @param[in] request The request.
 * @param[in] workspace The workspace.
 * @return OK, or kInvalidArgument naming the first bad field.
 */
[[nodiscard]] inline Status CheckRequest(
    const SpaceTimeRequest& request,
    const SpaceTimeWorkspace& workspace) noexcept {
  if (!workspace.holds_memory()) {
    return Status(ErrorCode::kInvalidArgument,
                  "the space-time workspace holds no memory");
  }
  if (request.coarse_cells < 1 || request.coarse_cells > kLargestCoarse ||
      request.coarse_steps < 1 || request.coarse_steps > kLargestCoarse) {
    return Status(ErrorCode::kInvalidArgument,
                  "the coarse cells and steps must be at least 1 and at "
                  "most (2^63 - 1) / 8");
  }
  if (request.resolved_cells < 0 || request.resolved_steps < 0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the resolved cells and steps must not be negative");
  }
  if (request.space_order > internal_estimate_mesh_doubling::kLargestOrder ||
      request.time_order > internal_estimate_mesh_doubling::kLargestOrder) {
    return Status(ErrorCode::kInvalidArgument, "the orders must be at most 52");
  }
  if (!std::isfinite(request.order_tolerance) ||
      request.order_tolerance < 0.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the order tolerance must be finite and not negative");
  }
  if (!std::isfinite(request.space_floor) || request.space_floor < 0.0 ||
      !std::isfinite(request.time_floor) || request.time_floor < 0.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "the difference floors must be finite and not negative");
  }
  if (!std::isfinite(request.safety) || !(request.safety > 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the safety factor must be finite and positive");
  }
  return Status::Ok();
}

/**
 * @brief Whether the counts of `work` have room for one coupled estimate
 *   of @f$m@f$ values.
 * @param[in] work The counts.
 * @param[in] values @f$m@f$.
 * @return True when no count of one estimate would overflow.
 */
[[nodiscard]] inline bool HasRoom(const SpaceTimeWork& work,
                                  std::uint64_t values) noexcept {
  using internal_estimate_mesh_doubling::HasRoom;
  const auto sequence = [values](const SpatialEstimateWork& counts) {
    return HasRoom(counts.observations, 3) &&
           values <= std::numeric_limits<std::uint64_t>::max() / 3 &&
           HasRoom(counts.observed_values, 3 * values) &&
           HasRoom(counts.assessments, 1) && HasRoom(counts.unavailable, 1);
  };
  return sequence(work.space) && sequence(work.time) &&
         HasRoom(work.solves, 5) && HasRoom(work.reused, 1) &&
         HasRoom(work.assessments, 1) && HasRoom(work.unavailable, 1);
}

/**
 * @brief The spatial sequence's observation operator: the caller's at a
 *   fixed number of steps, remembering the finest observation's bound.
 * @tparam Observe A SpaceTimeObservationOperator.
 */
template <typename Observe>
struct SpaceObserver {
  /// The caller's operator.
  Observe* observe;
  /// @f$4M@f$.
  std::int64_t steps;
  /// @f$4N@f$: the call at these cells is the shared observation.
  std::int64_t finest_cells;
  /// The solves.
  std::uint64_t* solves;
  /// Whether the shared observation was made and succeeded.
  bool finest_made = false;
  /// Its algebraic bound.
  double finest_algebraic = 0.0;

  /**
   * @brief Observes at `cells` cells and the fixed steps.
   * @param[in] cells The cells.
   * @param[in] out The observation.
   * @param[out] algebraic Its algebraic bound.
   * @return The caller's status.
   */
  Status operator()(std::int64_t cells, const ObservationView& out,
                    double& algebraic) noexcept {
    ++*solves;
    // The sizes are passed as prvalues, the argument types the concept
    // checks.
    const Status status =
        (*observe)(Prvalue(cells), Prvalue(steps), out, algebraic);
    if (status.ok() && cells == finest_cells) {
      finest_made = true;
      finest_algebraic = algebraic;
    }
    return status;
  }
};

/**
 * @brief The temporal sequence's observation operator: the caller's at a
 *   fixed number of cells, serving the shared finest observation from the
 *   spatial sequence when it was made.
 * @tparam Observe A SpaceTimeObservationOperator.
 */
template <typename Observe>
struct TimeObserver {
  /// The caller's operator.
  Observe* observe;
  /// @f$4N@f$.
  std::int64_t cells;
  /// @f$4M@f$: the call at these steps is the shared observation.
  std::int64_t finest_steps;
  /// The shared observation (the spatial sequence's finest level).
  ObservationView finest;
  /// Whether `finest` holds it.
  bool finest_made;
  /// Its algebraic bound.
  double finest_algebraic;
  /// The solves.
  std::uint64_t* solves;
  /// The reused observations.
  std::uint64_t* reused;

  /**
   * @brief Observes at `steps` steps and the fixed cells.
   * @param[in] steps The steps.
   * @param[in] out The observation.
   * @param[out] algebraic Its algebraic bound.
   * @return The caller's status, or OK for the copied shared observation.
   */
  Status operator()(std::int64_t steps, const ObservationView& out,
                    double& algebraic) noexcept {
    if (finest_made && steps == finest_steps) {
      for (index_t i = 0; i < out.size(); ++i) {
        out(i) = finest(i);
      }
      algebraic = finest_algebraic;
      ++*reused;
      return Status::Ok();
    }
    ++*solves;
    return (*observe)(Prvalue(cells), Prvalue(steps), out, algebraic);
  }
};

}  // namespace internal_estimate_spacetime

/**
 * @brief The coupled space-time estimate of the finest of five
 *   observations under independent refinement, or assessment_unavailable.
 * In order:
 * 1. Refusals, with `assessment` and `work` unchanged and nothing
 *    observed: kInvalidArgument for a workspace holding no memory, coarse
 *    cells or steps below 1 or above @f$(2^{63} - 1)/8@f$, negative
 *    resolved cells or steps, an order above 52, an order tolerance or a
 *    floor that is negative or not finite, or a safety factor that is not
 *    finite and positive; kOverflow when a work count could overflow.
 * 2. The spatial sequence: EstimateMeshDoubling() with the space order,
 *    the coarse and resolved cells, the order tolerance, the space floor
 *    and the safety factor, observing the caller's operator at
 *    @f$4M@f$ steps on @f$N, 2N, 4N@f$ cells (none when the order is below
 *    1 or the cells are unresolved).
 * 3. The temporal sequence: EstimateMeshDoubling() with the time order,
 *    the coarse and resolved steps, the order tolerance, the time floor and
 *    the safety factor, observing at @f$4N@f$ cells on @f$M, 2M, 4M@f$
 *    steps; the observation at @f$4M@f$ is copied from the spatial
 *    sequence when it made it, and solved otherwise.
 * 4. SpaceTimeAssessment::Make() of the two.
 *
 * A failing observation returns its Status with `assessment` unchanged
 * (the work done is charged).
 *
 * Work: the sequences' counts in `work.space` and `work.time` as
 * EstimateMeshDoubling() charges them, each call of `observe` in
 * `work.solves` (at most five), each copied observation in `work.reused`
 * (at most one), and one assessment or one unavailable.
 * @tparam Observe A SpaceTimeObservationOperator.
 * @param[in] requested The orders, meshes, tolerances and safety factor.
 *   Copied on entry.
 * @param[in] observe The observation operator.
 * @param[in] workspace Holds the observations of both sequences.
 * @param[out] assessment The result, when OK is returned.
 * @param[in,out] work The work charged.
 * @return OK with the assessment, or the refusal or the observation's
 *   failure.
 * @note Not thread-safe for one workspace; runs on the host only.
 * @ingroup imce_kernels
 */
template <typename Observe>
  requires SpaceTimeObservationOperator<Observe>
[[nodiscard]] Status EstimateSpaceTime(const SpaceTimeRequest& requested,
                                       Observe& observe,
                                       const SpaceTimeWorkspace& workspace,
                                       SpaceTimeAssessment& assessment,
                                       SpaceTimeWork& work) noexcept {
  namespace internal = internal_estimate_spacetime;
  const SpaceTimeRequest request = requested;
  Status checked = internal::CheckRequest(request, workspace);
  if (!checked.ok()) {
    return checked;
  }
  if (!internal::HasRoom(work,
                         static_cast<std::uint64_t>(workspace.values()))) {
    return Status(ErrorCode::kOverflow, "the work counts would overflow");
  }
  const std::int64_t cells = 4 * request.coarse_cells;
  const std::int64_t steps = 4 * request.coarse_steps;

  MeshDoublingRequest space_request;
  space_request.order = request.space_order;
  space_request.coarse_cells = request.coarse_cells;
  space_request.resolved_cells = request.resolved_cells;
  space_request.order_tolerance = request.order_tolerance;
  space_request.difference_floor = request.space_floor;
  space_request.safety = request.safety;
  internal::SpaceObserver<Observe> space_observe{&observe, steps, cells,
                                                 &work.solves};
  SpatialAssessment space;
  Status status = EstimateMeshDoubling(space_request, space_observe,
                                       workspace.space(), space, work.space);
  if (!status.ok()) {
    return status;
  }

  MeshDoublingRequest time_request = space_request;
  time_request.order = request.time_order;
  time_request.coarse_cells = request.coarse_steps;
  time_request.resolved_cells = request.resolved_steps;
  time_request.difference_floor = request.time_floor;
  internal::TimeObserver<Observe> time_observe{&observe,
                                               cells,
                                               steps,
                                               workspace.space().level(2),
                                               space_observe.finest_made,
                                               space_observe.finest_algebraic,
                                               &work.solves,
                                               &work.reused};
  SpatialAssessment time;
  status = EstimateMeshDoubling(time_request, time_observe, workspace.time(),
                                time, work.time);
  if (!status.ok()) {
    return status;
  }

  const double algebraic = space_observe.finest_algebraic;
  SpaceTimeAssessment made = SpaceTimeAssessment::Make(space, time, algebraic);
  status = AddCount(made.available() ? work.assessments : work.unavailable, 1);
  if (status.ok()) {
    assessment = made;
  }
  return status;
}

namespace internal_estimate_spacetime {

/**
 * @brief Checks the control fields of a request.
 * @param[in] request The request.
 * @return OK, or kInvalidArgument.
 */
[[nodiscard]] inline Status CheckControl(
    const SpaceTimeControlRequest& request) noexcept {
  if (!std::isfinite(request.tolerance) || !(request.tolerance > 0.0)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the tolerance must be finite and positive");
  }
  if (request.max_cells / 4 < request.estimate.coarse_cells ||
      request.max_steps / 4 < request.estimate.coarse_steps) {
    return Status(ErrorCode::kInvalidArgument,
                  "the budgets must be at least four times the first coarse "
                  "cells and steps");
  }
  return Status::Ok();
}

/**
 * @brief Doubles `coarse` without observing while it is below `resolved`
 *   and twice it fits the budget.
 * @param[in,out] coarse The coarse cells or steps.
 * @param[in] resolved The fewest resolving them.
 * @param[in] budget The most of any solve.
 */
inline void Resolve(std::int64_t& coarse, std::int64_t resolved,
                    std::int64_t budget) noexcept {
  while (coarse < resolved && coarse <= budget / 8) {
    coarse *= 2;
  }
}

}  // namespace internal_estimate_spacetime

/**
 * @brief Controls the coupled error by independent refinement of space and
 *   time until the estimate is at most a tolerance or the budgets end.
 * In order:
 * 1. Refusals, with `result` and `work` unchanged: those of
 *    EstimateSpaceTime() for `request.estimate`, and kInvalidArgument for a
 *    tolerance that is not finite and positive or a budget below four
 *    times the first coarse cells or steps.
 * 2. A budget above @f$4\,(2^{63} - 1)/8@f$ acts as that bound, so every
 *    level is within the range of EstimateSpaceTime(). The coarse cells
 *    double without observing while they are below the resolved cells and
 *    twice them fit the budget (@f$8N \le@f$ `max_cells`); the steps
 *    likewise.
 * 3. Each level is assessed by EstimateSpaceTime() (five solves). An
 *    available estimate at most the tolerance gives kMet. Otherwise the
 *    level is refined: when available, the cells double if
 *    @f$\eta_h \ge \eta_\tau@f$ and the steps double otherwise; when
 *    unavailable, the cells double if the spatial sequence is unavailable
 *    and the steps double if the temporal one is. A doubling that would
 *    exceed its budget (@f$8N >@f$ `max_cells`, @f$8M >@f$ `max_steps`)
 *    is not made; when available, the other sequence is doubled instead if
 *    it fits and the larger part plus @f$\alpha_{4N,4M}@f$ (rounded upward)
 *    is below the tolerance; otherwise the control stops (its stopping
 *    policy: the larger part is taken to stay as it is).
 *    When no doubling is made, the result is kNotMet if the last
 *    assessment is available and kUnavailable if not.
 *
 * A failing observation, or a count that would overflow, returns its
 * Status with `result` unchanged (the work done is charged).
 *
 * Work: as EstimateSpaceTime() for every level; levels share no solve.
 * @tparam Observe A SpaceTimeObservationOperator.
 * @param[in] requested The estimate, tolerance and budgets. Copied on
 *   entry.
 * @param[in] observe The observation operator.
 * @param[in] workspace Holds the observations of a level.
 * @param[out] result The outcome, the last assessment and the levels
 *   assessed, when OK is returned.
 * @param[in,out] work The work charged.
 * @return OK with the result, or the refusal or the observation's failure.
 * @note Not thread-safe for one workspace; runs on the host only.
 * @ingroup imce_kernels
 */
template <typename Observe>
  requires SpaceTimeObservationOperator<Observe>
[[nodiscard]] Status ControlSpaceTime(const SpaceTimeControlRequest& requested,
                                      Observe& observe,
                                      const SpaceTimeWorkspace& workspace,
                                      SpaceTimeControlResult& result,
                                      SpaceTimeWork& work) noexcept {
  namespace internal = internal_estimate_spacetime;
  const SpaceTimeControlRequest request = requested;
  Status status = internal::CheckRequest(request.estimate, workspace);
  if (status.ok()) {
    status = internal::CheckControl(request);
  }
  if (!status.ok()) {
    return status;
  }
  // Every level keeps its coarse sizes within the estimate's range: a
  // budget above four times kLargestCoarse acts as that.
  const std::int64_t max_cells =
      std::min(request.max_cells, 4 * internal::kLargestCoarse);
  const std::int64_t max_steps =
      std::min(request.max_steps, 4 * internal::kLargestCoarse);
  SpaceTimeRequest level = request.estimate;
  internal::Resolve(level.coarse_cells, level.resolved_cells, max_cells);
  internal::Resolve(level.coarse_steps, level.resolved_steps, max_steps);
  SpaceTimeControlResult made;
  while (true) {
    status =
        EstimateSpaceTime(level, observe, workspace, made.assessment, work);
    if (!status.ok()) {
      return status;
    }
    ++made.levels;
    const SpaceTimeAssessment& last = made.assessment;
    constexpr double kNone = std::numeric_limits<double>::infinity();
    if (last.available() &&
        last.estimate().value_or(kNone) <= request.tolerance) {
      made.outcome = SpaceTimeOutcome::kMet;
      break;
    }
    const bool space_fits = level.coarse_cells <= max_cells / 8;
    const bool time_fits = level.coarse_steps <= max_steps / 8;
    bool refine_space = false;
    bool refine_time = false;
    if (last.available()) {
      // The larger part first. When its budget ended, the other only while
      // the larger part and the algebraic part leave room under the
      // tolerance (the control's stopping policy).
      const double space_part = last.space_part().value_or(kNone);
      const double time_part = last.time_part().value_or(kNone);
      const bool space_first = space_part >= time_part;
      const double fixed = internal_estimate_mesh_doubling::Up(
          (space_first ? space_part : time_part) +
          last.algebraic().value_or(kNone));
      const bool room = fixed < request.tolerance;
      refine_space = space_fits && (space_first || (!time_fits && room));
      refine_time = !refine_space && time_fits && (!space_first || room);
    } else {
      refine_space = !last.space().available() && space_fits;
      refine_time = !last.time().available() && time_fits;
    }
    if (!refine_space && !refine_time) {
      made.outcome = last.available() ? SpaceTimeOutcome::kNotMet
                                      : SpaceTimeOutcome::kUnavailable;
      break;
    }
    if (refine_space) {
      level.coarse_cells *= 2;
    }
    if (refine_time) {
      level.coarse_steps *= 2;
    }
  }
  result = made;
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_KERNELS_ESTIMATE_SPACETIME_H_
