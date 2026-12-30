// SPDX-License-Identifier: Apache-2.0
// The refusals of every minimiser of kernels.optimize: each case makes ONE
// call on a fresh fixture and checks the returned code, that no callback
// was called (an independent counter shared by every callback), and that
// x, lambda, the bounds and the report are unchanged bit for bit (the
// report starts as SentinelReport(), whose fields all differ from a fresh
// report).
#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/optimize/bound_constrained.h"
#include "imce/kernels/optimize/equality_constrained.h"
#include "imce/kernels/optimize/least_squares.h"
#include "imce/kernels/optimize/nelder_mead.h"
#include "imce/kernels/optimize/newton_optimize.h"
#include "imce/kernels/optimize/optimize.h"
#include "imce/kernels/optimize/sqp.h"
#include "imce/kernels/optimize/unconstrained.h"
#include "optimize_test_support.h"

namespace imce {
namespace {

using optimize_test::AsDevice;
using optimize_test::HostVector;
using optimize_test::MakeVector;
using optimize_test::Matrix;
using optimize_test::SameBits;
using optimize_test::Values;
using optimize_test::Vector;
using optimize_test::ViewAt;

constexpr double kTiny = 0x1p-501;  // below the numeric domain
constexpr double kHuge = 0x1p501;   // above it
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
// Values outside their enumerations (the refusals under test).
// NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
constexpr auto kBadMethod = static_cast<UnconstrainedMethod>(7);
// NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
constexpr auto kBadGlobalization = static_cast<NewtonOptimizeGlobalization>(7);
// NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
constexpr auto kBadSquaresMethod = static_cast<LeastSquaresMethod>(7);
constexpr double kInf = std::numeric_limits<double>::infinity();

// The arrays of one call and callbacks that count into `calls`.
struct Fixture {
  std::int64_t calls = 0;
  HostVector x = MakeVector({0.5, 0.25});
  HostVector lambda = MakeVector({0.125});
  HostVector lower = MakeVector({-1.0, -1.0});
  HostVector upper = MakeVector({1.0, 1.0});
  HostVector wide = MakeVector({-1.0, -1.0, -1.0});
  HostVector high = MakeVector({100.0, 100.0});
  OptimizeReport report = optimize_test::SentinelReport();

  auto Objective() {
    return [this](const Vector&, double& value, const Vector&) {
      ++calls;
      value = 0.0;
      return Status::Ok();
    };
  }
  auto Value() {
    return [this](const Vector&, double& value) {
      ++calls;
      value = 0.0;
      return Status::Ok();
    };
  }
  auto Function() {
    return [this](const Vector&, const Vector&) {
      ++calls;
      return Status::Ok();
    };
  }
  auto MatrixFunction() {
    return [this](const Vector&, const Matrix&) {
      ++calls;
      return Status::Ok();
    };
  }
  auto Lagrangian() {
    return [this](const Vector&, const Vector&, const Matrix&) {
      ++calls;
      return Status::Ok();
    };
  }
};

// A minimiser called on x (with lambda, bounds and p from the fixture).
using Call = std::function<Status(Fixture&, const Vector& x)>;

struct Case {
  std::string name;
  ErrorCode code;
  std::function<Status(Fixture&)> call;
};

std::string Label(const std::string& name, const std::string& what) {
  std::string label = name;
  label += ": ";
  label += what;
  return label;
}

void ExpectRefused(const Case& c) {
  Fixture f;
  const auto x0 = Values(f.x.view());
  const auto lambda0 = Values(f.lambda.view());
  const auto lower0 = Values(f.lower.view());
  const auto upper0 = Values(f.upper.view());
  const auto wide0 = Values(f.wide.view());
  const auto high0 = Values(f.high.view());
  const Status status = c.call(f);
  EXPECT_EQ(status.code(), c.code) << c.name << ": " << status.message();
  EXPECT_EQ(f.calls, 0) << c.name;
  EXPECT_TRUE(SameBits(Values(f.x.view()), x0)) << c.name;
  EXPECT_TRUE(SameBits(Values(f.lambda.view()), lambda0)) << c.name;
  EXPECT_TRUE(SameBits(Values(f.lower.view()), lower0)) << c.name;
  EXPECT_TRUE(SameBits(Values(f.upper.view()), upper0)) << c.name;
  EXPECT_TRUE(SameBits(Values(f.wide.view()), wide0)) << c.name;
  EXPECT_TRUE(SameBits(Values(f.high.view()), high0)) << c.name;
  SCOPED_TRACE(c.name);
  optimize_test::ExpectSameReport(f.report, optimize_test::SentinelReport());
}

Status Unconstrained(Fixture& f, const Vector& x,
                     const UnconstrainedOptions& o = {}) {
  return MinimizeUnconstrained(f.Objective(), x, o, f.report);
}
Status Newton(Fixture& f, const Vector& x,
              const NewtonOptimizeOptions& o = {}) {
  return MinimizeNewton(f.Objective(), f.MatrixFunction(), x, o, f.report);
}
Status SquaresOf(Fixture& f, const Vector& x, const LeastSquaresOptions& o,
                 extent_t m) {
  return MinimizeLeastSquares(f.Function(), f.MatrixFunction(), m, x, o,
                              f.report);
}
Status Squares(Fixture& f, const Vector& x, const LeastSquaresOptions& o = {}) {
  return SquaresOf(f, x, o, 3);
}
Status Bounds(Fixture& f, const Vector& x, const BoundOptions& o = {}) {
  return MinimizeBoundConstrained(f.Objective(), f.lower.view(), f.upper.view(),
                                  x, o, f.report);
}
Status Augmented(Fixture& f, const Vector& x,
                 const AugmentedLagrangianOptions& o = {}) {
  return MinimizeAugmentedLagrangian(f.Objective(), f.Function(),
                                     f.MatrixFunction(), 1, x, f.lambda.view(),
                                     o, f.report);
}
Status Sqp(Fixture& f, const Vector& x, const SqpOptions& o = {}) {
  return MinimizeSqp(f.Objective(), f.Function(), f.MatrixFunction(),
                     f.Lagrangian(), 1, x, f.lambda.view(), o, f.report);
}
Status NelderMead(Fixture& f, const Vector& x,
                  const NelderMeadOptions& o = {}) {
  return MinimizeNelderMead(f.Value(), x, o, f.report);
}

TEST(OptimizeRefusals, EveryMinimiserRefusesBadIterates) {
  const std::vector<std::pair<std::string, Call>> minimisers = {
      {"unconstrained",
       [](Fixture& f, const Vector& x) { return Unconstrained(f, x); }},
      {"newton", [](Fixture& f, const Vector& x) { return Newton(f, x); }},
      {"least squares",
       [](Fixture& f, const Vector& x) { return Squares(f, x); }},
      {"bounds", [](Fixture& f, const Vector& x) { return Bounds(f, x); }},
      {"augmented",
       [](Fixture& f, const Vector& x) { return Augmented(f, x); }},
      {"sqp", [](Fixture& f, const Vector& x) { return Sqp(f, x); }},
      {"nelder-mead",
       [](Fixture& f, const Vector& x) { return NelderMead(f, x); }},
  };
  for (const auto& [name, call] : minimisers) {
    ExpectRefused(
        {name + ": x in device memory", ErrorCode::kMemoryAccess,
         [&call](Fixture& f) { return call(f, AsDevice(f.x.view())); }});
    ExpectRefused({name + ": empty x", ErrorCode::kShape, [&call](Fixture& f) {
                     return call(f, ViewAt(f.x.view().data(), 0));
                   }});
    ExpectRefused({name + ": x over the report", ErrorCode::kInvalidArgument,
                   [&call](Fixture& f) {
                     return call(f, ViewAt(&f.report.objective, 2));
                   }});
  }
}

// A minimiser called with its criteria changed by `edit`.
using CriteriaCall = std::function<Status(
    Fixture&, const std::function<void(OptimizeCriteria&)>& edit)>;

TEST(OptimizeRefusals, EveryCriteriaRefusal) {
  const std::vector<std::pair<std::string, CriteriaCall>> minimisers = {
      {"unconstrained",
       [](Fixture& f, const auto& edit) {
         UnconstrainedOptions o;
         edit(o.criteria);
         return Unconstrained(f, f.x.view(), o);
       }},
      {"newton",
       [](Fixture& f, const auto& edit) {
         NewtonOptimizeOptions o;
         edit(o.criteria);
         return Newton(f, f.x.view(), o);
       }},
      {"least squares",
       [](Fixture& f, const auto& edit) {
         LeastSquaresOptions o;
         edit(o.criteria);
         return Squares(f, f.x.view(), o);
       }},
      {"bounds",
       [](Fixture& f, const auto& edit) {
         BoundOptions o;
         edit(o.criteria);
         return Bounds(f, f.x.view(), o);
       }},
      {"augmented",
       [](Fixture& f, const auto& edit) {
         AugmentedLagrangianOptions o;
         edit(o.criteria);
         return Augmented(f, f.x.view(), o);
       }},
      {"augmented inner",
       [](Fixture& f, const auto& edit) {
         AugmentedLagrangianOptions o;
         edit(o.inner.criteria);
         return Augmented(f, f.x.view(), o);
       }},
      {"sqp",
       [](Fixture& f, const auto& edit) {
         SqpOptions o;
         edit(o.criteria);
         return Sqp(f, f.x.view(), o);
       }},
  };
  const std::vector<
      std::pair<std::string, std::function<void(OptimizeCriteria&)>>>
      edits = {
          {"negative absolute tolerance",
           [](OptimizeCriteria& c) { c.absolute_tolerance = -1e-8; }},
          {"absolute tolerance below the domain",
           [](OptimizeCriteria& c) { c.absolute_tolerance = kTiny; }},
          {"absolute tolerance above the domain",
           [](OptimizeCriteria& c) { c.absolute_tolerance = kHuge; }},
          {"NaN absolute tolerance",
           [](OptimizeCriteria& c) { c.absolute_tolerance = kNan; }},
          {"negative relative tolerance",
           [](OptimizeCriteria& c) { c.relative_tolerance = -0.5; }},
          {"NaN relative tolerance",
           [](OptimizeCriteria& c) { c.relative_tolerance = kNan; }},
          {"relative tolerance below the domain",
           [](OptimizeCriteria& c) { c.relative_tolerance = kTiny; }},
          {"relative tolerance above the domain",
           [](OptimizeCriteria& c) { c.relative_tolerance = kHuge; }},
          {"lower limit of magnitude below the domain",
           [](OptimizeCriteria& c) { c.objective_lower_limit = -kTiny; }},
          {"negative max_iterations",
           [](OptimizeCriteria& c) { c.max_iterations = -1; }},
          {"lower limit below the domain",
           [](OptimizeCriteria& c) { c.objective_lower_limit = -kHuge; }},
          {"lower limit -inf",
           [](OptimizeCriteria& c) { c.objective_lower_limit = -kInf; }},
          {"NaN lower limit",
           [](OptimizeCriteria& c) { c.objective_lower_limit = kNan; }},
      };
  for (const auto& [name, call] : minimisers) {
    for (const auto& [what, edit] : edits) {
      ExpectRefused({Label(name, what), ErrorCode::kInvalidArgument,
                     [&call, &edit](Fixture& f) { return call(f, edit); }});
    }
  }
}

// A minimiser called with its line-search options changed by `edit`.
using SearchCall = std::function<Status(
    Fixture&, const std::function<void(LineSearchOptions&)>& edit)>;

TEST(OptimizeRefusals, EveryLineSearchRefusal) {
  const std::vector<std::pair<std::string, SearchCall>> minimisers = {
      {"unconstrained",
       [](Fixture& f, const auto& edit) {
         UnconstrainedOptions o;
         edit(o.line_search);
         return Unconstrained(f, f.x.view(), o);
       }},
      {"newton",
       [](Fixture& f, const auto& edit) {
         NewtonOptimizeOptions o;
         edit(o.line_search);
         return Newton(f, f.x.view(), o);
       }},
      {"augmented inner",
       [](Fixture& f, const auto& edit) {
         AugmentedLagrangianOptions o;
         edit(o.inner.line_search);
         return Augmented(f, f.x.view(), o);
       }},
  };
  const std::vector<
      std::pair<std::string, std::function<void(LineSearchOptions&)>>>
      edits = {
          {"c1 = 0", [](LineSearchOptions& o) { o.sufficient_decrease = 0.0; }},
          {"c1 below the domain",
           [](LineSearchOptions& o) { o.sufficient_decrease = kTiny; }},
          {"c1 = 1", [](LineSearchOptions& o) { o.sufficient_decrease = 1.0; }},
          {"NaN c1",
           [](LineSearchOptions& o) { o.sufficient_decrease = kNan; }},
          {"c2 = c1",
           [](LineSearchOptions& o) { o.curvature = o.sufficient_decrease; }},
          {"c2 = 1", [](LineSearchOptions& o) { o.curvature = 1.0; }},
          {"NaN c2", [](LineSearchOptions& o) { o.curvature = kNan; }},
          {"max_evaluations 0",
           [](LineSearchOptions& o) { o.max_evaluations = 0; }},
          {"max_evaluations 1001",
           [](LineSearchOptions& o) { o.max_evaluations = 1001; }},
      };
  for (const auto& [name, call] : minimisers) {
    for (const auto& [what, edit] : edits) {
      ExpectRefused({Label(name, what), ErrorCode::kInvalidArgument,
                     [&call, &edit](Fixture& f) { return call(f, edit); }});
    }
  }
}

// One refusal per option outside its range, for one minimiser.
template <typename Options>
std::function<Status(Fixture&)> With(
    Status (*minimise)(Fixture&, const Vector&, const Options&),
    const std::function<void(Options&)>& edit) {
  return [minimise, edit](Fixture& f) {
    Options o;
    edit(o);
    return minimise(f, f.x.view(), o);
  };
}

TEST(OptimizeRefusals, EveryMethodOptionRefusal) {
  using U = UnconstrainedOptions;
  using N = NewtonOptimizeOptions;
  using L = LeastSquaresOptions;
  using B = BoundOptions;
  using A = AugmentedLagrangianOptions;
  using S = SqpOptions;
  using M = NelderMeadOptions;
  const ErrorCode bad = ErrorCode::kInvalidArgument;
  const std::vector<Case> cases = {
      {"unconstrained: method", bad,
       With<U>(Unconstrained, [](U& o) { o.method = kBadMethod; })},
      {"unconstrained: memory 0", bad,
       With<U>(Unconstrained, [](U& o) { o.memory = 0; })},
      {"unconstrained: memory 1001", bad,
       With<U>(Unconstrained, [](U& o) { o.memory = 1001; })},
      {"newton: globalization", bad,
       With<N>(Newton, [](N& o) { o.globalization = kBadGlobalization; })},
      {"newton: initial radius 0", bad,
       With<N>(Newton, [](N& o) { o.initial_radius = 0.0; })},
      {"newton: initial radius below the domain", bad,
       With<N>(Newton, [](N& o) { o.initial_radius = kTiny; })},
      {"newton: initial radius above max", bad,
       With<N>(Newton,
               [](N& o) {
                 o.max_radius = 1.0;
                 o.initial_radius = 2.0;
               })},
      {"newton: max radius above the domain", bad,
       With<N>(Newton, [](N& o) { o.max_radius = kHuge; })},
      {"newton: NaN max radius", bad,
       With<N>(Newton, [](N& o) { o.max_radius = kNan; })},
      {"newton: acceptance 1/4", bad,
       With<N>(Newton, [](N& o) { o.acceptance = 0.25; })},
      {"newton: negative acceptance", bad,
       With<N>(Newton, [](N& o) { o.acceptance = -0.1; })},
      {"newton: acceptance below the domain", bad,
       With<N>(Newton, [](N& o) { o.acceptance = kTiny; })},
      {"newton: max_rejections -1", bad,
       With<N>(Newton, [](N& o) { o.max_rejections = -1; })},
      {"newton: max_rejections 1001", bad,
       With<N>(Newton, [](N& o) { o.max_rejections = 1001; })},
      {"least squares: method", bad,
       With<L>(Squares, [](L& o) { o.method = kBadSquaresMethod; })},
      {"least squares: c1 = 0", bad,
       With<L>(Squares, [](L& o) { o.sufficient_decrease = 0.0; })},
      {"least squares: c1 = 1", bad,
       With<L>(Squares, [](L& o) { o.sufficient_decrease = 1.0; })},
      {"least squares: damping 0", bad,
       With<L>(Squares, [](L& o) { o.initial_damping = 0.0; })},
      {"least squares: damping above the domain", bad,
       With<L>(Squares, [](L& o) { o.initial_damping = kHuge; })},
      {"least squares: acceptance 1/4", bad,
       With<L>(Squares, [](L& o) { o.acceptance = 0.25; })},
      {"least squares: NaN acceptance", bad,
       With<L>(Squares, [](L& o) { o.acceptance = kNan; })},
      {"least squares: max_rejections -1", bad,
       With<L>(Squares, [](L& o) { o.max_rejections = -1; })},
      {"least squares: max_rejections 1001", bad,
       With<L>(Squares, [](L& o) { o.max_rejections = 1001; })},
      {"least squares: c1 below the domain", bad,
       With<L>(Squares, [](L& o) { o.sufficient_decrease = kTiny; })},
      {"least squares: negative damping", bad,
       With<L>(Squares, [](L& o) { o.initial_damping = -1.0; })},
      {"least squares: damping below the domain", bad,
       With<L>(Squares, [](L& o) { o.initial_damping = kTiny; })},
      {"least squares: negative acceptance", bad,
       With<L>(Squares, [](L& o) { o.acceptance = -0.1; })},
      {"bounds: c1 below the domain", bad,
       With<B>(Bounds, [](B& o) { o.sufficient_decrease = kTiny; })},
      {"sqp: c1 below the domain", bad,
       With<S>(Sqp, [](S& o) { o.sufficient_decrease = kTiny; })},
      {"sqp: merit weight below the domain", bad,
       With<S>(Sqp, [](S& o) { o.initial_merit_weight = kTiny; })},
      {"sqp: negative constraint tolerance", bad,
       With<S>(Sqp, [](S& o) { o.constraint_tolerance = -1.0; })},
      {"nelder-mead: relative step below the domain", bad,
       With<M>(NelderMead, [](M& o) { o.relative_step = kTiny; })},
      {"nelder-mead: point tolerance above the domain", bad,
       With<M>(NelderMead, [](M& o) { o.point_tolerance = kHuge; })},
      {"nelder-mead: lower limit of magnitude below the domain", bad,
       With<M>(NelderMead, [](M& o) { o.objective_lower_limit = -kTiny; })},
      {"newton: acceptance NaN", bad,
       With<N>(Newton, [](N& o) { o.acceptance = kNan; })},
      {"least squares: m = 0", ErrorCode::kShape,
       [](Fixture& f) { return SquaresOf(f, f.x.view(), {}, 0); }},
      {"bounds: c1 = 0", bad,
       With<B>(Bounds, [](B& o) { o.sufficient_decrease = 0.0; })},
      {"bounds: c1 = 1", bad,
       With<B>(Bounds, [](B& o) { o.sufficient_decrease = 1.0; })},
      {"bounds: max_rejections -1", bad,
       With<B>(Bounds, [](B& o) { o.max_rejections = -1; })},
      {"bounds: max_rejections 1001", bad,
       With<B>(Bounds, [](B& o) { o.max_rejections = 1001; })},
      {"augmented: negative constraint tolerance", bad,
       With<A>(Augmented, [](A& o) { o.constraint_tolerance = -1.0; })},
      {"augmented: constraint tolerance below the domain", bad,
       With<A>(Augmented, [](A& o) { o.constraint_tolerance = kTiny; })},
      {"augmented: penalty 0", bad,
       With<A>(Augmented, [](A& o) { o.initial_penalty = 0.0; })},
      {"augmented: penalty below the domain", bad,
       With<A>(Augmented, [](A& o) { o.initial_penalty = kTiny; })},
      {"augmented: max penalty above the domain", bad,
       With<A>(Augmented, [](A& o) { o.max_penalty = kHuge; })},
      {"augmented: growth above the domain", bad,
       With<A>(Augmented, [](A& o) { o.penalty_growth = kHuge; })},
      {"augmented: inner memory 1001", bad,
       With<A>(Augmented, [](A& o) { o.inner.memory = 1001; })},
      {"augmented: max penalty below the initial", bad,
       With<A>(Augmented, [](A& o) { o.max_penalty = 5.0; })},
      {"augmented: growth 1", bad,
       With<A>(Augmented, [](A& o) { o.penalty_growth = 1.0; })},
      {"augmented: NaN growth", bad,
       With<A>(Augmented, [](A& o) { o.penalty_growth = kNan; })},
      {"augmented: inner method", bad,
       With<A>(Augmented, [](A& o) { o.inner.method = kBadMethod; })},
      {"augmented: inner memory 0", bad,
       With<A>(Augmented, [](A& o) { o.inner.memory = 0; })},
      {"sqp: NaN constraint tolerance", bad,
       With<S>(Sqp, [](S& o) { o.constraint_tolerance = kNan; })},
      {"sqp: c1 = 0", bad,
       With<S>(Sqp, [](S& o) { o.sufficient_decrease = 0.0; })},
      {"sqp: c1 = 1", bad,
       With<S>(Sqp, [](S& o) { o.sufficient_decrease = 1.0; })},
      {"sqp: negative merit weight", bad,
       With<S>(Sqp, [](S& o) { o.initial_merit_weight = -1.0; })},
      {"sqp: merit weight above the domain", bad,
       With<S>(Sqp, [](S& o) { o.initial_merit_weight = kHuge; })},
      {"sqp: max_rejections -1", bad,
       With<S>(Sqp, [](S& o) { o.max_rejections = -1; })},
      {"sqp: max_rejections 1001", bad,
       With<S>(Sqp, [](S& o) { o.max_rejections = 1001; })},
      {"nelder-mead: relative step 0", bad,
       With<M>(NelderMead, [](M& o) { o.relative_step = 0.0; })},
      {"nelder-mead: relative step above the domain", bad,
       With<M>(NelderMead, [](M& o) { o.relative_step = kHuge; })},
      {"nelder-mead: zero step 0", bad,
       With<M>(NelderMead, [](M& o) { o.zero_step = 0.0; })},
      {"nelder-mead: zero step below the domain", bad,
       With<M>(NelderMead, [](M& o) { o.zero_step = kTiny; })},
      {"nelder-mead: NaN zero step", bad,
       With<M>(NelderMead, [](M& o) { o.zero_step = kNan; })},
      {"nelder-mead: negative point tolerance", bad,
       With<M>(NelderMead, [](M& o) { o.point_tolerance = -1.0; })},
      {"nelder-mead: NaN value tolerance", bad,
       With<M>(NelderMead, [](M& o) { o.value_tolerance = kNan; })},
      {"nelder-mead: negative max_iterations", bad,
       With<M>(NelderMead, [](M& o) { o.max_iterations = -1; })},
      {"nelder-mead: lower limit -inf", bad,
       With<M>(NelderMead, [](M& o) { o.objective_lower_limit = -kInf; })},
      {"least squares: acceptance below the domain", bad,
       With<L>(Squares, [](L& o) { o.acceptance = kTiny; })},
      {"nelder-mead: negative value tolerance", bad,
       With<M>(NelderMead, [](M& o) { o.value_tolerance = -1.0; })},
      {"nelder-mead: value tolerance below the domain", bad,
       With<M>(NelderMead, [](M& o) { o.value_tolerance = kTiny; })},
      {"nelder-mead: value tolerance above the domain", bad,
       With<M>(NelderMead, [](M& o) { o.value_tolerance = kHuge; })},
      {"nelder-mead: point tolerance below the domain", bad,
       With<M>(NelderMead, [](M& o) { o.point_tolerance = kTiny; })},
      {"nelder-mead: zero step above the domain", bad,
       With<M>(NelderMead, [](M& o) { o.zero_step = kHuge; })},
      {"augmented: constraint tolerance above the domain", bad,
       With<A>(Augmented, [](A& o) { o.constraint_tolerance = kHuge; })},
      {"sqp: constraint tolerance below the domain", bad,
       With<S>(Sqp, [](S& o) { o.constraint_tolerance = kTiny; })},
      {"sqp: constraint tolerance above the domain", bad,
       With<S>(Sqp, [](S& o) { o.constraint_tolerance = kHuge; })},
  };
  for (const Case& c : cases) {
    ExpectRefused(c);
  }
}

TEST(OptimizeRefusals, EveryBoundRefusal) {
  const auto bounds = [](const std::function<Vector(Fixture&)>& lower,
                         const std::function<Vector(Fixture&)>& upper) {
    return [lower, upper](Fixture& f) {
      return MinimizeBoundConstrained(f.Objective(), lower(f), upper(f),
                                      f.x.view(), BoundOptions(), f.report);
    };
  };
  const auto lower = [](Fixture& f) { return f.lower.view(); };
  const auto upper = [](Fixture& f) { return f.upper.view(); };
  const ErrorCode bad = ErrorCode::kInvalidArgument;
  const std::vector<Case> cases = {
      {"lower in device memory", ErrorCode::kMemoryAccess,
       bounds([](Fixture& f) { return AsDevice(f.lower.view()); }, upper)},
      {"upper in device memory", ErrorCode::kMemoryAccess,
       bounds(lower, [](Fixture& f) { return AsDevice(f.upper.view()); })},
      {"lower of the wrong size", ErrorCode::kShape,
       bounds([](Fixture& f) { return f.wide.view(); }, upper)},
      {"upper of the wrong size", ErrorCode::kShape,
       bounds(lower, [](Fixture& f) { return f.wide.view(); })},
      {"lower over x", bad,
       bounds([](Fixture& f) { return f.x.view(); }, upper)},
      {"upper over x", bad,
       bounds(lower, [](Fixture& f) { return f.x.view(); })},
      // Otherwise valid: the report's objective and initial optimality
      // (22.5, 23.5) lie below the upper bounds 100.
      {"lower over the report", bad,
       bounds([](Fixture& f) { return ViewAt(&f.report.objective, 2); },
              [](Fixture& f) { return f.high.view(); })},
      {"lower and upper the same memory", bad,
       bounds([](Fixture& f) { return f.lower.view(); },
              [](Fixture& f) { return f.lower.view(); })},
      {"upper over the report", bad,
       bounds(lower,
              [](Fixture& f) { return ViewAt(&f.report.objective, 2); })},
  };
  for (const Case& c : cases) {
    ExpectRefused(c);
  }
  // Bound values: each in a fresh fixture whose bound array holds it (the
  // check compares the arrays with the values they were given).
  struct Pair {
    const char* name;
    double l;
    double u;
  };
  for (const Pair& p :
       {Pair{"NaN lower", kNan, 1.0}, Pair{"NaN upper", -1.0, kNan},
        Pair{"lower above upper", 1.0, 0.5}, Pair{"lower +inf", kInf, kInf},
        Pair{"upper -inf", -kInf, -kInf}}) {
    Fixture f;
    f.lower = MakeVector({-1.0, p.l});
    f.upper = MakeVector({1.0, p.u});
    const auto x0 = Values(f.x.view());
    const auto l0 = Values(f.lower.view());
    const auto u0 = Values(f.upper.view());
    const Status status =
        MinimizeBoundConstrained(f.Objective(), f.lower.view(), f.upper.view(),
                                 f.x.view(), BoundOptions(), f.report);
    EXPECT_EQ(status.code(), bad) << p.name;
    EXPECT_EQ(f.calls, 0) << p.name;
    EXPECT_TRUE(SameBits(Values(f.x.view()), x0)) << p.name;
    EXPECT_TRUE(SameBits(Values(f.lower.view()), l0)) << p.name;
    EXPECT_TRUE(SameBits(Values(f.upper.view()), u0)) << p.name;
    SCOPED_TRACE(p.name);
    optimize_test::ExpectSameReport(f.report, optimize_test::SentinelReport());
  }
}

TEST(OptimizeRefusals, EveryMultiplierRefusal) {
  // Both equality-constrained minimisers, with lambda and p given.
  using Equality =
      std::function<Status(Fixture&, extent_t p, const Vector& lambda)>;
  const std::vector<std::pair<std::string, Equality>> minimisers = {
      {"augmented",
       [](Fixture& f, extent_t p, const Vector& lambda) {
         return MinimizeAugmentedLagrangian(
             f.Objective(), f.Function(), f.MatrixFunction(), p, f.x.view(),
             lambda, AugmentedLagrangianOptions(), f.report);
       }},
      {"sqp",
       [](Fixture& f, extent_t p, const Vector& lambda) {
         return MinimizeSqp(f.Objective(), f.Function(), f.MatrixFunction(),
                            f.Lagrangian(), p, f.x.view(), lambda, SqpOptions(),
                            f.report);
       }},
  };
  for (const auto& [name, call] : minimisers) {
    ExpectRefused({name + ": lambda in device memory", ErrorCode::kMemoryAccess,
                   [&call](Fixture& f) {
                     return call(f, 1, AsDevice(f.lambda.view()));
                   }});
    ExpectRefused({name + ": p = 0", ErrorCode::kShape, [&call](Fixture& f) {
                     return call(f, 0, ViewAt(f.lambda.view().data(), 0));
                   }});
    ExpectRefused(
        {name + ": lambda of the wrong size", ErrorCode::kShape,
         [&call](Fixture& f) { return call(f, 2, f.lambda.view()); }});
    ExpectRefused({name + ": lambda over x", ErrorCode::kInvalidArgument,
                   [&call](Fixture& f) {
                     return call(f, 1, ViewAt(f.x.view().data() + 1, 1));
                   }});
    ExpectRefused({name + ": lambda over the report",
                   ErrorCode::kInvalidArgument, [&call](Fixture& f) {
                     return call(f, 1, ViewAt(&f.report.penalty, 1));
                   }});
  }
}

}  // namespace
}  // namespace imce
