// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief kernels.phase_space: the discrete-velocity layout of phase-space
 *   intensities on a periodic uniform 1D grid, the upwind and Lax-Wendroff
 *   transport steps and the velocity and space moments, executed in a memory
 *   space of foundation.runtime (ADR 0012).
 *
 * Layout. A phase-space intensity has one value per cell centre and
 * discrete velocity. The values of one velocity are contiguous
 * (direction-major): value @f$f_{d,i}@f$ of velocity @f$d@f$ in cell
 * @f$i@f$ of @f$N@f$ cells is element @f$dN + i@f$. TransportStep() works on
 * the @f$N@f$ values of one velocity (View::Sub of the layout), Density() on
 * the whole layout.
 *
 * Scheme. For @f$f_t + v f_x = 0@f$ on a periodic grid of cell width
 * @f$h@f$ with time step @f$\Delta t@f$, the Courant number is
 * @f$r = v\Delta t/h@f$ and, with periodic neighbours
 * @f$f_{i\pm1}@f$, one step is
 * - upwind, @f$r \ge 0@f$: @f$f_i - r(f_i - f_{i-1})@f$;
 *   @f$r < 0@f$: @f$f_i - r(f_{i+1} - f_i)@f$ (first order);
 * - Lax-Wendroff: @f$f_i - \tfrac r2(f_{i+1} - f_{i-1}) +
 *   \tfrac{r^2}{2}(f_{i+1} - 2f_i + f_{i-1})@f$ (second order).
 * Both are stable for @f$|r| \le 1@f$, which TransportStep() requires.
 *
 * Execution. Every function runs its work with ParallelFor or
 * ParallelReduce in the space it is given, from the same source on the host
 * and on the device; the views must be in that space. On the host the work
 * completes before the call returns; TransportStep() and Density() may
 * return before device work completes (Launched): Fence() before reading or
 * releasing the views. MidpointMoment() completes before it returns. The
 * host and the device may round differently (the device compiler may
 * contract a product and a sum into one fused operation, and the order of
 * a device sum is unspecified), so results agree between spaces within a
 * tolerance, not bit for bit.
 *
 * One kind of translation unit. The functions are inline and call
 * ParallelFor, whose definition differs between translation units compiled
 * by the device compiler and the others (see parallel.h). A program must
 * therefore include this header only from translation units of one kind:
 * all compiled by the device compiler, or none.
 *
 * Numeric domain (docs/OS.md, "Numeric domain"). A nonzero Courant number
 * of magnitude below @f$2^{-500}@f$ and a length outside
 * @f$[2^{-500}, 2^{500}]@f$ are refused. The intensities, weights and test
 * values are arrays: that they are finite and zero or of magnitude in
 * @f$[2^{-500}, 2^{500}]@f$ is a documented precondition, not checked; for
 * other contents the results are unspecified but every access stays inside
 * the views. Density() and MidpointMoment() add their terms as they are:
 * where a product or a partial sum overflows or underflows, even for
 * in-domain inputs, the result is unspecified but every access stays inside
 * the views (docs/OS.md, "Intermediates"; no scaled evaluation).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_PHASE_SPACE_TRANSPORT_H_
#define IMCE_KERNELS_PHASE_SPACE_TRANSPORT_H_

#include <cmath>
#include <cstdint>
#include <functional>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/foundation/runtime/parallel.h"

namespace imce {

/**
 * @brief The transport scheme of TransportStep().
 * @ingroup imce_kernels
 */
enum class TransportScheme : std::uint8_t {
  /// First-order upwind differences.
  kUpwind,
  /// Second-order Lax-Wendroff differences.
  kLaxWendroff,
};

/**
 * @brief The smallest magnitude of a nonzero Courant number and of a length
 *   in the numeric domain, @f$2^{-500}@f$.
 * @ingroup imce_kernels
 */
inline constexpr double kPhaseSpaceSmallest = 0x1p-500;
/**
 * @brief The largest length in the numeric domain, @f$2^{500}@f$.
 * @ingroup imce_kernels
 */
inline constexpr double kPhaseSpaceLargest = 0x1p500;

namespace internal_phase_space {

/**
 * @brief Whether two views share memory.
 * @param[in] a A view.
 * @param[in] b A view.
 * @return `true` when both are nonempty and their element ranges overlap.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline bool SharesMemory(const View<double>& a,
                                       const View<double>& b) noexcept {
  if (a.size() == 0 || b.size() == 0) {
    return false;
  }
  const std::less<> before;
  return before(a.data(), b.data() + b.size()) &&
         before(b.data(), a.data() + a.size());
}

}  // namespace internal_phase_space

/**
 * @brief One explicit transport step of the values of one velocity on a
 *   periodic uniform grid: `out` = the scheme applied to `in` (file
 *   description), executed in `space`.
 * @param[in] space Where to execute; `in` and `out` must be in it.
 * @param[in] scheme The scheme.
 * @param[in] courant The Courant number @f$r = v\Delta t/h@f$.
 * @param[in] in The values at the cell centres before the step.
 * @param[out] out The values after the step.
 * @return Accepted (Launched::ok(); for the device not completion, see the
 *   file description); otherwise, by the argument checks, before any value
 *   is written:
 *   ErrorCode::kShape when `in` is empty or the sizes differ;
 *   ErrorCode::kInvalidArgument when `courant` is not finite, has magnitude
 *   above 1, is nonzero of magnitude below kPhaseSpaceSmallest, or when
 *   `out` shares memory with `in`; the failures of ParallelFor
 *   (ErrorCode::kMemoryAccess for a view not in `space`,
 *   ErrorCode::kUnavailable for the device without one, both before any
 *   write; a provider error may be reported after device work started).
 * @ingroup imce_kernels
 */
inline Launched TransportStep(MemorySpace space, TransportScheme scheme,
                              double courant, View<double> in,
                              View<double> out) noexcept {
  if (in.size() == 0 || out.size() != in.size()) {
    return Launched(Status(ErrorCode::kShape,
                           "a transport step needs nonempty values and "
                           "results of one size"));
  }
  if (!std::isfinite(courant) || std::fabs(courant) > 1.0 ||
      (courant != 0.0 && std::fabs(courant) < kPhaseSpaceSmallest)) {
    return Launched(Status(ErrorCode::kInvalidArgument,
                           "the Courant number must be finite, of magnitude "
                           "at most 1 and zero or at least 2^-500"));
  }
  if (internal_phase_space::SharesMemory(in, out)) {
    return Launched(Status(ErrorCode::kInvalidArgument,
                           "the results of a transport step must not share "
                           "memory with its values"));
  }
  const index_t n = in.size();
  const double r = courant;
  if (scheme == TransportScheme::kUpwind) {
    return ParallelFor(space, n, {in, out}, [=] IMCE_HOST_DEVICE(index_t i) {
      const index_t left = i == 0 ? n - 1 : i - 1;
      const index_t right = i + 1 == n ? 0 : i + 1;
      out[i] = r >= 0.0 ? in[i] - (r * (in[i] - in[left]))
                        : in[i] - (r * (in[right] - in[i]));
    });
  }
  const double half_r = 0.5 * r;
  const double half_r2 = 0.5 * r * r;
  return ParallelFor(space, n, {in, out}, [=] IMCE_HOST_DEVICE(index_t i) {
    const index_t left = i == 0 ? n - 1 : i - 1;
    const index_t right = i + 1 == n ? 0 : i + 1;
    out[i] = in[i] - (half_r * (in[right] - in[left])) +
             (half_r2 * ((in[right] - (2.0 * in[i])) + in[left]));
  });
}

/**
 * @brief The velocity moment @f$\rho_i = \sum_d w_d f_{d,i}@f$ of a
 *   direction-major layout (file description), executed in `space`.
 * @param[in] space Where to execute; the views must be in it.
 * @param[in] intensities The layout, `weights.size()` blocks of
 *   `density.size()` values.
 * @param[in] weights The weight of each velocity.
 * @param[out] density The moment in each cell.
 * @return Accepted (Launched::ok(); for the device not completion);
 *   otherwise, by the argument checks, before any value is written:
 *   ErrorCode::kShape when
 *   `weights` or `density` is empty or `intensities.size()` is not
 *   `weights.size() * density.size()`; ErrorCode::kInvalidArgument when
 *   `density` shares memory with `intensities` or `weights`; the failures
 *   of ParallelFor (see TransportStep()).
 * @ingroup imce_kernels
 */
inline Launched Density(MemorySpace space, View<double> intensities,
                        View<double> weights, View<double> density) noexcept {
  const index_t n = density.size();
  const index_t directions = weights.size();
  if (n == 0 || directions == 0 || directions > intensities.size() / n ||
      directions * n != intensities.size()) {
    return Launched(Status(ErrorCode::kShape,
                           "a density needs one block of cell values per "
                           "weight"));
  }
  if (internal_phase_space::SharesMemory(density, intensities) ||
      internal_phase_space::SharesMemory(density, weights)) {
    return Launched(Status(ErrorCode::kInvalidArgument,
                           "a density must not share memory with its "
                           "intensities or weights"));
  }
  return ParallelFor(space, n, {intensities, weights, density},
                     [=] IMCE_HOST_DEVICE(index_t i) {
                       double sum = 0.0;
                       for (index_t d = 0; d < directions; ++d) {
                         sum += weights[d] * intensities[(d * n) + i];
                       }
                       density[i] = sum;
                     });
}

/**
 * @brief The composite midpoint quadrature
 *   @f$\frac LN\sum_{i=0}^{N-1}\rho_i\varphi_i@f$ of a cell-centre density
 *   against cell-centre test values over a periodic grid of length
 *   @f$L@f$, evaluated in `space` with ParallelReduce.
 * @param[in] space Where to evaluate; the views must be in it.
 * @param[in] length The length @f$L@f$ of the grid.
 * @param[in] density The density @f$\rho_i@f$ at the @f$N@f$ cell centres.
 * @param[in] test The test values @f$\varphi_i@f$ at the same centres.
 * @return The quadrature (the order of the device sum is unspecified, see
 *   the file description); otherwise ErrorCode::kShape when `density` is
 *   empty or the sizes differ; ErrorCode::kInvalidArgument when `length`
 *   is not finite or outside [kPhaseSpaceSmallest, kPhaseSpaceLargest];
 *   the failures of ParallelReduce.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<double> MidpointMoment(MemorySpace space,
                                                   double length,
                                                   View<double> density,
                                                   View<double> test) noexcept {
  if (density.size() == 0 || test.size() != density.size()) {
    return Status(ErrorCode::kShape,
                  "a moment needs nonempty density and test values of one "
                  "size");
  }
  if (!std::isfinite(length) || length < kPhaseSpaceSmallest ||
      length > kPhaseSpaceLargest) {
    return Status(ErrorCode::kInvalidArgument,
                  "the length must be finite and in [2^-500, 2^500]");
  }
  const index_t n = density.size();
  Result<double> sum = ParallelReduce(
      space, n, {density, test},
      [=] IMCE_HOST_DEVICE(index_t i) { return density[i] * test[i]; });
  if (!sum.ok()) {
    return sum;
  }
  return (length / static_cast<double>(n)) * *sum;
}

}  // namespace imce

#endif  // IMCE_KERNELS_PHASE_SPACE_TRANSPORT_H_
