// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Tensor-product rules and Smolyak sparse-grid rules.
 *
 * Tensor product of rules @f$R_1, \dots, R_m@f$ (of dimensions
 * @f$D_1, \dots, D_m@f$, @f$\sum D_i \le@f$ kMaxCubatureDimension): the
 * points @f$(x^{(1)}_{j_1}, \dots, x^{(m)}_{j_m})@f$ with weights
 * @f$\prod_i w^{(i)}_{j_i}@f$, in lexicographic order (the last factor
 * varies fastest), on the product of the factors' regions with the product
 * weight function; degree the least degree of the factors.
 *
 * Smolyak rule of dimension @f$d@f$ and level @f$\ell \ge 0@f$ on
 * @f$[-1, 1]^d@f$ (weight 1), with @f$q = d + \ell@f$ and
 * @f$U^i@f$ the Gauss–Legendre rule of @f$i@f$ points (degree
 * @f$2i - 1@f$): @f$A(q, d) = \sum_{q - d + 1 \le |\mathbf{i}| \le q}
 * (-1)^{q - |\mathbf{i}|} \binom{d - 1}{q - |\mathbf{i}|}
 * U^{i_1} \otimes \dots \otimes U^{i_d}@f$ over @f$\mathbf{i} \ge 1@f$
 * (Wasilkowski and Woźniakowski, J. Complexity 11, 1995). It integrates
 * every polynomial of total degree at most @f$2\ell + 1@f$ exactly (Novak
 * and Ritter, Constr. Approx. 15, 1999). Points that coincide exactly are
 * merged (their weights added, in a fixed order) and a merged weight of
 * exactly zero is dropped; the points are in lexicographic order. Some
 * weights are negative for @f$d \ge 2@f$, @f$\ell \ge 1@f$.
 *
 * Both refuse with kInvalidArgument: no factor or a total dimension above
 * kMaxCubatureDimension, a Smolyak dimension outside 1 to
 * kMaxCubatureDimension or a level outside 0 to kMaxSmolyakLevel, and a
 * rule (before merging) of more than kMaxCubaturePoints points. Host only;
 * set-up work outside the counts of QuadratureWork.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_QUADRATURE_PRODUCT_RULES_H_
#define IMCE_KERNELS_QUADRATURE_PRODUCT_RULES_H_

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <span>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/quadrature/cubature_rule.h"
#include "imce/kernels/quadrature/gauss_rules.h"

namespace imce {

/// The largest level of a Smolyak rule.
/// @ingroup imce_kernels
inline constexpr int kMaxSmolyakLevel = 40;

namespace internal_kernels_quadrature_product_rules {

using internal_kernels_quadrature_cubature_rule::CubatureRuleAccess;

/**
 * @brief The tensor product of rules, without checks.
 * @param[in] factors The rules.
 * @param[in] scale A factor applied to every weight.
 * @param[in,out] nodes Coordinates appended, point after point.
 * @param[in,out] weights Weights appended.
 */
inline void AppendProduct(std::span<const CubatureRule* const> factors,
                          double scale, std::vector<double>& nodes,
                          std::vector<double>& weights) noexcept {
  std::vector<index_t> index(factors.size(), 0);
  while (true) {
    double w = scale;
    for (std::size_t f = 0; f < factors.size(); ++f) {
      w *= factors[f]->weight(index[f]);
      for (const double x : factors[f]->point(index[f])) {
        nodes.push_back(x);
      }
    }
    weights.push_back(w);
    std::size_t f = factors.size();
    while (f > 0) {
      --f;
      if (++index[f] < factors[f]->points()) {
        break;
      }
      index[f] = 0;
      if (f == 0) {
        return;
      }
    }
  }
}

/**
 * @brief Merges exactly coinciding points (weights added in the sorted
 *   order) and drops merged weights of exactly zero; sorts the points.
 * @param[in] dimension @f$D@f$.
 * @param[in,out] nodes The coordinates.
 * @param[in,out] weights The weights.
 */
inline void Merge(int dimension, std::vector<double>& nodes,
                  std::vector<double>& weights) noexcept {
  const auto d = static_cast<std::size_t>(dimension);
  std::vector<std::size_t> order(weights.size());
  std::iota(order.begin(), order.end(), std::size_t{0});
  const auto less = [&nodes, d](std::size_t a, std::size_t b) {
    return std::lexicographical_compare(
        nodes.begin() + static_cast<std::ptrdiff_t>(a * d),
        nodes.begin() + static_cast<std::ptrdiff_t>((a + 1) * d),
        nodes.begin() + static_cast<std::ptrdiff_t>(b * d),
        nodes.begin() + static_cast<std::ptrdiff_t>((b + 1) * d));
  };
  std::stable_sort(order.begin(), order.end(), less);
  std::vector<double> merged_nodes;
  std::vector<double> merged_weights;
  for (std::size_t i = 0; i < order.size();) {
    std::size_t k = i + 1;
    double w = weights[order[i]];
    while (k < order.size() && !less(order[i], order[k])) {
      w += weights[order[k]];
      ++k;
    }
    if (w != 0.0) {
      for (std::size_t c = 0; c < d; ++c) {
        merged_nodes.push_back(nodes[(order[i] * d) + c]);
      }
      merged_weights.push_back(w);
    }
    i = k;
  }
  nodes = std::move(merged_nodes);
  weights = std::move(merged_weights);
}

/**
 * @brief Calls `visit(i)` for every multi-index @f$\mathbf{i} \ge 1@f$ of
 *   @f$d@f$ entries with @f$lo \le |\mathbf{i}| \le hi@f$, in
 *   lexicographic order, until a call returns false.
 * @param[in] d The number of entries.
 * @param[in] lo The least sum.
 * @param[in] hi The largest sum.
 * @param[in] visit The visitor, returning whether to continue.
 */
template <class Visit>
void ForEachIndex(int d, int lo, int hi, Visit visit) noexcept {
  std::vector<int> i(static_cast<std::size_t>(d), 1);
  while (true) {
    const int sum = std::accumulate(i.begin(), i.end(), 0);
    if (sum >= lo && sum <= hi && !visit(i)) {
      return;
    }
    // Next index with sum at most hi, in lexicographic order.
    std::size_t k = i.size();
    bool advanced = false;
    while (k > 0) {
      --k;
      ++i[k];
      if (std::accumulate(i.begin(), i.end(), 0) <= hi) {
        advanced = true;
        break;
      }
      i[k] = 1;
    }
    if (!advanced) {
      return;
    }
  }
}

}  // namespace internal_kernels_quadrature_product_rules

/**
 * @brief The tensor product of `factors` (see the file).
 * @param[in] factors The rules, at least one.
 * @return The rule, or kInvalidArgument (see the file).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<CubatureRule> MakeTensorRule(
    std::span<const CubatureRule> factors) noexcept {
  namespace internal = internal_kernels_quadrature_product_rules;
  if (factors.empty()) {
    return Status(ErrorCode::kInvalidArgument, "a tensor rule has a factor");
  }
  int dimension = 0;
  int degree = factors.front().degree();
  index_t points = 1;
  std::vector<const CubatureRule*> pointers;
  for (const CubatureRule& factor : factors) {
    dimension += factor.dimension();
    degree = std::min(degree, factor.degree());
    if (dimension > kMaxCubatureDimension ||
        factor.points() > kMaxCubaturePoints / points) {
      return Status(ErrorCode::kInvalidArgument,
                    "a tensor rule has at most 8 dimensions and 2^22 points");
    }
    points *= factor.points();
    pointers.push_back(&factor);
  }
  std::vector<double> nodes;
  std::vector<double> weights;
  nodes.reserve(static_cast<std::size_t>(points) *
                static_cast<std::size_t>(dimension));
  weights.reserve(static_cast<std::size_t>(points));
  internal::AppendProduct(pointers, 1.0, nodes, weights);
  return internal::CubatureRuleAccess::Make(dimension, degree, std::move(nodes),
                                            std::move(weights));
}

/**
 * @brief The Smolyak rule of dimension @f$d@f$ and level @f$\ell@f$ on
 *   @f$[-1, 1]^d@f$ from Gauss–Legendre rules (see the file), degree
 *   @f$2\ell + 1@f$.
 * @param[in] dimension @f$d@f$, 1 to kMaxCubatureDimension.
 * @param[in] level @f$\ell@f$, 0 to kMaxSmolyakLevel.
 * @return The rule, or an error (see the file; kInternal if a
 *   Gauss–Legendre rule failed, a defect).
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<CubatureRule> MakeSmolyakRule(int dimension,
                                                          int level) noexcept {
  namespace internal = internal_kernels_quadrature_product_rules;
  if (dimension < 1 || dimension > kMaxCubatureDimension || level < 0 ||
      level > kMaxSmolyakLevel) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Smolyak rule has 1 to 8 dimensions and level 0 to 40");
  }
  const int d = dimension;
  const int q = d + level;
  const int lo = std::max(d, q - d + 1);
  // Count the points before building anything.
  index_t total = 0;
  bool too_many = false;
  internal::ForEachIndex(d, lo, q, [&](const std::vector<int>& i) {
    index_t product = 1;
    for (const int m : i) {
      if (product > kMaxCubaturePoints / m) {
        too_many = true;
        return false;
      }
      product *= m;
    }
    total += product;
    too_many = total > kMaxCubaturePoints;
    return !too_many;
  });
  if (too_many) {
    return Status(ErrorCode::kInvalidArgument,
                  "a Smolyak rule has at most 2^22 points before merging");
  }
  std::vector<CubatureRule> gauss;
  for (int m = 1; m <= level + 1; ++m) {
    Result<CubatureRule> rule = MakeGaussJacobiRule(m, 0.0, 0.0);
    if (!rule.ok()) {
      return Status(ErrorCode::kInternal, "a Gauss-Legendre rule failed");
    }
    gauss.push_back(std::move(*rule));
  }
  std::vector<double> nodes;
  std::vector<double> weights;
  std::vector<const CubatureRule*> factors(static_cast<std::size_t>(d));
  internal::ForEachIndex(d, lo, q, [&](const std::vector<int>& i) {
    const int norm = std::accumulate(i.begin(), i.end(), 0);
    const int k = q - norm;
    // (-1)^k binom(d - 1, k), exactly (d <= 8).
    double coefficient = 1.0;
    for (int r = 0; r < k; ++r) {
      coefficient = coefficient * (d - 1 - r) / (r + 1);
    }
    if (k % 2 == 1) {
      coefficient = -coefficient;
    }
    for (std::size_t a = 0; a < i.size(); ++a) {
      factors[a] = &gauss[static_cast<std::size_t>(i[a] - 1)];
    }
    internal::AppendProduct(factors, coefficient, nodes, weights);
    return true;
  });
  internal::Merge(d, nodes, weights);
  return internal::CubatureRuleAccess::Make(
      d, (2 * level) + 1, std::move(nodes), std::move(weights));
}

}  // namespace imce

#endif  // IMCE_KERNELS_QUADRATURE_PRODUCT_RULES_H_
