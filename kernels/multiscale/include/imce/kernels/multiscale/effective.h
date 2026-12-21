// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The effective (homogenised) coefficient of a periodic 1D
 *   coefficient: its harmonic mean over one period, and the counts of its
 *   work.
 *
 * Written from the mathematics (docs/mathematics/benchmarks.md, section B).
 * For @f$-(a(x/\varepsilon) u_\varepsilon')' = f@f$ in 1D with @f$a@f$
 * positive, bounded away from zero and of period @f$L@f$, the solutions
 * converge as @f$\varepsilon \to 0@f$ to the solution of the effective
 * problem @f$-(a^* u_0')' = f@f$ with the constant coefficient
 * @f[
 *   a^* = \Big( \frac{1}{L} \int_0^L \frac{dy}{a(y)} \Big)^{-1},
 * @f]
 * the harmonic mean of @f$a@f$ over one period. For
 * @f$a(y) = 2 + \sin(2\pi y / L)@f$ the mean of @f$1/a@f$ is
 * @f$1/\sqrt{2^2 - 1^2}@f$, so @f$a^* = \sqrt3@f$.
 *
 * EffectiveCoefficient() takes the period as a periodic UniformMesh of
 * @f$N@f$ cells of @f$[c, c + L]@f$ and evaluates the coefficient once at
 * each distinct node @f$x_i@f$ = UniformMesh::Node(@f$i@f$),
 * @f$i = 0, \dots, N - 1@f$, in that order:
 * @f[
 *   a^*_N = \frac{N}{S}, \qquad S = \sum_{i=0}^{N-1} \frac{1}{a(x_i)},
 * @f]
 * with @f$S@f$ summed in index order. This is @f$L@f$ divided by the
 * periodic trapezoidal rule of @f$N@f$ points applied to @f$1/a@f$ (the
 * rule of IntegratePeriodic() in kernels.quadrature), written without the
 * factor @f$L@f$ so that the period's length neither overflows nor
 * underflows the result. It is exact (in exact arithmetic) when @f$1/a@f$
 * is a trigonometric polynomial of degree below @f$N@f$ in
 * @f$2\pi y / L@f$, and for @f$1/a@f$ analytic in a strip around the real
 * axis its error decreases geometrically in @f$N@f$: for
 * @f$a = 2 + \sin(2\pi (y - c) / L)@f$,
 * @f$1 / a^*_N = \tfrac{1}{\sqrt3} \big(1 + 2 \sum_{m \ge 1}
 * (\sqrt3 - 2)^{mN} \cos(m N \pi / 2)\big)@f$, a relative error below
 * @f$3 (2 - \sqrt3)^N@f$ (below @f$10^{-17}@f$ for @f$N \ge 32@f$).
 * While every reciprocal @f$1/a(x_i)@f$ is a normal double, the rounding
 * of the reciprocals and of @f$S@f$ adds at most about @f$(N + 1) u@f$
 * relative to @f$a^*_N@f$ (@f$u = 2^{-53}@f$), plus the error of the
 * coefficient values themselves; a reciprocal below the normal range
 * (@f$a > 2^{1022}@f$) is rounded to an absolute @f$2^{-1075}@f$, a larger
 * relative error. The number of nodes is the caller's choice; the
 * function does not estimate its error.
 *
 * The coefficient is called on the calling thread, once per node in index
 * order; a value that is not positive and finite, a reciprocal or partial
 * sum that is not finite, or an effective coefficient that is not finite
 * ends the computation at once with kNumerical. The function is
 * `noexcept`: a coefficient, or the conversion of its result to `double`,
 * that throws ends the program (std::terminate), so no exception leaves it
 * (CODING_STANDARD 3.8). Host only.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MULTISCALE_EFFECTIVE_H_
#define IMCE_KERNELS_MULTISCALE_EFFECTIVE_H_

#include <cmath>

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/multiscale/work.h"
#include "imce/kernels/quadrature/integrate.h"

namespace imce {

/**
 * @brief The effective coefficient @f$a^*_N = N / \sum_{i<N} 1/a(x_i)@f$ of
 *   the periodic coefficient `coefficient` over the period that `period`
 *   meshes (see the file description).
 *
 * Checks first; a call refused by its checks calls nothing, changes and
 * charges nothing. Otherwise it charges one effective coefficient and one
 * coefficient evaluation per call of `coefficient` (@f$N@f$ on success),
 * and on failure also one failed effective coefficient. The periodicity of
 * the coefficient with the period of the mesh is the caller's statement;
 * it is not checked.
 * @param[in] coefficient The coefficient @f$a@f$, an Integrand.
 * @param[in] period A periodic mesh of one period, of @f$N@f$ cells.
 * @param[out] effective The effective coefficient; changed only on
 *   success.
 * @param[in,out] work The counts, increased as described.
 * @return OK, kInvalidArgument for a mesh that is not periodic, or
 *   kNumerical for a coefficient value that is not positive and finite, a
 *   reciprocal or partial sum that is not finite, or an effective
 *   coefficient that overflows (the computation stops at the first one).
 * @ingroup imce_kernels
 */
template <Integrand A>
[[nodiscard]] Status EffectiveCoefficient(A&& coefficient,
                                          const UniformMesh& period,
                                          double& effective,
                                          MultiscaleWork& work) noexcept {
  if (!period.periodic()) {
    return Status(ErrorCode::kInvalidArgument,
                  "the effective coefficient needs a periodic mesh of one "
                  "period");
  }
  ++work.effective_coefficients;
  const auto fail = [&work](const char* message) {
    ++work.failed_effective_coefficients;
    return Status(ErrorCode::kNumerical, message);
  };
  const extent_t points = period.cells();
  double sum = 0.0;
  for (index_t i = 0; i < points; ++i) {
    double point = period.Node(i);
    ++work.coefficient_evaluations;
    const double value = static_cast<double>(coefficient(point));
    if (!(value > 0.0) || !std::isfinite(value)) {
      return fail("the coefficient is not positive and finite");
    }
    const double inverse = 1.0 / value;
    if (!std::isfinite(inverse)) {
      return fail("the reciprocal of the coefficient overflows");
    }
    sum += inverse;
    if (!std::isfinite(sum)) {
      return fail("the sum of reciprocals overflows");
    }
  }
  const double result = static_cast<double>(points) / sum;
  if (!std::isfinite(result)) {
    return fail("the effective coefficient overflows");
  }
  effective = result;
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_KERNELS_MULTISCALE_EFFECTIVE_H_
