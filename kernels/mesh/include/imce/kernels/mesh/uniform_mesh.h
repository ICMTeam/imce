// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief One-dimensional uniform meshes of an interval
 *   @f$[a, b]@f$, bounded or periodic.
 *
 * Written from the definition: @f$N@f$ cells of width
 * @f$h = (b - a) / N@f$, node @f$x_i = a + i h@f$ for
 * @f$0 \le i \le N@f$ (with @f$x_0 = a@f$ and @f$x_N = b@f$ exactly) and
 * cell @f$i@f$ the interval @f$[x_i, x_{i+1}]@f$ with centre
 * @f$a + (i + \tfrac12) h@f$, @f$0 \le i < N@f$. A periodic mesh
 * identifies @f$x_N@f$ with @f$x_0@f$: its distinct nodes are
 * @f$x_0, \dots, x_{N-1}@f$, every integer is a cell index modulo
 * @f$N@f$ and every real number lies in a cell modulo the period
 * @f$b - a@f$. Each node and centre is computed directly from its index
 * (two roundings, of the product and of the sum) and limited to @f$b@f$,
 * so rounding does not accumulate along the mesh and every node and centre
 * lies in @f$[a, b]@f$; they are non-decreasing in the index. The values are
 * scalars on the host; FillNodes() and FillCentres() write them into host
 * arrays.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_UNIFORM_MESH_H_
#define IMCE_KERNELS_MESH_UNIFORM_MESH_H_

#include <cmath>
#include <cstdint>

#include "imce/foundation/array/array_view.h"
#include "imce/foundation/core/assert.h"
#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/foundation/runtime/memory_space.h"

namespace imce {

/**
 * @brief How a UniformMesh treats its ends.
 * @ingroup imce_kernels
 */
enum class MeshBoundary : std::uint8_t {
  kBounded,   ///< @f$[a, b]@f$ with two ends; @f$N + 1@f$ distinct nodes.
  kPeriodic,  ///< @f$b@f$ identified with @f$a@f$; @f$N@f$ distinct nodes.
};

class UniformMesh;

namespace internal_kernels_uniform_mesh {
struct UniformMeshAccess;
}  // namespace internal_kernels_uniform_mesh

/**
 * @brief A uniform mesh of @f$N@f$ cells of an interval @f$[a, b]@f$,
 *   bounded or periodic; made by MakeUniformMesh().
 *
 * A value type: copies are independent and cheap, and every member
 * function is a pure function of the mesh. Not default-constructible.
 * @ingroup imce_kernels
 */
class UniformMesh {
 public:
  /// @return the left end @f$a@f$.
  [[nodiscard]] double lower() const noexcept { return lower_; }
  /// @return the right end @f$b@f$.
  [[nodiscard]] double upper() const noexcept { return upper_; }
  /// @return the length @f$b - a@f$ (the period of a periodic mesh), as
  /// rounded.
  [[nodiscard]] double length() const noexcept { return length_; }
  /// @return the cell width @f$h = (b - a) / N@f$, as rounded.
  [[nodiscard]] double width() const noexcept { return width_; }
  /// @return the number of cells @f$N \ge 1@f$.
  [[nodiscard]] extent_t cells() const noexcept { return cells_; }
  /// @return how the mesh treats its ends.
  [[nodiscard]] MeshBoundary boundary() const noexcept { return boundary_; }
  /// @return whether the mesh is periodic.
  [[nodiscard]] bool periodic() const noexcept {
    return boundary_ == MeshBoundary::kPeriodic;
  }
  /// @return the number of distinct nodes: @f$N + 1@f$ bounded, @f$N@f$
  /// periodic.
  [[nodiscard]] extent_t nodes() const noexcept {
    return periodic() ? cells_ : cells_ + 1;
  }

  /**
   * @brief The node @f$x_i@f$: `lower()` for @f$i = 0@f$, `upper()` for
   *   @f$i = N@f$ and otherwise @f$\min(a + i h, b)@f$, with the product and
   *   the sum rounded and @f$h@f$ the rounded `width()`.
   * @param[in] i The node index; the caller guarantees
   *   @f$0 \le i \le N@f$ (checked in debug builds), also for a periodic
   *   mesh, where @f$x_N@f$ is the image of @f$x_0@f$ one period on.
   * @return The coordinate of the node.
   */
  [[nodiscard]] double Node(index_t i) const noexcept {
    IMCE_DEBUG_ASSERT_MESSAGE(i >= 0 && i <= cells_,
                              "a node index is outside the mesh");
    if (i == cells_) {
      return upper_;
    }
    return std::fmin(lower_ + (static_cast<double>(i) * width_), upper_);
  }

  /**
   * @brief The centre of cell @f$i@f$,
   *   @f$\min(a + (i + \tfrac12) h, b)@f$, rounded as Node().
   * @param[in] i The cell index; the caller guarantees @f$0 \le i < N@f$
   *   (checked in debug builds).
   * @return The coordinate of the centre.
   */
  [[nodiscard]] double Centre(index_t i) const noexcept {
    IMCE_DEBUG_ASSERT_MESSAGE(i >= 0 && i < cells_,
                              "a cell index is outside the mesh");
    return std::fmin(lower_ + ((static_cast<double>(i) + 0.5) * width_),
                     upper_);
  }

  /**
   * @brief The cell of index `i`: `i` itself in a bounded mesh, `i` modulo
   *   @f$N@f$ (in @f$[0, N)@f$) in a periodic one.
   * @param[in] i Any index; a periodic mesh accepts every `index_t`.
   * @return The cell index in @f$[0, N)@f$, or kIndex for `i` outside
   *   @f$[0, N)@f$ in a bounded mesh.
   */
  [[nodiscard]] Result<index_t> Cell(index_t i) const noexcept {
    if (periodic()) {
      index_t r = i % cells_;
      if (r < 0) {
        r += cells_;
      }
      return r;
    }
    if (i < 0 || i >= cells_) {
      return Status(ErrorCode::kIndex, "the cell index is outside the mesh");
    }
    return i;
  }

  /**
   * @brief The cell containing the point `x`.
   *
   * The result @f$c@f$ is the cell with
   * `Node(c) <= x' < Node(c + 1)` for the values Node() returns, or
   * @f$N - 1@f$ for @f$x' = b@f$, where @f$x' = x@f$ in a bounded mesh. In a
   * periodic mesh @f$x'@f$ is the image of @f$x@f$ in @f$[a, b)@f$: @f$x@f$
   * itself when it lies in @f$[a, b)@f$, cell 0 for @f$x = b@f$ (the image
   * of @f$a@f$), and otherwise
   * @f$r = \operatorname{fmod}(x, L)@f$ and
   * @f$s = \operatorname{fmod}(a, L)@f$ (both exact, @f$L@f$ = `length()`)
   * are brought to the same sign by adding @f$L@f$ to the negative one, so
   * that their difference neither overflows nor loses @f$x@f$ to rounding
   * of @f$x - a@f$; @f$d = r - s@f$, increased by @f$L@f$ when negative, is
   * the offset from @f$a@f$ (each step rounded once), and
   * @f$x' = a + d@f$, the image rounded; an @f$x'@f$ that rounds to
   * @f$b@f$ or beyond is the image of @f$a@f$ and lies in cell 0. The search
   * starts from
   * @f$\lfloor (x' - a) / h \rfloor@f$ and moves to the neighbouring cells
   * until the inequality holds, so the result agrees with Node().
   * @param[in] x The point.
   * @return The cell index, kInvalidArgument for an `x` that is not finite,
   *   or kIndex for @f$x@f$ outside @f$[a, b]@f$ in a bounded mesh.
   */
  [[nodiscard]] Result<index_t> Locate(double x) const noexcept {
    if (!std::isfinite(x)) {
      return Status(ErrorCode::kInvalidArgument, "the point is not finite");
    }
    if (periodic() && x == upper_) {
      return index_t{0};
    }
    if (periodic() && (x < lower_ || x >= upper_)) {
      double r = std::fmod(x, length_);
      double s = std::fmod(lower_, length_);
      if (r < 0.0 && s >= 0.0) {
        r += length_;
      } else if (s < 0.0 && r >= 0.0) {
        s += length_;
      }
      double d = r - s;
      if (d < 0.0) {
        d += length_;
      }
      x = lower_ + d;
      if (x >= upper_) {
        return index_t{0};
      }
    } else if (x < lower_ || x > upper_) {
      return Status(ErrorCode::kIndex, "the point is outside the mesh");
    }
    const double guess = std::floor((x - lower_) / width_);
    index_t c = 0;
    if (guess >= static_cast<double>(cells_)) {
      c = cells_ - 1;
    } else if (guess > 0.0) {
      c = static_cast<index_t>(guess);
    }
    while (c > 0 && x < Node(c)) {
      --c;
    }
    while (c < cells_ - 1 && x >= Node(c + 1)) {
      ++c;
    }
    return c;
  }

 private:
  friend struct internal_kernels_uniform_mesh::UniformMeshAccess;

  UniformMesh(double lower, double upper, extent_t cells,
              MeshBoundary boundary) noexcept
      : lower_(lower),
        upper_(upper),
        length_(upper - lower),
        width_((upper - lower) / static_cast<double>(cells)),
        cells_(cells),
        boundary_(boundary) {}

  double lower_;
  double upper_;
  double length_;
  double width_;
  extent_t cells_;
  MeshBoundary boundary_;
};

namespace internal_kernels_uniform_mesh {

/// Constructs a UniformMesh for MakeUniformMesh(), which checks the values.
struct UniformMeshAccess {
  /**
   * @brief A mesh of checked values.
   * @param[in] lower The left end.
   * @param[in] upper The right end.
   * @param[in] cells The number of cells.
   * @param[in] boundary How the mesh treats its ends.
   * @return The mesh.
   */
  [[nodiscard]] static UniformMesh Make(double lower, double upper,
                                        extent_t cells,
                                        MeshBoundary boundary) noexcept {
    return {lower, upper, cells, boundary};
  }
};

}  // namespace internal_kernels_uniform_mesh

/**
 * @brief A uniform mesh of `cells` cells of @f$[a, b]@f$ =
 *   [`lower`, `upper`].
 *
 * @f$N@f$ must not exceed @f$\lfloor (b - a) / s \rfloor@f$, with @f$s@f$
 * the spacing of doubles just below the larger of @f$|a|@f$ and
 * @f$|b|@f$, the coarsest spacing of doubles in @f$[a, b]@f$ (compared as
 * integers: @f$s@f$ is a power of two, so the quotient is exact, and it is
 * at most @f$2^{54}@f$); narrower cells cannot have distinct nodes, and are
 * refused.
 * The check is necessary, not sufficient: it does not prove that every
 * pair of computed nodes differs.
 * @param[in] lower The left end @f$a@f$.
 * @param[in] upper The right end @f$b@f$.
 * @param[in] cells The number of cells @f$N@f$.
 * @param[in] boundary Bounded (the default) or periodic.
 * @return The mesh, or kInvalidArgument for an end that is not finite,
 *   @f$b \le a@f$, a length @f$b - a@f$ that overflows or cells too
 *   narrow, or kShape for @f$N < 1@f$.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Result<UniformMesh> MakeUniformMesh(
    double lower, double upper, extent_t cells,
    MeshBoundary boundary = MeshBoundary::kBounded) noexcept {
  if (!std::isfinite(lower) || !std::isfinite(upper)) {
    return Status(ErrorCode::kInvalidArgument, "an end is not finite");
  }
  if (!(lower < upper)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the upper end is not above the lower end");
  }
  if (cells < 1) {
    return Status(ErrorCode::kShape, "a mesh needs at least one cell");
  }
  const double length = upper - lower;
  if (!std::isfinite(length)) {
    return Status(ErrorCode::kInvalidArgument, "the length overflows");
  }
  const double largest = std::fmax(std::fabs(lower), std::fabs(upper));
  const double spacing = largest - std::nextafter(largest, 0.0);
  const auto capacity = static_cast<extent_t>(std::floor(length / spacing));
  if (cells > capacity) {
    return Status(ErrorCode::kInvalidArgument,
                  "the cells are narrower than the spacing of doubles");
  }
  return internal_kernels_uniform_mesh::UniformMeshAccess::Make(
      lower, upper, cells, boundary);
}

namespace internal_kernels_uniform_mesh {

/**
 * @brief Checks that `values` is a host vector of `expected` elements.
 * @param[in] values The vector to be written.
 * @param[in] expected The number of elements it must have.
 * @return OK, kShape for another number or kMemoryAccess for device memory.
 */
[[nodiscard]] inline Status CheckOutput(const ArrayView<double, 1>& values,
                                        extent_t expected) noexcept {
  if (values.size() != expected) {
    return Status(ErrorCode::kShape,
                  "the vector does not have one element per value");
  }
  if (values.space() != MemorySpace::kHost) {
    return Status(ErrorCode::kMemoryAccess, "the vector is not in host memory");
  }
  return Status::Ok();
}

}  // namespace internal_kernels_uniform_mesh

/**
 * @brief Writes the distinct nodes, `values(i)` = `mesh.Node(i)` for
 *   @f$0 \le i <@f$ `mesh.nodes()`.
 * @param[in] mesh The mesh.
 * @param[out] values A host vector of `mesh.nodes()` elements, in any
 *   layout; unchanged on failure.
 * @return OK, kShape for another number of elements or kMemoryAccess for a
 *   vector that is not in host memory.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status FillNodes(
    const UniformMesh& mesh, const ArrayView<double, 1>& values) noexcept {
  if (Status checked =
          internal_kernels_uniform_mesh::CheckOutput(values, mesh.nodes());
      !checked.ok()) {
    return checked;
  }
  for (index_t i = 0; i < mesh.nodes(); ++i) {
    values(i) = mesh.Node(i);
  }
  return Status::Ok();
}

/**
 * @brief Writes the cell centres, `values(i)` = `mesh.Centre(i)` for
 *   @f$0 \le i <@f$ `mesh.cells()`.
 * @param[in] mesh The mesh.
 * @param[out] values A host vector of `mesh.cells()` elements, in any
 *   layout; unchanged on failure.
 * @return OK, kShape for another number of elements or kMemoryAccess for a
 *   vector that is not in host memory.
 * @ingroup imce_kernels
 */
[[nodiscard]] inline Status FillCentres(
    const UniformMesh& mesh, const ArrayView<double, 1>& values) noexcept {
  if (Status checked =
          internal_kernels_uniform_mesh::CheckOutput(values, mesh.cells());
      !checked.ok()) {
    return checked;
  }
  for (index_t i = 0; i < mesh.cells(); ++i) {
    values(i) = mesh.Centre(i);
  }
  return Status::Ok();
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_UNIFORM_MESH_H_
