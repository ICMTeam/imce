// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Solution transfer between the meshes before and after an
 *   adaptation, and the limits that every adaptive mesh obeys.
 *
 * Written from the definitions. Each adaptive mesh of kernels.mesh.adapt
 * (TreeMesh, BisectionMesh, RedGreenMesh) fills an AdaptTransfer when it
 * is refined or coarsened. The transfer holds two sparse matrices in
 * compressed row form:
 *
 * - **vertex rows**: one row per vertex of the new mesh, a combination of
 *   vertices of the old mesh; TransferVertexValues() applies it to nodal
 *   values (continuous piecewise linear or multilinear functions);
 * - **cell rows**: one row per cell of the new mesh, a combination of
 *   cells of the old mesh; TransferCellValues() applies it to cell values
 *   (piecewise constant functions).
 *
 * The meshes document what their rows are: interpolation of the old
 * function at the new vertices on refinement, injection on coarsening, a
 * copy of the parent's value for a refined cell and the measure-weighted
 * mean of the children for a coarsened one, which conserves the integral.
 * A mesh that does not provide cell rows leaves them empty and
 * TransferCellValues() refuses it with ErrorCode::kInvalidState.
 *
 * The old and the new values may share storage (overlapping spans): the
 * new values are computed into a temporary vector and copied at the end.
 * Every function here lives on the host. The storage is std::vector;
 * a failure to allocate it terminates the program.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_ADAPT_TRANSFER_H_
#define IMCE_KERNELS_MESH_ADAPT_TRANSFER_H_

#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/shapes.h"

namespace imce {

/**
 * @brief The largest refinement level an adaptive mesh accepts as its
 *   limit, 20: a cell of level @f$l@f$ has been split @f$l@f$ times from
 *   its root cell.
 * @ingroup imce_kernels
 */
inline constexpr int kMaxAdaptLevel = 20;

/**
 * @brief The largest number of cells (and of vertices) an adaptive mesh
 *   accepts as its limit, @f$2^{31}@f$.
 * @ingroup imce_kernels
 */
inline constexpr extent_t kMaxAdaptEntities = extent_t{1} << 31;

/**
 * @brief The limits of an adaptive mesh.
 *
 * A refinement that would make a cell's level exceed `max_level`, or the
 * number of cells or vertices exceed `max_entities`, is refused with
 * ErrorCode::kOverflow and leaves the mesh unchanged.
 * @ingroup imce_kernels
 */
struct AdaptLimits {
  /// The largest level of a cell, 0 to kMaxAdaptLevel.
  int max_level = kMaxAdaptLevel;
  /// The largest number of cells and of vertices, 1 to kMaxAdaptEntities.
  extent_t max_entities = kMaxAdaptEntities;
};

/**
 * @brief Whether limits are in their ranges.
 * @param[in] limits The limits.
 * @return True when `max_level` is in [0, kMaxAdaptLevel] and
 *   `max_entities` in [1, kMaxAdaptEntities].
 * @ingroup imce_kernels
 */
[[nodiscard]] constexpr bool ValidAdaptLimits(
    const AdaptLimits& limits) noexcept {
  return limits.max_level >= 0 && limits.max_level <= kMaxAdaptLevel &&
         limits.max_entities >= 1 && limits.max_entities <= kMaxAdaptEntities;
}

/**
 * @brief The transfer from the mesh before an adaptation to the mesh after
 *   it: vertex rows and cell rows in compressed row form.
 *
 * Row @f$i@f$ of the vertex rows is the entries @f$k@f$ with
 * `vertex_offsets[i] <= k < vertex_offsets[i + 1]`: the new value of
 * vertex @f$i@f$ is @f$\sum_k w_k u_{s_k}@f$ with @f$s_k@f$ =
 * `vertex_sources[k]` and @f$w_k@f$ = `vertex_weights[k]`. The cell rows
 * are alike. Sources are numbered in the old mesh, rows in the new one.
 * @ingroup imce_kernels
 */
struct AdaptTransfer {
  /// The number of vertices of the old mesh.
  extent_t old_vertices = 0;
  /// The number of cells of the old mesh.
  extent_t old_cells = 0;
  /// Row starts of the vertex rows, one more than the new vertices.
  std::vector<extent_t> vertex_offsets;
  /// The old vertex of each entry.
  std::vector<index_t> vertex_sources;
  /// The weight of each entry.
  std::vector<double> vertex_weights;
  /// Row starts of the cell rows, one more than the new cells; empty when
  /// the mesh provides no cell transfer.
  std::vector<extent_t> cell_offsets;
  /// The old cell of each entry.
  std::vector<index_t> cell_sources;
  /// The weight of each entry.
  std::vector<double> cell_weights;
};

/// @cond INTERNAL
namespace internal_kernels_adapt_transfer {

/**
 * @brief Applies rows in compressed form to `in`, writing `out`.
 * @param[in] offsets Row starts.
 * @param[in] sources Source index of each entry.
 * @param[in] weights Weight of each entry.
 * @param[in] in Old values.
 * @param[out] out New values.
 * @return kShape when the sizes do not agree, kIndex for a source outside
 *   `in`; `out` is written only when the call succeeds, after every row
 *   is computed (so `in` and `out` may overlap).
 */
[[nodiscard]] inline Status ApplyRows(std::span<const extent_t> offsets,
                                      std::span<const index_t> sources,
                                      std::span<const double> weights,
                                      std::span<const double> in,
                                      std::span<double> out) noexcept {
  if (offsets.size() != out.size() + 1 || sources.size() != weights.size() ||
      offsets.front() != 0 ||
      offsets.back() != static_cast<extent_t>(sources.size())) {
    return Status(ErrorCode::kShape, "the transfer does not fit the values");
  }
  for (std::size_t i = 0; i + 1 < offsets.size(); ++i) {
    if (offsets[i] > offsets[i + 1]) {
      return Status(ErrorCode::kShape, "the transfer rows are not ordered");
    }
  }
  for (const index_t s : sources) {
    if (s < 0 || static_cast<std::size_t>(s) >= in.size()) {
      return Status(ErrorCode::kIndex,
                    "a transfer source is outside the "
                    "old values");
    }
  }
  std::vector<double> values(out.size());
  for (std::size_t i = 0; i < out.size(); ++i) {
    double v = 0.0;
    for (auto k = static_cast<std::size_t>(offsets[i]);
         k < static_cast<std::size_t>(offsets[i + 1]); ++k) {
      v += weights[k] * in[static_cast<std::size_t>(sources[k])];
    }
    values[i] = v;
  }
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = values[i];
  }
  return Status{};
}

/**
 * @brief The midpoint z of a and b, each coordinate @f$(a_k + b_k) \cdot
 *   0.5@f$, and whether it is exact: every sum @f$a_k + b_k@f$ is a finite
 *   double (its rounding error, computed exactly by Knuth's TwoSum, is
 *   zero) and halving it is exact.
 * @tparam D The dimension.
 * @param[in] a One end.
 * @param[in] b The other end.
 * @param[out] z The midpoint.
 * @return Whether z is the exact midpoint.
 */
template <std::size_t D>
[[nodiscard]] inline bool ExactMidpoint(const GeometryPoint<D>& a,
                                        const GeometryPoint<D>& b,
                                        GeometryPoint<D>& z) noexcept {
  bool exact = true;
  for (std::size_t k = 0; k < D; ++k) {
    const double s = a[k] + b[k];
    const double bb = s - a[k];
    const double error = (a[k] - (s - bb)) + (b[k] - bb);
    z[k] = s * 0.5;
    exact = exact && std::isfinite(s) && error == 0.0 && z[k] * 2.0 == s;
  }
  return exact;
}

}  // namespace internal_kernels_adapt_transfer
/// @endcond

/**
 * @brief Transfers nodal values from the old mesh to the new one.
 * @param[in] transfer The transfer filled by the adaptation.
 * @param[in] old_values One value per vertex of the old mesh.
 * @param[out] new_values One value per vertex of the new mesh; written only
 *   when the call succeeds.
 * @return ErrorCode::kShape when `old_values` does not have
 *   `transfer.old_vertices` entries or `new_values` does not have one per
 *   vertex row (or the rows are malformed), ErrorCode::kIndex for a source
 *   outside the old values.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status TransferVertexValues(
    const AdaptTransfer& transfer, std::span<const double> old_values,
    std::span<double> new_values) noexcept {
  if (static_cast<extent_t>(old_values.size()) != transfer.old_vertices ||
      transfer.vertex_offsets.empty()) {
    return Status(ErrorCode::kShape, "the values do not fit the transfer");
  }
  return internal_kernels_adapt_transfer::ApplyRows(
      transfer.vertex_offsets, transfer.vertex_sources, transfer.vertex_weights,
      old_values, new_values);
}

/**
 * @brief Transfers cell values from the old mesh to the new one.
 * @param[in] transfer The transfer filled by the adaptation.
 * @param[in] old_values One value per cell of the old mesh.
 * @param[out] new_values One value per cell of the new mesh; written only
 *   when the call succeeds.
 * @return ErrorCode::kInvalidState when the transfer has no cell rows,
 *   otherwise as TransferVertexValues().
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status TransferCellValues(
    const AdaptTransfer& transfer, std::span<const double> old_values,
    std::span<double> new_values) noexcept {
  if (transfer.cell_offsets.empty()) {
    return Status(ErrorCode::kInvalidState,
                  "this adaptation provides no cell transfer");
  }
  if (static_cast<extent_t>(old_values.size()) != transfer.old_cells) {
    return Status(ErrorCode::kShape, "the values do not fit the transfer");
  }
  return internal_kernels_adapt_transfer::ApplyRows(
      transfer.cell_offsets, transfer.cell_sources, transfer.cell_weights,
      old_values, new_values);
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_ADAPT_TRANSFER_H_
