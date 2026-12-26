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
 * Sums. Density() and MidpointMoment() add their terms (products of two
 * array values) in two groups: terms of magnitude below @f$2^{900}@f$ as
 * they are, larger terms scaled by @f$2^{-100}@f$ (exact). Neither group can
 * overflow for in-domain contents (each term is at most @f$2^{1000}@f$, and
 * there are fewer than @f$2^{63}@f$ terms), and no scaled term is subnormal;
 * the groups are combined with the length factor so that the result
 * overflows only when the rounded result itself exceeds the largest double.
 * Each group is an ordinary floating-point sum (in an unspecified order on
 * the device), so the result is backward stable (docs/OS.md, "Numeric
 * domain"), apart from the rounding of a result in the subnormal range.
 *
 * Numeric domain (docs/OS.md, "Numeric domain"). A nonzero Courant number
 * of magnitude below @f$2^{-500}@f$ and a length outside
 * @f$[2^{-500}, 2^{500}]@f$ are refused. The intensities, weights and test
 * values are arrays: that they are finite and zero or of magnitude in
 * @f$[2^{-500}, 2^{500}]@f$ is a documented precondition, not checked; for
 * other contents the results are unspecified but every access stays inside
 * the views.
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

/**
 * @brief Terms of at least this magnitude are summed in the scaled group
 *   (file description, "Sums"), @f$2^{900}@f$.
 * @ingroup imce_kernels
 */
inline constexpr double kLargeTerm = 0x1p900;
/**
 * @brief The scale of the large group, @f$2^{-100}@f$.
 * @ingroup imce_kernels
 */
inline constexpr double kLargeScale = 0x1p-100;
/**
 * @brief The inverse of kLargeScale, @f$2^{100}@f$.
 * @ingroup imce_kernels
 */
inline constexpr double kLargeUnscale = 0x1p100;

/**
 * @brief The magnitude of a value, callable on the host and the device.
 * @param[in] value A value.
 * @return @f$|x|@f$ (a NaN for a NaN).
 * @ingroup imce_kernels
 */
[[nodiscard]] IMCE_HOST_DEVICE inline double Magnitude(double value) noexcept {
  return value < 0.0 ? -value : value;
}

/**
 * @brief The small-group part of a term: the term when its magnitude is
 *   below kLargeTerm, else 0.
 * @param[in] term A term.
 * @return The part.
 * @ingroup imce_kernels
 */
[[nodiscard]] IMCE_HOST_DEVICE inline double SmallPart(double term) noexcept {
  return Magnitude(term) < kLargeTerm ? term : 0.0;
}

/**
 * @brief The large-group part of a term: the term times kLargeScale when its
 *   magnitude is at least kLargeTerm (or it is a NaN), else 0.
 * @param[in] term A term.
 * @return The part.
 * @ingroup imce_kernels
 */
[[nodiscard]] IMCE_HOST_DEVICE inline double LargePart(double term) noexcept {
  return Magnitude(term) < kLargeTerm ? 0.0 : term * kLargeScale;
}

/**
 * @brief @f$c\,(s + 2^{100} l)@f$ for the small-group sum @f$s@f$ and the
 *   scaled large-group sum @f$l@f$, without an intermediate overflow: a
 *   nonzero @f$l@f$ has magnitude at least @f$2^{748}@f$ (a sum of scaled
 *   terms of magnitude at least @f$2^{800}@f$), so @f$s\,2^{-100}@f$ loses
 *   nothing that matters beside it.
 * @param[in] c The factor: 1, or a length over a number of cells, in
 *   @f$[2^{-563}, 2^{500}]@f$.
 * @param[in] small The small-group sum.
 * @param[in] large The large-group sum.
 * @return The combination.
 * @ingroup imce_kernels
 */
[[nodiscard]] IMCE_HOST_DEVICE inline double Combine(double c, double small,
                                                     double large) noexcept {
  if (large == 0.0) {
    return c * small;
  }
  return (c * kLargeUnscale) * ((small * kLargeScale) + large);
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
 *   of ParallelFor (see TransportStep()). The sum is formed as the file
 *   description, "Sums", says.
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
  return ParallelFor(
      space, n, {intensities, weights, density},
      [=] IMCE_HOST_DEVICE(index_t i) {
        double small = 0.0;
        double large = 0.0;
        for (index_t d = 0; d < directions; ++d) {
          const double term = weights[d] * intensities[(d * n) + i];
          small += internal_phase_space::SmallPart(term);
          large += internal_phase_space::LargePart(term);
        }
        density[i] = internal_phase_space::Combine(1.0, small, large);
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
 *   the failures of ParallelReduce. The sum is formed as the file
 *   description, "Sums", says (two ParallelReduce passes).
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
  Result<double> small = ParallelReduce(
      space, n, {density, test}, [=] IMCE_HOST_DEVICE(index_t i) {
        return internal_phase_space::SmallPart(density[i] * test[i]);
      });
  if (!small.ok()) {
    return small;
  }
  Result<double> large = ParallelReduce(
      space, n, {density, test}, [=] IMCE_HOST_DEVICE(index_t i) {
        return internal_phase_space::LargePart(density[i] * test[i]);
      });
  if (!large.ok()) {
    return large;
  }
  return internal_phase_space::Combine(length / static_cast<double>(n), *small,
                                       *large);
}

}  // namespace imce

#endif  // IMCE_KERNELS_PHASE_SPACE_TRANSPORT_H_
