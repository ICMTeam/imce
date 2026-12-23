// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Reducers for ParallelReduce over an ExecutionContext: sum, min,
 *   max, argmin, argmax and user-defined joins (execution model 2).
 *
 * A reducer turns each term into a partial value (Lift()), combines two
 * partial values (Join()) and starts from Identity(). ParallelReduce
 * evaluates the terms in an order of its own (see ExecutionContext and
 * Determinism), so Join() must be associative and commutative: exactly
 * for an exact result, or up to rounding for a floating-point sum. The
 * built-in joins of MinReducer, MaxReducer, ArgMinReducer and ArgMaxReducer are
 * exactly associative and commutative, including for NaN and signed zeros (see
 * each).
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RUNTIME_EXEC2_REDUCERS_H_
#define IMCE_FOUNDATION_RUNTIME_EXEC2_REDUCERS_H_

#include <cmath>
#include <concepts>
#include <limits>
#include <type_traits>
#include <utility>

#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/annotations.h"
#include "imce/foundation/runtime/buffer.h"

namespace imce {

/**
 * @brief The scalars of the built-in reducers: floating-point and integer
 *   types other than `bool`.
 * @tparam T The candidate type.
 * @ingroup imce_foundation
 */
template <typename T>
concept ReducerScalar =
    (std::is_floating_point_v<T> || std::is_integral_v<T>) &&
    !std::same_as<T, bool> && std::same_as<T, std::remove_cv_t<T>>;

/**
 * @brief What ParallelReduce needs of a reducer `R`.
 *
 * `R::input_type` is what the loop body returns for one index and
 * `R::value_type` the partial and final value, which must be a
 * BufferElement (it is copied between memory spaces). `Identity()`,
 * `Lift(term, position)` and `Join(a, b)` must be callable on the host and,
 * in a translation unit compiled by the device compiler, on the device
 * (IMCE_HOST_DEVICE), and must not throw; `position` is the term's
 * row-major position in the range (see Range).
 * @tparam R The candidate type.
 * @ingroup imce_foundation
 */
template <typename R>
concept Reducer =
    std::is_trivially_copyable_v<R> && BufferElement<typename R::value_type> &&
    requires(const R reducer, typename R::value_type a,
             typename R::input_type term, index_t position) {
      { reducer.Identity() } -> std::same_as<typename R::value_type>;
      { reducer.Lift(term, position) } -> std::same_as<typename R::value_type>;
      { reducer.Join(a, a) } -> std::same_as<typename R::value_type>;
    };

namespace internal_exec2_reducers {

/**
 * @brief Whether `a` comes before `b` in the order of MinReducer: NaN first,
 * then ascending values, with -0 before +0. Exact and total up to NaN payloads,
 * so the join built on it is associative and commutative.
 * @tparam T A ReducerScalar.
 * @param[in] a A value.
 * @param[in] b A value.
 * @return Whether `a` strictly precedes `b`.
 * @ingroup imce_foundation
 */
template <ReducerScalar T>
IMCE_HOST_DEVICE inline bool Precedes(T a, T b) noexcept {
  if constexpr (std::is_floating_point_v<T>) {
    const bool a_nan = std::isnan(a);
    const bool b_nan = std::isnan(b);
    if (a_nan || b_nan) {
      return a_nan && !b_nan;
    }
    if (a == b) {
      return std::signbit(a) && !std::signbit(b);
    }
  }
  return a < b;
}

/**
 * @brief Whether `a` comes before `b` in the order of MaxReducer: NaN first,
 * then descending values, with +0 before -0.
 * @tparam T A ReducerScalar.
 * @param[in] a A value.
 * @param[in] b A value.
 * @return Whether `a` strictly precedes `b`.
 * @ingroup imce_foundation
 */
template <ReducerScalar T>
IMCE_HOST_DEVICE inline bool Follows(T a, T b) noexcept {
  if constexpr (std::is_floating_point_v<T>) {
    const bool a_nan = std::isnan(a);
    const bool b_nan = std::isnan(b);
    if (a_nan || b_nan) {
      return a_nan && !b_nan;
    }
    if (a == b) {
      return !std::signbit(a) && std::signbit(b);
    }
  }
  return b < a;
}

/**
 * @brief The largest value of `T`: +infinity for floating point.
 * @tparam T A ReducerScalar.
 * @return The value.
 * @ingroup imce_foundation
 */
template <ReducerScalar T>
constexpr T Top() noexcept {
  if constexpr (std::is_floating_point_v<T>) {
    return std::numeric_limits<T>::infinity();
  } else {
    return std::numeric_limits<T>::max();
  }
}

/**
 * @brief The smallest value of `T`: -infinity for floating point.
 * @tparam T A ReducerScalar.
 * @return The value.
 * @ingroup imce_foundation
 */
template <ReducerScalar T>
constexpr T Bottom() noexcept {
  if constexpr (std::is_floating_point_v<T>) {
    return -std::numeric_limits<T>::infinity();
  } else {
    return std::numeric_limits<T>::lowest();
  }
}

}  // namespace internal_exec2_reducers

/**
 * @brief A value and the row-major position of the term it came from: the
 *   result of ArgMinReducer and ArgMaxReducer.
 * @tparam T A ReducerScalar.
 * @ingroup imce_foundation
 */
template <ReducerScalar T>
struct Located {
  /** @brief The value. */
  T value;
  /** @brief Its position in the range (see Range); -1 for an empty one. */
  index_t position;
};

/**
 * @brief The sum of the terms; 0 for an empty range.
 *
 * Integer sums are exact as long as no partial sum overflows `T` (an
 * overflow of a signed type is undefined behaviour, as for `+`).
 * Floating-point sums round; see Determinism for what is reproducible and
 * ParallelReduce for the bound.
 * @tparam T A ReducerScalar.
 * @ingroup imce_foundation
 */
template <ReducerScalar T>
struct SumReducer {
  /** @brief What the loop body returns. */
  using input_type = T;
  /** @brief The partial and final value. */
  using value_type = T;
  /**
   * @brief The start of the reduction.
   * @return 0.
   */
  [[nodiscard]] IMCE_HOST_DEVICE T Identity() const noexcept { return T{0}; }
  /**
   * @brief A term as a partial value.
   * @param[in] term The term.
   * @return `term`.
   */
  [[nodiscard]] IMCE_HOST_DEVICE T Lift(T term,
                                        index_t /*position*/) const noexcept {
    return term;
  }
  /**
   * @brief Combines two partial values.
   * @param[in] a A partial sum.
   * @param[in] b A partial sum.
   * @return `a + b`.
   */
  [[nodiscard]] IMCE_HOST_DEVICE T Join(T a, T b) const noexcept {
    return a + b;
  }
};

/**
 * @brief The smallest term: +infinity (floating point) or the largest
 *   value of `T` for an empty range.
 *
 * A NaN term makes the result NaN (one of the NaN terms); -0 is smaller
 * than +0. The join is exact, so the result does not depend on the order.
 * @tparam T A ReducerScalar.
 * @ingroup imce_foundation
 */
template <ReducerScalar T>
struct MinReducer {
  /** @brief What the loop body returns. */
  using input_type = T;
  /** @brief The partial and final value. */
  using value_type = T;
  /**
   * @brief The start of the reduction.
   * @return The largest value of `T` (+infinity for floating point).
   */
  [[nodiscard]] IMCE_HOST_DEVICE T Identity() const noexcept { return top; }
  /**
   * @brief A term as a partial value.
   * @param[in] term The term.
   * @return `term`.
   */
  [[nodiscard]] IMCE_HOST_DEVICE T Lift(T term,
                                        index_t /*position*/) const noexcept {
    return term;
  }
  /**
   * @brief Combines two partial values.
   * @param[in] a A partial minimum.
   * @param[in] b A partial minimum.
   * @return The one that comes first (NaN, then the smaller, -0 before +0).
   */
  [[nodiscard]] IMCE_HOST_DEVICE T Join(T a, T b) const noexcept {
    return internal_exec2_reducers::Precedes(b, a) ? b : a;
  }
  /** @brief The identity, set on the host. */
  T top = internal_exec2_reducers::Top<T>();
};

/**
 * @brief The largest term: -infinity (floating point) or the smallest
 *   value of `T` for an empty range.
 *
 * A NaN term makes the result NaN (one of the NaN terms); +0 is larger
 * than -0. The join is exact, so the result does not depend on the order.
 * @tparam T A ReducerScalar.
 * @ingroup imce_foundation
 */
template <ReducerScalar T>
struct MaxReducer {
  /** @brief What the loop body returns. */
  using input_type = T;
  /** @brief The partial and final value. */
  using value_type = T;
  /**
   * @brief The start of the reduction.
   * @return The smallest value of `T` (-infinity for floating point).
   */
  [[nodiscard]] IMCE_HOST_DEVICE T Identity() const noexcept { return bottom; }
  /**
   * @brief A term as a partial value.
   * @param[in] term The term.
   * @return `term`.
   */
  [[nodiscard]] IMCE_HOST_DEVICE T Lift(T term,
                                        index_t /*position*/) const noexcept {
    return term;
  }
  /**
   * @brief Combines two partial values.
   * @param[in] a A partial maximum.
   * @param[in] b A partial maximum.
   * @return The one that comes first (NaN, then the larger, +0 before -0).
   */
  [[nodiscard]] IMCE_HOST_DEVICE T Join(T a, T b) const noexcept {
    return internal_exec2_reducers::Follows(b, a) ? b : a;
  }
  /** @brief The identity, set on the host. */
  T bottom = internal_exec2_reducers::Bottom<T>();
};

/**
 * @brief The smallest term and its position: of equal terms (also of
 *   NaN terms, which come first, as in MinReducer) the one at the smallest
 *   position. For an empty range: MinReducer's identity at position -1.
 * @tparam T A ReducerScalar.
 * @ingroup imce_foundation
 */
template <ReducerScalar T>
struct ArgMinReducer {
  /** @brief What the loop body returns. */
  using input_type = T;
  /** @brief The partial and final value. */
  using value_type = Located<T>;
  /**
   * @brief The start of the reduction.
   * @return MinReducer's identity at position -1.
   */
  [[nodiscard]] IMCE_HOST_DEVICE Located<T> Identity() const noexcept {
    return Located<T>{top, -1};
  }
  /**
   * @brief A term as a partial value.
   * @param[in] term The term.
   * @param[in] position Its position.
   * @return The term at its position.
   */
  [[nodiscard]] IMCE_HOST_DEVICE Located<T> Lift(
      T term, index_t position) const noexcept {
    return Located<T>{term, position};
  }
  /**
   * @brief Combines two partial values.
   * @param[in] a A partial result.
   * @param[in] b A partial result.
   * @return The one whose value comes first in MinReducer's order; of two that
   *   are equal in it (or both NaN), the one at the smaller position, where
   *   the identity's position -1 counts as after every other.
   */
  [[nodiscard]] IMCE_HOST_DEVICE Located<T> Join(Located<T> a,
                                                 Located<T> b) const noexcept {
    return internal_exec2_reducers::Precedes(b.value, a.value) ||
                   (!internal_exec2_reducers::Precedes(a.value, b.value) &&
                    Earlier(b.position, a.position))
               ? b
               : a;
  }
  /** @brief MinReducer's identity, set on the host. */
  T top = internal_exec2_reducers::Top<T>();

 private:
  // Whether position p comes before q, -1 (the identity) last.
  IMCE_HOST_DEVICE static bool Earlier(index_t p, index_t q) noexcept {
    return p >= 0 && (q < 0 || p < q);
  }
};

/**
 * @brief The largest term and its position: of equal terms (also of
 *   NaN terms, which come first, as in MaxReducer) the one at the smallest
 *   position. For an empty range: MaxReducer's identity at position -1.
 * @tparam T A ReducerScalar.
 * @ingroup imce_foundation
 */
template <ReducerScalar T>
struct ArgMaxReducer {
  /** @brief What the loop body returns. */
  using input_type = T;
  /** @brief The partial and final value. */
  using value_type = Located<T>;
  /**
   * @brief The start of the reduction.
   * @return MaxReducer's identity at position -1.
   */
  [[nodiscard]] IMCE_HOST_DEVICE Located<T> Identity() const noexcept {
    return Located<T>{bottom, -1};
  }
  /**
   * @brief A term as a partial value.
   * @param[in] term The term.
   * @param[in] position Its position.
   * @return The term at its position.
   */
  [[nodiscard]] IMCE_HOST_DEVICE Located<T> Lift(
      T term, index_t position) const noexcept {
    return Located<T>{term, position};
  }
  /**
   * @brief Combines two partial values.
   * @param[in] a A partial result.
   * @param[in] b A partial result.
   * @return The one whose value comes first in MaxReducer's order; of two that
   *   are equal in it (or both NaN), the one at the smaller position, where
   *   the identity's position -1 counts as after every other.
   */
  [[nodiscard]] IMCE_HOST_DEVICE Located<T> Join(Located<T> a,
                                                 Located<T> b) const noexcept {
    return internal_exec2_reducers::Follows(b.value, a.value) ||
                   (!internal_exec2_reducers::Follows(a.value, b.value) &&
                    Earlier(b.position, a.position))
               ? b
               : a;
  }
  /** @brief MaxReducer's identity, set on the host. */
  T bottom = internal_exec2_reducers::Bottom<T>();

 private:
  // Whether position p comes before q, -1 (the identity) last.
  IMCE_HOST_DEVICE static bool Earlier(index_t p, index_t q) noexcept {
    return p >= 0 && (q < 0 || p < q);
  }
};

/**
 * @brief A user-defined reduction: the terms (of type `T`) combined by
 *   `JoinFunction`, starting from a given identity. Made with MakeJoin().
 *
 * The join must be associative and commutative, and `identity` its
 * neutral element; otherwise the result depends on the order of
 * evaluation, which ParallelReduce does not specify across contexts.
 * @tparam T The term, partial and final value: a BufferElement.
 * @tparam JoinFunction A trivially copyable callable `T(T, T)`, annotated
 *   IMCE_HOST_DEVICE when used on the device.
 * @ingroup imce_foundation
 */
template <BufferElement T, class JoinFunction>
  requires std::is_trivially_copyable_v<JoinFunction>
class JoinReducer {
 public:
  /** @brief What the loop body returns. */
  using input_type = T;
  /** @brief The partial and final value. */
  using value_type = T;
  /**
   * @brief The reduction with `identity` and `join`.
   * @param[in] identity The neutral element of `join`.
   * @param[in] join The combination of two partial values.
   */
  JoinReducer(T identity, JoinFunction join) noexcept
      : identity_(identity), join_(std::move(join)) {}
  /**
   * @brief The start of the reduction.
   * @return The identity.
   */
  [[nodiscard]] IMCE_HOST_DEVICE T Identity() const noexcept {
    return identity_;
  }
  /**
   * @brief A term as a partial value.
   * @param[in] term The term.
   * @return `term`.
   */
  [[nodiscard]] IMCE_HOST_DEVICE T Lift(T term,
                                        index_t /*position*/) const noexcept {
    return term;
  }
  /**
   * @brief Combines two partial values.
   * @param[in] a A partial value.
   * @param[in] b A partial value.
   * @return `join(a, b)`.
   */
  [[nodiscard]] IMCE_HOST_DEVICE T Join(T a, T b) const noexcept {
    return join_(a, b);
  }

 private:
  T identity_;
  JoinFunction join_;
};

/**
 * @brief Makes a JoinReducer reducer.
 * @tparam T The value type.
 * @tparam JoinFunction The join (see JoinReducer).
 * @param[in] identity The neutral element of `join`.
 * @param[in] join The combination of two partial values.
 * @return The reducer.
 * @ingroup imce_foundation
 */
template <BufferElement T, class JoinFunction>
  requires std::is_trivially_copyable_v<JoinFunction>
[[nodiscard]] JoinReducer<T, JoinFunction> MakeJoin(
    T identity, JoinFunction join) noexcept {
  return JoinReducer<T, JoinFunction>(identity, std::move(join));
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_RUNTIME_EXEC2_REDUCERS_H_
