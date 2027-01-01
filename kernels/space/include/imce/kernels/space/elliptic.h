// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The conservative discretisation of the 1D elliptic problem
 *   @f$-(a u')' = f@f$ on a bounded uniform mesh with Dirichlet values,
 *   and the declared recovery of flux, gradient and solution at a point.
 *
 * Written from the mathematics (docs/mathematics/benchmarks.md, section B).
 * The unknowns are the node values @f$u_i \approx u(x_i)@f$,
 * @f$i = 0, \dots, N@f$, with @f$u_0@f$ and @f$u_N@f$ the Dirichlet
 * values. The flux convention is the positive gradient flux
 * @f$q = a u'@f$, so that @f$q' = -f@f$.
 *
 * - **Coefficient processing.** Cell @f$i = [x_i, x_{i+1}]@f$ gets the
 *   conductance @f$k_i = 1 / \int_{x_i}^{x_{i+1}} a^{-1}\,dx@f$, the
 *   integral taken with the Gauss–Legendre rule of
 *   EllipticOptions::quadrature_points points on the cell (so
 *   @f$k_i = \bar a_i / h_i@f$ with @f$\bar a_i@f$ the cell harmonic mean
 *   and @f$h_i@f$ the cell width).
 * - **Discrete flux.** @f$q_i = k_i (u_{i+1} - u_i)@f$, one value per cell,
 *   which approximates @f$q@f$ at the cell centre @f$m_i@f$.
 * - **Conservation.** For each interior node,
 *   @f$q_i - q_{i-1} = -F_i@f$ with the load
 *   @f$F_i = \int_{m_{i-1}}^{m_i} f\,dx@f$ of its control volume (the
 *   halves @f$[m_{i-1}, x_i]@f$ and @f$[x_i, m_i]@f$ each with the same
 *   rule). This is the symmetric positive definite tridiagonal system
 *   @f$-k_{i-1} u_{i-1} + (k_{i-1} + k_i) u_i - k_i u_{i+1} = F_i@f$,
 *   solved by Gaussian elimination without pivoting (the Thomas
 *   algorithm), which is stable for it; a pivot that is not positive and
 *   finite is reported.
 * - **Flux recovery** at a point @f$x@f$ of cell @f$c@f$ (the cell
 *   UniformMesh::Locate() gives):
 *   @f$q_h(x) = q_c - Q_c(x)@f$, with @f$Q_c(x)@f$ the same rule mapped
 *   onto @f$[m_c, x]@f$ applied to @f$f@f$. With the quadrature error
 *   @f$E_c(x) = \int_{m_c}^{x} f\,dy - Q_c(x)@f$, inside every cell
 *   @f$q_h' = -f + E_c'@f$; so @f$q_h' = -f@f$ exactly when the rule
 *   integrates @f$f@f$ exactly on every such interval (a polynomial
 *   @f$f@f$ of degree below twice the number of points).
 * - **Gradient recovery**: @f$u_h'(x) = q_h(x) / a(x)@f$.
 * - **Solution recovery**: linear interpolation of the node values on the
 *   cell, exact at the nodes.
 *
 * **Meshes.** Each function also takes the mesh as a GridAxis of
 * kernels.mesh (tensor_grid.h); an axis may be graded, with the cell widths
 * @f$h_i = x_{i+1} - x_i@f$ of its stored nodes and the centres
 * GridAxis::Centre(). The UniformMesh functions are unchanged from before
 * the GridAxis overloads were added; the GridAxis overloads are separate
 * functions with their own code, whose internal calls are qualified, so a
 * callable's namespace cannot replace one of their steps. On the axis of a
 * UniformMesh the nodes are the mesh's, but a cell centre may differ from
 * UniformMesh::Centre() in its last bits, so results agree to rounding,
 * not bit for bit. An axis without cells is refused (kInvalidArgument).
 *
 * For a smooth coefficient resolved by the mesh the design order is 2 for
 * the node values, the flux and the gradient. The scheme is a fine-scale
 * discretisation; it does not homogenise. The work is on the host only.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_SPACE_ELLIPTIC_H_
#define IMCE_KERNELS_SPACE_ELLIPTIC_H_

#include <cmath>
#include <concepts>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <utility>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/mesh/tensor_grid.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/quadrature/integrate.h"
#include "imce/kernels/quadrature/rule.h"
#include "imce/kernels/space/work.h"

namespace imce {

/**
 * @brief The options of SolveElliptic() and the recovery functions.
 * @ingroup imce_kernels
 */
struct EllipticOptions {
  /// Points of the Gauss–Legendre rule for the cell integrals of
  /// @f$1/a@f$ and @f$f@f$, 1 to kMaxQuadraturePoints.
  int quadrature_points = 4;
};

namespace internal_kernels_space_elliptic {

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
                  "a vector does not have the size the mesh requires");
  }
  if (values.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "kernels.space works in host memory");
  }
  return Status::Ok();
}

/**
 * @brief Checks the mesh and makes the rule of `options`.
 * @param[in] mesh The mesh.
 * @param[in] options The options.
 * @return The rule, or kInvalidArgument for a periodic mesh or a number of
 *   points outside 1 to kMaxQuadraturePoints.
 */
[[nodiscard]] inline Result<QuadratureRule> MakeRule(
    const UniformMesh& mesh, const EllipticOptions& options) noexcept {
  if (mesh.periodic()) {
    return Status(ErrorCode::kInvalidArgument,
                  "the elliptic problem needs a bounded mesh");
  }
  return MakeGaussLegendreRule(options.quadrature_points);
}

/**
 * @brief The integral of `f` from `from` to `to` by `rule` mapped onto
 *   that interval: @f$\frac{t - s}{2} \sum_j w_j f(\cdot)@f$, signed (an
 *   interval with `to` < `from` gives minus the integral over
 *   [`to`, `from`]; equal ends give 0 without a call).
 * @param[in,out] f The integrand.
 * @param[in] from The start @f$s@f$.
 * @param[in] to The end @f$t@f$.
 * @param[in] rule The rule on @f$[-1, 1]@f$.
 * @param[in,out] calls Gains one per call of `f`.
 * @return The integral; not finite when a value or the sum is not.
 */
template <Integrand F>
[[nodiscard]] double Apply(F& f, double from, double to,
                           const QuadratureRule& rule,
                           std::int64_t& calls) noexcept {
  if (from == to) {
    return 0.0;
  }
  const double half = 0.5 * (to - from);
  const double middle = from + half;
  double sum = 0.0;
  for (int j = 0; j < rule.points(); ++j) {
    double point = middle + (half * rule.node(j));
    ++calls;
    sum += rule.weight(j) * static_cast<double>(f(point));
  }
  return half * sum;
}

/**
 * @brief Writes the conductance @f$k_i@f$ of every cell into `flux` and
 *   the load @f$F_i@f$ of every interior node into `solution` (elements 1
 *   to @f$N - 1@f$).
 * @param[in] mesh The bounded mesh.
 * @param[in,out] coefficient @f$a@f$.
 * @param[in,out] source @f$f@f$.
 * @param[in] rule The cell rule.
 * @param[out] solution Receives the loads.
 * @param[out] flux Receives the conductances.
 * @param[in,out] work Gains the evaluations and the assembled cells.
 * @return OK, or kNumerical for a conductance that is not positive and
 *   finite or a load that is not finite.
 */
template <Integrand A, Integrand F>
[[nodiscard]] Status Assemble(const UniformMesh& mesh, A& coefficient,
                              F& source, const QuadratureRule& rule,
                              const ArrayView<double, 1>& solution,
                              const ArrayView<double, 1>& flux,
                              SpaceWork& work) noexcept {
  auto inverse = [&coefficient](double& x) {
    const double value = static_cast<double>(coefficient(x));
    return value > 0.0 && std::isfinite(value)
               ? 1.0 / value
               : std::numeric_limits<double>::quiet_NaN();
  };
  const extent_t cells = mesh.cells();
  double right_half = 0.0;
  for (index_t i = 0; i < cells; ++i) {
    const double left = mesh.Node(i);
    const double right = mesh.Node(i + 1);
    const double centre = mesh.Centre(i);
    ++work.cells_assembled;
    const double resistance =
        Apply(inverse, left, right, rule, work.coefficient_evaluations);
    const double conductance = 1.0 / resistance;
    if (!(conductance > 0.0) || !std::isfinite(conductance)) {
      return Status(ErrorCode::kNumerical,
                    "a cell conductance is not positive and finite (the "
                    "coefficient is not positive and finite there)");
    }
    flux(i) = conductance;
    if (i > 0) {
      solution(i) = right_half +
                    Apply(source, left, centre, rule, work.source_evaluations);
      if (!std::isfinite(solution(i))) {
        return Status(ErrorCode::kNumerical, "a load is not finite");
      }
    }
    if (i + 1 < cells) {
      right_half = Apply(source, centre, right, rule, work.source_evaluations);
    }
  }
  return Status::Ok();
}

/**
 * @brief Solves the tridiagonal system for the interior node values and
 *   writes the cell fluxes.
 * @param[in] cells @f$N@f$.
 * @param[in,out] solution The loads in elements 1 to @f$N - 1@f$ and the
 *   Dirichlet values at 0 and @f$N@f$ on entry; the node values on
 *   success.
 * @param[in,out] flux The conductances on entry; the fluxes on success.
 * @param[out] pivots Scratch for the pivots (elements 1 to @f$N - 1@f$).
 * @return OK, or kNumerical for a pivot that is not positive and finite
 *   or a node value or flux that is not finite.
 */
[[nodiscard]] inline Status SolveTridiagonal(
    extent_t cells, const ArrayView<double, 1>& solution,
    const ArrayView<double, 1>& flux,
    const ArrayView<double, 1>& pivots) noexcept {
  const ArrayView<double, 1>& u = solution;
  const ArrayView<double, 1>& k = flux;
  if (cells > 1) {
    u(1) += k(0) * u(0);
    u(cells - 1) += k(cells - 1) * u(cells);
  }
  for (index_t i = 1; i < cells; ++i) {
    double pivot = k(i - 1) + k(i);
    if (i > 1) {
      const double ratio = k(i - 1) / pivots(i - 1);
      pivot -= ratio * k(i - 1);
      u(i) += ratio * u(i - 1);
    }
    if (!(pivot > 0.0) || !std::isfinite(pivot)) {
      return Status(ErrorCode::kNumerical,
                    "a pivot is not positive and finite");
    }
    pivots(i) = pivot;
  }
  for (index_t i = cells - 1; i >= 1; --i) {
    const double coupled = i + 1 < cells ? k(i) * u(i + 1) : 0.0;
    u(i) = (u(i) + coupled) / pivots(i);
    if (!std::isfinite(u(i))) {
      return Status(ErrorCode::kNumerical, "a node value is not finite");
    }
  }
  for (index_t i = 0; i < cells; ++i) {
    k(i) *= u(i + 1) - u(i);
    if (!std::isfinite(k(i))) {
      return Status(ErrorCode::kNumerical, "a flux is not finite");
    }
  }
  return Status::Ok();
}

/**
 * @brief Checks the vectors of SolveElliptic().
 * @param[in] mesh The mesh.
 * @param[in] solution @f$N + 1@f$ elements.
 * @param[in] flux @f$N@f$ elements.
 * @param[in] scratch @f$N + 1@f$ elements.
 * @return OK, kShape, kMemoryAccess, or kInvalidArgument for vectors that
 *   share memory.
 */
[[nodiscard]] inline Status CheckSolveVectors(
    const UniformMesh& mesh, const ArrayView<double, 1>& solution,
    const ArrayView<double, 1>& flux,
    const ArrayView<double, 1>& scratch) noexcept {
  for (const auto& [vector, size] :
       {std::pair{&solution, mesh.nodes()}, std::pair{&flux, mesh.cells()},
        std::pair{&scratch, mesh.nodes()}}) {
    if (Status checked = CheckVector(*vector, size); !checked.ok()) {
      return checked;
    }
  }
  if (Overlap(solution, flux) || Overlap(solution, scratch) ||
      Overlap(flux, scratch)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the solution, flux and scratch vectors share memory");
  }
  return Status::Ok();
}

}  // namespace internal_kernels_space_elliptic

// The steps of the GridAxis overloads: separate from those of the
// UniformMesh functions (internal_kernels_space_elliptic, unchanged), every
// internal call qualified.
namespace internal_kernels_space_elliptic_axis {

/**
 * @brief The mesh of the GridAxis overloads (their own code; the UniformMesh
 *   functions above do not use it).
 * @tparam M The mesh type.
 */
template <typename M>
concept EllipticMesh = std::same_as<M, GridAxis>;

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
                  "a vector does not have the size the mesh requires");
  }
  if (values.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "kernels.space works in host memory");
  }
  return Status::Ok();
}

/**
 * @brief Checks the mesh and makes the rule of `options`.
 * @param[in] mesh The mesh.
 * @param[in] options The options.
 * @return The rule, or kInvalidArgument for a periodic mesh, an axis
 *   without cells or a number of points outside 1 to kMaxQuadraturePoints.
 */
template <EllipticMesh M>
[[nodiscard]] Result<QuadratureRule> MakeRule(
    const M& mesh, const EllipticOptions& options) noexcept {
  if constexpr (std::same_as<M, GridAxis>) {
    if (mesh.cells() == 0) {
      return Status(ErrorCode::kInvalidArgument, "the axis has no cells");
    }
  }
  if (mesh.periodic()) {
    return Status(ErrorCode::kInvalidArgument,
                  "the elliptic problem needs a bounded mesh");
  }
  return MakeGaussLegendreRule(options.quadrature_points);
}

/**
 * @brief The integral of `f` from `from` to `to` by `rule` mapped onto
 *   that interval: @f$\frac{t - s}{2} \sum_j w_j f(\cdot)@f$, signed (an
 *   interval with `to` < `from` gives minus the integral over
 *   [`to`, `from`]; equal ends give 0 without a call).
 * @param[in,out] f The integrand.
 * @param[in] from The start @f$s@f$.
 * @param[in] to The end @f$t@f$.
 * @param[in] rule The rule on @f$[-1, 1]@f$.
 * @param[in,out] calls Gains one per call of `f`.
 * @return The integral; not finite when a value or the sum is not.
 */
template <Integrand F>
[[nodiscard]] double Apply(F& f, double from, double to,
                           const QuadratureRule& rule,
                           std::int64_t& calls) noexcept {
  if (from == to) {
    return 0.0;
  }
  const double half = 0.5 * (to - from);
  const double middle = from + half;
  double sum = 0.0;
  for (int j = 0; j < rule.points(); ++j) {
    double point = middle + (half * rule.node(j));
    ++calls;
    sum += rule.weight(j) * static_cast<double>(f(point));
  }
  return half * sum;
}

/**
 * @brief Writes the conductance @f$k_i@f$ of every cell into `flux` and
 *   the load @f$F_i@f$ of every interior node into `solution` (elements 1
 *   to @f$N - 1@f$).
 * @param[in] mesh The bounded mesh.
 * @param[in,out] coefficient @f$a@f$.
 * @param[in,out] source @f$f@f$.
 * @param[in] rule The cell rule.
 * @param[out] solution Receives the loads.
 * @param[out] flux Receives the conductances.
 * @param[in,out] work Gains the evaluations and the assembled cells.
 * @return OK, or kNumerical for a conductance that is not positive and
 *   finite or a load that is not finite.
 */
template <EllipticMesh M, Integrand A, Integrand F>
[[nodiscard]] Status Assemble(const M& mesh, A& coefficient, F& source,
                              const QuadratureRule& rule,
                              const ArrayView<double, 1>& solution,
                              const ArrayView<double, 1>& flux,
                              SpaceWork& work) noexcept {
  auto inverse = [&coefficient](double& x) {
    const double value = static_cast<double>(coefficient(x));
    return value > 0.0 && std::isfinite(value)
               ? 1.0 / value
               : std::numeric_limits<double>::quiet_NaN();
  };
  const extent_t cells = mesh.cells();
  double right_half = 0.0;
  for (index_t i = 0; i < cells; ++i) {
    const double left = mesh.Node(i);
    const double right = mesh.Node(i + 1);
    const double centre = mesh.Centre(i);
    ++work.cells_assembled;
    const double resistance = internal_kernels_space_elliptic_axis::Apply(
        inverse, left, right, rule, work.coefficient_evaluations);
    const double conductance = 1.0 / resistance;
    if (!(conductance > 0.0) || !std::isfinite(conductance)) {
      return Status(ErrorCode::kNumerical,
                    "a cell conductance is not positive and finite (the "
                    "coefficient is not positive and finite there)");
    }
    flux(i) = conductance;
    if (i > 0) {
      solution(i) =
          right_half + internal_kernels_space_elliptic_axis::Apply(
                           source, left, centre, rule, work.source_evaluations);
      if (!std::isfinite(solution(i))) {
        return Status(ErrorCode::kNumerical, "a load is not finite");
      }
    }
    if (i + 1 < cells) {
      right_half = internal_kernels_space_elliptic_axis::Apply(
          source, centre, right, rule, work.source_evaluations);
    }
  }
  return Status::Ok();
}

/**
 * @brief Solves the tridiagonal system for the interior node values and
 *   writes the cell fluxes.
 * @param[in] cells @f$N@f$.
 * @param[in,out] solution The loads in elements 1 to @f$N - 1@f$ and the
 *   Dirichlet values at 0 and @f$N@f$ on entry; the node values on
 *   success.
 * @param[in,out] flux The conductances on entry; the fluxes on success.
 * @param[out] pivots Scratch for the pivots (elements 1 to @f$N - 1@f$).
 * @return OK, or kNumerical for a pivot that is not positive and finite
 *   or a node value or flux that is not finite.
 */
[[nodiscard]] inline Status SolveTridiagonal(
    extent_t cells, const ArrayView<double, 1>& solution,
    const ArrayView<double, 1>& flux,
    const ArrayView<double, 1>& pivots) noexcept {
  const ArrayView<double, 1>& u = solution;
  const ArrayView<double, 1>& k = flux;
  if (cells > 1) {
    u(1) += k(0) * u(0);
    u(cells - 1) += k(cells - 1) * u(cells);
  }
  for (index_t i = 1; i < cells; ++i) {
    double pivot = k(i - 1) + k(i);
    if (i > 1) {
      const double ratio = k(i - 1) / pivots(i - 1);
      pivot -= ratio * k(i - 1);
      u(i) += ratio * u(i - 1);
    }
    if (!(pivot > 0.0) || !std::isfinite(pivot)) {
      return Status(ErrorCode::kNumerical,
                    "a pivot is not positive and finite");
    }
    pivots(i) = pivot;
  }
  for (index_t i = cells - 1; i >= 1; --i) {
    const double coupled = i + 1 < cells ? k(i) * u(i + 1) : 0.0;
    u(i) = (u(i) + coupled) / pivots(i);
    if (!std::isfinite(u(i))) {
      return Status(ErrorCode::kNumerical, "a node value is not finite");
    }
  }
  for (index_t i = 0; i < cells; ++i) {
    k(i) *= u(i + 1) - u(i);
    if (!std::isfinite(k(i))) {
      return Status(ErrorCode::kNumerical, "a flux is not finite");
    }
  }
  return Status::Ok();
}

/**
 * @brief Checks the vectors of SolveElliptic().
 * @param[in] mesh The mesh.
 * @param[in] solution @f$N + 1@f$ elements.
 * @param[in] flux @f$N@f$ elements.
 * @param[in] scratch @f$N + 1@f$ elements.
 * @return OK, kShape, kMemoryAccess, or kInvalidArgument for vectors that
 *   share memory.
 */
template <EllipticMesh M>
[[nodiscard]] Status CheckSolveVectors(
    const M& mesh, const ArrayView<double, 1>& solution,
    const ArrayView<double, 1>& flux,
    const ArrayView<double, 1>& scratch) noexcept {
  for (const auto& [vector, size] :
       {std::pair{&solution, mesh.nodes()}, std::pair{&flux, mesh.cells()},
        std::pair{&scratch, mesh.nodes()}}) {
    if (Status checked =
            internal_kernels_space_elliptic_axis::CheckVector(*vector, size);
        !checked.ok()) {
      return checked;
    }
  }
  if (internal_kernels_space_elliptic_axis::Overlap(solution, flux) ||
      internal_kernels_space_elliptic_axis::Overlap(solution, scratch) ||
      internal_kernels_space_elliptic_axis::Overlap(flux, scratch)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the solution, flux and scratch vectors share memory");
  }
  return Status::Ok();
}

/**
 * @brief SolveElliptic() on a GridAxis (see the file).
 *
 * Runs on the calling thread and completes before it returns. With
 * @f$N@f$ = `mesh.cells()`, `solution` has @f$N + 1@f$ elements, `flux`
 * @f$N@f$ and `scratch` @f$N + 1@f$, all in host memory, any stride, none
 * sharing memory with another. On success `solution` holds the node values
 * (the Dirichlet values at both ends, exactly) and `flux` the cell fluxes
 * @f$q_i@f$; `scratch` is overwritten. On ErrorCode::kNumerical the three
 * vectors are unspecified; on the checks before it they are unchanged and
 * `work` is not updated.
 * @param[in] mesh The axis.
 * @param[in,out] coefficient @f$a@f$: an lvalue callable as `a(x)` for a
 *   `double` lvalue `x`; it must be positive and finite at every
 *   quadrature point.
 * @param[in,out] source @f$f@f$, callable as `coefficient`.
 * @param[in] left_value @f$u@f$ at the lower end.
 * @param[in] right_value @f$u@f$ at the upper end.
 * @param[in] options The quadrature rule.
 * @param[out] solution The node values.
 * @param[out] flux The cell fluxes.
 * @param[out] scratch Working memory.
 * @param[in,out] work Gains one elliptic solve once the checks pass, the
 *   evaluations and assembled cells, one linear solve of @f$N - 1@f$
 *   unknowns once the system is assembled, and one failed solve on
 *   failure.
 * @retval ErrorCode::kOk the solution and fluxes are written.
 * @retval ErrorCode::kInvalidArgument a periodic mesh, a number of
 *   quadrature points outside 1 to kMaxQuadraturePoints, a Dirichlet
 *   value that is not finite, or vectors that share memory.
 * @retval ErrorCode::kShape a vector of the wrong size.
 * @retval ErrorCode::kMemoryAccess a vector not in host memory.
 * @retval ErrorCode::kNumerical a conductance that is not positive and
 *   finite (the coefficient is not positive and finite at a quadrature
 *   point), a load that is not finite, or a pivot, node value or flux that
 *   is not positive and finite or not finite.
 * @note Not thread-safe for the same arguments; runs on the host only.
 */
template <EllipticMesh M, Integrand A, Integrand F>
[[nodiscard]] Status Solve(const M& mesh, A& coefficient, F& source,
                           double left_value, double right_value,
                           const EllipticOptions& options,
                           const ArrayView<double, 1>& solution,
                           const ArrayView<double, 1>& flux,
                           const ArrayView<double, 1>& scratch,
                           SpaceWork& work) noexcept {
  const Result<QuadratureRule> rule =
      internal_kernels_space_elliptic_axis::MakeRule(mesh, options);
  if (!rule.ok()) {
    return rule.status();
  }
  if (!std::isfinite(left_value) || !std::isfinite(right_value)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Dirichlet value is not finite");
  }
  if (Status checked = internal_kernels_space_elliptic_axis::CheckSolveVectors(
          mesh, solution, flux, scratch);
      !checked.ok()) {
    return checked;
  }
  ++work.elliptic_solves;
  Status status = internal_kernels_space_elliptic_axis::Assemble(
      mesh, coefficient, source, *rule, solution, flux, work);
  if (status.ok()) {
    ++work.linear_solves;
    work.linear_unknowns += mesh.cells() - 1;
    solution(0) = left_value;
    solution(mesh.cells()) = right_value;
    status = internal_kernels_space_elliptic_axis::SolveTridiagonal(
        mesh.cells(), solution, flux, scratch);
  }
  if (!status.ok()) {
    ++work.failed_elliptic_solves;
  }
  return status;
}

/**
 * @brief RecoverFlux() on a GridAxis (see the file).
 * @param[in] mesh The axis.
 * @param[in] flux The @f$N@f$ cell fluxes, in host memory.
 * @param[in,out] source @f$f@f$, as for SolveElliptic().
 * @param[in] options The quadrature rule (as for the solve).
 * @param[in] x The point, in @f$[a, b]@f$.
 * @param[out] value @f$q_h(x)@f$; changed only on success.
 * @param[in,out] work Gains the source evaluations (none when @f$x@f$ is
 *   the centre @f$m_c@f$); nothing when the checks refuse the call.
 * @return OK; kInvalidArgument for a periodic mesh, a number of points
 *   outside 1 to kMaxQuadraturePoints or an `x` that is not finite;
 *   kIndex for @f$x@f$ outside @f$[a, b]@f$; kShape or kMemoryAccess for
 *   `flux`; kNumerical for a result that is not finite.
 */
template <EllipticMesh M, Integrand F>
[[nodiscard]] Status RecoverFluxOn(const M& mesh,
                                   const ArrayView<double, 1>& flux, F& source,
                                   const EllipticOptions& options, double x,
                                   double& value, SpaceWork& work) noexcept {
  const Result<QuadratureRule> rule =
      internal_kernels_space_elliptic_axis::MakeRule(mesh, options);
  if (!rule.ok()) {
    return rule.status();
  }
  if (Status checked =
          internal_kernels_space_elliptic_axis::CheckVector(flux, mesh.cells());
      !checked.ok()) {
    return checked;
  }
  const Result<index_t> cell = mesh.Locate(x);
  if (!cell.ok()) {
    return cell.status();
  }
  const double recovered =
      flux(*cell) -
      internal_kernels_space_elliptic_axis::Apply(
          source, mesh.Centre(*cell), x, *rule, work.source_evaluations);
  if (!std::isfinite(recovered)) {
    return Status(ErrorCode::kNumerical, "the recovered flux is not finite");
  }
  value = recovered;
  return Status::Ok();
}

/**
 * @brief RecoverGradient() on a GridAxis (see the file).
 * @param[in] mesh The axis.
 * @param[in] flux The @f$N@f$ cell fluxes, in host memory.
 * @param[in,out] coefficient @f$a@f$, as for SolveElliptic().
 * @param[in,out] source @f$f@f$, as for SolveElliptic().
 * @param[in] options The quadrature rule (as for the solve).
 * @param[in] x The point, in @f$[a, b]@f$.
 * @param[out] value @f$u_h'(x)@f$; changed only on success.
 * @param[in,out] work Gains the source evaluations of RecoverFlux() and
 *   one coefficient evaluation once the flux is recovered.
 * @return As RecoverFlux(), and kNumerical when @f$a(x)@f$ is not positive
 *   and finite or the quotient is not finite.
 */
template <EllipticMesh M, Integrand A, Integrand F>
[[nodiscard]] Status RecoverGradientOn(const M& mesh,
                                       const ArrayView<double, 1>& flux,
                                       A& coefficient, F& source,
                                       const EllipticOptions& options, double x,
                                       double& value,
                                       SpaceWork& work) noexcept {
  double recovered = 0.0;
  if (Status status = internal_kernels_space_elliptic_axis::RecoverFluxOn(
          mesh, flux, source, options, x, recovered, work);
      !status.ok()) {
    return status;
  }
  ++work.coefficient_evaluations;
  const double a = static_cast<double>(coefficient(x));
  if (!(a > 0.0) || !std::isfinite(a)) {
    return Status(ErrorCode::kNumerical,
                  "the coefficient is not positive and finite at the point");
  }
  const double gradient = recovered / a;
  if (!std::isfinite(gradient)) {
    return Status(ErrorCode::kNumerical,
                  "the recovered gradient is not finite");
  }
  value = gradient;
  return Status::Ok();
}

/**
 * @brief RecoverSolution() on a GridAxis (see the file).
 * @param[in] mesh The axis.
 * @param[in] solution The @f$N + 1@f$ node values, in host memory.
 * @param[in] x The point, in @f$[a, b]@f$.
 * @param[out] value The interpolant at @f$x@f$; changed only on success.
 * @return OK; kInvalidArgument for a periodic mesh or an `x` that is not
 *   finite; kIndex for @f$x@f$ outside @f$[a, b]@f$; kShape or
 *   kMemoryAccess for `solution`; kNumerical for a result that is not
 *   finite.
 */
template <EllipticMesh M>
[[nodiscard]] Status RecoverSolutionOn(const M& mesh,
                                       const ArrayView<double, 1>& solution,
                                       double x, double& value) noexcept {
  if constexpr (std::same_as<M, GridAxis>) {
    if (mesh.cells() == 0) {
      return Status(ErrorCode::kInvalidArgument, "the axis has no cells");
    }
  }
  if (mesh.periodic()) {
    return Status(ErrorCode::kInvalidArgument,
                  "the elliptic problem needs a bounded mesh");
  }
  if (Status checked = internal_kernels_space_elliptic_axis::CheckVector(
          solution, mesh.nodes());
      !checked.ok()) {
    return checked;
  }
  const Result<index_t> cell = mesh.Locate(x);
  if (!cell.ok()) {
    return cell.status();
  }
  const index_t c = *cell;
  const double left = mesh.Node(c);
  double recovered = solution(c);
  if (x == mesh.Node(c + 1)) {
    // Only the upper end: Locate() gives cell N - 1 for it.
    recovered = solution(c + 1);
  } else if (x != left) {
    const double fraction = (x - left) / (mesh.Node(c + 1) - left);
    recovered += fraction * (solution(c + 1) - solution(c));
  }
  if (!std::isfinite(recovered)) {
    return Status(ErrorCode::kNumerical,
                  "the recovered solution is not finite");
  }
  value = recovered;
  return Status::Ok();
}

}  // namespace internal_kernels_space_elliptic_axis

/**
 * @brief Solves @f$-(a u')' = f@f$ on the bounded `mesh` with
 *   @f$u(a) =@f$ `left_value` and @f$u(b) =@f$ `right_value` by the
 *   conservative scheme of this file.
 *
 * Runs on the calling thread and completes before it returns. With
 * @f$N@f$ = `mesh.cells()`, `solution` has @f$N + 1@f$ elements, `flux`
 * @f$N@f$ and `scratch` @f$N + 1@f$, all in host memory, any stride, none
 * sharing memory with another. On success `solution` holds the node values
 * (the Dirichlet values at both ends, exactly) and `flux` the cell fluxes
 * @f$q_i@f$; `scratch` is overwritten. On ErrorCode::kNumerical the three
 * vectors are unspecified; on the checks before it they are unchanged and
 * `work` is not updated.
 * @param[in] mesh A bounded mesh.
 * @param[in,out] coefficient @f$a@f$: an lvalue callable as `a(x)` for a
 *   `double` lvalue `x`; it must be positive and finite at every
 *   quadrature point.
 * @param[in,out] source @f$f@f$, callable as `coefficient`.
 * @param[in] left_value @f$u@f$ at the lower end.
 * @param[in] right_value @f$u@f$ at the upper end.
 * @param[in] options The quadrature rule.
 * @param[out] solution The node values.
 * @param[out] flux The cell fluxes.
 * @param[out] scratch Working memory.
 * @param[in,out] work Gains one elliptic solve once the checks pass, the
 *   evaluations and assembled cells, one linear solve of @f$N - 1@f$
 *   unknowns once the system is assembled, and one failed solve on
 *   failure.
 * @retval ErrorCode::kOk the solution and fluxes are written.
 * @retval ErrorCode::kInvalidArgument a periodic mesh, a number of
 *   quadrature points outside 1 to kMaxQuadraturePoints, a Dirichlet
 *   value that is not finite, or vectors that share memory.
 * @retval ErrorCode::kShape a vector of the wrong size.
 * @retval ErrorCode::kMemoryAccess a vector not in host memory.
 * @retval ErrorCode::kNumerical a conductance that is not positive and
 *   finite (the coefficient is not positive and finite at a quadrature
 *   point), a load that is not finite, or a pivot, node value or flux that
 *   is not positive and finite or not finite.
 * @note Not thread-safe for the same arguments; runs on the host only.
 * @ingroup imce_kernels
 */
template <Integrand A, Integrand F>
[[nodiscard]] Status SolveElliptic(
    const UniformMesh& mesh, A&& coefficient, F&& source, double left_value,
    double right_value, const EllipticOptions& options,
    const ArrayView<double, 1>& solution, const ArrayView<double, 1>& flux,
    const ArrayView<double, 1>& scratch, SpaceWork& work) noexcept {
  namespace internal = internal_kernels_space_elliptic;
  const Result<QuadratureRule> rule = internal::MakeRule(mesh, options);
  if (!rule.ok()) {
    return rule.status();
  }
  if (!std::isfinite(left_value) || !std::isfinite(right_value)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Dirichlet value is not finite");
  }
  if (Status checked =
          internal::CheckSolveVectors(mesh, solution, flux, scratch);
      !checked.ok()) {
    return checked;
  }
  ++work.elliptic_solves;
  Status status = internal::Assemble(mesh, coefficient, source, *rule, solution,
                                     flux, work);
  if (status.ok()) {
    ++work.linear_solves;
    work.linear_unknowns += mesh.cells() - 1;
    solution(0) = left_value;
    solution(mesh.cells()) = right_value;
    status = internal::SolveTridiagonal(mesh.cells(), solution, flux, scratch);
  }
  if (!status.ok()) {
    ++work.failed_elliptic_solves;
  }
  return status;
}

/**
 * @brief Solves @f$-(a u')' = f@f$ on the bounded `axis` with
 *   @f$u(a) =@f$ `left_value` and @f$u(b) =@f$ `right_value` by the
 *   conservative scheme of this file.
 *
 * Runs on the calling thread and completes before it returns. With
 * @f$N@f$ = `axis.cells()`, `solution` has @f$N + 1@f$ elements, `flux`
 * @f$N@f$ and `scratch` @f$N + 1@f$, all in host memory, any stride, none
 * sharing memory with another. On success `solution` holds the node values
 * (the Dirichlet values at both ends, exactly) and `flux` the cell fluxes
 * @f$q_i@f$; `scratch` is overwritten. On ErrorCode::kNumerical the three
 * vectors are unspecified; on the checks before it they are unchanged and
 * `work` is not updated.
 * @param[in] axis A bounded GridAxis with at least one cell (see the
 *   file: its nodes, centres and GridAxis::Locate() are used).
 * @param[in,out] coefficient @f$a@f$: an lvalue callable as `a(x)` for a
 *   `double` lvalue `x`; it must be positive and finite at every
 *   quadrature point.
 * @param[in,out] source @f$f@f$, callable as `coefficient`.
 * @param[in] left_value @f$u@f$ at the lower end.
 * @param[in] right_value @f$u@f$ at the upper end.
 * @param[in] options The quadrature rule.
 * @param[out] solution The node values.
 * @param[out] flux The cell fluxes.
 * @param[out] scratch Working memory.
 * @param[in,out] work Gains one elliptic solve once the checks pass, the
 *   evaluations and assembled cells, one linear solve of @f$N - 1@f$
 *   unknowns once the system is assembled, and one failed solve on
 *   failure.
 * @retval ErrorCode::kOk the solution and fluxes are written.
 * @retval ErrorCode::kInvalidArgument a periodic mesh, a number of
 *   quadrature points outside 1 to kMaxQuadraturePoints, a Dirichlet
 *   value that is not finite, vectors that share memory, or an axis
 *   without cells.
 * @retval ErrorCode::kShape a vector of the wrong size.
 * @retval ErrorCode::kMemoryAccess a vector not in host memory.
 * @retval ErrorCode::kNumerical a conductance that is not positive and
 *   finite (the coefficient is not positive and finite at a quadrature
 *   point), a load that is not finite, or a pivot, node value or flux that
 *   is not positive and finite or not finite.
 * @note Not thread-safe for the same arguments; runs on the host only.
 * @ingroup imce_kernels
 */
template <Integrand A, Integrand F>
[[nodiscard]] Status SolveElliptic(
    const GridAxis& axis, A&& coefficient, F&& source, double left_value,
    double right_value, const EllipticOptions& options,
    const ArrayView<double, 1>& solution, const ArrayView<double, 1>& flux,
    const ArrayView<double, 1>& scratch, SpaceWork& work) noexcept {
  return internal_kernels_space_elliptic_axis::Solve(
      axis, coefficient, source, left_value, right_value, options, solution,
      flux, scratch, work);
}

/**
 * @brief The recovered flux @f$q_h(x) = q_c - \int_{m_c}^{x} f\,dy@f$ at
 *   the point `x`, with @f$c@f$ the cell UniformMesh::Locate() gives and
 *   @f$q_c@f$ its flux from SolveElliptic().
 * @param[in] mesh The bounded mesh of the solve.
 * @param[in] flux The @f$N@f$ cell fluxes, in host memory.
 * @param[in,out] source @f$f@f$, as for SolveElliptic().
 * @param[in] options The quadrature rule (as for the solve).
 * @param[in] x The point, in @f$[a, b]@f$.
 * @param[out] value @f$q_h(x)@f$; changed only on success.
 * @param[in,out] work Gains the source evaluations (none when @f$x@f$ is
 *   the centre @f$m_c@f$); nothing when the checks refuse the call.
 * @return OK; kInvalidArgument for a periodic mesh, a number of points
 *   outside 1 to kMaxQuadraturePoints or an `x` that is not finite;
 *   kIndex for @f$x@f$ outside @f$[a, b]@f$; kShape or kMemoryAccess for
 *   `flux`; kNumerical for a result that is not finite.
 * @ingroup imce_kernels
 */
template <Integrand F>
[[nodiscard]] Status RecoverFlux(const UniformMesh& mesh,
                                 const ArrayView<double, 1>& flux, F&& source,
                                 const EllipticOptions& options, double x,
                                 double& value, SpaceWork& work) noexcept {
  namespace internal = internal_kernels_space_elliptic;
  const Result<QuadratureRule> rule = internal::MakeRule(mesh, options);
  if (!rule.ok()) {
    return rule.status();
  }
  if (Status checked = internal::CheckVector(flux, mesh.cells());
      !checked.ok()) {
    return checked;
  }
  const Result<index_t> cell = mesh.Locate(x);
  if (!cell.ok()) {
    return cell.status();
  }
  const double recovered =
      flux(*cell) - internal::Apply(source, mesh.Centre(*cell), x, *rule,
                                    work.source_evaluations);
  if (!std::isfinite(recovered)) {
    return Status(ErrorCode::kNumerical, "the recovered flux is not finite");
  }
  value = recovered;
  return Status::Ok();
}

/**
 * @brief The recovered flux @f$q_h(x) = q_c - \int_{m_c}^{x} f\,dy@f$ at
 *   the point `x`, with @f$c@f$ the cell GridAxis::Locate() gives and
 *   @f$q_c@f$ its flux from SolveElliptic().
 * @param[in] axis A bounded GridAxis with at least one cell (see the
 *   file: its nodes, centres and GridAxis::Locate() are used).
 * @param[in] flux The @f$N@f$ cell fluxes, in host memory.
 * @param[in,out] source @f$f@f$, as for SolveElliptic().
 * @param[in] options The quadrature rule (as for the solve).
 * @param[in] x The point, in @f$[a, b]@f$.
 * @param[out] value @f$q_h(x)@f$; changed only on success.
 * @param[in,out] work Gains the source evaluations (none when @f$x@f$ is
 *   the centre @f$m_c@f$); nothing when the checks refuse the call.
 * @return OK; kInvalidArgument for a periodic mesh, a number of points
 *   outside 1 to kMaxQuadraturePoints or an `x` that is not finite;
 *   kIndex for @f$x@f$ outside @f$[a, b]@f$; kShape or kMemoryAccess for
 *   `flux`; kNumerical for a result that is not finite.
 *   An axis without cells, or an `x` outside the numeric domain of
 *   GridAxis::Locate(), is kInvalidArgument.
 * @ingroup imce_kernels
 */
template <Integrand F>
[[nodiscard]] Status RecoverFlux(const GridAxis& axis,
                                 const ArrayView<double, 1>& flux, F&& source,
                                 const EllipticOptions& options, double x,
                                 double& value, SpaceWork& work) noexcept {
  return internal_kernels_space_elliptic_axis::RecoverFluxOn(
      axis, flux, source, options, x, value, work);
}

/**
 * @brief The recovered gradient @f$u_h'(x) = q_h(x) / a(x)@f$, with
 *   @f$q_h@f$ from RecoverFlux().
 * @param[in] mesh The bounded mesh of the solve.
 * @param[in] flux The @f$N@f$ cell fluxes, in host memory.
 * @param[in,out] coefficient @f$a@f$, as for SolveElliptic().
 * @param[in,out] source @f$f@f$, as for SolveElliptic().
 * @param[in] options The quadrature rule (as for the solve).
 * @param[in] x The point, in @f$[a, b]@f$.
 * @param[out] value @f$u_h'(x)@f$; changed only on success.
 * @param[in,out] work Gains the source evaluations of RecoverFlux() and
 *   one coefficient evaluation once the flux is recovered.
 * @return As RecoverFlux(), and kNumerical when @f$a(x)@f$ is not positive
 *   and finite or the quotient is not finite.
 * @ingroup imce_kernels
 */
template <Integrand A, Integrand F>
[[nodiscard]] Status RecoverGradient(const UniformMesh& mesh,
                                     const ArrayView<double, 1>& flux,
                                     A&& coefficient, F&& source,
                                     const EllipticOptions& options, double x,
                                     double& value, SpaceWork& work) noexcept {
  double recovered = 0.0;
  if (Status status =
          RecoverFlux(mesh, flux, source, options, x, recovered, work);
      !status.ok()) {
    return status;
  }
  ++work.coefficient_evaluations;
  const double a = static_cast<double>(coefficient(x));
  if (!(a > 0.0) || !std::isfinite(a)) {
    return Status(ErrorCode::kNumerical,
                  "the coefficient is not positive and finite at the point");
  }
  const double gradient = recovered / a;
  if (!std::isfinite(gradient)) {
    return Status(ErrorCode::kNumerical,
                  "the recovered gradient is not finite");
  }
  value = gradient;
  return Status::Ok();
}

/**
 * @brief The recovered gradient @f$u_h'(x) = q_h(x) / a(x)@f$, with
 *   @f$q_h@f$ from RecoverFlux().
 * @param[in] axis A bounded GridAxis with at least one cell (see the
 *   file: its nodes, centres and GridAxis::Locate() are used).
 * @param[in] flux The @f$N@f$ cell fluxes, in host memory.
 * @param[in,out] coefficient @f$a@f$, as for SolveElliptic().
 * @param[in,out] source @f$f@f$, as for SolveElliptic().
 * @param[in] options The quadrature rule (as for the solve).
 * @param[in] x The point, in @f$[a, b]@f$.
 * @param[out] value @f$u_h'(x)@f$; changed only on success.
 * @param[in,out] work Gains the source evaluations of RecoverFlux() and
 *   one coefficient evaluation once the flux is recovered.
 * @return As RecoverFlux(), and kNumerical when @f$a(x)@f$ is not positive
 *   and finite or the quotient is not finite.
 *   An axis without cells, or an `x` outside the numeric domain of
 *   GridAxis::Locate(), is kInvalidArgument.
 * @ingroup imce_kernels
 */
template <Integrand A, Integrand F>
[[nodiscard]] Status RecoverGradient(const GridAxis& axis,
                                     const ArrayView<double, 1>& flux,
                                     A&& coefficient, F&& source,
                                     const EllipticOptions& options, double x,
                                     double& value, SpaceWork& work) noexcept {
  return internal_kernels_space_elliptic_axis::RecoverGradientOn(
      axis, flux, coefficient, source, options, x, value, work);
}

/**
 * @brief The recovered solution at `x`: the linear interpolant
 *   @f$u_c + \frac{x - x_c}{x_{c+1} - x_c} (u_{c+1} - u_c)@f$ of the node
 *   values on the cell @f$c@f$ UniformMesh::Locate() gives; the node value
 *   itself, exactly, at a node (the upper end included).
 * @param[in] mesh The bounded mesh of the solve.
 * @param[in] solution The @f$N + 1@f$ node values, in host memory.
 * @param[in] x The point, in @f$[a, b]@f$.
 * @param[out] value The interpolant at @f$x@f$; changed only on success.
 * @return OK; kInvalidArgument for a periodic mesh or an `x` that is not
 *   finite; kIndex for @f$x@f$ outside @f$[a, b]@f$; kShape or
 *   kMemoryAccess for `solution`; kNumerical for a result that is not
 *   finite.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status RecoverSolution(
    const UniformMesh& mesh, const ArrayView<double, 1>& solution, double x,
    double& value) noexcept {
  namespace internal = internal_kernels_space_elliptic;
  if (mesh.periodic()) {
    return Status(ErrorCode::kInvalidArgument,
                  "the elliptic problem needs a bounded mesh");
  }
  if (Status checked = internal::CheckVector(solution, mesh.nodes());
      !checked.ok()) {
    return checked;
  }
  const Result<index_t> cell = mesh.Locate(x);
  if (!cell.ok()) {
    return cell.status();
  }
  const index_t c = *cell;
  const double left = mesh.Node(c);
  double recovered = solution(c);
  if (x == mesh.Node(c + 1)) {
    // Only the upper end: Locate() gives cell N - 1 for it.
    recovered = solution(c + 1);
  } else if (x != left) {
    const double fraction = (x - left) / (mesh.Node(c + 1) - left);
    recovered += fraction * (solution(c + 1) - solution(c));
  }
  if (!std::isfinite(recovered)) {
    return Status(ErrorCode::kNumerical,
                  "the recovered solution is not finite");
  }
  value = recovered;
  return Status::Ok();
}

/**
 * @brief The recovered solution at `x`: the linear interpolant
 *   @f$u_c + \frac{x - x_c}{x_{c+1} - x_c} (u_{c+1} - u_c)@f$ of the node
 *   values on the cell @f$c@f$ GridAxis::Locate() gives; the node value
 *   itself, exactly, at a node (the upper end included).
 * @param[in] axis A bounded GridAxis with at least one cell (see the
 *   file: its nodes, centres and GridAxis::Locate() are used).
 * @param[in] solution The @f$N + 1@f$ node values, in host memory.
 * @param[in] x The point, in @f$[a, b]@f$.
 * @param[out] value The interpolant at @f$x@f$; changed only on success.
 * @return OK; kInvalidArgument for a periodic mesh or an `x` that is not
 *   finite; kIndex for @f$x@f$ outside @f$[a, b]@f$; kShape or
 *   kMemoryAccess for `solution`; kNumerical for a result that is not
 *   finite.
 *   An axis without cells, or an `x` outside the numeric domain of
 *   GridAxis::Locate(), is kInvalidArgument.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status RecoverSolution(
    const GridAxis& axis, const ArrayView<double, 1>& solution, double x,
    double& value) noexcept {
  return internal_kernels_space_elliptic_axis::RecoverSolutionOn(axis, solution,
                                                                 x, value);
}

}  // namespace imce

#endif  // IMCE_KERNELS_SPACE_ELLIPTIC_H_
