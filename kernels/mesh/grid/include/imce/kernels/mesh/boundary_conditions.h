// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Boundary conditions as data: Dirichlet, Neumann, Robin, periodic,
 *   inflow, outflow and reflecting conditions, assigned per boundary part
 *   of a TensorGrid, with time-dependent data.
 *
 * Written from the definitions, with @f$n@f$ the outward unit normal of the
 * boundary part (OutwardNormal()) and @f$g(x, t)@f$ the condition's data:
 *
 * | Kind | Meaning |
 * |---|---|
 * | Dirichlet | @f$u = g@f$ |
 * | Neumann | @f$\partial u / \partial n = g@f$ |
 * | Robin | @f$\alpha u + \beta\, \partial u / \partial n = g@f$, @f$(\alpha,
 * \beta) \ne 0@f$ | | Periodic | the two ends of a periodic axis are one; no
 * data | | Inflow | @f$u = g@f$ where the transport velocity @f$a@f$ enters,
 * @f$a \cdot n < 0@f$ | | Outflow | nothing is imposed where @f$a \cdot n \ge
 * 0@f$; no data | | Reflecting | specular reflection: the incoming state at
 * velocity @f$v@f$ is the outgoing one at @f$v - 2 (v \cdot n) n@f$
 * (ReflectVelocity()); for a scalar field @f$\partial u / \partial n = 0@f$; no
 * data |
 *
 * Mixed conditions are different kinds on different boundary parts: a
 * BoundaryConditionSet holds one condition per part, of any kinds. Dirichlet
 * and Neumann are stored as Robin coefficients @f$(1, 0)@f$ and
 * @f$(0, 1)@f$. These are data only: how a discretisation imposes them is
 * the discretisation's.
 *
 * Numbers follow the numeric domain of docs/OS.md: a constant, a Robin
 * coefficient, a time or a coordinate that is not finite or is nonzero of
 * magnitude outside @f$[2^{-500}, 2^{500}]@f$ is refused with
 * kInvalidArgument.
 * @ingroup imce_kernels
 */
#ifndef IMCE_KERNELS_MESH_BOUNDARY_CONDITIONS_H_
#define IMCE_KERNELS_MESH_BOUNDARY_CONDITIONS_H_

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/tensor_grid.h"

namespace imce {

/**
 * @brief The kind of a boundary condition.
 * @ingroup imce_kernels
 */
enum class BoundaryKind : std::uint8_t {
  kDirichlet,   ///< @f$u = g@f$.
  kNeumann,     ///< @f$\partial u / \partial n = g@f$.
  kRobin,       ///< @f$\alpha u + \beta\, \partial u / \partial n = g@f$.
  kPeriodic,    ///< The ends of a periodic axis are identified.
  kInflow,      ///< @f$u = g@f$ where @f$a \cdot n < 0@f$.
  kOutflow,     ///< Nothing imposed where @f$a \cdot n \ge 0@f$.
  kReflecting,  ///< Specular reflection; @f$\partial u / \partial n = 0@f$.
};

/**
 * @brief The data @f$g(x, t)@f$ of a condition: a constant, or a function
 *   of the boundary point and the time.
 * @tparam Dim The dimension, 1 to 3.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
struct BoundaryData {
  /// A function @f$g(x, t)@f$ with a caller's context.
  using Function = double (*)(const GeometryPoint<Dim>& x, double t,
                              const void* context) noexcept;
  /// The function, or null for the constant.
  Function function = nullptr;
  /// Passed to the function unchanged; the caller keeps it alive.
  const void* context = nullptr;
  /// The value when `function` is null.
  double constant = 0.0;
};

namespace internal_kernels_boundary_conditions {
template <std::size_t Dim>
  requires GeometryDimension<Dim>
struct BoundaryConditionAccess;
}  // namespace internal_kernels_boundary_conditions

/**
 * @brief One boundary condition; made by DirichletCondition(),
 *   NeumannCondition(), RobinCondition(), PeriodicCondition(),
 *   InflowCondition(), OutflowCondition() or ReflectingCondition().
 *
 * A value type; copies are independent (a function's context is shared).
 * The default value is a homogeneous Dirichlet condition.
 * @tparam Dim The dimension, 1 to 3.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
class BoundaryCondition {
 public:
  /// A homogeneous Dirichlet condition, @f$u = 0@f$.
  BoundaryCondition() noexcept = default;

  /// @return the kind.
  [[nodiscard]] BoundaryKind kind() const noexcept { return kind_; }
  /// @return @f$\alpha@f$: 1 Dirichlet, 0 Neumann, the given value Robin,
  /// 0 otherwise.
  [[nodiscard]] double alpha() const noexcept { return alpha_; }
  /// @return @f$\beta@f$: 0 Dirichlet, 1 Neumann, the given value Robin,
  /// 0 otherwise.
  [[nodiscard]] double beta() const noexcept { return beta_; }
  /// @return whether the kind carries data @f$g@f$ (Dirichlet, Neumann,
  /// Robin, inflow).
  [[nodiscard]] bool has_data() const noexcept {
    return kind_ == BoundaryKind::kDirichlet ||
           kind_ == BoundaryKind::kNeumann || kind_ == BoundaryKind::kRobin ||
           kind_ == BoundaryKind::kInflow;
  }

  /**
   * @brief The data @f$g(x, t)@f$: the constant, or the function's value.
   * @param[in] x The boundary point.
   * @param[in] t The time.
   * @return The value; kInvalidArgument for a kind without data or an
   *   @f$x@f$ or @f$t@f$ outside the numeric domain; kNumerical when the
   *   function returns a value that is not finite.
   */
  [[nodiscard]] Result<double> Value(const GeometryPoint<Dim>& x,
                                     double t) const noexcept;

 private:
  friend struct internal_kernels_boundary_conditions::BoundaryConditionAccess<
      Dim>;

  BoundaryKind kind_ = BoundaryKind::kDirichlet;
  double alpha_ = 1.0;
  double beta_ = 0.0;
  BoundaryData<Dim> data_{};
};

namespace internal_kernels_boundary_conditions {

/**
 * @brief Whether `x` is finite and zero or of magnitude in
 *   @f$[2^{-500}, 2^{500}]@f$.
 * @param[in] x The number.
 * @return True inside the numeric domain.
 */
[[nodiscard]] inline bool InDomain(double x) noexcept {
  return std::isfinite(x) && internal_kernels_tensor_grid::InDomain(x);
}

/// Builds BoundaryCondition values for the factories.
template <std::size_t Dim>
  requires GeometryDimension<Dim>
struct BoundaryConditionAccess {
  /**
   * @brief A condition of checked values.
   * @param[in] kind The kind.
   * @param[in] alpha The coefficient of @f$u@f$.
   * @param[in] beta The coefficient of @f$\partial u / \partial n@f$.
   * @param[in] data The data.
   * @return The condition.
   */
  [[nodiscard]] static BoundaryCondition<Dim> Make(
      BoundaryKind kind, double alpha, double beta,
      const BoundaryData<Dim>& data) noexcept {
    BoundaryCondition<Dim> c;
    c.kind_ = kind;
    c.alpha_ = alpha;
    c.beta_ = beta;
    c.data_ = data;
    return c;
  }
};

/**
 * @brief Checks the constant of `data` (a function is checked when called).
 * @tparam Dim The dimension.
 * @param[in] data The data.
 * @return OK, or kInvalidArgument for a constant outside the domain.
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Status CheckData(const BoundaryData<Dim>& data) noexcept {
  if (data.function == nullptr && !InDomain(data.constant)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the constant is outside the numeric domain");
  }
  return Status::Ok();
}

/**
 * @brief A condition with data after checking the data.
 * @tparam Dim The dimension.
 * @param[in] kind The kind.
 * @param[in] alpha The coefficient of @f$u@f$.
 * @param[in] beta The coefficient of the normal derivative.
 * @param[in] data The data.
 * @return The condition, or the refusal of CheckData().
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<BoundaryCondition<Dim>> WithData(
    BoundaryKind kind, double alpha, double beta,
    const BoundaryData<Dim>& data) noexcept {
  if (Status checked = CheckData(data); !checked.ok()) {
    return checked;
  }
  return BoundaryConditionAccess<Dim>::Make(kind, alpha, beta, data);
}

}  // namespace internal_kernels_boundary_conditions

template <std::size_t Dim>
  requires GeometryDimension<Dim>
Result<double> BoundaryCondition<Dim>::Value(const GeometryPoint<Dim>& x,
                                             double t) const noexcept {
  namespace bc = internal_kernels_boundary_conditions;
  if (!has_data()) {
    return Status(ErrorCode::kInvalidArgument, "the condition has no data");
  }
  if (!bc::InDomain(t)) {
    return Status(ErrorCode::kInvalidArgument,
                  "the time is outside the numeric domain");
  }
  for (std::size_t a = 0; a < Dim; ++a) {
    if (!bc::InDomain(x[a])) {
      return Status(ErrorCode::kInvalidArgument,
                    "a coordinate is outside the numeric domain");
    }
  }
  if (data_.function == nullptr) {
    return data_.constant;
  }
  const double g = data_.function(x, t, data_.context);
  if (!std::isfinite(g)) {
    return Status(ErrorCode::kNumerical, "the data is not finite");
  }
  return g;
}

/**
 * @brief @f$u = g@f$.
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] data @f$g@f$.
 * @return The condition, or kInvalidArgument for a constant outside the
 *   numeric domain.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<BoundaryCondition<Dim>> DirichletCondition(
    const BoundaryData<Dim>& data) noexcept {
  return internal_kernels_boundary_conditions::WithData<Dim>(
      BoundaryKind::kDirichlet, 1.0, 0.0, data);
}

/**
 * @brief @f$\partial u / \partial n = g@f$.
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] data @f$g@f$.
 * @return The condition, or kInvalidArgument for a constant outside the
 *   numeric domain.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<BoundaryCondition<Dim>> NeumannCondition(
    const BoundaryData<Dim>& data) noexcept {
  return internal_kernels_boundary_conditions::WithData<Dim>(
      BoundaryKind::kNeumann, 0.0, 1.0, data);
}

/**
 * @brief @f$\alpha u + \beta\, \partial u / \partial n = g@f$.
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] alpha @f$\alpha@f$.
 * @param[in] beta @f$\beta@f$.
 * @param[in] data @f$g@f$.
 * @return The condition, kept with the given coefficients;
 *   kInvalidArgument for a coefficient or constant outside the numeric
 *   domain or @f$\alpha = \beta = 0@f$.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<BoundaryCondition<Dim>> RobinCondition(
    double alpha, double beta, const BoundaryData<Dim>& data) noexcept {
  namespace bc = internal_kernels_boundary_conditions;
  if (!bc::InDomain(alpha) || !bc::InDomain(beta)) {
    return Status(ErrorCode::kInvalidArgument,
                  "a coefficient is outside the numeric domain");
  }
  if (alpha == 0.0 && beta == 0.0) {
    return Status(ErrorCode::kInvalidArgument,
                  "both Robin coefficients are zero");
  }
  return bc::WithData<Dim>(BoundaryKind::kRobin, alpha, beta, data);
}

/**
 * @brief @f$u = g@f$ on the inflow part, @f$a \cdot n < 0@f$.
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] data @f$g@f$.
 * @return The condition, or kInvalidArgument for a constant outside the
 *   numeric domain.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<BoundaryCondition<Dim>> InflowCondition(
    const BoundaryData<Dim>& data) noexcept {
  return internal_kernels_boundary_conditions::WithData<Dim>(
      BoundaryKind::kInflow, 0.0, 0.0, data);
}

/**
 * @brief The periodic condition (no data).
 * @tparam Dim The dimension, 1 to 3.
 * @return The condition.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] BoundaryCondition<Dim> PeriodicCondition() noexcept {
  return internal_kernels_boundary_conditions::BoundaryConditionAccess<
      Dim>::Make(BoundaryKind::kPeriodic, 0.0, 0.0, {});
}

/**
 * @brief The outflow condition (no data).
 * @tparam Dim The dimension, 1 to 3.
 * @return The condition.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] BoundaryCondition<Dim> OutflowCondition() noexcept {
  return internal_kernels_boundary_conditions::BoundaryConditionAccess<
      Dim>::Make(BoundaryKind::kOutflow, 0.0, 0.0, {});
}

/**
 * @brief The reflecting condition (no data).
 * @tparam Dim The dimension, 1 to 3.
 * @return The condition.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] BoundaryCondition<Dim> ReflectingCondition() noexcept {
  return internal_kernels_boundary_conditions::BoundaryConditionAccess<
      Dim>::Make(BoundaryKind::kReflecting, 0.0, 0.0, {});
}

/**
 * @brief How a velocity meets a boundary part.
 * @ingroup imce_kernels
 */
enum class FlowDirection : std::uint8_t {
  kIn,          ///< @f$a \cdot n < 0@f$: the velocity enters the grid.
  kOut,         ///< @f$a \cdot n > 0@f$: it leaves.
  kTangential,  ///< @f$a \cdot n = 0@f$.
};

/**
 * @brief The direction of a velocity at a boundary part: the sign of
 *   @f$a \cdot n = \pm a_k@f$ (exact, since @f$n = \pm e_k@f$).
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] part The part; the caller guarantees `part.axis < Dim`.
 * @param[in] velocity The velocity @f$a@f$.
 * @return The direction, or kInvalidArgument for a component outside the
 *   numeric domain or an axis outside the grid.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<FlowDirection> Flow(
    GridBoundaryPart part, const GeometryPoint<Dim>& velocity) noexcept {
  if (part.axis >= Dim) {
    return Status(ErrorCode::kInvalidArgument, "the axis is outside the grid");
  }
  for (std::size_t a = 0; a < Dim; ++a) {
    if (!internal_kernels_boundary_conditions::InDomain(velocity[a])) {
      return Status(ErrorCode::kInvalidArgument,
                    "a velocity component is outside the numeric domain");
    }
  }
  const double an = part.side == GridSide::kUpper ? velocity[part.axis]
                                                  : -velocity[part.axis];
  if (an < 0.0) {
    return FlowDirection::kIn;
  }
  return an > 0.0 ? FlowDirection::kOut : FlowDirection::kTangential;
}

/**
 * @brief The specular reflection @f$v - 2 (v \cdot n) n@f$ of a velocity at
 *   a boundary part: component @f$k@f$ of the part's axis negated, the
 *   others kept (exact).
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] part The part.
 * @param[in] velocity The velocity @f$v@f$.
 * @return The reflected velocity, or kInvalidArgument for a component
 *   outside the numeric domain or an axis outside the grid.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<GeometryPoint<Dim>> ReflectVelocity(
    GridBoundaryPart part, const GeometryPoint<Dim>& velocity) noexcept {
  Result<FlowDirection> checked = Flow<Dim>(part, velocity);
  if (!checked.ok()) {
    return checked.status();
  }
  GeometryPoint<Dim> r = velocity;
  r[part.axis] = -r[part.axis];
  return r;
}

/**
 * @brief A condition for one boundary part, as given to
 *   MakeBoundaryConditionSet().
 * @tparam Dim The dimension, 1 to 3.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
struct BoundaryAssignment {
  GridBoundaryPart part{};             ///< The part.
  BoundaryCondition<Dim> condition{};  ///< Its condition.
};

namespace internal_kernels_boundary_conditions {
template <std::size_t Dim>
  requires GeometryDimension<Dim>
struct BoundaryConditionSetAccess;
}  // namespace internal_kernels_boundary_conditions

/**
 * @brief One condition for each of the @f$2D@f$ sides of a grid; made by
 *   MakeBoundaryConditionSet() for a given grid. The sides of a periodic
 *   axis hold PeriodicCondition(), those of a bounded axis a condition of
 *   another kind.
 * @tparam Dim The dimension, 1 to 3.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
class BoundaryConditionSet {
 public:
  /**
   * @brief The condition of a side.
   * @param[in] part The side.
   * @return The condition, or kIndex for an axis outside the grid.
   */
  [[nodiscard]] Result<BoundaryCondition<Dim>> Condition(
      GridBoundaryPart part) const noexcept {
    if (part.axis >= Dim) {
      return Status(ErrorCode::kIndex, "the axis is outside the grid");
    }
    return conditions_[part.id()];
  }

  /**
   * @brief The condition of a boundary face (GridFace::part).
   * @param[in] face A face of the grid the set was made for.
   * @return The condition; kInvalidArgument for a face that is not on a
   *   boundary part; kIndex for an axis outside the grid.
   */
  [[nodiscard]] Result<BoundaryCondition<Dim>> Condition(
      const GridFace<Dim>& face) const noexcept {
    if (!face.boundary) {
      return Status(ErrorCode::kInvalidArgument,
                    "the face is not on a boundary part");
    }
    return Condition(face.part);
  }

  /**
   * @brief The data of the condition of a side at a point and time
   *   (BoundaryCondition::Value()).
   * @param[in] part The side.
   * @param[in] x The point.
   * @param[in] t The time.
   * @return The value, or the refusal of Condition() or Value().
   */
  [[nodiscard]] Result<double> Value(GridBoundaryPart part,
                                     const GeometryPoint<Dim>& x,
                                     double t) const noexcept {
    Result<BoundaryCondition<Dim>> c = Condition(part);
    if (!c.ok()) {
      return c.status();
    }
    return c->Value(x, t);
  }

 private:
  friend struct internal_kernels_boundary_conditions::
      BoundaryConditionSetAccess<Dim>;

  BoundaryConditionSet() noexcept = default;

  std::array<BoundaryCondition<Dim>, 2 * Dim> conditions_{};
};

namespace internal_kernels_boundary_conditions {

/// Builds BoundaryConditionSet values for the factory.
template <std::size_t Dim>
  requires GeometryDimension<Dim>
struct BoundaryConditionSetAccess {
  /**
   * @brief A set of checked conditions.
   * @param[in] conditions One per side, by GridBoundaryPart::id().
   * @return The set.
   */
  [[nodiscard]] static BoundaryConditionSet<Dim> Make(
      const std::array<BoundaryCondition<Dim>, 2 * Dim>& conditions) noexcept {
    BoundaryConditionSet<Dim> set;
    set.conditions_ = conditions;
    return set;
  }
};

}  // namespace internal_kernels_boundary_conditions

/**
 * @brief The conditions of a grid: every bounded side assigned exactly once
 *   a condition that is not periodic. The sides of a periodic axis take
 *   PeriodicCondition(); they may be assigned it explicitly, once each, and
 *   nothing else.
 * @tparam Dim The dimension, 1 to 3.
 * @param[in] grid The grid.
 * @param[in] assignments The conditions, in any order.
 * @return The set; kIndex for an axis outside the grid; kInvalidArgument for
 *   a side assigned twice, a bounded side left out or given the periodic
 *   condition, or a periodic side given another condition.
 * @ingroup imce_kernels
 */
template <std::size_t Dim>
  requires GeometryDimension<Dim>
[[nodiscard]] Result<BoundaryConditionSet<Dim>> MakeBoundaryConditionSet(
    const TensorGrid<Dim>& grid,
    std::span<const BoundaryAssignment<Dim>> assignments) noexcept {
  std::array<BoundaryCondition<Dim>, 2 * Dim> conditions{};
  std::array<bool, 2 * Dim> given{};
  for (const BoundaryAssignment<Dim>& entry : assignments) {
    if (entry.part.axis >= Dim) {
      return Status(ErrorCode::kIndex, "the axis is outside the grid");
    }
    const std::size_t id = entry.part.id();
    if (given[id]) {
      return Status(ErrorCode::kInvalidArgument, "a side is assigned twice");
    }
    const bool periodic_axis = grid.axis(entry.part.axis).periodic();
    const bool periodic_kind =
        entry.condition.kind() == BoundaryKind::kPeriodic;
    if (periodic_axis != periodic_kind) {
      return Status(ErrorCode::kInvalidArgument,
                    periodic_axis
                        ? "a periodic side takes only the periodic condition"
                        : "a bounded side cannot be periodic");
    }
    given[id] = true;
    conditions[id] = entry.condition;
  }
  for (std::size_t a = 0; a < Dim; ++a) {
    for (const GridSide side : {GridSide::kLower, GridSide::kUpper}) {
      const std::size_t id = GridBoundaryPart{a, side}.id();
      if (grid.axis(a).periodic()) {
        conditions[id] = PeriodicCondition<Dim>();
      } else if (!given[id]) {
        return Status(ErrorCode::kInvalidArgument,
                      "a bounded side has no condition");
      }
    }
  }
  return internal_kernels_boundary_conditions::BoundaryConditionSetAccess<
      Dim>::Make(conditions);
}

}  // namespace imce

#endif  // IMCE_KERNELS_MESH_BOUNDARY_CONDITIONS_H_
