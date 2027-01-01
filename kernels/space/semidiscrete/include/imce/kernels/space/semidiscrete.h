// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief The semidiscrete (method of lines) form of the conservative 1D
 *   scheme of elliptic.h on a bounded uniform mesh with homogeneous
 *   Dirichlet values: the diffusion operator and the control-volume
 *   averages of a source on the interior nodes.
 *
 * Written from the mathematics (docs/mathematics/benchmarks.md, section C).
 * For @f$u_t - (a u_x)_x = s@f$ with @f$u = 0@f$ at both ends, the unknowns
 * are the interior node values @f$u_j \approx u(x_{j+1})@f$,
 * @f$j = 0, \dots, n - 1@f$, @f$n = N - 1@f$ for @f$N@f$ cells of width
 * @f$h@f$. With the cell conductances
 * @f$k_i = 1 / \int_{x_i}^{x_{i+1}} a^{-1}\,dx@f$ of elliptic.h (the same
 * Gauss–Legendre rule on each cell) and the control volume
 * @f$[m_j, m_{j+1}]@f$ of node @f$j + 1@f$ (length @f$h@f$), the balance of
 * elliptic.h divided by @f$h@f$, with the time derivative lumped to the
 * node, is
 * @f[
 *   u_j' = -(A u)_j + \bar s_j, \quad
 *   (A u)_j = \frac{-k_j u_{j-1} + (k_j + k_{j+1}) u_j - k_{j+1} u_{j+1}}{h},
 *   \quad \bar s_j = \frac{1}{h} \int_{m_j}^{m_{j+1}} s\,dx,
 * @f]
 * with @f$u_{-1} = u_n = 0@f$. @f$A@f$ is symmetric (the mesh is uniform)
 * and weakly diagonally dominant with a positive diagonal, so it is
 * positive semidefinite; it is what kernels.time's imex.h integrates. For
 * a smooth coefficient resolved by the mesh the design order in space is 2
 * at the nodes. A reaction term @f$-u/\delta@f$ adds @f$1/\delta@f$ to the
 * diagonal. The work is on the host only.
 *
 * Both functions also take a uniform GridAxis of kernels.mesh
 * (tensor_grid.h): its nodes are those of the UniformMesh with its ends,
 * cells and boundary (MakeUniformAxis() and MakeAxis() of a UniformMesh
 * both give them), so the axis overloads make that UniformMesh, which
 * allocates nothing, and call the UniformMesh overloads, whose results
 * they return bit for bit. An axis without cells or not uniform is
 * refused (ErrorCode::kInvalidArgument): the operator of this file is
 * symmetric only on a uniform mesh. So is a uniform axis whose ends and
 * cells MakeUniformMesh() refuses, with that refusal: its spacing check is
 * conservative, so it refuses some axes MakeUniformAxis() accepts (cells
 * narrower than the spacing of doubles at the larger end, where the
 * doubles are finer near the other, as 2 cells of
 * [1 - 2^-53, 1 + 2^-52]). The axis overloads take the axes whose
 * UniformMesh MakeUniformMesh() makes, and only those.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_SPACE_SEMIDISCRETE_H_
#define IMCE_KERNELS_SPACE_SEMIDISCRETE_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"
#include "imce/kernels/mesh/tensor_grid.h"
#include "imce/kernels/mesh/uniform_mesh.h"
#include "imce/kernels/quadrature/integrate.h"
#include "imce/kernels/quadrature/rule.h"
#include "imce/kernels/space/elliptic.h"
#include "imce/kernels/space/work.h"

namespace imce {

namespace internal_kernels_space_semidiscrete {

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
 * @brief Checks the mesh, makes the rule of `options` and checks one
 *   output vector.
 * @param[in] mesh The mesh.
 * @param[in] options The options.
 * @param[in] values The output vector.
 * @param[in] size The size it must have.
 * @return The rule; kInvalidArgument for a periodic mesh, fewer than 2
 *   cells or a number of points outside 1 to kMaxQuadraturePoints; kShape
 *   for another size; kMemoryAccess for memory that is not the host's.
 */
[[nodiscard]] inline Result<QuadratureRule> Prepare(
    const UniformMesh& mesh, const EllipticOptions& options,
    const ArrayView<double, 1>& values, extent_t size) noexcept {
  if (mesh.periodic() || mesh.cells() < 2) {
    return Status(ErrorCode::kInvalidArgument,
                  "the semidiscrete scheme needs a bounded mesh of at least "
                  "2 cells");
  }
  Result<QuadratureRule> rule =
      MakeGaussLegendreRule(options.quadrature_points);
  if (!rule.ok()) {
    return rule.status();
  }
  if (values.size() != size) {
    return Status(ErrorCode::kShape,
                  "a vector does not have the size the mesh requires");
  }
  if (values.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess,
                  "kernels.space works in host memory");
  }
  return rule;
}

/**
 * @brief The smallest double at least @f$a + b@f$ (exact sum), for finite
 *   positive @f$a@f$ and @f$b@f$: the rounded sum @f$s@f$, or the next
 *   double above it when the exact error @f$(a + b) - s@f$ (Fast2Sum) is
 *   positive.
 * @param[in] a One term.
 * @param[in] b The other.
 * @return The sum rounded upwards; infinite when it overflows.
 */
[[nodiscard]] inline double SumRoundedUp(double a, double b) noexcept {
  const double large = std::max(a, b);
  const double small = std::min(a, b);
  const double sum = large + small;
  if (!std::isfinite(sum)) {
    return sum;
  }
  const double error = small - (sum - large);
  return error > 0.0
             ? std::nextafter(sum, std::numeric_limits<double>::infinity())
             : sum;
}

/**
 * @brief The integral of `f` over [`from`, `to`] by `rule` mapped onto
 *   that interval, @f$\frac{t - s}{2} \sum_j w_j f(\cdot)@f$ (the rule of
 *   elliptic.h).
 * @param[in,out] f The integrand.
 * @param[in] from The start @f$s@f$.
 * @param[in] to The end @f$t > s@f$.
 * @param[in] rule The rule on @f$[-1, 1]@f$.
 * @param[in,out] calls Gains one per call of `f`.
 * @return The integral; not finite when a value or the sum is not.
 */
template <Integrand F>
[[nodiscard]] double Apply(F& f, double from, double to,
                           const QuadratureRule& rule,
                           std::int64_t& calls) noexcept {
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
 * @brief The UniformMesh of a uniform axis: the same ends, cells and
 *   boundary, hence the same nodes.
 * @param[in] axis The axis.
 * @return The mesh; kInvalidArgument for an axis without cells or not
 *   uniform; the refusal of MakeUniformMesh() for its ends and cells.
 */
[[nodiscard]] inline Result<UniformMesh> MeshOf(const GridAxis& axis) noexcept {
  if (axis.cells() == 0) {
    return Status(ErrorCode::kInvalidArgument, "the axis has no cells");
  }
  if (!axis.uniform()) {
    return Status(ErrorCode::kInvalidArgument, "the axis is not uniform");
  }
  return MakeUniformMesh(axis.lower(), axis.upper(), axis.cells(),
                         axis.boundary());
}

}  // namespace internal_kernels_space_semidiscrete

/**
 * @brief Writes the symmetric tridiagonal diffusion operator @f$A@f$ of
 *   this file on the @f$n = N - 1@f$ interior nodes of `mesh`.
 *
 * Runs on the calling thread. `diagonal` has @f$n@f$ elements and
 * `off_diagonal` @f$n - 1@f$, both in host memory, not sharing memory:
 * `off_diagonal(j)` @f$= -k_{j+1}/h@f$ (the quotient rounded) couples
 * unknowns @f$j@f$ and @f$j + 1@f$, and `diagonal(j)` is the smallest
 * double at least the exact sum of the rounded quotients @f$k_j/h@f$ and
 * @f$k_{j+1}/h@f$ (the rounded sum, or the next double above it when
 * rounding went down), so that every diagonal entry is at least the sum of
 * the magnitudes of its row's off-diagonal entries in exact arithmetic, as
 * IntegrateImex() requires.
 * On ErrorCode::kNumerical the vectors are unspecified; on the checks
 * before it they are unchanged and `work` is not updated.
 * @param[in] mesh A bounded mesh of at least 2 cells.
 * @param[in,out] coefficient @f$a@f$: an lvalue callable as `a(x)` for a
 *   `double` lvalue `x`; positive and finite at every quadrature point.
 * @param[in] options The quadrature rule of the cell integrals of
 *   @f$1/a@f$.
 * @param[out] diagonal The diagonal of @f$A@f$.
 * @param[out] off_diagonal The off-diagonal of @f$A@f$.
 * @param[in,out] work Gains the coefficient evaluations and one assembled
 *   cell per cell started.
 * @retval ErrorCode::kOk The operator is written.
 * @retval ErrorCode::kInvalidArgument A periodic mesh, fewer than 2 cells,
 *   a number of points outside 1 to kMaxQuadraturePoints, or vectors that
 *   share memory.
 * @retval ErrorCode::kShape A vector of the wrong size.
 * @retval ErrorCode::kMemoryAccess A vector not in host memory.
 * @retval ErrorCode::kNumerical A conductance or an entry that is not
 *   positive and finite (in magnitude).
 * @note Not thread-safe for the same arguments; runs on the host only.
 * @ingroup imce_kernels
 */
template <Integrand A>
[[nodiscard]] Status AssembleDiffusionOperator(
    const UniformMesh& mesh, A&& coefficient, const EllipticOptions& options,
    const ArrayView<double, 1>& diagonal,
    const ArrayView<double, 1>& off_diagonal, SpaceWork& work) noexcept {
  namespace internal = internal_kernels_space_semidiscrete;
  const extent_t cells = mesh.cells();
  const Result<QuadratureRule> rule =
      internal::Prepare(mesh, options, diagonal, cells - 1);
  if (!rule.ok()) {
    return rule.status();
  }
  if (Status checked =
          internal::Prepare(mesh, options, off_diagonal, cells - 2).status();
      !checked.ok()) {
    return checked;
  }
  if (internal::Overlap(diagonal, off_diagonal)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the diagonal and off-diagonal share memory");
  }
  auto inverse = [&coefficient](double& x) {
    const double value = static_cast<double>(coefficient(x));
    return value > 0.0 && std::isfinite(value)
               ? 1.0 / value
               : std::numeric_limits<double>::quiet_NaN();
  };
  const double width = mesh.width();
  double left_entry = 0.0;  // k_i / h of the cell left of the node
  for (index_t i = 0; i < cells; ++i) {
    ++work.cells_assembled;
    const double resistance =
        internal::Apply(inverse, mesh.Node(i), mesh.Node(i + 1), *rule,
                        work.coefficient_evaluations);
    const double conductance = 1.0 / resistance;
    const double entry = conductance / width;
    if (!(conductance > 0.0) || !std::isfinite(conductance) || !(entry > 0.0) ||
        !std::isfinite(entry)) {
      return Status(ErrorCode::kNumerical,
                    "a cell conductance is not positive and finite (the "
                    "coefficient is not positive and finite there)");
    }
    if (i > 0) {
      const double sum = internal::SumRoundedUp(left_entry, entry);
      if (!std::isfinite(sum)) {
        return Status(ErrorCode::kNumerical, "a diagonal entry is not finite");
      }
      diagonal(i - 1) = sum;
      if (i + 1 < cells) {
        off_diagonal(i - 1) = -entry;
      }
    }
    left_entry = entry;
  }
  return Status::Ok();
}

/**
 * @brief Writes the control-volume averages
 *   @f$\bar s_j = \frac{1}{h} \int_{m_j}^{m_{j+1}} s\,dx@f$ of a source on
 *   the @f$n = N - 1@f$ interior nodes of `mesh`.
 *
 * Each half @f$[m_j, x_{j+1}]@f$ and @f$[x_{j+1}, m_{j+1}]@f$ of the
 * control volume is integrated with the rule of `options` (as the loads of
 * elliptic.h), and the sum divided by @f$h@f$. Runs on the calling thread.
 * `averages` has @f$n@f$ elements in host memory. On ErrorCode::kNumerical
 * it is unspecified; on the checks before it it is unchanged and `work` is
 * not updated.
 * @param[in] mesh A bounded mesh of at least 2 cells.
 * @param[in,out] source @f$s@f$, callable as the coefficient of
 *   AssembleDiffusionOperator().
 * @param[in] options The quadrature rule.
 * @param[out] averages The averages @f$\bar s_j@f$.
 * @param[in,out] work Gains the source evaluations.
 * @retval ErrorCode::kOk The averages are written.
 * @retval ErrorCode::kInvalidArgument A periodic mesh, fewer than 2 cells
 *   or a number of points outside 1 to kMaxQuadraturePoints.
 * @retval ErrorCode::kShape `averages` of the wrong size.
 * @retval ErrorCode::kMemoryAccess `averages` not in host memory.
 * @retval ErrorCode::kNumerical An average that is not finite.
 * @note Not thread-safe for the same arguments; runs on the host only.
 * @ingroup imce_kernels
 */
template <Integrand F>
[[nodiscard]] Status AssembleControlVolumeAverages(
    const UniformMesh& mesh, F&& source, const EllipticOptions& options,
    const ArrayView<double, 1>& averages, SpaceWork& work) noexcept {
  namespace internal = internal_kernels_space_semidiscrete;
  const extent_t cells = mesh.cells();
  const Result<QuadratureRule> rule =
      internal::Prepare(mesh, options, averages, cells - 1);
  if (!rule.ok()) {
    return rule.status();
  }
  const double width = mesh.width();
  for (index_t j = 0; j + 1 < cells; ++j) {
    const double node = mesh.Node(j + 1);
    const double left = internal::Apply(source, mesh.Centre(j), node, *rule,
                                        work.source_evaluations);
    const double right = internal::Apply(source, node, mesh.Centre(j + 1),
                                         *rule, work.source_evaluations);
    const double average = (left + right) / width;
    if (!std::isfinite(average)) {
      return Status(ErrorCode::kNumerical, "an average is not finite");
    }
    averages(j) = average;
  }
  return Status::Ok();
}

/**
 * @brief AssembleDiffusionOperator() on a uniform GridAxis: the operator of
 *   the UniformMesh with the axis's ends, cells and boundary, bit for bit
 *   (see the file).
 * @param[in] axis A uniform, bounded axis of at least 2 cells.
 * @param[in,out] coefficient As for the UniformMesh overload.
 * @param[in] options As for the UniformMesh overload.
 * @param[out] diagonal As for the UniformMesh overload.
 * @param[out] off_diagonal As for the UniformMesh overload.
 * @param[in,out] work As for the UniformMesh overload.
 * @return As the UniformMesh overload, and kInvalidArgument for an axis
 *   without cells or not uniform (before any other check).
 * @note Not thread-safe for the same arguments; runs on the host only.
 * @ingroup imce_kernels
 */
template <Integrand A>
[[nodiscard]] Status AssembleDiffusionOperator(
    const GridAxis& axis, A&& coefficient, const EllipticOptions& options,
    const ArrayView<double, 1>& diagonal,
    const ArrayView<double, 1>& off_diagonal, SpaceWork& work) noexcept {
  const Result<UniformMesh> mesh =
      internal_kernels_space_semidiscrete::MeshOf(axis);
  if (!mesh.ok()) {
    return mesh.status();
  }
  return AssembleDiffusionOperator(*mesh, coefficient, options, diagonal,
                                   off_diagonal, work);
}

/**
 * @brief AssembleControlVolumeAverages() on a uniform GridAxis: the
 *   averages of the UniformMesh with the axis's ends, cells and boundary,
 *   bit for bit (see the file).
 * @param[in] axis A uniform, bounded axis of at least 2 cells.
 * @param[in,out] source As for the UniformMesh overload.
 * @param[in] options As for the UniformMesh overload.
 * @param[out] averages As for the UniformMesh overload.
 * @param[in,out] work As for the UniformMesh overload.
 * @return As the UniformMesh overload, and kInvalidArgument for an axis
 *   without cells or not uniform (before any other check).
 * @note Not thread-safe for the same arguments; runs on the host only.
 * @ingroup imce_kernels
 */
template <Integrand F>
[[nodiscard]] Status AssembleControlVolumeAverages(
    const GridAxis& axis, F&& source, const EllipticOptions& options,
    const ArrayView<double, 1>& averages, SpaceWork& work) noexcept {
  const Result<UniformMesh> mesh =
      internal_kernels_space_semidiscrete::MeshOf(axis);
  if (!mesh.ok()) {
    return mesh.status();
  }
  return AssembleControlVolumeAverages(*mesh, source, options, averages, work);
}

}  // namespace imce

#endif  // IMCE_KERNELS_SPACE_SEMIDISCRETE_H_
