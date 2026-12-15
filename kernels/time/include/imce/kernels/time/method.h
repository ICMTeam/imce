// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The one-step methods of kernels.time for @f$u' = f(t, u)@f$:
 *   forward Euler, backward Euler and Heun-Euler 2(1); their order, their
 *   stability predicate on a relaxation time and their amplification
 *   factor.
 * Written from the mathematics (docs/mathematics/benchmarks.md, section
 * A). On the scalar relaxation @f$u' = -u/\varepsilon@f$ one step of
 * size @f$\Delta t@f$ multiplies @f$u@f$ by the amplification factor
 * @f$R(-r)@f$, @f$r = \Delta t/\varepsilon@f$: @f$1 - r@f$ for forward
 * Euler, @f$1/(1 + r)@f$ for backward Euler and @f$1 - r + r^2/2@f$ for
 * Heun's method. A perturbation of the state is multiplied by the same
 * factor, since the step is linear in @f$u@f$. The explicit methods are
 * stable, @f$|R| < 1@f$, exactly for @f$0 < r < 2@f$; backward Euler for
 * every @f$r > 0@f$. The stability predicate of a method is this
 * condition with @f$\varepsilon@f$ the relaxation time the problem
 * declares (its fastest decay time); explicit steps outside it are
 * refused (step.h, integrate.h).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_TIME_METHOD_H_
#define IMCE_KERNELS_TIME_METHOD_H_

#include <cmath>
#include <cstdint>
#include <limits>
#include <string_view>

namespace imce {

/**
 * @brief A one-step method of kernels.time.
 * @ingroup imce_kernels
 */
enum class OdeMethod : std::uint8_t {
  /// Forward Euler, @f$u_{n+1} = u_n + \Delta t\, f(t_n, u_n)@f$; order
  /// 1, explicit.
  kForwardEuler,
  /// Backward Euler, @f$u_{n+1} = u_n + \Delta t\, f(t_{n+1}, u_{n+1})@f$,
  /// solved by Newton's method; order 1, implicit.
  kBackwardEuler,
  /// Heun-Euler 2(1): Heun's method (order 2, explicit) with the forward
  /// Euler predictor as its embedded order-1 solution; the difference of
  /// the two is a local error indicator for step control only (E5).
  kHeunEuler21,
};

/**
 * @brief What a method is: the facts its method card states.
 * @ingroup imce_kernels
 */
struct OdeMethodTraits {
  /// The method's identifier, as in benchmarks/references/A/cases.json.
  std::string_view id;
  /// The order of the solution it delivers.
  int order = 0;
  /// Whether every stage is explicit.
  bool is_explicit = false;
  /// The order of the embedded solution, 0 for none.
  int embedded_order = 0;
};

/**
 * @brief Describes a method.
 * @param[in] method The method.
 * @return Its traits: `forward_euler` (1, explicit), `backward_euler`
 *   (1, implicit), `heun_euler_21` (2, explicit, embedded order 1).
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr OdeMethodTraits DescribeOdeMethod(
    OdeMethod method) noexcept {
  switch (method) {
    case OdeMethod::kForwardEuler:
      return {"forward_euler", 1, true, 0};
    case OdeMethod::kBackwardEuler:
      return {"backward_euler", 1, false, 0};
    case OdeMethod::kHeunEuler21:
      return {"heun_euler_21", 2, true, 1};
  }
  return {};
}

/**
 * @brief Whether a value of OdeMethod names a method.
 * @param[in] method The value.
 * @return Whether it is one of the enumerators (a value cast from another
 *   integer is not).
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr bool IsOdeMethod(OdeMethod method) noexcept {
  return DescribeOdeMethod(method).order > 0;
}

/**
 * @brief Whether a relaxation time is valid: positive and not NaN
 *   (@f$+\infty@f$ declares that the problem has no decaying mode).
 * @param[in] relaxation_time @f$\varepsilon@f$.
 * @return Whether @f$\varepsilon > 0@f$.
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr bool IsRelaxationTime(double relaxation_time) noexcept {
  return relaxation_time > 0.0;  // false for NaN
}

/**
 * @brief The stability predicate of a method on a relaxation time.
 * Explicit methods: @f$r = \Delta t/\varepsilon < 2@f$, evaluated exactly
 * as @f$\Delta t < 2\varepsilon@f$ (doubling is exact in binary floating
 * point, below overflow); always true for @f$\varepsilon = +\infty@f$.
 * Backward Euler: always true.
 * @param[in] method The method.
 * @param[in] step @f$\Delta t > 0@f$, finite.
 * @param[in] relaxation_time @f$\varepsilon@f$, IsRelaxationTime().
 * @return Whether the step satisfies the predicate; false for a step or
 *   relaxation time outside its domain and for a value that names no
 *   method (IsOdeMethod()).
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr bool IsStableStep(OdeMethod method, double step,
                                          double relaxation_time) noexcept {
  if (!(step > 0.0) || step == std::numeric_limits<double>::infinity() ||
      !IsRelaxationTime(relaxation_time) || !IsOdeMethod(method)) {
    return false;
  }
  if (!DescribeOdeMethod(method).is_explicit) {
    return true;
  }
  // 2 eps overflows to +inf for eps above half the largest double, where
  // every finite step is stable: the comparison stays right.
  return step < 2.0 * relaxation_time;
}

/**
 * @brief The amplification factor of one step on
 *   @f$u' = -u/\varepsilon@f$ with @f$r = \Delta t/\varepsilon@f$.
 * @param[in] method The method.
 * @param[in] r @f$r \ge 0@f$.
 * @return @f$1 - r@f$ (forward Euler), @f$1/(1 + r)@f$ (backward Euler)
 *   or @f$1 - r + r^2/2@f$ (Heun's method, the solution Heun-Euler 2(1)
 *   delivers); NaN for a negative or NaN `r` and for a value that names
 *   no method.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline double AmplificationFactor(OdeMethod method,
                                                double r) noexcept {
  if (!(r >= 0.0)) {
    return std::nan("");
  }
  switch (method) {
    case OdeMethod::kForwardEuler:
      return 1.0 - r;
    case OdeMethod::kBackwardEuler:
      return 1.0 / (1.0 + r);
    case OdeMethod::kHeunEuler21:
      return 1.0 - r + (0.5 * r * r);
  }
  return std::nan("");
}

}  // namespace imce

#endif  // IMCE_KERNELS_TIME_METHOD_H_
