// SPDX-License-Identifier: Apache-2.0
// imce.kernels.mesh.grid.boundary_conditions: boundary conditions as data.
// Expected values are written from the definitions in the header's table.
#include "imce/kernels/mesh/boundary_conditions.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/mesh/shapes.h"
#include "imce/kernels/mesh/tensor_grid.h"
#include "imce/kernels/mesh/uniform_mesh.h"

namespace imce {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

const std::vector<double>& OutsideDomain() {
  static const std::vector<double> values = {
      kNaN,
      kInf,
      -kInf,
      0x1p501,
      -0x1p501,
      0x1p-501,
      -0x1p-501,
      std::numeric_limits<double>::denorm_min(),
      std::numeric_limits<double>::max()};
  return values;
}

const std::vector<double>& DomainEnds() {
  static const std::vector<double> values = {0.0,      -0.0,     0x1p500,
                                             -0x1p500, 0x1p-500, -0x1p-500};
  return values;
}

// g(x, t) = 1000 t + x0 + 10 x1 + 100 x2 + context, exact for the values
// used below, so the tests see that x, t and the context arrive unchanged.
template <std::size_t Dim>
double Probe(const GeometryPoint<Dim>& x, double t,
             const void* context) noexcept {
  double g = 1000.0 * t;
  double scale = 1.0;
  for (std::size_t a = 0; a < Dim; ++a) {
    g += scale * x[a];
    scale *= 10.0;
  }
  return g + *static_cast<const double*>(context);
}

template <std::size_t Dim>
double NotFinite(const GeometryPoint<Dim>& /*x*/, double t,
                 const void* /*context*/) noexcept {
  return t > 0.0 ? kInf : kNaN;
}

template <std::size_t Dim>
BoundaryData<Dim> Constant(double c) {
  BoundaryData<Dim> d;
  d.constant = c;
  return d;
}

TEST(BoundaryCondition, KindsAndCoefficients) {
  // The table of the header: kind, alpha, beta, whether it carries data.
  struct Row {
    double alpha, beta;
    BoundaryCondition<2> c;
    BoundaryKind kind;
    bool data;
  };
  const Row rows[] = {
      {1.0, 0.0, *DirichletCondition<2>(Constant<2>(3.0)),
       BoundaryKind::kDirichlet, true},
      {0.0, 1.0, *NeumannCondition<2>(Constant<2>(-1.0)),
       BoundaryKind::kNeumann, true},
      {2.0, 0.5, *RobinCondition<2>(2.0, 0.5, Constant<2>(1.0)),
       BoundaryKind::kRobin, true},
      {0.0, 0.0, *InflowCondition<2>(Constant<2>(4.0)), BoundaryKind::kInflow,
       true},
      {0.0, 0.0, PeriodicCondition<2>(), BoundaryKind::kPeriodic, false},
      {0.0, 0.0, OutflowCondition<2>(), BoundaryKind::kOutflow, false},
      {0.0, 0.0, ReflectingCondition<2>(), BoundaryKind::kReflecting, false},
      {1.0, 0.0, BoundaryCondition<2>(), BoundaryKind::kDirichlet, true}};
  const double data[] = {3.0, -1.0, 1.0, 4.0, 0.0, 0.0, 0.0, 0.0};
  std::size_t k = 0;
  for (const Row& r : rows) {
    EXPECT_EQ(r.c.kind(), r.kind) << k;
    EXPECT_EQ(r.c.alpha(), r.alpha) << k;
    EXPECT_EQ(r.c.beta(), r.beta) << k;
    EXPECT_EQ(r.c.has_data(), r.data) << k;
    const Result<double> v = r.c.Value({0.0, 0.0}, 0.0);
    if (r.data) {
      ASSERT_TRUE(v.ok()) << k;
      EXPECT_EQ(*v, data[k]) << k;  // the default is u = 0
    } else {
      EXPECT_EQ(v.status().code(), ErrorCode::kInvalidArgument) << k;
    }
    ++k;
  }
}

TEST(BoundaryCondition, ConstantAndTimeDependentData) {
  EXPECT_EQ(*DirichletCondition<1>(Constant<1>(3.0))->Value({0.5}, 7.0), 3.0);
  const double offset = 0.25;
  BoundaryData<3> data;
  data.function = &Probe<3>;
  data.context = &offset;
  for (const auto& c :
       {*DirichletCondition<3>(data), *NeumannCondition<3>(data),
        *RobinCondition<3>(1.0, 2.0, data), *InflowCondition<3>(data)}) {
    EXPECT_EQ(*c.Value({1.0, 2.0, 3.0}, 0.0), 321.25);
    EXPECT_EQ(*c.Value({1.0, 2.0, 3.0}, 0.5), 821.25);
    EXPECT_EQ(*c.Value({0.0, 0.0, 0.0}, 2.0), 2000.25);
  }
  BoundaryData<2> bad;
  bad.function = &NotFinite<2>;
  const auto c = *NeumannCondition<2>(bad);
  EXPECT_EQ(c.Value({0.0, 0.0}, 1.0).status().code(), ErrorCode::kNumerical);
  EXPECT_EQ(c.Value({0.0, 0.0}, 0.0).status().code(), ErrorCode::kNumerical);
}

TEST(BoundaryCondition, DomainRefusals) {
  for (const double x : OutsideDomain()) {
    EXPECT_EQ(DirichletCondition<2>(Constant<2>(x)).status().code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(NeumannCondition<2>(Constant<2>(x)).status().code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(InflowCondition<2>(Constant<2>(x)).status().code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(RobinCondition<2>(1.0, 1.0, Constant<2>(x)).status().code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(RobinCondition<2>(x, 1.0, Constant<2>(0.0)).status().code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(RobinCondition<2>(1.0, x, Constant<2>(0.0)).status().code(),
              ErrorCode::kInvalidArgument);
    const auto c = *DirichletCondition<2>(Constant<2>(1.0));
    EXPECT_EQ(c.Value({0.0, 0.0}, x).status().code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(c.Value({x, 0.0}, 0.0).status().code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(c.Value({0.0, x}, 0.0).status().code(),
              ErrorCode::kInvalidArgument);
  }
  EXPECT_EQ(RobinCondition<2>(0.0, 0.0, Constant<2>(1.0)).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(RobinCondition<2>(-0.0, 0.0, Constant<2>(1.0)).status().code(),
            ErrorCode::kInvalidArgument);
  for (const double x : DomainEnds()) {
    EXPECT_TRUE(DirichletCondition<2>(Constant<2>(x)).ok()) << x;
    EXPECT_TRUE(RobinCondition<2>(x, 1.0, Constant<2>(x)).ok()) << x;
    EXPECT_TRUE(RobinCondition<2>(1.0, x, Constant<2>(x)).ok()) << x;
    const auto c = *DirichletCondition<2>(Constant<2>(x));
    EXPECT_EQ(*c.Value({x, x}, x), x);
  }
  // Robin with one zero coefficient is accepted (a Dirichlet or Neumann
  // condition written as Robin).
  EXPECT_TRUE(RobinCondition<2>(0.0, 3.0, Constant<2>(1.0)).ok());
  EXPECT_TRUE(RobinCondition<2>(3.0, 0.0, Constant<2>(1.0)).ok());
}

TEST(BoundaryCondition, FlowDirectionAtEachSide) {
  using P = GridBoundaryPart;
  // Upper end of axis 0: n = +e0.
  EXPECT_EQ(*Flow<2>(P{0, GridSide::kUpper}, {1.0, 0.0}), FlowDirection::kOut);
  EXPECT_EQ(*Flow<2>(P{0, GridSide::kUpper}, {-1.0, 5.0}), FlowDirection::kIn);
  EXPECT_EQ(*Flow<2>(P{0, GridSide::kUpper}, {0.0, 5.0}),
            FlowDirection::kTangential);
  // Lower end: n = -e0.
  EXPECT_EQ(*Flow<2>(P{0, GridSide::kLower}, {1.0, 0.0}), FlowDirection::kIn);
  EXPECT_EQ(*Flow<2>(P{0, GridSide::kLower}, {-0x1p-500, 0.0}),
            FlowDirection::kOut);
  EXPECT_EQ(*Flow<2>(P{0, GridSide::kLower}, {-0.0, 0.0}),
            FlowDirection::kTangential);
  EXPECT_EQ(*Flow<3>(P{2, GridSide::kLower}, {0.0, 0.0, 2.0}),
            FlowDirection::kIn);
  EXPECT_EQ(*Flow<3>(P{2, GridSide::kUpper}, {0.0, 0.0, 2.0}),
            FlowDirection::kOut);
  EXPECT_EQ(Flow<2>(P{2, GridSide::kLower}, {1.0, 0.0}).status().code(),
            ErrorCode::kInvalidArgument);
  for (const double x : OutsideDomain()) {
    EXPECT_EQ(Flow<2>(P{0, GridSide::kLower}, {x, 0.0}).status().code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(Flow<2>(P{0, GridSide::kLower}, {0.0, x}).status().code(),
              ErrorCode::kInvalidArgument);
    EXPECT_EQ(
        ReflectVelocity<2>(P{1, GridSide::kLower}, {x, 1.0}).status().code(),
        ErrorCode::kInvalidArgument);
  }
}

TEST(BoundaryCondition, SpecularReflection) {
  using P = GridBoundaryPart;
  const GeometryPoint<3> v{0.3, -1.5, 2.0};
  for (std::size_t a = 0; a < 3; ++a) {
    for (const GridSide side : {GridSide::kLower, GridSide::kUpper}) {
      const P part{a, side};
      const GeometryPoint<3> r = *ReflectVelocity<3>(part, v);
      // n = +e_a at the upper end, -e_a at the lower end, built here.
      GeometryPoint<3> n{};
      n[a] = side == GridSide::kUpper ? 1.0 : -1.0;
      const double vn = (v[0] * n[0]) + (v[1] * n[1]) + (v[2] * n[2]);
      for (std::size_t b = 0; b < 3; ++b) {
        EXPECT_EQ(r[b], v[b] - (2.0 * vn * n[b]));
      }
      EXPECT_EQ(*ReflectVelocity<3>(part, r), v);
      // v . n decides in (< 0) and out (> 0); reflection exchanges them.
      const FlowDirection in_or_out =
          vn < 0.0 ? FlowDirection::kIn : FlowDirection::kOut;
      const FlowDirection swapped =
          vn < 0.0 ? FlowDirection::kOut : FlowDirection::kIn;
      EXPECT_EQ(*Flow<3>(part, v), in_or_out);
      EXPECT_EQ(*Flow<3>(part, r), swapped);
    }
  }
  // A tangential velocity stays tangential and unchanged.
  const GeometryPoint<3> t{0.0, 4.0, -1.0};
  EXPECT_EQ(*ReflectVelocity<3>(P{0, GridSide::kLower}, t),
            (GeometryPoint<3>{-0.0, 4.0, -1.0}));
  EXPECT_EQ(*Flow<3>(P{0, GridSide::kLower}, t), FlowDirection::kTangential);
  EXPECT_EQ(
      ReflectVelocity<2>(P{2, GridSide::kLower}, {1.0, 0.0}).status().code(),
      ErrorCode::kInvalidArgument);
}

TensorGrid<2> MixedGrid() {
  // Axis 0 bounded [0, 2] in 2 cells, axis 1 periodic [0, 1] in 2 cells.
  std::array<GridAxis, 2> axes{
      std::move(*MakeUniformAxis(0.0, 2.0, 2)),
      std::move(*MakeUniformAxis(0.0, 1.0, 2, MeshBoundary::kPeriodic))};
  return std::move(*MakeTensorGrid<2>(axes));
}

TEST(BoundaryConditionSet, MixedConditionsPerSide) {
  const TensorGrid<2> g = MixedGrid();
  using P = GridBoundaryPart;
  const std::array<BoundaryAssignment<2>, 2> given{
      BoundaryAssignment<2>{P{0, GridSide::kUpper},
                            *RobinCondition<2>(1.0, 2.0, Constant<2>(5.0))},
      BoundaryAssignment<2>{P{0, GridSide::kLower},
                            *DirichletCondition<2>(Constant<2>(-1.0))}};
  const Result<BoundaryConditionSet<2>> set =
      MakeBoundaryConditionSet<2>(g, given);
  ASSERT_TRUE(set.ok()) << set.status().message();
  EXPECT_EQ(set->Condition(P{0, GridSide::kLower})->kind(),
            BoundaryKind::kDirichlet);
  EXPECT_EQ(set->Condition(P{0, GridSide::kUpper})->kind(),
            BoundaryKind::kRobin);
  EXPECT_EQ(set->Condition(P{1, GridSide::kLower})->kind(),
            BoundaryKind::kPeriodic);
  EXPECT_EQ(set->Condition(P{1, GridSide::kUpper})->kind(),
            BoundaryKind::kPeriodic);
  EXPECT_EQ(*set->Value(P{0, GridSide::kLower}, {0.0, 0.5}, 1.0), -1.0);
  EXPECT_EQ(*set->Value(P{0, GridSide::kUpper}, {2.0, 0.5}, 1.0), 5.0);
  EXPECT_EQ(set->Value(P{1, GridSide::kUpper}, {1.0, 1.0}, 1.0).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(set->Condition(P{2, GridSide::kUpper}).status().code(),
            ErrorCode::kIndex);
  // The boundary faces of the grid find their side's condition.
  for (index_t j = 0; j < 2; ++j) {
    EXPECT_EQ(set->Condition(*g.Face(0, {0, j}))->kind(),
              BoundaryKind::kDirichlet);
    EXPECT_EQ(set->Condition(*g.Face(0, {2, j}))->kind(), BoundaryKind::kRobin);
  }
  EXPECT_EQ(set->Condition(*g.Face(0, {1, 0})).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_EQ(set->Condition(*g.Face(1, {0, 0})).status().code(),
            ErrorCode::kInvalidArgument);
}

TEST(BoundaryConditionSet, EveryKindInOneSetWithTimeDependence) {
  std::array<GridAxis, 3> axes{std::move(*MakeUniformAxis(0.0, 1.0, 2)),
                               std::move(*MakeUniformAxis(0.0, 1.0, 2)),
                               std::move(*MakeUniformAxis(0.0, 1.0, 2))};
  const TensorGrid<3> g = std::move(*MakeTensorGrid<3>(axes));
  const double offset = 0.0;
  BoundaryData<3> data;
  data.function = &Probe<3>;
  data.context = &offset;
  using P = GridBoundaryPart;
  const std::array<BoundaryAssignment<3>, 6> given{
      BoundaryAssignment<3>{P{0, GridSide::kLower},
                            *DirichletCondition<3>(data)},
      BoundaryAssignment<3>{P{0, GridSide::kUpper},
                            *NeumannCondition<3>(Constant<3>(0.0))},
      BoundaryAssignment<3>{P{1, GridSide::kLower},
                            *RobinCondition<3>(1.0, 1.0, Constant<3>(2.0))},
      BoundaryAssignment<3>{P{1, GridSide::kUpper}, *InflowCondition<3>(data)},
      BoundaryAssignment<3>{P{2, GridSide::kLower}, OutflowCondition<3>()},
      BoundaryAssignment<3>{P{2, GridSide::kUpper}, ReflectingCondition<3>()}};
  const auto set = MakeBoundaryConditionSet<3>(g, given);
  ASSERT_TRUE(set.ok());
  const BoundaryKind kinds[] = {
      BoundaryKind::kDirichlet, BoundaryKind::kNeumann,
      BoundaryKind::kRobin,     BoundaryKind::kInflow,
      BoundaryKind::kOutflow,   BoundaryKind::kReflecting};
  for (std::size_t id = 0; id < 6; ++id) {
    const P part{id / 2, id % 2 == 0 ? GridSide::kLower : GridSide::kUpper};
    EXPECT_EQ(set->Condition(part)->kind(), kinds[id]) << id;
  }
  // Time-dependent data: the same point at two times.
  EXPECT_EQ(*set->Value(P{0, GridSide::kLower}, {0.0, 0.5, 0.25}, 0.0), 30.0);
  EXPECT_EQ(*set->Value(P{0, GridSide::kLower}, {0.0, 0.5, 0.25}, 0.125),
            155.0);
  EXPECT_EQ(*set->Value(P{1, GridSide::kUpper}, {0.5, 1.0, 0.0}, 1.0), 1010.5);
}

TEST(BoundaryConditionSet, Refusals) {
  const TensorGrid<2> g = MixedGrid();
  using P = GridBoundaryPart;
  using A = BoundaryAssignment<2>;
  const auto d = *DirichletCondition<2>(Constant<2>(0.0));
  const auto code = [&](std::vector<A> given) {
    return MakeBoundaryConditionSet<2>(g, std::span<const A>(given))
        .status()
        .code();
  };
  // A bounded side left out.
  EXPECT_EQ(code({A{P{0, GridSide::kLower}, d}}), ErrorCode::kInvalidArgument);
  EXPECT_EQ(code({}), ErrorCode::kInvalidArgument);
  // A side assigned twice.
  EXPECT_EQ(code({A{P{0, GridSide::kLower}, d}, A{P{0, GridSide::kUpper}, d},
                  A{P{0, GridSide::kLower}, d}}),
            ErrorCode::kInvalidArgument);
  // The periodic condition on a bounded side.
  EXPECT_EQ(code({A{P{0, GridSide::kLower}, PeriodicCondition<2>()},
                  A{P{0, GridSide::kUpper}, d}}),
            ErrorCode::kInvalidArgument);
  // Another condition on a periodic side.
  EXPECT_EQ(code({A{P{0, GridSide::kLower}, d}, A{P{0, GridSide::kUpper}, d},
                  A{P{1, GridSide::kLower}, d}}),
            ErrorCode::kInvalidArgument);
  // An axis outside the grid.
  EXPECT_EQ(code({A{P{0, GridSide::kLower}, d}, A{P{0, GridSide::kUpper}, d},
                  A{P{2, GridSide::kLower}, d}}),
            ErrorCode::kIndex);
  // The periodic condition given explicitly, once per periodic side, is
  // accepted; given twice it is refused.
  EXPECT_EQ(code({A{P{0, GridSide::kLower}, d}, A{P{0, GridSide::kUpper}, d},
                  A{P{1, GridSide::kLower}, PeriodicCondition<2>()},
                  A{P{1, GridSide::kUpper}, PeriodicCondition<2>()}}),
            ErrorCode::kOk);
  EXPECT_EQ(code({A{P{0, GridSide::kLower}, d}, A{P{0, GridSide::kUpper}, d},
                  A{P{1, GridSide::kLower}, PeriodicCondition<2>()},
                  A{P{1, GridSide::kLower}, PeriodicCondition<2>()}}),
            ErrorCode::kInvalidArgument);
}

// The first version of rewritten tests, kept as additional checks.

TEST(BoundaryCondition, KindsAndCoefficientsFirstVersion) {
  const auto d = *DirichletCondition<2>(Constant<2>(3.0));
  EXPECT_EQ(d.kind(), BoundaryKind::kDirichlet);
  EXPECT_EQ(d.alpha(), 1.0);
  EXPECT_EQ(d.beta(), 0.0);
  EXPECT_TRUE(d.has_data());
  const auto n = *NeumannCondition<2>(Constant<2>(-1.0));
  EXPECT_EQ(n.kind(), BoundaryKind::kNeumann);
  EXPECT_EQ(n.alpha(), 0.0);
  EXPECT_EQ(n.beta(), 1.0);
  const auto r = *RobinCondition<2>(2.0, 0.5, Constant<2>(1.0));
  EXPECT_EQ(r.kind(), BoundaryKind::kRobin);
  EXPECT_EQ(r.alpha(), 2.0);
  EXPECT_EQ(r.beta(), 0.5);
  const auto i = *InflowCondition<2>(Constant<2>(4.0));
  EXPECT_EQ(i.kind(), BoundaryKind::kInflow);
  EXPECT_TRUE(i.has_data());
  EXPECT_EQ(PeriodicCondition<2>().kind(), BoundaryKind::kPeriodic);
  EXPECT_EQ(OutflowCondition<2>().kind(), BoundaryKind::kOutflow);
  EXPECT_EQ(ReflectingCondition<2>().kind(), BoundaryKind::kReflecting);
  for (const auto& c : {PeriodicCondition<2>(), OutflowCondition<2>(),
                        ReflectingCondition<2>()}) {
    EXPECT_FALSE(c.has_data());
    const Result<double> v = c.Value({0.0, 0.0}, 0.0);
    EXPECT_EQ(v.status().code(), ErrorCode::kInvalidArgument);
  }
  // The default is u = 0.
  const BoundaryCondition<3> def;
  EXPECT_EQ(def.kind(), BoundaryKind::kDirichlet);
  EXPECT_EQ(*def.Value({1.0, 2.0, 3.0}, 0.0), 0.0);
}

TEST(BoundaryCondition, SpecularReflectionFirstVersion) {
  using P = GridBoundaryPart;
  const GeometryPoint<3> v{0.3, -1.5, 2.0};
  for (std::size_t a = 0; a < 3; ++a) {
    for (const GridSide side : {GridSide::kLower, GridSide::kUpper}) {
      const P part{a, side};
      const GeometryPoint<3> r = *ReflectVelocity<3>(part, v);
      // v - 2 (v . n) n with n = +-e_a, written out.
      const GeometryPoint<3> n = OutwardNormal<3>(part);
      const double vn = (v[0] * n[0]) + (v[1] * n[1]) + (v[2] * n[2]);
      for (std::size_t b = 0; b < 3; ++b) {
        EXPECT_EQ(r[b], v[b] - (2.0 * vn * n[b]));
      }
      EXPECT_EQ(*ReflectVelocity<3>(part, r), v);
      // An incoming velocity leaves after reflection and vice versa.
      const FlowDirection before = *Flow<3>(part, v);
      const FlowDirection after = *Flow<3>(part, r);
      EXPECT_NE(before, after);
    }
  }
  EXPECT_EQ(
      ReflectVelocity<2>(P{2, GridSide::kLower}, {1.0, 0.0}).status().code(),
      ErrorCode::kInvalidArgument);
}

}  // namespace
}  // namespace imce
