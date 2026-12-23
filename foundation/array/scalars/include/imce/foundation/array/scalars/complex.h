// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Complex<T>: the complex element type of arrays, for T = float or
 *   double.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_ARRAY_SCALARS_COMPLEX_H_
#define IMCE_FOUNDATION_ARRAY_SCALARS_COMPLEX_H_

#include <cmath>
#include <complex>
#include <concepts>
#include <type_traits>

#include "imce/foundation/runtime/annotations.h"

namespace imce {

/**
 * @brief The real scalar types of arrays: `float` and `double`.
 * @ingroup imce_foundation
 */
template <class T>
concept RealScalar = std::same_as<T, float> || std::same_as<T, double>;

/**
 * @brief A complex number with real and imaginary parts of type `T`, stored
 *   as the two parts in this order, as `std::complex<T>` and the complex
 *   types of the vendor libraries store them.
 *
 * Unlike `std::complex<T>`, it is a BufferElement (trivially copyable and
 * trivially default-constructible), so arrays and buffers hold it; its
 * arithmetic is callable on the host and in device-compiled code. A
 * default-initialised Complex has indeterminate parts, like a `double`;
 * `Complex<T>{}` and the arrays of foundation.array give zero. The
 * arithmetic uses the textbook formulas of the parts, except division,
 * which uses Smith's scaling; it does not treat infinities and NaN as C
 * Annex G does.
 * @tparam T `float` or `double`.
 * @ingroup imce_foundation
 */
template <RealScalar T>
class alignas(2 * sizeof(T)) Complex {
 public:
  /// The type of the parts.
  using value_type = T;

  /**
   * @brief Indeterminate parts (trivial); `Complex<T>{}` gives zero.
   * @ingroup imce_foundation
   */
  Complex() noexcept = default;

  /**
   * @brief The real number `real` (imaginary part 0), implicitly, as a real
   *   number converts to `std::complex<T>`.
   * @param[in] real The real part.
   * @ingroup imce_foundation
   */
  // A real scalar is a complex number, as for std::complex.
  // NOLINTNEXTLINE(google-explicit-constructor)
  IMCE_HOST_DEVICE constexpr Complex(T real) noexcept : real_(real), imag_(0) {}

  /**
   * @brief The number `real + i imag`.
   * @param[in] real The real part.
   * @param[in] imag The imaginary part.
   * @ingroup imce_foundation
   */
  IMCE_HOST_DEVICE constexpr Complex(T real, T imag) noexcept
      : real_(real), imag_(imag) {}

  /**
   * @brief The number of another precision, each part converted by
   *   `static_cast<T>` (rounded to nearest when narrowing).
   * @tparam U The other part type.
   * @param[in] other The number.
   * @ingroup imce_foundation
   */
  template <RealScalar U>
    requires(!std::same_as<U, T>)
  IMCE_HOST_DEVICE explicit constexpr Complex(const Complex<U>& other) noexcept
      : real_(static_cast<T>(other.real())),
        imag_(static_cast<T>(other.imag())) {}

  /**
   * @brief The value of a `std::complex<T>` (host code only).
   * @param[in] other The number.
   * @ingroup imce_foundation
   */
  explicit constexpr Complex(const std::complex<T>& other) noexcept
      : real_(other.real()), imag_(other.imag()) {}

  /**
   * @brief The real part.
   * @return The real part.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE constexpr T real() const noexcept {
    return real_;
  }
  /**
   * @brief The imaginary part.
   * @return The imaginary part.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE constexpr T imag() const noexcept {
    return imag_;
  }

  /**
   * @brief The same number as a `std::complex<T>` (host code only).
   * @return The number.
   * @ingroup imce_foundation
   */
  [[nodiscard]] constexpr std::complex<T> ToStd() const noexcept {
    return std::complex<T>(real_, imag_);
  }

  /**
   * @brief Adds `other`.
   * @param[in] other The addend.
   * @return This number.
   * @ingroup imce_foundation
   */
  IMCE_HOST_DEVICE constexpr Complex& operator+=(
      const Complex& other) noexcept {
    real_ += other.real_;
    imag_ += other.imag_;
    return *this;
  }
  /**
   * @brief Subtracts `other`.
   * @param[in] other The subtrahend.
   * @return This number.
   * @ingroup imce_foundation
   */
  IMCE_HOST_DEVICE constexpr Complex& operator-=(
      const Complex& other) noexcept {
    real_ -= other.real_;
    imag_ -= other.imag_;
    return *this;
  }
  /**
   * @brief Multiplies by `other`: @f$(a + ib)(c + id) = (ac - bd) +
   *   i(ad + bc)@f$.
   * @param[in] other The factor.
   * @return This number.
   * @ingroup imce_foundation
   */
  IMCE_HOST_DEVICE constexpr Complex& operator*=(
      const Complex& other) noexcept {
    const T real = (real_ * other.real_) - (imag_ * other.imag_);
    imag_ = (real_ * other.imag_) + (imag_ * other.real_);
    real_ = real;
    return *this;
  }
  /**
   * @brief Divides by `other` with Smith's algorithm: the smaller part of
   *   the divisor is scaled by the larger, so the divisor's squared
   *   magnitude, which can overflow when the quotient does not, is never
   *   formed. The scaled ratio rounds, so a quotient exact in the textbook
   *   formula need not be exact here, and parts within a factor of 2 of
   *   the largest finite value can still overflow in the scaled sums.
   * @param[in] other The divisor.
   * @return This number; an infinite or NaN part when `other` is 0.
   * @ingroup imce_foundation
   */
  IMCE_HOST_DEVICE constexpr Complex& operator/=(
      const Complex& other) noexcept {
    const T c = other.real_;
    const T d = other.imag_;
    const T abs_c = c < 0 ? -c : c;
    const T abs_d = d < 0 ? -d : d;
    if (abs_c >= abs_d) {
      const T ratio = d / c;
      const T denominator = c + (d * ratio);
      const T real = (real_ + (imag_ * ratio)) / denominator;
      imag_ = (imag_ - (real_ * ratio)) / denominator;
      real_ = real;
    } else {
      const T ratio = c / d;
      const T denominator = (c * ratio) + d;
      const T real = ((real_ * ratio) + imag_) / denominator;
      imag_ = ((imag_ * ratio) - real_) / denominator;
      real_ = real;
    }
    return *this;
  }

  /**
   * @brief The sum.
   * @param[in] a The first addend.
   * @param[in] b The second addend.
   * @return `a + b`.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE friend constexpr Complex operator+(
      Complex a, const Complex& b) noexcept {
    return a += b;
  }
  /**
   * @brief The difference.
   * @param[in] a The minuend.
   * @param[in] b The subtrahend.
   * @return `a - b`.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE friend constexpr Complex operator-(
      Complex a, const Complex& b) noexcept {
    return a -= b;
  }
  /**
   * @brief The product.
   * @param[in] a The first factor.
   * @param[in] b The second factor.
   * @return `a * b`.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE friend constexpr Complex operator*(
      Complex a, const Complex& b) noexcept {
    return a *= b;
  }
  /**
   * @brief The quotient, as operator/=().
   * @param[in] a The dividend.
   * @param[in] b The divisor.
   * @return `a / b`.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE friend constexpr Complex operator/(
      Complex a, const Complex& b) noexcept {
    return a /= b;
  }
  /**
   * @brief The negation.
   * @param[in] a The number.
   * @return `-a`.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE friend constexpr Complex operator-(
      const Complex& a) noexcept {
    return Complex(-a.real_, -a.imag_);
  }
  /**
   * @brief Whether both parts are equal (so +0 equals -0, and a NaN part is
   *   never equal).
   * @param[in] a The first number.
   * @param[in] b The second number.
   * @return `true` when equal.
   * @ingroup imce_foundation
   */
  [[nodiscard]] IMCE_HOST_DEVICE friend constexpr bool operator==(
      const Complex& a, const Complex& b) noexcept {
    return a.real_ == b.real_ && a.imag_ == b.imag_;
  }

 private:
  T real_;
  T imag_;
};

/**
 * @brief The complex conjugate.
 * @tparam T The part type.
 * @param[in] z The number.
 * @return @f$\bar z@f$.
 * @ingroup imce_foundation
 */
template <RealScalar T>
[[nodiscard]] IMCE_HOST_DEVICE constexpr Complex<T> Conj(
    const Complex<T>& z) noexcept {
  return Complex<T>(z.real(), -z.imag());
}

/**
 * @brief The squared magnitude @f$|z|^2 = \mathrm{Re}(z)^2 +
 *   \mathrm{Im}(z)^2@f$, rounded as that sum.
 * @tparam T The part type.
 * @param[in] z The number.
 * @return The squared magnitude.
 * @ingroup imce_foundation
 */
template <RealScalar T>
[[nodiscard]] IMCE_HOST_DEVICE constexpr T Norm(const Complex<T>& z) noexcept {
  return (z.real() * z.real()) + (z.imag() * z.imag());
}

/**
 * @brief The magnitude @f$|z|@f$, computed with `std::hypot` (no
 *   intermediate overflow); host code only.
 * @tparam T The part type.
 * @param[in] z The number.
 * @return The magnitude.
 * @ingroup imce_foundation
 */
template <RealScalar T>
[[nodiscard]] T Abs(const Complex<T>& z) noexcept {
  return std::hypot(z.real(), z.imag());
}

}  // namespace imce

#endif  // IMCE_FOUNDATION_ARRAY_SCALARS_COMPLEX_H_
