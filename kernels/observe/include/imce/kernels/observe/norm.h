// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Discrete norms of observation vectors and of mesh functions, the
 *   pointwise distance of two observations, and the integral of a mesh
 *   function.
 * For a vector @f$x \in \mathbb{R}^n@f$ (an observation, for example):
 * @f$\|x\|_\infty = \max_i |x_i|@f$, @f$\|x\|_1 = \sum_i |x_i|@f$ and
 * @f$\|x\|_2 = (\sum_i x_i^2)^{1/2}@f$, with @f$\|x\| = 0@f$ for
 * @f$n = 0@f$. The distance of two observations is the norm of their
 * pointwise difference, @f$\|a - b\|@f$; for the maximum norm this is
 * @f$\max_i |a_i - b_i|@f$, never the difference of the two peaks
 * (docs/mathematics/benchmarks.md section A). For values @f$v_i@f$ on the
 * @f$N@f$ cells of a uniform mesh of width @f$h@f$ (cell averages or
 * centre values), the mesh norms are @f$\|v\|_{h,\infty} = \max_i |v_i|@f$,
 * @f$\|v\|_{h,1} = h \sum_i |v_i|@f$ and
 * @f$\|v\|_{h,2} = (h \sum_i v_i^2)^{1/2}@f$, and the integral is
 * @f$h \sum_i v_i@f$ (the midpoint rule for centre values, the exact
 * integral of the piecewise-constant function of cell averages), with
 * @f$h@f$ the mesh's rounded `width()`. The same norms and integral are
 * taken on a uniform GridAxis of kernels.mesh (tensor_grid.h) with
 * @f$h = (x_N - x_0) / N@f$ rounded: for the axis of a UniformMesh
 * (MakeAxis()) or one made by MakeUniformAxis() with the mesh's ends,
 * cells and boundary, this is the mesh's `width()`, so both overloads
 * return the same bits. An axis that is not uniform is refused (its cells
 * differ in width; weighted mesh norms are not provided). The UniformMesh
 * overloads are kept unchanged and do not go through a GridAxis, so they
 * allocate nothing.
 *
 * The norms are formed from the values scaled by the power of two
 * @f$2^{-e}@f$ that brings the largest magnitude into @f$[\tfrac12, 1)@f$,
 * so no partial sum overflows; a scaled value or square that underflows
 * changes a norm by less than its stated bound, since the largest scaled
 * term is at least @f$\tfrac14@f$. The integral is summed with
 * compensation from the values scaled by @f$2^{-k}@f$ with
 * @f$k = \max(0, e + b + 2 - 1024)@f$, where @f$2^{e-1} \le \max_i |v_i| <
 * 2^e@f$ and @f$2^{b-1} \le N < 2^b@f$: enough to keep every partial sum
 * below @f$2^{1024}@f$, and no scaling at all when
 * @f$\max_i |v_i| < 2^{1022 - b}@f$, when the scaling loses no bit of any
 * value (the compensated sum itself may still round a small residual
 * away, within its bound); with @f$k > 0@f$ a value's bits below
 * @f$2^{k-1074}@f$ may be lost, which is within the second term of the
 * integral's bound. The width and the sum are split into fraction and
 * exponent and the exponents are applied once, at the end. A result whose
 * computed value is not finite is a failure (ErrorCode::kNumerical), not
 * infinity; an exact result just above the largest double may instead be
 * returned as a finite value within its stated bound (the largest double, for
 * example).
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_OBSERVE_NORM_H_
#define IMCE_KERNELS_OBSERVE_NORM_H_

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/mesh/tensor_grid.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/observe/work.h"

namespace imce {

/**
 * @brief Which discrete norm.
 * @ingroup imce_kernels
 */
enum class NormKind : std::uint8_t {
  kMax,  ///< The maximum norm, @f$\max_i |x_i|@f$.
  kOne,  ///< The one-norm, @f$\sum_i |x_i|@f$ (times @f$h@f$ on a mesh).
  kTwo,  ///< The two-norm, @f$(\sum_i x_i^2)^{1/2}@f$ (with @f$h@f$ inside).
};

namespace internal_kernels_observe_norm {

/**
 * @brief What a reduction computes.
 */
enum class Reduction : std::uint8_t {
  kMax,      ///< The largest magnitude.
  kAbsSum,   ///< The sum of the magnitudes.
  kSquares,  ///< The square root of the sum of the squares.
  kSum,      ///< The signed sum, compensated.
};

/**
 * @brief The reduction of a norm kind.
 * @param[in] kind The kind, one of NormKind.
 * @return The reduction.
 */
[[nodiscard]] inline Reduction ReductionOf(NormKind kind) noexcept {
  switch (kind) {
    case NormKind::kOne:
      return Reduction::kAbsSum;
    case NormKind::kTwo:
      return Reduction::kSquares;
    case NormKind::kMax:
    default:
      return Reduction::kMax;
  }
}

/**
 * @brief Whether `kind` names a norm.
 * @param[in] kind The kind.
 * @return Whether it is one of the enumerators.
 */
[[nodiscard]] inline bool IsNorm(NormKind kind) noexcept {
  return kind == NormKind::kMax || kind == NormKind::kOne ||
         kind == NormKind::kTwo;
}

/**
 * @brief The operands of a reduction: @f$x_i@f$, or @f$a_i - b_i@f$ when a
 *   second vector is given.
 */
struct Operands {
  ArrayView<double, 1> first;   ///< @f$x@f$ or @f$a@f$.
  ArrayView<double, 1> second;  ///< @f$b@f$; read only when `difference`.
  bool difference = false;      ///< Whether the operand is @f$a_i - b_i@f$.

  /// @return the number of operands.
  [[nodiscard]] index_t size() const noexcept { return first.size(); }
  /// @return the number of values read.
  [[nodiscard]] std::uint64_t values() const noexcept {
    const auto n = static_cast<std::uint64_t>(first.size());
    return difference ? 2 * n : n;
  }
  /// @param[in] i The index. @return the operand @f$i@f$, as rounded.
  [[nodiscard]] double operator()(index_t i) const noexcept {
    return difference ? first(i) - second(i) : first(i);
  }
};

/**
 * @brief Two doubles whose exact sum is the sum of two others: the rounded
 *   sum and its error (Knuth's TwoSum).
 */
struct TwoSumResult {
  double sum;    ///< The rounded sum.
  double error;  ///< The exact error of the rounding.
};

/**
 * @brief Knuth's TwoSum: @f$s + e = a + b@f$ exactly, @f$s = fl(a + b)@f$,
 *   when no intermediate overflows.
 * @param[in] a One summand.
 * @param[in] b The other.
 * @return The sum and its error.
 */
[[nodiscard]] inline TwoSumResult TwoSum(double a, double b) noexcept {
  const double sum = a + b;
  const double other = sum - a;
  const double error = (a - (sum - other)) + (b - other);
  return {sum, error};
}

/**
 * @brief The scaled reduction @f$S@f$ of the operands divided by
 *   @f$2^{e}@f$ (see the file description).
 * @param[in] reduction What to compute (not kMax).
 * @param[in] operands The operands, all finite with finite differences.
 * @param[in] exponent @f$e@f$, the scaling exponent (see Reduce()).
 * @return @f$S@f$: @f$\sum |y_i|@f$, @f$\sum y_i^2@f$ or the compensated
 *   @f$\sum y_i@f$ (Ogita, Rump and Oishi's Sum2) of
 *   @f$y_i = 2^{-e} x_i@f$.
 */
[[nodiscard]] inline double ScaledSum(Reduction reduction,
                                      const Operands& operands,
                                      int exponent) noexcept {
  double sum = 0.0;
  double correction = 0.0;
  for (index_t i = 0; i < operands.size(); ++i) {
    const double y = std::ldexp(operands(i), -exponent);
    switch (reduction) {
      case Reduction::kAbsSum:
        sum += std::fabs(y);
        break;
      case Reduction::kSquares:
        sum += y * y;
        break;
      case Reduction::kSum:
      case Reduction::kMax:
      default: {
        const TwoSumResult step = TwoSum(sum, y);
        sum = step.sum;
        correction += step.error;
        break;
      }
    }
  }
  return sum + correction;
}

/**
 * @brief The reduction of the operands times a width @f$h@f$ (see the file
 *   description).
 * @param[in] reduction What to compute.
 * @param[in] operands The operands.
 * @param[in] width @f$h > 0@f$, finite; 1 for a vector norm.
 * @param[out] result The result; written only on success.
 * @return OK, or kNumerical when an operand value or difference is not
 *   finite or the computed result is not.
 */
[[nodiscard]] inline Status Reduce(Reduction reduction,
                                   const Operands& operands, double width,
                                   double& result) noexcept {
  double largest = 0.0;
  bool finite = true;
  for (index_t i = 0; i < operands.size(); ++i) {
    const double x = operands.first(i);
    const double y = operands.difference ? operands.second(i) : 0.0;
    if (!std::isfinite(x) || !std::isfinite(y)) {
      finite = false;
      continue;
    }
    largest = std::fmax(largest, std::fabs(operands(i)));
  }
  if (!finite) {
    return Status(ErrorCode::kNumerical, "a value is not finite");
  }
  if (!std::isfinite(largest)) {
    return Status(ErrorCode::kNumerical, "a difference is not finite");
  }
  if (reduction == Reduction::kMax || largest == 0.0) {
    result = largest;
    return Status::Ok();
  }
  int exponent = 0;
  static_cast<void>(std::frexp(largest, &exponent));
  if (reduction == Reduction::kSum) {
    // Every partial sum and TwoSum intermediate is at most 4 N max |v| in
    // magnitude, below 2^(exponent + bit_width(N) + 2) after the scaling.
    const int bits =
        std::bit_width(static_cast<std::uint64_t>(operands.size()));
    exponent = std::max(0, exponent + bits + 2 - 1024);
  }
  const double sum = ScaledSum(reduction, operands, exponent);
  int width_exponent = 0;
  double fraction = std::frexp(width, &width_exponent);
  double value = 0.0;
  if (reduction == Reduction::kSquares) {
    // sqrt(f 2^w S) 2^e with w even: sqrt(f S) 2^(e + w/2).
    if (width_exponent % 2 != 0) {
      fraction *= 2.0;
      --width_exponent;
    }
    value =
        std::ldexp(std::sqrt(fraction * sum), exponent + (width_exponent / 2));
  } else {
    // The sum (subnormal, perhaps, for an integral) split into fraction and
    // exponent as well: the product of the fractions is at least 1/4 in
    // magnitude, so it rounds once, relatively, and cannot underflow.
    int sum_exponent = 0;
    const double sum_fraction = std::frexp(sum, &sum_exponent);
    value = std::ldexp(fraction * sum_fraction,
                       exponent + width_exponent + sum_exponent);
  }
  if (!std::isfinite(value)) {
    return Status(ErrorCode::kNumerical, "the result does not fit a double");
  }
  result = value;
  return Status::Ok();
}

/**
 * @brief Checks a host vector and the work's room, then reduces and
 *   charges (the common body of the public functions).
 * @param[in] reduction What to compute.
 * @param[in] operands The operands.
 * @param[in] width @f$h@f$.
 * @param[out] result The result; written only on success.
 * @param[in,out] work The counts.
 * @return OK, a refusal, or kNumerical.
 */
[[nodiscard]] inline Status ReduceCharged(Reduction reduction,
                                          const Operands& operands,
                                          double width, double& result,
                                          ObserveWork& work) noexcept {
  if (operands.first.space() != MemorySpace::kHost ||
      (operands.difference && operands.second.space() != MemorySpace::kHost)) {
    return Status(ErrorCode::kMemoryAccess,
                  "the values must be in host memory");
  }
  if (!internal_kernels_observe_work::HasRoom(work, operands.values(), 0)) {
    return Status(ErrorCode::kOverflow, "the work counts would overflow");
  }
  double value = 0.0;
  Status status = Reduce(reduction, operands, width, value);
  if (!status.ok()) {
    internal_kernels_observe_work::ChargeFailure(operands.values(), work);
    return status;
  }
  result = value;
  work.values_read += operands.values();
  ++work.calls;
  return Status::Ok();
}

}  // namespace internal_kernels_observe_norm

/**
 * @brief The norm @f$\|x\|@f$ of a vector (see the file description).
 *
 * The maximum norm is exact. The one- and two-norms are formed from the
 * scaled values (see the file description) and, for a result of at least
 * @f$2^{-1022}@f$, are within @f$(n + 2)\,2^{-53}@f$ of the exact norm,
 * relatively.
 * @param[in] kind The norm.
 * @param[in] x The vector, in host memory; may be empty (norm 0).
 * @param[out] norm The norm; written only on success.
 * @param[in,out] work Gains the @f$n@f$ values read and one call (on
 *   kNumerical, the values and one failed call).
 * @retval ErrorCode::kOk the norm is written.
 * @retval ErrorCode::kInvalidArgument `kind` names no norm.
 * @retval ErrorCode::kMemoryAccess `x` is not in host memory.
 * @retval ErrorCode::kOverflow a count of `work` would overflow.
 * @retval ErrorCode::kNumerical a value is not finite, or the computed
 *   norm is not (see the file description).
 * Each refusal (not kNumerical) reads nothing and charges nothing.
 * @note Runs on the host only.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status VectorNorm(NormKind kind,
                                       const ArrayView<double, 1>& x,
                                       double& norm,
                                       ObserveWork& work) noexcept {
  if (!internal_kernels_observe_norm::IsNorm(kind)) {
    return Status(ErrorCode::kInvalidArgument, "the kind names no norm");
  }
  return internal_kernels_observe_norm::ReduceCharged(
      internal_kernels_observe_norm::ReductionOf(kind), {x, {}, false}, 1.0,
      norm, work);
}

/**
 * @brief The distance @f$\|a - b\|@f$ of two observations: the norm of
 *   their pointwise difference (see the file description).
 *
 * Each difference @f$a_i - b_i@f$ is rounded once; the norm of the rounded
 * differences is as in VectorNorm(), so the maximum distance is the
 * largest rounded difference exactly, and the one- and two-norm distances
 * are within @f$(n + 3)\,2^{-53}@f$ of the exact ones, relatively, for a
 * result of at least @f$2^{-1022}@f$.
 * @param[in] kind The norm.
 * @param[in] a One observation, in host memory.
 * @param[in] b The other, with as many elements, in host memory.
 * @param[out] distance The distance; written only on success.
 * @param[in,out] work Gains the @f$2n@f$ values read and one call (on
 *   kNumerical, the values and one failed call).
 * @retval ErrorCode::kOk the distance is written.
 * @retval ErrorCode::kInvalidArgument `kind` names no norm.
 * @retval ErrorCode::kShape `a` and `b` differ in length.
 * @retval ErrorCode::kMemoryAccess `a` or `b` is not in host memory.
 * @retval ErrorCode::kOverflow a count of `work` would overflow.
 * @retval ErrorCode::kNumerical a value or a computed difference is not
 *   finite, or the computed distance is not (see the file description).
 * Each refusal (not kNumerical) reads nothing and charges nothing.
 * @note Runs on the host only.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status DistanceNorm(NormKind kind,
                                         const ArrayView<double, 1>& a,
                                         const ArrayView<double, 1>& b,
                                         double& distance,
                                         ObserveWork& work) noexcept {
  if (!internal_kernels_observe_norm::IsNorm(kind)) {
    return Status(ErrorCode::kInvalidArgument, "the kind names no norm");
  }
  if (a.size() != b.size()) {
    return Status(ErrorCode::kShape, "the observations differ in length");
  }
  return internal_kernels_observe_norm::ReduceCharged(
      internal_kernels_observe_norm::ReductionOf(kind), {a, b, true}, 1.0,
      distance, work);
}

/**
 * @brief The mesh norm @f$\|v\|_{h}@f$ of values on the cells of a uniform
 *   mesh (see the file description).
 *
 * The maximum norm is exact; the one- and two-norms are within
 * @f$(N + 3)\,2^{-53}@f$ of the exact mesh norm with the rounded width,
 * relatively, for a result of at least @f$2^{-1022}@f$.
 * @param[in] kind The norm.
 * @param[in] mesh The mesh (bounded or periodic: @f$N@f$ cells either way).
 * @param[in] values One value per cell, in host memory.
 * @param[out] norm The norm; written only on success.
 * @param[in,out] work Gains the @f$N@f$ values read and one call (on
 *   kNumerical, the values and one failed call).
 * @retval ErrorCode::kOk the norm is written.
 * @retval ErrorCode::kInvalidArgument `kind` names no norm.
 * @retval ErrorCode::kShape `values` has not one element per cell.
 * @retval ErrorCode::kMemoryAccess `values` is not in host memory.
 * @retval ErrorCode::kOverflow a count of `work` would overflow.
 * @retval ErrorCode::kNumerical a value is not finite, or the computed
 *   norm is not (see the file description).
 * Each refusal (not kNumerical) reads nothing and charges nothing.
 * @note Runs on the host only.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status MeshNorm(NormKind kind, const UniformMesh& mesh,
                                     const ArrayView<double, 1>& values,
                                     double& norm, ObserveWork& work) noexcept {
  if (!internal_kernels_observe_norm::IsNorm(kind)) {
    return Status(ErrorCode::kInvalidArgument, "the kind names no norm");
  }
  if (values.size() != mesh.cells()) {
    return Status(ErrorCode::kShape, "there is one value per cell");
  }
  return internal_kernels_observe_norm::ReduceCharged(
      internal_kernels_observe_norm::ReductionOf(kind), {values, {}, false},
      mesh.width(), norm, work);
}

/**
 * @brief The integral @f$h \sum_i v_i@f$ of values on the cells of a
 *   uniform mesh (see the file description).
 *
 * The scaled values are summed with compensation (Sum2 of Ogita, Rump and
 * Oishi), so the error is at most @f$2^{-52} |I| + N^2\,2^{-105}\,h
 * \sum_i |v_i| + 2^{-1075}@f$, for @f$I = h \sum_i v_i@f$ exactly with the
 * rounded width (the last term for a subnormal result).
 * @param[in] mesh The mesh.
 * @param[in] values One value per cell, in host memory.
 * @param[out] integral The integral; written only on success.
 * @param[in,out] work Gains the @f$N@f$ values read and one call (on
 *   kNumerical, the values and one failed call).
 * @retval ErrorCode::kOk the integral is written.
 * @retval ErrorCode::kShape `values` has not one element per cell.
 * @retval ErrorCode::kMemoryAccess `values` is not in host memory.
 * @retval ErrorCode::kOverflow a count of `work` would overflow.
 * @retval ErrorCode::kNumerical a value is not finite, or the computed
 *   integral is not (see the file description).
 * Each refusal (not kNumerical) reads nothing and charges nothing.
 * @note Runs on the host only.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status MeshIntegral(const UniformMesh& mesh,
                                         const ArrayView<double, 1>& values,
                                         double& integral,
                                         ObserveWork& work) noexcept {
  if (values.size() != mesh.cells()) {
    return Status(ErrorCode::kShape, "there is one value per cell");
  }
  return internal_kernels_observe_norm::ReduceCharged(
      internal_kernels_observe_norm::Reduction::kSum, {values, {}, false},
      mesh.width(), integral, work);
}

namespace internal_kernels_observe_norm {
/**
 * @brief The width of a uniform axis as the mesh norms use it, or a
 *   refusal.
 * @param[in] axis The axis.
 * @param[out] width @f$(x_N - x_0) / N@f$ rounded.
 * @return OK; kInvalidArgument for an axis without cells or not uniform.
 */
[[nodiscard]] inline Status UniformWidth(const GridAxis& axis,
                                         double& width) noexcept {
  if (axis.cells() == 0) {
    return Status(ErrorCode::kInvalidArgument, "the axis has no cells");
  }
  if (!axis.uniform()) {
    return Status(ErrorCode::kInvalidArgument, "the axis is not uniform");
  }
  width = (axis.upper() - axis.lower()) / static_cast<double>(axis.cells());
  return Status::Ok();
}
}  // namespace internal_kernels_observe_norm

/**
 * @brief The mesh norm @f$\|v\|_{h}@f$ of values on the cells of a uniform
 *   GridAxis (see the file description): the same bits as MeshNorm() of
 *   the UniformMesh with the axis's ends, cells and boundary.
 * @param[in] kind The norm.
 * @param[in] axis The axis: uniform, with @f$N \ge 1@f$ cells (bounded or
 *   periodic).
 * @param[in] values One value per cell, in host memory.
 * @param[out] norm The norm; written only on success.
 * @param[in,out] work As for the UniformMesh overload.
 * @retval ErrorCode::kOk the norm is written.
 * @retval ErrorCode::kInvalidArgument `kind` names no norm, or the axis
 *   has no cells or is not uniform.
 * @retval ErrorCode::kShape `values` has not one element per cell.
 * @retval ErrorCode::kMemoryAccess `values` is not in host memory.
 * @retval ErrorCode::kOverflow a count of `work` would overflow.
 * @retval ErrorCode::kNumerical a value is not finite, or the computed
 *   norm is not (see the file description).
 * Each refusal (not kNumerical) reads nothing and charges nothing.
 * @note Runs on the host only.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status MeshNorm(NormKind kind, const GridAxis& axis,
                                     const ArrayView<double, 1>& values,
                                     double& norm, ObserveWork& work) noexcept {
  if (!internal_kernels_observe_norm::IsNorm(kind)) {
    return Status(ErrorCode::kInvalidArgument, "the kind names no norm");
  }
  double width = 0.0;
  if (Status checked = internal_kernels_observe_norm::UniformWidth(axis, width);
      !checked.ok()) {
    return checked;
  }
  if (values.size() != axis.cells()) {
    return Status(ErrorCode::kShape, "there is one value per cell");
  }
  return internal_kernels_observe_norm::ReduceCharged(
      internal_kernels_observe_norm::ReductionOf(kind), {values, {}, false},
      width, norm, work);
}

/**
 * @brief The integral @f$h \sum_i v_i@f$ of values on the cells of a
 *   uniform GridAxis (see the file description): the same bits as
 *   MeshIntegral() of the UniformMesh with the axis's ends, cells and
 *   boundary.
 * @param[in] axis The axis: uniform, with @f$N \ge 1@f$ cells.
 * @param[in] values One value per cell, in host memory.
 * @param[out] integral The integral; written only on success.
 * @param[in,out] work As for the UniformMesh overload.
 * @retval ErrorCode::kOk the integral is written.
 * @retval ErrorCode::kInvalidArgument the axis has no cells or is not
 *   uniform.
 * @retval ErrorCode::kShape `values` has not one element per cell.
 * @retval ErrorCode::kMemoryAccess `values` is not in host memory.
 * @retval ErrorCode::kOverflow a count of `work` would overflow.
 * @retval ErrorCode::kNumerical a value is not finite, or the computed
 *   integral is not (see the file description).
 * Each refusal (not kNumerical) reads nothing and charges nothing.
 * @note Runs on the host only.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status MeshIntegral(const GridAxis& axis,
                                         const ArrayView<double, 1>& values,
                                         double& integral,
                                         ObserveWork& work) noexcept {
  double width = 0.0;
  if (Status checked = internal_kernels_observe_norm::UniformWidth(axis, width);
      !checked.ok()) {
    return checked;
  }
  if (values.size() != axis.cells()) {
    return Status(ErrorCode::kShape, "there is one value per cell");
  }
  return internal_kernels_observe_norm::ReduceCharged(
      internal_kernels_observe_norm::Reduction::kSum, {values, {}, false},
      width, integral, work);
}

}  // namespace imce

#endif  // IMCE_KERNELS_OBSERVE_NORM_H_
