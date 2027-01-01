// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief solvers.evolution: the 1D reaction–diffusion problem of benchmark
 *   C, solved on the host by kernels.time or with its time integration
 *   resident on the device.
 *
 * Written from docs/mathematics/benchmarks.md (section C).
 *
 * **Problem.** @f$u_t - (a u_x)_x = -u/\delta + f@f$ on
 * @f$[0, 1] \times [0, T]@f$ with @f$u = 0@f$ at @f$x = 0@f$ and
 * @f$x = 1@f$ and @f$u(0, x) = 2 g(x)@f$, where
 * - @f$a(x) = 2 + \sin(2\pi x / \varepsilon)@f$ is the coefficient of
 *   benchmark B (ReactionDiffusionCoefficient(); the definition
 *   research/interfaces/ref-B.json states and parity-evolution.json
 *   repeats), with @f$1/\varepsilon@f$ an integer;
 * - @f$g(x) = \sin(\pi x) + \varepsilon \sin(2\pi x/\varepsilon)@f$ and
 *   @f$b(t) = 1 + e^{-t/\delta}@f$;
 * - @f$f = b' g - b (a' g' + a g'') + b g / \delta
 *   = g / \delta - b\,(a' g' + a g'')@f$, the manufactured source
 *   (ReactionDiffusionSource()), so that @f$u = b g@f$ solves the problem.
 *   The solver evaluates the source and the initial value, never
 *   @f$u@f$.
 *
 * **Discretisation.** The conservative scheme of kernels.space on @f$N@f$
 * uniform cells: AssembleDiffusionOperator() gives the operator @f$D@f$ on
 * the @f$n = N - 1@f$ interior nodes and AssembleControlVolumeAverages()
 * the averages @f$G_0@f$ of @f$g@f$ and @f$G_1@f$ of
 * @f$a' g' + a g''@f$ (each with its default Gauss–Legendre rule), so that
 * @f[
 *   u' = -A u + G_0/\delta - b(t)\,G_1, \qquad A = D + I/\delta,
 * @f]
 * the reaction implicit and no explicit term. It is integrated to @f$T@f$
 * in @f$M@f$ uniform steps of IMEX Euler (backward Euler here) or
 * ARS(2,2,2) with direct (elimination) stage solves, as kernels.time's
 * IntegrateImex() defines them (step ends
 * @f$t_k = (k/M)\,T@f$, @f$t_M = T@f$).
 *
 * **Two paths** (EvolutionRequest::space).
 * - **Host** (MemorySpace::kHost): IntegrateImex() of kernels.time on the
 *   assembled system, with StageSolver::kDirect.
 * - **Device** (MemorySpace::kDevice): the same steps, written once
 *   against foundation.runtime's ParallelFor and executed on the device.
 *   The system is assembled on the host, copied to the device once (five
 *   copies: diagonal, off-diagonal, @f$G_0@f$, @f$G_1@f$ and the initial
 *   state with a status word), every step runs there (each right-hand side
 *   by a loop over the nodes, each stage solve by the elimination of
 *   IntegrateImex() on one device thread), and the state comes back once
 *   (one copy), whatever @f$M@f$. Only @f$b(t)@f$ is evaluated on the host
 *   and passed by value. No residual is recorded on this path.
 *
 * EvolutionWork counts every copy between the spaces and its bytes, and
 * every device loop launched. The two paths perform the same operations in
 * the same order; a device compiler may contract a multiply and an add
 * into one rounding, so their results agree within a tolerance, not bit
 * for bit (research/interfaces/parity-evolution.json declares it).
 *
 * **Device code.** The device path runs only in a translation unit compiled
 * by the device compiler (otherwise ParallelFor() refuses with
 * ErrorCode::kUnavailable, after the system was copied). The functions here
 * are inline and their device loops are compiled into the translation
 * unit that includes this header, so a program includes it from
 * translation units of one kind only (all compiled by the device compiler,
 * or none): two kinds would give two definitions of one inline function.
 * @ingroup imce_solvers
 */
#ifndef IMCE_SOLVERS_EVOLUTION_REACTION_DIFFUSION_H_
#define IMCE_SOLVERS_EVOLUTION_REACTION_DIFFUSION_H_

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <utility>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/array/extents.h"
#include "imce/foundation/array/layout.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/device.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"
#include "imce/kernels/mesh/tensor_grid.h"
#include "imce/kernels/space/elliptic.h"
#include "imce/kernels/space/semidiscrete.h"
#include "imce/kernels/space/work.h"
#include "imce/kernels/time/imex.h"

namespace imce {

/**
 * @brief The coefficient of benchmark B,
 *   @f$a(x) = 2 + \sin(2\pi x/\varepsilon)@f$.
 * @param[in] epsilon @f$\varepsilon@f$, the period.
 * @param[in] x The point.
 * @return @f$a(x)@f$, evaluated as written (@f$2\pi@f$ rounded, then
 *   times @f$x@f$, then divided by @f$\varepsilon@f$).
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_solvers
 */
[[nodiscard]] inline double ReactionDiffusionCoefficient(double epsilon,
                                                         double x) noexcept {
  return 2.0 + std::sin(2.0 * std::numbers::pi * x / epsilon);
}

/**
 * @brief The profile of benchmark C,
 *   @f$g(x) = \sin(\pi x) + \varepsilon \sin(2\pi x/\varepsilon)@f$; the
 *   initial value is @f$2 g@f$.
 * @param[in] epsilon @f$\varepsilon@f$.
 * @param[in] x The point.
 * @return @f$g(x)@f$.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_solvers
 */
[[nodiscard]] inline double ReactionDiffusionProfile(double epsilon,
                                                     double x) noexcept {
  return std::sin(std::numbers::pi * x) +
         (epsilon * std::sin(2.0 * std::numbers::pi * x / epsilon));
}

/**
 * @brief The flux derivative of the profile,
 *   @f$(a g')' = a' g' + a g''@f$, written out.
 * @param[in] epsilon @f$\varepsilon@f$.
 * @param[in] x The point.
 * @return @f$a'(x) g'(x) + a(x) g''(x)@f$.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_solvers
 */
[[nodiscard]] inline double ReactionDiffusionFluxDerivative(double epsilon,
                                                            double x) noexcept {
  const double pi = std::numbers::pi;
  const double w = 2.0 * pi / epsilon;
  const double a = ReactionDiffusionCoefficient(epsilon, x);
  const double a1 = w * std::cos(w * x);
  const double g1 = (pi * std::cos(pi * x)) + (epsilon * w * std::cos(w * x));
  const double g2 =
      (-pi * pi * std::sin(pi * x)) - (epsilon * w * w * std::sin(w * x));
  return (a1 * g1) + (a * g2);
}

/**
 * @brief The manufactured source of benchmark C,
 *   @f$f(t, x) = g(x)/\delta - b(t)\,(a' g' + a g'')(x)@f$ with
 *   @f$b(t) = 1 + e^{-t/\delta}@f$.
 * @param[in] epsilon @f$\varepsilon@f$.
 * @param[in] delta @f$\delta@f$.
 * @param[in] t The time.
 * @param[in] x The point.
 * @return @f$f(t, x)@f$.
 * @note Thread-safe; runs on the host only.
 * @ingroup imce_solvers
 */
[[nodiscard]] inline double ReactionDiffusionSource(double epsilon,
                                                    double delta, double t,
                                                    double x) noexcept {
  const double b = 1.0 + std::exp(-t / delta);
  return (ReactionDiffusionProfile(epsilon, x) / delta) -
         (b * ReactionDiffusionFluxDerivative(epsilon, x));
}

/**
 * @brief The largest number of cells of SolveReactionDiffusion().
 * @ingroup imce_solvers
 */
inline constexpr std::int64_t kMaxEvolutionCells = std::int64_t{1} << 20;

/**
 * @brief The largest number of steps of SolveReactionDiffusion().
 * @ingroup imce_solvers
 */
inline constexpr std::int64_t kMaxEvolutionSteps = std::int64_t{1} << 30;

/**
 * @brief The largest number of periods @f$1/\varepsilon@f$.
 * @ingroup imce_solvers
 */
inline constexpr std::int64_t kMaxEvolutionPeriods = std::int64_t{1} << 20;

/**
 * @brief What SolveReactionDiffusion() solves, and where.
 *
 * Every number is in the numeric domain (zero or of magnitude in
 * @f$[2^{-500}, 2^{500}]@f$).
 * @ingroup imce_solvers
 */
struct EvolutionRequest {
  /// @f$\varepsilon@f$: @f$1/\varepsilon@f$ (as rounded) an integer from 1
  /// to kMaxEvolutionPeriods.
  double epsilon = 0.25;
  /// @f$\delta > 0@f$.
  double delta = 0.1;
  /// The time integration method.
  ImexMethod method = ImexMethod::kImexEuler;
  /// @f$T > 0@f$, the end of the integration.
  double final_time = 0.1;
  /// @f$N@f$, 2 to kMaxEvolutionCells uniform cells.
  std::int64_t cells = 128;
  /// @f$M@f$, 1 to kMaxEvolutionSteps uniform steps.
  std::int64_t steps = 8;
  /// Where the time integration runs.
  MemorySpace space = MemorySpace::kHost;
};

/**
 * @brief The work of SolveReactionDiffusion(); every field only grows.
 * The counts are 64-bit; SolveReactionDiffusion() refuses a call that
 * could make one exceed @f$2^{63} - 1@f$ (ErrorCode::kOverflow).
 * @note Not thread-safe: one EvolutionWork is updated by one thread at a
 *   time.
 * @ingroup imce_solvers
 */
struct EvolutionWork {
  /// The assembly on the host: coefficient and source evaluations (the
  /// @f$N - 1@f$ evaluations of the initial value counted among them) and
  /// cells assembled.
  SpaceWork space;
  /// The time integration: on the host the counts of IntegrateImex(); on
  /// the device its steps, stage solves, stage unknowns, source
  /// evaluations (one per evaluation of @f$b(t)@f$) and operator
  /// applications, with no residual recorded.
  ImexWork time;
  /// Device loops launched (ParallelFor calls that were accepted).
  std::int64_t device_launches = 0;
  /// Copies (calls of Copy()) from the host to the device, empty ones
  /// included, each counted when it is attempted.
  std::int64_t host_to_device_copies = 0;
  /// Copies (calls of Copy()) from the device to the host, each counted
  /// when it is attempted.
  std::int64_t device_to_host_copies = 0;
  /// Bytes of the copies to the device, counted when they are attempted.
  std::int64_t host_to_device_bytes = 0;
  /// Bytes of the copies to the host, counted when they are attempted.
  std::int64_t device_to_host_bytes = 0;
};

namespace internal_solvers_evolution {

/// The smallest magnitude of the numeric domain.
inline constexpr double kDomainMin = 0x1p-500;
/// The largest magnitude of the numeric domain.
inline constexpr double kDomainMax = 0x1p500;

/**
 * @brief Whether a value is positive and in the numeric domain.
 * @param[in] value The value.
 * @return @f$2^{-500} \le v \le 2^{500}@f$.
 */
[[nodiscard]] inline bool PositiveInDomain(double value) noexcept {
  return value >= kDomainMin && value <= kDomainMax;
}

/**
 * @brief Checks the request and the solution vector.
 * @param[in] request The request.
 * @param[in] solution The solution vector.
 * @return OK; kInvalidArgument for a number, method or space outside its
 *   range; kShape for a solution of another size than @f$N - 1@f$;
 *   kMemoryAccess for a solution not in host memory.
 */
[[nodiscard]] inline Status CheckRequest(
    const EvolutionRequest& request,
    const ArrayView<double, 1>& solution) noexcept {
  if (!PositiveInDomain(request.epsilon)) {
    return Status(ErrorCode::kInvalidArgument,
                  "epsilon must be positive and in the numeric domain");
  }
  const double periods = 1.0 / request.epsilon;
  if (!(periods >= 1.0) ||
      !(periods <= static_cast<double>(kMaxEvolutionPeriods)) ||
      periods != std::floor(periods)) {
    return Status(ErrorCode::kInvalidArgument,
                  "1/epsilon must be an integer from 1 to "
                  "kMaxEvolutionPeriods");
  }
  if (!PositiveInDomain(request.delta)) {
    return Status(ErrorCode::kInvalidArgument,
                  "delta must be positive and in the numeric domain");
  }
  if (!PositiveInDomain(request.final_time)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the final time must be positive and in the numeric "
                  "domain");
  }
  if (!IsImexMethod(request.method)) {
    return Status(ErrorCode::kInvalidArgument, "the value names no method");
  }
  if (request.cells < 2 || request.cells > kMaxEvolutionCells) {
    return Status(ErrorCode::kInvalidArgument,
                  "the cells must be from 2 to kMaxEvolutionCells");
  }
  if (request.steps < 1 || request.steps > kMaxEvolutionSteps) {
    return Status(ErrorCode::kInvalidArgument,
                  "the steps must be from 1 to kMaxEvolutionSteps");
  }
  if (request.space != MemorySpace::kHost &&
      request.space != MemorySpace::kDevice) {
    return Status(ErrorCode::kInvalidArgument, "the value names no space");
  }
  if (solution.size() != request.cells - 1) {
    return Status(ErrorCode::kShape,
                  "the solution must have one value per interior node");
  }
  if (solution.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "the solution must be in host memory");
  }
  return Status::Ok();
}

/**
 * @brief Whether the memory of a host vector intersects an object.
 * @param[in] values The vector.
 * @param[in] object The object.
 * @param[in] bytes Its size.
 * @return `true` when the vector is non-empty and its span intersects
 *   [`object`, `object + bytes`).
 */
[[nodiscard]] inline bool Intersects(const ArrayView<double, 1>& values,
                                     const void* object,
                                     std::size_t bytes) noexcept {
  const extent_t span = values.layout().required_span();
  if (span == 0) {
    return false;
  }
  // Compared as integers: the two may belong to different objects.
  const auto begin = reinterpret_cast<std::uintptr_t>(values.data());
  const auto end = begin + (static_cast<std::uintptr_t>(span) * sizeof(double));
  const auto object_begin = reinterpret_cast<std::uintptr_t>(object);
  return begin < object_begin + bytes && object_begin < end;
}

/**
 * @brief The most a call of SolveReactionDiffusion() with `request` adds
 *   to each count of EvolutionWork (exactly what a successful call adds,
 *   and one failed step); zero for the counts it does not change.
 * @param[in] request A checked request.
 * @return The increments, each at most @f$2^{51}@f$.
 */
[[nodiscard]] inline EvolutionWork Increments(
    const EvolutionRequest& request) noexcept {
  const std::int64_t cells = request.cells;
  const std::int64_t n = cells - 1;
  const std::int64_t steps = request.steps;
  const std::int64_t stages =
      DescribeImexMethod(request.method).implicit_stages;
  const std::int64_t points = EllipticOptions{}.quadrature_points;
  EvolutionWork add;
  add.space.coefficient_evaluations = points * cells;
  add.space.source_evaluations = (std::int64_t{4} * points * n) + n;
  add.space.cells_assembled = cells;
  add.time.steps = steps;
  add.time.failed_steps = 1;
  add.time.source_evaluations = stages * steps;
  add.time.operator_applications = (stages - 1) * steps;
  add.time.stage_solves = stages * steps;
  add.time.stage_unknowns = stages * steps * n;
  if (request.space == MemorySpace::kDevice) {
    constexpr auto kDouble = static_cast<std::int64_t>(sizeof(double));
    add.device_launches = 2 * stages * steps;
    add.host_to_device_copies = 5;
    add.device_to_host_copies = 1;
    add.host_to_device_bytes = kDouble * 5 * n;
    add.device_to_host_bytes = kDouble * (n + 1);
  }
  return add;
}

/**
 * @brief Checks that every count of `work` has room for the increments of
 *   `request`.
 * @param[in] request A checked request.
 * @param[in] work The counts.
 * @return OK, or kOverflow when a count plus its increment could exceed
 *   @f$2^{63} - 1@f$.
 */
[[nodiscard]] inline Status CheckCapacity(const EvolutionRequest& request,
                                          const EvolutionWork& work) noexcept {
  const EvolutionWork add = Increments(request);
  const std::array<std::pair<std::int64_t, std::int64_t>, 14> counts{{
      {work.space.coefficient_evaluations, add.space.coefficient_evaluations},
      {work.space.source_evaluations, add.space.source_evaluations},
      {work.space.cells_assembled, add.space.cells_assembled},
      {work.time.steps, add.time.steps},
      {work.time.failed_steps, add.time.failed_steps},
      {work.time.source_evaluations, add.time.source_evaluations},
      {work.time.operator_applications, add.time.operator_applications},
      {work.time.stage_solves, add.time.stage_solves},
      {work.time.stage_unknowns, add.time.stage_unknowns},
      {work.device_launches, add.device_launches},
      {work.host_to_device_copies, add.host_to_device_copies},
      {work.device_to_host_copies, add.device_to_host_copies},
      {work.host_to_device_bytes, add.host_to_device_bytes},
      {work.device_to_host_bytes, add.device_to_host_bytes},
  }};
  for (const auto& [count, increment] : counts) {
    if (count > std::numeric_limits<std::int64_t>::max() - increment) {
      return Status(ErrorCode::kOverflow,
                    "a work count has no room for the work of the call");
    }
  }
  return Status::Ok();
}

/**
 * @brief A rank-1 array view of a host buffer.
 * @param[in] buffer The buffer, in host memory.
 * @return The view, contiguous.
 */
[[nodiscard]] inline ArrayView<double, 1> ArrayOf(
    const Buffer<double>& buffer) noexcept {
  // The extents and layout of a buffer's own size are valid.
  return *MakeArrayView(
      buffer.view(),
      *MakeLayout(*MakeExtents(static_cast<extent_t>(buffer.size())),
                  LayoutLeft{}));
}

/// The vectors of the system on the host.
enum HostVector : std::uint8_t {
  kDiagonal,     ///< The diagonal of @f$A = D + I/\delta@f$.
  kOffDiagonal,  ///< The off-diagonal of @f$A@f$ (@f$n - 1@f$ elements).
  kAverages0,    ///< @f$G_0@f$.
  kAverages1,    ///< @f$G_1@f$.
  kState,        ///< The state, then the status word (@f$n + 1@f$).
  kHostVectors,  ///< The number of vectors.
};

/**
 * @brief Allocates the host vectors of a system of @f$n@f$ unknowns.
 * @param[in] n The unknowns.
 * @param[out] vectors The vectors, zero.
 * @return OK, or the failure of an allocation.
 */
[[nodiscard]] inline Status AllocateHost(
    extent_t n, std::array<Buffer<double>, kHostVectors>& vectors) noexcept {
  const std::array<extent_t, kHostVectors> sizes{n, n - 1, n, n, n + 1};
  for (std::size_t k = 0; k < sizes.size(); ++k) {
    Result<Buffer<double>> made = CreateBuffer<double>(
        MemorySpace::kHost, static_cast<index_t>(sizes[k]));
    if (!made.ok()) {
      return made.status();
    }
    vectors[k] = std::move(made).value();
  }
  return Status::Ok();
}

/**
 * @brief Assembles the system on the host: @f$A = D + I/\delta@f$,
 *   @f$G_0@f$, @f$G_1@f$ and the initial state @f$2 g(x_{j+1})@f$ (its
 *   status word 0).
 * @param[in] request The checked request.
 * @param[in] vectors The host vectors.
 * @param[in,out] work Gains the assembly work.
 * @return OK, the failure of the axis's allocation, or the failure of the
 *   assembly (kNumerical).
 */
[[nodiscard]] inline Status Assemble(
    const EvolutionRequest& request,
    const std::array<Buffer<double>, kHostVectors>& vectors,
    SpaceWork& work) noexcept {
  // Two to 2^20 cells of the unit interval: the axis is valid, and its
  // nodes, those of the UniformMesh of the same cells, give the semidiscrete
  // functions' results bit for bit (semidiscrete.h). It owns its nodes, so
  // making it can fail to allocate.
  const Result<GridAxis> made = MakeUniformAxis(0.0, 1.0, request.cells);
  if (!made.ok()) {
    return made.status();
  }
  const GridAxis& mesh = *made;
  const double epsilon = request.epsilon;
  const EllipticOptions options;
  if (Status s = AssembleDiffusionOperator(
          mesh,
          [epsilon](const double& x) {
            return ReactionDiffusionCoefficient(epsilon, x);
          },
          options, ArrayOf(vectors[kDiagonal]), ArrayOf(vectors[kOffDiagonal]),
          work);
      !s.ok()) {
    return s;
  }
  if (Status s = AssembleControlVolumeAverages(
          mesh,
          [epsilon](const double& x) {
            return ReactionDiffusionProfile(epsilon, x);
          },
          options, ArrayOf(vectors[kAverages0]), work);
      !s.ok()) {
    return s;
  }
  if (Status s = AssembleControlVolumeAverages(
          mesh,
          [epsilon](const double& x) {
            return ReactionDiffusionFluxDerivative(epsilon, x);
          },
          options, ArrayOf(vectors[kAverages1]), work);
      !s.ok()) {
    return s;
  }
  const View<double> diagonal = vectors[kDiagonal].view();
  const View<double> state = vectors[kState].view();
  const double reaction = 1.0 / request.delta;
  const index_t n = diagonal.size();
  for (index_t j = 0; j < n; ++j) {
    diagonal[j] += reaction;
    if (!std::isfinite(diagonal[j])) {
      return Status(ErrorCode::kNumerical,
                    "a diagonal entry with the reaction is not finite");
    }
    ++work.source_evaluations;
    state[j] = 2.0 * ReactionDiffusionProfile(epsilon, mesh.Node(j + 1));
  }
  state[n] = 0.0;
  return Status::Ok();
}

/**
 * @brief The host path: IntegrateImex() with direct stage solves on the
 *   assembled system; the state is integrated in place.
 * @param[in] request The checked request.
 * @param[in] vectors The assembled host vectors.
 * @param[in,out] work Gains the integration work.
 * @return OK, or the failure of IntegrateImex().
 */
[[nodiscard]] inline Status IntegrateOnHost(
    const EvolutionRequest& request,
    const std::array<Buffer<double>, kHostVectors>& vectors,
    ImexWork& work) noexcept {
  const index_t n = vectors[kDiagonal].size();
  Result<Buffer<double>> scratch = CreateBuffer<double>(
      MemorySpace::kHost, kImexScratchVectors * static_cast<index_t>(n));
  if (!scratch.ok()) {
    return scratch.status();
  }
  const View<double> g0 = vectors[kAverages0].view();
  const View<double> g1 = vectors[kAverages1].view();
  const double delta = request.delta;
  const auto source = [g0, g1, delta](
                          double t, const ArrayView<double, 1>& out) noexcept {
    const double b = 1.0 + std::exp(-t / delta);
    for (index_t j = 0; j < out.size(); ++j) {
      out(j) = (g0[j] / delta) - (b * g1[j]);
    }
    return Status::Ok();
  };
  const SymmetricTridiagonalView op{ArrayOf(vectors[kDiagonal]),
                                    ArrayOf(vectors[kOffDiagonal])};
  const View<double> state = vectors[kState].view();
  // The state without its status word; a subrange of a valid view.
  const ArrayView<double, 1> u = *MakeArrayView(
      state.Sub(0, n), *MakeLayout(*MakeExtents(n), LayoutLeft{}));
  StageSolveOptions solve;
  solve.solver = StageSolver::kDirect;
  return IntegrateImex(request.method, op, source, NoExplicitTerm{}, 0.0,
                       request.final_time, request.steps, solve, u,
                       ArrayOf(*scratch), work);
}

/// The vectors of the system on the device.
enum DeviceVector : std::uint8_t {
  kDeviceDiagonal,     ///< The diagonal of @f$A@f$.
  kDeviceOffDiagonal,  ///< The off-diagonal of @f$A@f$.
  kDeviceAverages0,    ///< @f$G_0@f$.
  kDeviceAverages1,    ///< @f$G_1@f$.
  kDeviceState,        ///< The state and its status word.
  kDeviceRhs,          ///< The right-hand side of a stage solve.
  kDeviceUpper,        ///< The eliminated upper diagonal.
  kDeviceStage,        ///< The stage value @f$U@f$ of ARS(2,2,2).
  kDeviceVectors,      ///< The number of vectors.
};

/**
 * @brief Allocates the device vectors of a system of @f$n@f$ unknowns.
 * @param[in] n The unknowns.
 * @param[out] vectors The vectors.
 * @return OK, or the failure of an allocation (kUnavailable without a
 *   device).
 */
[[nodiscard]] inline Status AllocateDevice(
    extent_t n, std::array<Buffer<double>, kDeviceVectors>& vectors) noexcept {
  const std::array<extent_t, kDeviceVectors> sizes{n,     n - 1, n, n,
                                                   n + 1, n,     n, n};
  for (std::size_t k = 0; k < sizes.size(); ++k) {
    Result<Buffer<double>> made = CreateBuffer<double>(
        MemorySpace::kDevice, static_cast<index_t>(sizes[k]));
    if (!made.ok()) {
      return made.status();
    }
    vectors[k] = std::move(made).value();
  }
  return Status::Ok();
}

/**
 * @brief Copies one buffer to another space and counts the copy.
 * @param[in] from The source.
 * @param[in,out] to The destination, of the same size.
 * @param[in,out] work Gains the copy and its bytes in its direction.
 * @return The status of Copy().
 */
[[nodiscard]] inline Status CountedCopy(const Buffer<double>& from,
                                        Buffer<double>& to,
                                        EvolutionWork& work) noexcept {
  Status copied = Copy(from, to);
  const auto bytes = static_cast<std::int64_t>(from.size()) *
                     static_cast<std::int64_t>(sizeof(double));
  if (to.space() == MemorySpace::kDevice) {
    ++work.host_to_device_copies;
    work.host_to_device_bytes += bytes;
  } else {
    ++work.device_to_host_copies;
    work.device_to_host_bytes += bytes;
  }
  return copied;
}

/**
 * @brief Counts an accepted launch and returns its status.
 * @param[in] launched The launch.
 * @param[in,out] work Gains one launch when it was accepted.
 * @return Its status.
 */
[[nodiscard]] inline Status Counted(const Launched& launched,
                                    EvolutionWork& work) noexcept {
  if (launched.ok()) {
    ++work.device_launches;
  }
  return launched.status();
}

/**
 * @brief The device views of a step.
 */
struct DeviceViews {
  View<double> diagonal;  ///< The diagonal of @f$A@f$.
  View<double> off;       ///< The off-diagonal of @f$A@f$.
  View<double> g0;        ///< @f$G_0@f$.
  View<double> g1;        ///< @f$G_1@f$.
  View<double> state;     ///< The state and its status word.
  View<double> rhs;       ///< The right-hand side.
  View<double> upper;     ///< The eliminated upper diagonal.
  View<double> stage;     ///< The stage value.
};

/**
 * @brief Launches the solve of @f$(I + cA) x = r@f$ by the elimination of
 *   IntegrateImex() on one device thread; a pivot that is not positive and
 *   finite, or a value of @f$x@f$ that is not finite, sets the status word
 *   (element @f$n@f$ of the state) to 1.
 * @param[in] v The views.
 * @param[in] c The factor @f$c@f$.
 * @param[in] x The solution: the state or the stage value (@f$n@f$
 *   elements).
 * @param[in,out] work Gains the launch and the stage solve.
 * @return The status of the launch.
 */
[[nodiscard]] inline Status LaunchSolve(const DeviceViews& v, double c,
                                        View<double> x,
                                        EvolutionWork& work) noexcept {
  const index_t n = v.diagonal.size();
  const double largest = std::numeric_limits<double>::max();
  const View<double> diagonal = v.diagonal;
  const View<double> off = v.off;
  const View<double> rhs = v.rhs;
  const View<double> upper = v.upper;
  const View<double> state = v.state;
  ++work.time.stage_solves;
  work.time.stage_unknowns += static_cast<std::int64_t>(n);
  return Counted(
      ParallelFor(MemorySpace::kDevice, 1,
                  {diagonal, off, rhs, upper, state, x},
                  [=] IMCE_HOST_DEVICE(index_t /*unused*/) {
                    bool failed = false;
                    for (index_t j = 0; j < n; ++j) {
                      const double lower = j > 0 ? c * off[j - 1] : 0.0;
                      double pivot = 1.0 + (c * diagonal[j]);
                      double value = rhs[j];
                      if (j > 0) {
                        pivot -= lower * upper[j - 1];
                        value -= lower * x[j - 1];
                      }
                      // Written so that a NaN pivot is refused.
                      const bool usable = pivot > 0.0 && pivot <= largest;
                      if (!usable) {
                        failed = true;
                        break;
                      }
                      upper[j] = j + 1 < n ? (c * off[j]) / pivot : 0.0;
                      x[j] = value / pivot;
                    }
                    if (!failed) {
                      for (index_t j = n - 2; j >= 0; --j) {
                        x[j] -= upper[j] * x[j + 1];
                      }
                      for (index_t j = 0; j < n; ++j) {
                        // Written so that a NaN value is refused.
                        const bool finite = x[j] >= -largest && x[j] <= largest;
                        if (!finite) {
                          failed = true;
                        }
                      }
                    }
                    if (failed) {
                      state[n] = 1.0;
                    }
                  }),
      work);
}

/**
 * @brief Launches one IMEX Euler step from @f$t@f$ to @f$t + \Delta t@f$:
 *   @f$r = u + \Delta t\,(G_0/\delta - b(t + \Delta t) G_1)@f$, then
 *   @f$(I + \Delta t A) u = r@f$.
 * @param[in] v The views.
 * @param[in] delta @f$\delta@f$.
 * @param[in] t The start of the step.
 * @param[in] next The end of the step.
 * @param[in,out] work Gains the launches, the source evaluation and the
 *   stage solve.
 * @return The status of the first launch refused, or OK.
 */
[[nodiscard]] inline Status LaunchEuler(const DeviceViews& v, double delta,
                                        double t, double next,
                                        EvolutionWork& work) noexcept {
  const double dt = next - t;
  ++work.time.source_evaluations;
  const double b = 1.0 + std::exp(-next / delta);
  const View<double> g0 = v.g0;
  const View<double> g1 = v.g1;
  const View<double> u = v.state.Sub(0, v.diagonal.size());
  const View<double> rhs = v.rhs;
  if (Status s = Counted(
          ParallelFor(MemorySpace::kDevice, u.size(), {g0, g1, u, rhs},
                      [=] IMCE_HOST_DEVICE(index_t j) {
                        const double source = (g0[j] / delta) - (b * g1[j]);
                        rhs[j] = u[j] + (dt * source);
                      }),
          work);
      !s.ok()) {
    return s;
  }
  return LaunchSolve(v, dt, u, work);
}

/**
 * @brief Launches one ARS(2,2,2) step from @f$t@f$ to @f$t + \Delta t@f$
 *   as IntegrateImex() takes it without an explicit term:
 *   @f$(I + \gamma\Delta t A) U = u + \gamma\Delta t\, g(t + \gamma\Delta
 *   t)@f$, then @f$(I + \gamma\Delta t A) u = u + \Delta t\,[(1 - \gamma)
 *   (g(t + \gamma\Delta t) - A U) + \gamma g(t + \Delta t)]@f$, with
 *   @f$g(s) = G_0/\delta - b(s) G_1@f$.
 * @param[in] v The views.
 * @param[in] delta @f$\delta@f$.
 * @param[in] t The start of the step.
 * @param[in] next The end of the step.
 * @param[in,out] work Gains the launches, the two source evaluations, the
 *   operator application and the two stage solves.
 * @return The status of the first launch refused, or OK.
 */
[[nodiscard]] inline Status LaunchArs222(const DeviceViews& v, double delta,
                                         double t, double next,
                                         EvolutionWork& work) noexcept {
  constexpr double kGamma = 1.0 - (1.0 / std::numbers::sqrt2);
  const double dt = next - t;
  const double stage_time = t + (kGamma * dt);
  const double c = kGamma * dt;
  ++work.time.source_evaluations;
  const double b_stage = 1.0 + std::exp(-stage_time / delta);
  const View<double> g0 = v.g0;
  const View<double> g1 = v.g1;
  const View<double> diagonal = v.diagonal;
  const View<double> off = v.off;
  const index_t n = diagonal.size();
  const View<double> u = v.state.Sub(0, n);
  const View<double> rhs = v.rhs;
  const View<double> stage = v.stage;
  if (Status s = Counted(ParallelFor(MemorySpace::kDevice, n, {g0, g1, u, rhs},
                                     [=] IMCE_HOST_DEVICE(index_t j) {
                                       const double source =
                                           (g0[j] / delta) - (b_stage * g1[j]);
                                       rhs[j] = u[j] + (kGamma * dt * source);
                                     }),
                         work);
      !s.ok()) {
    return s;
  }
  if (Status s = LaunchSolve(v, c, stage, work); !s.ok()) {
    return s;
  }
  ++work.time.operator_applications;
  ++work.time.source_evaluations;
  const double b_next = 1.0 + std::exp(-next / delta);
  if (Status s = Counted(
          ParallelFor(
              MemorySpace::kDevice, n, {g0, g1, diagonal, off, u, rhs, stage},
              [=] IMCE_HOST_DEVICE(index_t j) {
                double au = diagonal[j] * stage[j];
                if (j > 0) {
                  au += off[j - 1] * stage[j - 1];
                }
                if (j + 1 < n) {
                  au += off[j] * stage[j + 1];
                }
                const double first = ((g0[j] / delta) - (b_stage * g1[j])) - au;
                const double second = (g0[j] / delta) - (b_next * g1[j]);
                rhs[j] = u[j] +
                         (dt * (((1.0 - kGamma) * first) + (kGamma * second)));
              }),
          work);
      !s.ok()) {
    return s;
  }
  return LaunchSolve(v, c, u, work);
}

/**
 * @brief The device path: copies the assembled system to the device,
 *   integrates there and copies the state with its status word back into
 *   the host state.
 * @param[in] request The checked request.
 * @param[in] host The assembled host vectors; the state is overwritten
 *   with the device's on success of the copy back.
 * @param[in] device The device vectors.
 * @param[in,out] work Gains the copies, launches and integration work.
 * @return OK; the failure of a copy or a launch; kNumerical when the
 *   status word reports a failed stage solve.
 */
[[nodiscard]] inline Status IntegrateOnDevice(
    const EvolutionRequest& request,
    std::array<Buffer<double>, kHostVectors>& host,
    std::array<Buffer<double>, kDeviceVectors>& device,
    EvolutionWork& work) noexcept {
  constexpr std::array<std::pair<HostVector, DeviceVector>, 5> kUploads{{
      {kDiagonal, kDeviceDiagonal},
      {kOffDiagonal, kDeviceOffDiagonal},
      {kAverages0, kDeviceAverages0},
      {kAverages1, kDeviceAverages1},
      {kState, kDeviceState},
  }};
  for (const auto& [from, to] : kUploads) {
    if (Status s = CountedCopy(host[from], device[to], work); !s.ok()) {
      return s;
    }
  }
  const DeviceViews v{
      device[kDeviceDiagonal].view(),  device[kDeviceOffDiagonal].view(),
      device[kDeviceAverages0].view(), device[kDeviceAverages1].view(),
      device[kDeviceState].view(),     device[kDeviceRhs].view(),
      device[kDeviceUpper].view(),     device[kDeviceStage].view()};
  const std::int64_t steps = request.steps;
  const auto count = static_cast<double>(steps);
  const double t0 = 0.0;
  const double t1 = request.final_time;
  double t = t0;
  for (std::int64_t k = 1; k <= steps; ++k) {
    // The step ends of IntegrateImex(). For a checked request they
    // increase strictly: k/M grows by a relative 2^-30 or more per step,
    // far above the rounding of the product with T, which stays normal.
    const double next =
        k == steps ? t1 : t0 + ((static_cast<double>(k) / count) * (t1 - t0));
    const Status launched = request.method == ImexMethod::kImexEuler
                                ? LaunchEuler(v, request.delta, t, next, work)
                                : LaunchArs222(v, request.delta, t, next, work);
    if (!launched.ok()) {
      ++work.time.failed_steps;
      // Work that was launched may still run: wait for it before the
      // device buffers are released.
      static_cast<void>(Fence(MemorySpace::kDevice));
      return launched;
    }
    ++work.time.steps;
    t = next;
  }
  if (Status s = CountedCopy(device[kDeviceState], host[kState], work);
      !s.ok()) {
    return s;
  }
  const View<double> state = host[kState].view();
  if (state[state.size() - 1] != 0.0) {
    ++work.time.failed_steps;
    return Status(ErrorCode::kNumerical,
                  "a pivot or a stage value is not positive and finite");
  }
  return Status::Ok();
}

}  // namespace internal_solvers_evolution

/**
 * @brief Solves benchmark C (see the file description) on @f$N@f$ cells
 *   and @f$M@f$ steps to @f$T@f$, on the host or with the time integration
 *   resident on the device, and writes @f$u(T)@f$ at the interior nodes.
 *
 * Runs on the calling thread; the device path waits for its device work
 * before it returns. The system is assembled on the host in either case.
 * On success `solution(j)` holds the computed value at
 * @f$x_{j+1} = (j + 1)/N@f$, @f$j = 0, \dots, N - 2@f$. On every failure
 * `solution` is unchanged. A refusal by the checks, or a device buffer that
 * cannot be created (ErrorCode::kUnavailable in a build or on a machine
 * without the device), leaves `work` unchanged; any later failure leaves
 * the work done up to it counted.
 * @param[in] request The problem, the discretisation and the space.
 * @param[out] solution @f$N - 1@f$ values in host memory, any stride.
 * @param[in,out] work Gains the assembly, the integration, the device
 *   launches and every copy between the spaces with its bytes: on the
 *   device path five copies to the device
 *   (@f$8 (5N - 5)@f$ bytes; for @f$N = 2@f$ the off-diagonal copy is
 *   empty) and one back (@f$8N@f$ bytes), whatever @f$M@f$; on the host
 *   path none.
 * @retval ErrorCode::kOk `solution` holds @f$u(T)@f$ at the interior
 *   nodes.
 * @retval ErrorCode::kInvalidArgument A number, method or space outside
 *   its range (EvolutionRequest), or a solution that shares memory with
 *   `work` or `request`.
 * @retval ErrorCode::kOverflow A count of `work` without room for the work
 *   the call may add (see EvolutionWork).
 * @retval ErrorCode::kShape A solution of another size than @f$N - 1@f$.
 * @retval ErrorCode::kMemoryAccess A solution not in host memory.
 * @retval ErrorCode::kUnavailable The device path without a device, or in
 *   a translation unit not compiled by the device compiler (see the file
 *   description).
 * @retval ErrorCode::kNumerical An assembled entry, a pivot or a value that
 *   is not finite (positive where required): a defence that no request
 *   the tests make reaches (for accepted requests the entries, pivots and
 *   values stay far below the largest double).
 * @return Otherwise the failure of an allocation, a copy or a device
 *   launch (ErrorCode::kAllocation, ErrorCode::kProvider).
 * @note Not thread-safe for the same arguments.
 * @ingroup imce_solvers
 */
[[nodiscard]] inline Status SolveReactionDiffusion(
    const EvolutionRequest& request, const ArrayView<double, 1>& solution,
    EvolutionWork& work) noexcept {
  namespace internal = internal_solvers_evolution;
  if (Status s = internal::CheckRequest(request, solution); !s.ok()) {
    return s;
  }
  if (internal::Intersects(solution, &work, sizeof(work)) ||
      internal::Intersects(solution, &request, sizeof(request))) {
    return Status(ErrorCode::kInvalidArgument,
                  "the solution shares memory with the work or the request");
  }
  if (Status s = internal::CheckCapacity(request, work); !s.ok()) {
    return s;
  }
  const auto n = static_cast<extent_t>(request.cells - 1);
  std::array<Buffer<double>, internal::kDeviceVectors> device;
  if (request.space == MemorySpace::kDevice) {
    if (Status s = internal::AllocateDevice(n, device); !s.ok()) {
      return s;
    }
  }
  std::array<Buffer<double>, internal::kHostVectors> host;
  if (Status s = internal::AllocateHost(n, host); !s.ok()) {
    return s;
  }
  if (Status s = internal::Assemble(request, host, work.space); !s.ok()) {
    return s;
  }
  if (Status s = request.space == MemorySpace::kHost
                     ? internal::IntegrateOnHost(request, host, work.time)
                     : internal::IntegrateOnDevice(request, host, device, work);
      !s.ok()) {
    return s;
  }
  const View<double> state = host[internal::kState].view();
  for (index_t j = 0; j < static_cast<index_t>(n); ++j) {
    solution(j) = state[j];
  }
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_SOLVERS_EVOLUTION_REACTION_DIFFUSION_H_
