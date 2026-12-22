// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief A computable bound of the algebraic error of a conservative 1D
 *   two-point flux system from its residual.
 * Written from docs/mathematics/error-and-cost.md (M2: control of the
 * algebraic error). The system has node unknowns @f$u_0, \dots, u_N@f$
 * with @f$u_0@f$ and @f$u_N@f$ fixed (Dirichlet values), cell
 * conductances @f$k_i > 0@f$, cell fluxes
 * @f$q_i = k_i (u_{i+1} - u_i)@f$ and the balance
 * @f$q_i - q_{i-1} = -F_i@f$ at every interior node @f$i = 1, \dots,
 * N - 1@f$, that is @f$A u = F@f$ with the symmetric M-matrix
 * @f$A = \operatorname{tridiag}(-k_{i-1}, k_{i-1} + k_i, -k_i)@f$ (the
 * scheme of kernels.space, for example).
 *
 * For an approximate solution @f$u@f$ (same end values) with residual
 * @f$r_i = F_i + q_i - q_{i-1}@f$, the error @f$e = u^* - u@f$ of the
 * exact solution @f$u^*@f$ of the system is @f$e = G r@f$ with the
 * discrete Green's function of the resistor chain: with the resistances
 * @f$\rho_i = \sum_{l < i} 1/k_l@f$ from the lower end and
 * @f$R = \sum_l 1/k_l@f$,
 * @f$G_{ij} = \rho_{\min(i,j)} (R - \rho_{\max(i,j)}) / R@f$, so
 * @f$0 \le G_{ij} \le R/4@f$ and
 * @f[
 *   \max_i |u^*_i - u_i| \le \frac{R}{4} \sum_{j=1}^{N-1} |r_j| = \beta,
 *   \qquad
 *   \max_i |q^*_i - q_i| \le 2 \max_i k_i \, \beta .
 * @f]
 * The bound is evaluated with the computed residual @f$\hat r@f$; the
 * rounding of its three terms is covered by adding, per node,
 * @f$8u\,(|F_j| + |\hat q_j| + |\hat q_{j-1}|)@f$ plus four times the least
 * subnormal (@f$u = 2^{-53}@f$; the error of @f$\hat r_j@f$ is at most
 * about @f$4u@f$ times that sum), and every further operation is rounded
 * upward. The bound concerns the system as given: the difference between
 * that system and the one a solver assembled is the caller's to bound.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_ESTIMATE_ALGEBRAIC_H_
#define IMCE_KERNELS_ESTIMATE_ALGEBRAIC_H_

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <utility>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/metering/work.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/estimate/spatial_work.h"

namespace imce {

/**
 * @brief The algebraic error bounds of BoundTridiagonalAlgebraicError().
 * @ingroup imce_kernels
 */
struct TridiagonalAlgebraicBound {
  /// @f$\beta@f$: bounds @f$\max_i |u^*_i - u_i|@f$ over the nodes.
  double solution = 0.0;
  /// @f$2 \max_i k_i\,\beta@f$: bounds @f$\max_i |q^*_i - q_i|@f$ over the
  /// cells.
  double flux = 0.0;
};

namespace internal_estimate_algebraic {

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
 * @brief Checks one vector.
 * @param[in] values The vector.
 * @param[in] size The size it must have.
 * @return OK, kShape or kMemoryAccess.
 */
[[nodiscard]] inline Status CheckVector(const ArrayView<double, 1>& values,
                                        extent_t size) noexcept {
  if (values.size() != size) {
    return Status(ErrorCode::kShape,
                  "a vector does not have the size the cells require");
  }
  if (values.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "the algebraic bound works in host memory");
  }
  return Status::Ok();
}

/**
 * @brief Checks the inputs of BoundTridiagonalAlgebraicError().
 * @param[in] conductances @f$N@f$ values.
 * @param[in] loads @f$N + 1@f$ values.
 * @param[in] solution @f$N + 1@f$ values.
 * @return OK, kShape, kMemoryAccess or kInvalidArgument.
 */
[[nodiscard]] inline Status CheckInputs(
    const ArrayView<double, 1>& conductances, const ArrayView<double, 1>& loads,
    const ArrayView<double, 1>& solution) noexcept {
  const extent_t cells = conductances.size();
  if (cells < 1) {
    return Status(ErrorCode::kShape, "the system needs at least one cell");
  }
  for (const auto& [vector, size] :
       {std::pair{&conductances, cells}, std::pair{&loads, cells + 1},
        std::pair{&solution, cells + 1}}) {
    if (Status checked = CheckVector(*vector, size); !checked.ok()) {
      return checked;
    }
  }
  for (extent_t i = 0; i < cells; ++i) {
    if (!(conductances(i) > 0.0) || !std::isfinite(conductances(i))) {
      return Status(ErrorCode::kInvalidArgument,
                    "a conductance is not positive and finite");
    }
  }
  for (extent_t i = 0; i <= cells; ++i) {
    if (!std::isfinite(solution(i)) ||
        (i > 0 && i < cells && !std::isfinite(loads(i)))) {
      return Status(ErrorCode::kInvalidArgument,
                    "a node value or an interior load is not finite");
    }
  }
  return Status::Ok();
}

}  // namespace internal_estimate_algebraic

/**
 * @brief Bounds the algebraic error of an approximate solution of the
 *   two-point flux system of this file from its residual.
 *
 * With @f$N@f$ = `conductances.size()`: `conductances` holds
 * @f$k_0, \dots, k_{N-1}@f$, `loads` @f$N + 1@f$ values of which elements
 * 1 to @f$N - 1@f$ are the loads @f$F_i@f$ (the end elements are not
 * read), and `solution` the @f$N + 1@f$ node values @f$u@f$ whose end
 * values are the Dirichlet values of the system. All in host memory, any
 * stride. One cell (no interior node) gives zero bounds.
 * @param[in] conductances The cell conductances, positive and finite.
 * @param[in] loads The interior loads, finite.
 * @param[in] solution The approximate node values, finite.
 * @param[out] bound @f$\beta@f$ and the flux bound; changed only on
 *   success.
 * @param[in,out] work Gains @f$N - 1@f$ residuals once the checks pass
 *   (also when the bound is then not finite) and one algebraic bound on
 *   success; nothing when a check refuses the call.
 * @retval ErrorCode::kOk the bounds are written.
 * @retval ErrorCode::kShape no cell, or a vector of the wrong size.
 * @retval ErrorCode::kMemoryAccess a vector not in host memory.
 * @retval ErrorCode::kInvalidArgument a conductance that is not positive
 *   and finite, or a node value or interior load that is not finite.
 * @retval ErrorCode::kNumerical a bound that is not finite.
 * @retval ErrorCode::kOverflow a work count would overflow.
 * @note Thread-safe for distinct outputs; runs on the host only.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status BoundTridiagonalAlgebraicError(
    const ArrayView<double, 1>& conductances, const ArrayView<double, 1>& loads,
    const ArrayView<double, 1>& solution, TridiagonalAlgebraicBound& bound,
    SpatialEstimateWork& work) noexcept {
  namespace internal = internal_estimate_algebraic;
  using internal::Up;
  if (Status checked = internal::CheckInputs(conductances, loads, solution);
      !checked.ok()) {
    return checked;
  }
  const extent_t cells = conductances.size();
  const auto interior = static_cast<std::uint64_t>(cells - 1);
  if (!internal::HasRoom(work.residuals, interior) ||
      !internal::HasRoom(work.algebraic_bounds, 1)) {
    return Status(ErrorCode::kOverflow, "the work counts would overflow");
  }
  constexpr double kAllowance = 8.0 * 0x1p-53;
  constexpr double kFloor = 4.0 * std::numeric_limits<double>::denorm_min();
  double resistance = 0.0;
  double largest = 0.0;
  for (extent_t i = 0; i < cells; ++i) {
    resistance = Up(resistance + Up(1.0 / conductances(i)));
    largest = std::fmax(largest, conductances(i));
  }
  double residuals = 0.0;
  double left = conductances(0) * (solution(1) - solution(0));
  for (extent_t i = 1; i < cells; ++i) {
    const double right = conductances(i) * (solution(i + 1) - solution(i));
    const double computed = (loads(i) + right) - left;
    const double terms =
        Up(Up(std::fabs(loads(i)) + std::fabs(right)) + std::fabs(left));
    const double entry =
        Up(Up(std::fabs(computed) + Up(kAllowance * terms)) + kFloor);
    residuals = Up(residuals + entry);
    left = right;
  }
  const double solution_bound =
      (cells == 1) ? 0.0 : Up(Up(resistance * 0.25) * residuals);
  const double flux_bound =
      (cells == 1) ? 0.0 : Up(Up(2.0 * largest) * solution_bound);
  // The residuals were computed: they are charged also when the bound is
  // then refused (R10).
  work.residuals += interior;
  if (!std::isfinite(solution_bound) || !std::isfinite(flux_bound)) {
    return Status(ErrorCode::kNumerical, "the algebraic bound is not finite");
  }
  ++work.algebraic_bounds;
  bound = TridiagonalAlgebraicBound{solution_bound, flux_bound};
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_KERNELS_ESTIMATE_ALGEBRAIC_H_
