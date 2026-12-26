// SPDX-License-Identifier: Apache-2.0
// Tests of kernels.estimate.spacetime (spacetime.h) on observations known
// in closed form: O_{N,M} = c + a N^-p + b M^-q (+ k N^-p M^-q), with every
// value exact in double for the powers of two used, so the estimate can be
// compared with its formula evaluated in long double and with the true
// error of the finest observation.
#include "imce/kernels/estimate/spacetime.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/core/types.h"
#include "imce/kernels/estimate/mesh_doubling.h"
#include "imce/kernels/estimate/spatial_work.h"
#include "imce/kernels/estimate/step_doubling.h"

namespace imce {
namespace {

// Each upward-rounded operation adds at most two units in the last place;
// the estimate chains at most eight (four in each sequence's part, two
// additions), so a result is within this relative distance above its exact
// value.
constexpr double kUpwardSlack = 32.0 * 0x1p-52;

void ExpectRoundedUp(double computed, long double exact) {
  EXPECT_GE(static_cast<long double>(computed), exact);
  EXPECT_LE(static_cast<long double>(computed),
            exact * (1.0L + static_cast<long double>(kUpwardSlack)))
      << "computed " << computed << " exact " << static_cast<double>(exact);
}

double Value(const std::optional<double>& value) {
  EXPECT_TRUE(value.has_value());
  return value.value_or(std::nan(""));
}

// The observations of three values, O_i = c_i + a_i N^-p + b_i M^-q
// + k_i N^-p M^-q, with an algebraic bound alpha(N, M), a log of the calls
// and optional failures.
struct Synthetic {
  static constexpr extent_t kValues = 3;
  std::array<double, kValues> c{1.0, -2.0, 0.5};
  std::array<double, kValues> a{3.0, -1.0, 0.25};
  std::array<double, kValues> b{-0.5, 2.0, 1.0};
  std::array<double, kValues> k{0.0, 0.0, 0.0};
  int p = 2;
  int q = 1;
  std::function<double(std::int64_t, std::int64_t)> alpha =
      [](std::int64_t, std::int64_t) { return 0.0; };
  // A failing call, or a NaN written, at these (cells, steps).
  std::pair<std::int64_t, std::int64_t> fail_at{-1, -1};
  std::pair<std::int64_t, std::int64_t> nan_at{-1, -1};
  std::vector<std::pair<std::int64_t, std::int64_t>> calls;

  [[nodiscard]] long double Exact(extent_t i, std::int64_t cells,
                                  std::int64_t steps) const {
    const auto idx = static_cast<std::size_t>(i);
    const long double h = std::pow(static_cast<long double>(cells), -p);
    const long double t = std::pow(static_cast<long double>(steps), -q);
    return static_cast<long double>(c[idx]) + (a[idx] * h) + (b[idx] * t) +
           (k[idx] * h * t);
  }

  Status operator()(std::int64_t cells, std::int64_t steps,
                    const ObservationView& out, double& algebraic) noexcept {
    calls.emplace_back(cells, steps);
    if (std::pair(cells, steps) == fail_at) {
      return Status(ErrorCode::kNumerical, "the solve failed");
    }
    for (extent_t i = 0; i < kValues; ++i) {
      out(i) = static_cast<double>(Exact(i, cells, steps));
    }
    if (std::pair(cells, steps) == nan_at) {
      out(1) = std::nan("");
    }
    algebraic = alpha(cells, steps);
    return Status::Ok();
  }

  // max_i |O_{N,M} - O_{N',M'}| in long double.
  [[nodiscard]] long double Difference(std::int64_t n1, std::int64_t m1,
                                       std::int64_t n2, std::int64_t m2) const {
    long double d = 0.0L;
    for (extent_t i = 0; i < kValues; ++i) {
      d = std::fmax(
          d,
          std::fabs(
              static_cast<long double>(static_cast<double>(Exact(i, n1, m1))) -
              static_cast<long double>(static_cast<double>(Exact(i, n2, m2)))));
    }
    return d;
  }

  // The true error max_i |O_{N,M} - c_i| of an observation.
  [[nodiscard]] long double TrueError(std::int64_t cells,
                                      std::int64_t steps) const {
    long double e = 0.0L;
    for (extent_t i = 0; i < kValues; ++i) {
      const auto idx = static_cast<std::size_t>(i);
      e = std::fmax(e, std::fabs(static_cast<long double>(static_cast<double>(
                                     Exact(i, cells, steps))) -
                                 static_cast<long double>(c[idx])));
    }
    return e;
  }
};

SpaceTimeWorkspace MakeWorkspace() {
  Result<SpaceTimeWorkspace> made =
      CreateSpaceTimeWorkspace(Synthetic::kValues);
  EXPECT_TRUE(made.ok());
  return std::move(made).value();
}

SpaceTimeRequest BaseRequest() {
  SpaceTimeRequest r;
  r.space_order = 2;
  r.time_order = 1;
  r.coarse_cells = 8;
  r.coarse_steps = 16;
  r.order_tolerance = 0.25;
  r.safety = 1.0;
  return r;
}

// Work with every count non-zero, to see that a refusal changes none.
SpaceTimeWork NonDefaultWork() {
  SpaceTimeWork w;
  w.space = {1, 2, 3, 4, 5, 6, 7};
  w.time = {8, 9, 10, 11, 12, 13, 14};
  w.solves = 15;
  w.reused = 16;
  w.assessments = 17;
  w.unavailable = 18;
  return w;
}

void ExpectSameWork(const SpaceTimeWork& x, const SpaceTimeWork& y) {
  const auto same = [](const SpatialEstimateWork& u,
                       const SpatialEstimateWork& v) {
    EXPECT_EQ(u.observations, v.observations);
    EXPECT_EQ(u.observed_values, v.observed_values);
    EXPECT_EQ(u.assessments, v.assessments);
    EXPECT_EQ(u.unavailable, v.unavailable);
    EXPECT_EQ(u.residuals, v.residuals);
    EXPECT_EQ(u.algebraic_bounds, v.algebraic_bounds);
    EXPECT_EQ(u.model_error_bounds, v.model_error_bounds);
  };
  same(x.space, y.space);
  same(x.time, y.time);
  EXPECT_EQ(x.solves, y.solves);
  EXPECT_EQ(x.reused, y.reused);
  EXPECT_EQ(x.assessments, y.assessments);
  EXPECT_EQ(x.unavailable, y.unavailable);
}

// The expected estimate from the formula of spacetime.h, in long double.
long double ExpectedEstimate(const Synthetic& o, const SpaceTimeRequest& r) {
  const std::int64_t n = r.coarse_cells;
  const std::int64_t m = r.coarse_steps;
  const long double s = r.safety;
  const long double space = s *
                            (o.Difference(2 * n, 4 * m, 4 * n, 4 * m) +
                             o.alpha(2 * n, 4 * m) + o.alpha(4 * n, 4 * m)) /
                            (std::ldexp(1.0L, r.space_order) - 1.0L);
  const long double time = s *
                           (o.Difference(4 * n, 2 * m, 4 * n, 4 * m) +
                            o.alpha(4 * n, 2 * m) + o.alpha(4 * n, 4 * m)) /
                           (std::ldexp(1.0L, r.time_order) - 1.0L);
  return space + time + o.alpha(4 * n, 4 * m);
}

TEST(EstimateSpaceTime, SeparableErrorIsEstimatedExactly) {
  // For O = c + a N^-p + b M^-q the parts equal the spatial and temporal
  // errors of the finest observation: a (2N)^-p - a (4N)^-p = (2^p - 1)
  // a (4N)^-p. The estimate is at least the formula's exact value and the
  // true error, and at most 32 ulp above them.
  for (const auto& [p, q] :
       {std::pair{2, 1}, std::pair{2, 2}, std::pair{1, 3}}) {
    Synthetic o;
    o.p = p;
    o.q = q;
    // Same signs and the same largest index, so the largest error is the
    // sum of the largest spatial and temporal errors.
    o.a = {3.0, 1.0, 0.25};
    o.b = {2.0, 0.5, 1.0};
    SpaceTimeRequest r = BaseRequest();
    r.space_order = p;
    r.time_order = q;
    const SpaceTimeWorkspace ws = MakeWorkspace();
    SpaceTimeAssessment a;
    SpaceTimeWork w;
    ASSERT_TRUE(EstimateSpaceTime(r, o, ws, a, w).ok());
    ASSERT_TRUE(a.available());
    const long double exact = ExpectedEstimate(o, r);
    ExpectRoundedUp(Value(a.estimate()), exact);
    ExpectRoundedUp(Value(a.estimate()), o.TrueError(32, 64));
    ExpectRoundedUp(Value(a.space_part()),
                    o.Difference(16, 64, 32, 64) / (std::ldexp(1.0L, p) - 1));
    ExpectRoundedUp(Value(a.time_part()),
                    o.Difference(32, 32, 32, 64) / (std::ldexp(1.0L, q) - 1));
    EXPECT_EQ(Value(a.algebraic()), 0.0);
    EXPECT_EQ(a.cells(), 32);
    EXPECT_EQ(a.steps(), 64);
    EXPECT_NEAR(Value(a.space().observed_order()), p, 1e-12);
    EXPECT_NEAR(Value(a.time().observed_order()), q, 1e-12);
  }
}

TEST(EstimateSpaceTime, ObservesFiveSolvesAndReusesTheFinest) {
  Synthetic o;
  const SpaceTimeRequest r = BaseRequest();
  const SpaceTimeWorkspace ws = MakeWorkspace();
  SpaceTimeAssessment a;
  SpaceTimeWork w;
  ASSERT_TRUE(EstimateSpaceTime(r, o, ws, a, w).ok());
  const std::vector<std::pair<std::int64_t, std::int64_t>> expected{
      {8, 64}, {16, 64}, {32, 64}, {32, 16}, {32, 32}};
  EXPECT_EQ(o.calls, expected);
  SpaceTimeWork want;
  want.space = {3, 9, 1, 0, 0, 0, 0};
  want.time = {3, 9, 1, 0, 0, 0, 0};
  want.solves = 5;
  want.reused = 1;
  want.assessments = 1;
  want.unavailable = 0;
  ExpectSameWork(w, want);
  // The temporal sequence's finest level is the copied observation.
  for (extent_t i = 0; i < Synthetic::kValues; ++i) {
    EXPECT_EQ(ws.time().level(2)(i), ws.space().level(2)(i));
    EXPECT_EQ(ws.space().level(2)(i), static_cast<double>(o.Exact(i, 32, 64)));
  }
}

TEST(EstimateSpaceTime, AlgebraicBoundsEnterEachPart) {
  Synthetic o;
  // A distinct bound per observation: 2^-23 cells + 2^-30 steps.
  o.alpha = [](std::int64_t cells, std::int64_t steps) {
    return (0x1p-23 * static_cast<double>(cells)) +
           (0x1p-30 * static_cast<double>(steps));
  };
  SpaceTimeRequest r = BaseRequest();
  r.safety = 1.5;
  const SpaceTimeWorkspace ws = MakeWorkspace();
  SpaceTimeAssessment a;
  SpaceTimeWork w;
  ASSERT_TRUE(EstimateSpaceTime(r, o, ws, a, w).ok());
  ASSERT_TRUE(a.available());
  ExpectRoundedUp(Value(a.estimate()), ExpectedEstimate(o, r));
  EXPECT_EQ(Value(a.algebraic()), o.alpha(32, 64));
}

TEST(EstimateSpaceTime, CoupledTermIsNotEstimated) {
  // A mixed term k N^-p M^-q is outside the hypothesis: the estimate is
  // the formula, which differs from the true error by about the mixed
  // term's share. This shows the estimate is computed from the two
  // sequences only, as documented.
  Synthetic o;
  o.a = {0.0, 0.0, 0.0};
  o.b = {0.0, 0.0, 0.0};
  o.k = {1024.0, 0.0, 0.0};
  o.c = {0.0, 0.0, 0.0};
  const SpaceTimeRequest r = BaseRequest();
  const SpaceTimeWorkspace ws = MakeWorkspace();
  SpaceTimeAssessment a;
  SpaceTimeWork w;
  ASSERT_TRUE(EstimateSpaceTime(r, o, ws, a, w).ok());
  ASSERT_TRUE(a.available());
  ExpectRoundedUp(Value(a.estimate()), ExpectedEstimate(o, r));
  // Space: d2 = 1024 / 64 (1/256 - 1/1024) = 3/64 / 3 = 1/64 = true;
  // time: d2 = 1024 / 1024 (1/32 - 1/64) = 1/64; the sum is twice the
  // true error 1/64 of the finest observation.
  EXPECT_NEAR(Value(a.estimate()), 2.0 * 0x1p-6, 1e-15);
  EXPECT_NEAR(static_cast<double>(o.TrueError(32, 64)), 0x1p-6, 1e-15);
}

TEST(EstimateSpaceTime, UnavailableSequencesGiveNoNumber) {
  const SpaceTimeWorkspace ws = MakeWorkspace();
  using Reason = SpatialUnavailableReason;
  {
    // No space order: no spatial solve; the temporal sequence solves all
    // three of its observations and is assessed.
    Synthetic o;
    SpaceTimeRequest r = BaseRequest();
    r.space_order = 0;
    SpaceTimeAssessment a;
    SpaceTimeWork w;
    ASSERT_TRUE(EstimateSpaceTime(r, o, ws, a, w).ok());
    EXPECT_FALSE(a.available());
    EXPECT_FALSE(a.estimate().has_value());
    EXPECT_FALSE(a.space_part().has_value());
    EXPECT_FALSE(a.time_part().has_value());
    EXPECT_FALSE(a.algebraic().has_value());
    EXPECT_EQ(a.space().reason(), Reason::kNoOrder);
    EXPECT_TRUE(a.time().available());
    const std::vector<std::pair<std::int64_t, std::int64_t>> expected{
        {32, 16}, {32, 32}, {32, 64}};
    EXPECT_EQ(o.calls, expected);
    EXPECT_EQ(w.solves, 3U);
    EXPECT_EQ(w.reused, 0U);
    EXPECT_EQ(w.unavailable, 1U);
    EXPECT_EQ(w.assessments, 0U);
  }
  {
    // Unresolved steps: the temporal sequence observes nothing.
    Synthetic o;
    SpaceTimeRequest r = BaseRequest();
    r.resolved_steps = 17;
    SpaceTimeAssessment a;
    SpaceTimeWork w;
    ASSERT_TRUE(EstimateSpaceTime(r, o, ws, a, w).ok());
    EXPECT_FALSE(a.available());
    EXPECT_TRUE(a.space().available());
    EXPECT_EQ(a.time().reason(), Reason::kUnresolved);
    EXPECT_EQ(o.calls.size(), 3U);
  }
  {
    // Unresolved cells.
    Synthetic o;
    SpaceTimeRequest r = BaseRequest();
    r.resolved_cells = 9;
    SpaceTimeAssessment a;
    SpaceTimeWork w;
    ASSERT_TRUE(EstimateSpaceTime(r, o, ws, a, w).ok());
    EXPECT_EQ(a.space().reason(), Reason::kUnresolved);
    EXPECT_TRUE(a.time().available());
    EXPECT_FALSE(a.available());
  }
  {
    // The temporal order stated wrong (2 for an order-1 error): not
    // asymptotic.
    Synthetic o;
    SpaceTimeRequest r = BaseRequest();
    r.time_order = 2;
    SpaceTimeAssessment a;
    SpaceTimeWork w;
    ASSERT_TRUE(EstimateSpaceTime(r, o, ws, a, w).ok());
    EXPECT_TRUE(a.space().available());
    EXPECT_EQ(a.time().reason(), Reason::kNotAsymptotic);
    EXPECT_FALSE(a.available());
  }
  {
    // A time floor at the finer temporal difference: below the floor.
    Synthetic o;
    SpaceTimeRequest r = BaseRequest();
    r.time_floor = static_cast<double>(o.Difference(32, 32, 32, 64));
    SpaceTimeAssessment a;
    SpaceTimeWork w;
    ASSERT_TRUE(EstimateSpaceTime(r, o, ws, a, w).ok());
    EXPECT_EQ(a.time().reason(), Reason::kBelowFloor);
    EXPECT_FALSE(a.available());
    // A space floor at the finer spatial difference: space below the
    // floor, time available.
    r.time_floor = 0.0;
    r.space_floor = static_cast<double>(o.Difference(16, 64, 32, 64));
    Synthetic o2;
    ASSERT_TRUE(EstimateSpaceTime(r, o2, ws, a, w).ok());
    EXPECT_EQ(a.space().reason(), Reason::kBelowFloor);
    EXPECT_TRUE(a.time().available());
  }
  {
    // A NaN in the shared finest observation makes both unavailable; the
    // copy is used, not a new solve.
    Synthetic o;
    o.nan_at = {32, 64};
    SpaceTimeRequest r = BaseRequest();
    SpaceTimeAssessment a;
    SpaceTimeWork w;
    ASSERT_TRUE(EstimateSpaceTime(r, o, ws, a, w).ok());
    EXPECT_EQ(a.space().reason(), Reason::kNonFiniteObservation);
    EXPECT_EQ(a.time().reason(), Reason::kNonFiniteObservation);
    EXPECT_EQ(w.solves, 5U);
    EXPECT_EQ(w.reused, 1U);
  }
  {
    // A negative algebraic bound.
    Synthetic o;
    o.alpha = [](std::int64_t cells, std::int64_t steps) {
      return (cells == 32 && steps == 16) ? -1.0 : 0.0;
    };
    SpaceTimeRequest r = BaseRequest();
    SpaceTimeAssessment a;
    SpaceTimeWork w;
    ASSERT_TRUE(EstimateSpaceTime(r, o, ws, a, w).ok());
    EXPECT_TRUE(a.space().available());
    EXPECT_EQ(a.time().reason(), Reason::kInvalidAlgebraicBound);
  }
}

TEST(EstimateSpaceTime, MakeRefusesABadAlgebraicBound) {
  Synthetic o;
  const SpaceTimeWorkspace ws = MakeWorkspace();
  SpaceTimeAssessment a;
  SpaceTimeWork w;
  ASSERT_TRUE(EstimateSpaceTime(BaseRequest(), o, ws, a, w).ok());
  ASSERT_TRUE(a.available());
  for (const double bad :
       {-1.0, std::nan(""), std::numeric_limits<double>::infinity()}) {
    EXPECT_FALSE(
        SpaceTimeAssessment::Make(a.space(), a.time(), bad).available());
  }
  EXPECT_TRUE(SpaceTimeAssessment::Make(a.space(), a.time(), 0.0).available());
  // An overflowing sum is unavailable.
  EXPECT_FALSE(SpaceTimeAssessment::Make(a.space(), a.time(),
                                         std::numeric_limits<double>::max())
                   .available());
  // A default assessment is unavailable with nothing assessed.
  const SpaceTimeAssessment none;
  EXPECT_FALSE(none.available());
  EXPECT_EQ(none.space().reason(), SpatialUnavailableReason::kNotAssessed);
  EXPECT_EQ(none.time().reason(), SpatialUnavailableReason::kNotAssessed);
}

TEST(EstimateSpaceTime, FailingObservationReturnsItsStatus) {
  const SpaceTimeWorkspace ws = MakeWorkspace();
  for (const auto& at : {std::pair<std::int64_t, std::int64_t>{16, 64},
                         std::pair<std::int64_t, std::int64_t>{32, 32}}) {
    Synthetic o;
    o.fail_at = at;
    SpaceTimeAssessment a = SpaceTimeAssessment::Make(
        SpatialAssessment::Available(1, 2.0, 1.0, 1.0, 0.0, 1.0),
        SpatialAssessment::Available(1, 1.0, 1.0, 1.0, 0.0, 1.0), 0.0);
    const double before = Value(a.estimate());
    SpaceTimeWork w;
    const Status status = EstimateSpaceTime(BaseRequest(), o, ws, a, w);
    EXPECT_EQ(status.code(), ErrorCode::kNumerical);
    // Unchanged.
    EXPECT_TRUE(a.available());
    EXPECT_EQ(Value(a.estimate()), before);
    // The work done is charged.
    EXPECT_EQ(w.solves, static_cast<std::uint64_t>(o.calls.size()));
    EXPECT_EQ(w.assessments + w.unavailable, 0U);
  }
}

TEST(EstimateSpaceTime, Refusals) {
  const SpaceTimeWorkspace ws = MakeWorkspace();
  constexpr std::int64_t kBig = std::numeric_limits<std::int64_t>::max() / 4;
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::nan("");
  const std::vector<std::function<void(SpaceTimeRequest&)>> bad{
      [](SpaceTimeRequest& r) { r.coarse_cells = 0; },
      [](SpaceTimeRequest& r) { r.coarse_cells = kBig + 1; },
      [](SpaceTimeRequest& r) { r.coarse_steps = 0; },
      [](SpaceTimeRequest& r) { r.coarse_steps = kBig + 1; },
      [](SpaceTimeRequest& r) { r.resolved_cells = -1; },
      [](SpaceTimeRequest& r) { r.resolved_steps = -1; },
      [](SpaceTimeRequest& r) { r.space_order = 53; },
      [](SpaceTimeRequest& r) { r.time_order = 53; },
      [](SpaceTimeRequest& r) { r.order_tolerance = -0.1; },
      [nan](SpaceTimeRequest& r) { r.order_tolerance = nan; },
      [inf](SpaceTimeRequest& r) { r.order_tolerance = inf; },
      [](SpaceTimeRequest& r) { r.space_floor = -1e-300; },
      [nan](SpaceTimeRequest& r) { r.space_floor = nan; },
      [inf](SpaceTimeRequest& r) { r.time_floor = inf; },
      [](SpaceTimeRequest& r) { r.time_floor = -1.0; },
      [](SpaceTimeRequest& r) { r.safety = 0.0; },
      [](SpaceTimeRequest& r) { r.safety = -1.0; },
      [nan](SpaceTimeRequest& r) { r.safety = nan; },
      [inf](SpaceTimeRequest& r) { r.safety = inf; },
  };
  for (std::size_t i = 0; i < bad.size(); ++i) {
    SpaceTimeRequest r = BaseRequest();
    bad[i](r);
    Synthetic o;
    SpaceTimeAssessment a;
    SpaceTimeWork w = NonDefaultWork();
    EXPECT_EQ(EstimateSpaceTime(r, o, ws, a, w).code(),
              ErrorCode::kInvalidArgument)
        << i;
    EXPECT_TRUE(o.calls.empty()) << i;
    EXPECT_EQ(a.space().reason(), SpatialUnavailableReason::kNotAssessed);
    ExpectSameWork(w, NonDefaultWork());
  }
  // The largest accepted values are accepted.
  {
    SpaceTimeRequest r = BaseRequest();
    r.space_order = 52;
    r.time_order = 52;
    Synthetic o;
    SpaceTimeAssessment a;
    SpaceTimeWork w;
    EXPECT_TRUE(EstimateSpaceTime(r, o, ws, a, w).ok());
  }
  // A workspace holding no memory.
  {
    const SpaceTimeWorkspace empty;
    EXPECT_FALSE(empty.holds_memory());
    Synthetic o;
    SpaceTimeAssessment a;
    SpaceTimeWork w = NonDefaultWork();
    EXPECT_EQ(EstimateSpaceTime(BaseRequest(), o, empty, a, w).code(),
              ErrorCode::kInvalidArgument);
    EXPECT_TRUE(o.calls.empty());
    ExpectSameWork(w, NonDefaultWork());
  }
  EXPECT_FALSE(CreateSpaceTimeWorkspace(0).ok());
  // A work count that could overflow.
  for (int field = 0; field < 4; ++field) {
    Synthetic o;
    SpaceTimeAssessment a;
    SpaceTimeWork w = NonDefaultWork();
    const std::uint64_t full = std::numeric_limits<std::uint64_t>::max();
    switch (field) {
      case 0:
        w.solves = full - 5;
        break;
      case 1:
        w.space.observations = full - 2;
        break;
      case 2:
        w.time.observed_values = full;
        break;
      default:
        w.unavailable = full;
        break;
    }
    const SpaceTimeWork before = w;
    EXPECT_EQ(EstimateSpaceTime(BaseRequest(), o, ws, a, w).code(),
              ErrorCode::kOverflow)
        << field;
    EXPECT_TRUE(o.calls.empty());
    ExpectSameWork(w, before);
  }
}

TEST(EstimateSpaceTime, RequestIsCopiedOnEntry) {
  Synthetic o;
  SpaceTimeRequest r = BaseRequest();
  const SpaceTimeWorkspace ws = MakeWorkspace();
  SpaceTimeAssessment a;
  SpaceTimeWork w;
  // The operator changes the request while it runs; the estimate uses the
  // request as it was on entry.
  auto observe = [&o, &r](std::int64_t cells, std::int64_t steps,
                          const ObservationView& out,
                          double& algebraic) noexcept {
    r.coarse_cells = 1;
    r.safety = 100.0;
    return o(cells, steps, out, algebraic);
  };
  const SpaceTimeRequest copy = r;
  ASSERT_TRUE(EstimateSpaceTime(r, observe, ws, a, w).ok());
  Synthetic fresh;
  ExpectRoundedUp(Value(a.estimate()), ExpectedEstimate(fresh, copy));
}

// --- Control -------------------------------------------------------------

SpaceTimeControlRequest BaseControl() {
  SpaceTimeControlRequest c;
  c.estimate = BaseRequest();
  c.tolerance = 1e-3;
  c.max_cells = 1 << 12;
  c.max_steps = 1 << 20;
  return c;
}

// The coarse (cells, steps) of each level, read from the log: each level
// begins with the spatial sequence's first call (N, 4M), or with the
// temporal one's (4N, M) when space observes nothing.
std::vector<std::pair<std::int64_t, std::int64_t>> Levels(
    const std::vector<std::pair<std::int64_t, std::int64_t>>& calls) {
  std::vector<std::pair<std::int64_t, std::int64_t>> levels;
  for (std::size_t i = 0; i + 5 <= calls.size(); i += 5) {
    levels.emplace_back(calls[i].first, calls[i + 3].second);
  }
  return levels;
}

TEST(ControlSpaceTime, MetAtTheFirstLevel) {
  Synthetic o;
  SpaceTimeControlRequest c = BaseControl();
  c.tolerance = 1.0;
  const SpaceTimeWorkspace ws = MakeWorkspace();
  SpaceTimeControlResult res;
  SpaceTimeWork w;
  ASSERT_TRUE(ControlSpaceTime(c, o, ws, res, w).ok());
  EXPECT_EQ(res.outcome, SpaceTimeOutcome::kMet);
  EXPECT_EQ(res.levels, 1U);
  EXPECT_EQ(o.calls.size(), 5U);
  EXPECT_LE(Value(res.assessment.estimate()), 1.0);
}

TEST(ControlSpaceTime, RefinesTheLargerPartIndependently) {
  // Temporal error dominates (b M^-1 with b up to 2, a N^-2 with a up to
  // 3): the control doubles the steps until the temporal part falls below
  // the spatial one, then the cells, and so on. Each level's choice is
  // checked against the parts of the previous level, and the final
  // estimate is at most the tolerance and at least the true error.
  Synthetic o;
  o.a = {3.0, 1.0, 0.25};
  o.b = {0.5, 2.0, 1.0};
  SpaceTimeControlRequest c = BaseControl();
  c.tolerance = 1e-4;
  const SpaceTimeWorkspace ws = MakeWorkspace();
  SpaceTimeControlResult res;
  SpaceTimeWork w;
  ASSERT_TRUE(ControlSpaceTime(c, o, ws, res, w).ok());
  EXPECT_EQ(res.outcome, SpaceTimeOutcome::kMet);
  const auto levels = Levels(o.calls);
  ASSERT_EQ(levels.size(), res.levels);
  ASSERT_GE(levels.size(), 3U);
  bool doubled_cells = false;
  bool doubled_steps = false;
  for (std::size_t i = 1; i < levels.size(); ++i) {
    const auto [n0, m0] = levels[i - 1];
    const auto [n1, m1] = levels[i];
    // The parts of level i - 1, from the closed form.
    const long double space = o.Difference(2 * n0, 4 * m0, 4 * n0, 4 * m0) / 3;
    const long double time = o.Difference(4 * n0, 2 * m0, 4 * n0, 4 * m0);
    if (space >= time) {
      EXPECT_EQ(n1, 2 * n0) << i;
      EXPECT_EQ(m1, m0) << i;
      doubled_cells = true;
    } else {
      EXPECT_EQ(n1, n0) << i;
      EXPECT_EQ(m1, 2 * m0) << i;
      doubled_steps = true;
    }
  }
  EXPECT_TRUE(doubled_cells);
  EXPECT_TRUE(doubled_steps);
  EXPECT_LE(Value(res.assessment.estimate()), c.tolerance);
  const auto [n, m] = levels.back();
  EXPECT_GE(static_cast<long double>(Value(res.assessment.estimate())),
            o.TrueError(4 * n, 4 * m));
  EXPECT_EQ(w.solves, 5U * res.levels);
  EXPECT_EQ(w.reused, res.levels);
}

TEST(ControlSpaceTime, BudgetOfTheLargerPartEnds) {
  const SpaceTimeWorkspace ws = MakeWorkspace();
  {
    // Time dominates (0.031 against 0.0029) and its steps cannot double
    // (4M = max_steps): the temporal part alone exceeds the tolerance, so
    // refining the cells cannot meet it: not met after one level.
    Synthetic o;
    SpaceTimeControlRequest c = BaseControl();
    c.tolerance = 1e-9;
    c.max_steps = 64;
    c.max_cells = 1024;
    SpaceTimeControlResult res;
    SpaceTimeWork w;
    ASSERT_TRUE(ControlSpaceTime(c, o, ws, res, w).ok());
    EXPECT_EQ(res.outcome, SpaceTimeOutcome::kNotMet);
    EXPECT_EQ(res.levels, 1U);
    EXPECT_EQ(o.calls.size(), 5U);
    EXPECT_TRUE(res.assessment.available());
  }
  {
    // Time dominates (0.25/64 = 3.9e-3 against 3/1024 = 2.9e-3) below the
    // tolerance 5e-3, whose sum exceeds: the cells double although time
    // dominates, and the next level (2.9e-3 / 4 + 3.9e-3) meets it.
    Synthetic o;
    o.b = {0.25, 0.125, 0.0625};
    SpaceTimeControlRequest c = BaseControl();
    c.tolerance = 5e-3;
    c.max_steps = 64;
    SpaceTimeControlResult res;
    SpaceTimeWork w;
    ASSERT_TRUE(ControlSpaceTime(c, o, ws, res, w).ok());
    EXPECT_EQ(res.outcome, SpaceTimeOutcome::kMet);
    const std::vector<std::pair<std::int64_t, std::int64_t>> expected{{8, 16},
                                                                      {16, 16}};
    EXPECT_EQ(Levels(o.calls), expected);
  }
  {
    // Space dominates (2.9e-3 against 2^-8/64 = 6.1e-5) and its cells
    // cannot double (4N = max_cells): with the tolerance 1e-9 not met after
    // one level; with 2.95e-3 the steps double until the temporal part
    // (3.1e-5, then 1.5e-5) leaves the sum under it.
    for (const double tolerance : {1e-9, 2.95e-3}) {
      Synthetic o;
      o.b = {0x1p-8, 0x1p-9, 0x1p-10};
      SpaceTimeControlRequest c = BaseControl();
      c.tolerance = tolerance;
      c.max_cells = 32;
      SpaceTimeControlResult res;
      SpaceTimeWork w;
      ASSERT_TRUE(ControlSpaceTime(c, o, ws, res, w).ok());
      if (tolerance < 1e-6) {
        EXPECT_EQ(res.outcome, SpaceTimeOutcome::kNotMet);
        EXPECT_EQ(res.levels, 1U);
      } else {
        EXPECT_EQ(res.outcome, SpaceTimeOutcome::kMet);
        const std::vector<std::pair<std::int64_t, std::int64_t>> expected{
            {8, 16}, {8, 32}, {8, 64}};
        EXPECT_EQ(Levels(o.calls), expected);
      }
    }
  }
}

TEST(ControlSpaceTime, UnavailableRefinesTheUnavailableSequence) {
  // Space is unresolved below 32 coarse cells: the control doubles the
  // cells without observing (8 -> 16 -> 32) and starts there. With a
  // stated time order of 2 for an order-1 error the temporal sequence is
  // never asymptotic: the steps are doubled each level until their budget
  // ends, giving kUnavailable; the cells are not refined.
  Synthetic o;
  SpaceTimeControlRequest c = BaseControl();
  c.estimate.resolved_cells = 32;
  c.estimate.time_order = 2;
  c.max_steps = 256;  // 16, 32, 64 coarse steps
  const SpaceTimeWorkspace ws = MakeWorkspace();
  SpaceTimeControlResult res;
  SpaceTimeWork w;
  ASSERT_TRUE(ControlSpaceTime(c, o, ws, res, w).ok());
  EXPECT_EQ(res.outcome, SpaceTimeOutcome::kUnavailable);
  const std::vector<std::pair<std::int64_t, std::int64_t>> expected{
      {32, 16}, {32, 32}, {32, 64}};
  EXPECT_EQ(Levels(o.calls), expected);
  EXPECT_FALSE(res.assessment.available());
  EXPECT_TRUE(res.assessment.space().available());
  EXPECT_EQ(res.assessment.time().reason(),
            SpatialUnavailableReason::kNotAsymptotic);
  EXPECT_EQ(res.levels, 3U);
}

TEST(ControlSpaceTime, UnresolvedBeyondTheBudget) {
  // Resolved cells beyond the budget: the coarse cells double while 8N fits
  // (8 -> 16 -> 32 with max 128), then the spatial sequence is unresolved at
  // every level and cannot be refined: kUnavailable after one level.
  Synthetic o;
  SpaceTimeControlRequest c = BaseControl();
  c.estimate.resolved_cells = 1000;
  c.max_cells = 128;
  const SpaceTimeWorkspace ws = MakeWorkspace();
  SpaceTimeControlResult res;
  SpaceTimeWork w;
  ASSERT_TRUE(ControlSpaceTime(c, o, ws, res, w).ok());
  EXPECT_EQ(res.outcome, SpaceTimeOutcome::kUnavailable);
  EXPECT_EQ(res.levels, 1U);
  EXPECT_EQ(res.assessment.space().reason(),
            SpatialUnavailableReason::kUnresolved);
  EXPECT_EQ(res.assessment.cells(), 128);
  // Only the temporal sequence observed (at 4N = 128 cells).
  const std::vector<std::pair<std::int64_t, std::int64_t>> expected{
      {128, 16}, {128, 32}, {128, 64}};
  EXPECT_EQ(o.calls, expected);
}

TEST(ControlSpaceTime, Refusals) {
  const SpaceTimeWorkspace ws = MakeWorkspace();
  const std::vector<std::function<void(SpaceTimeControlRequest&)>> bad{
      [](SpaceTimeControlRequest& c) { c.tolerance = 0.0; },
      [](SpaceTimeControlRequest& c) { c.tolerance = -1.0; },
      [](SpaceTimeControlRequest& c) { c.tolerance = std::nan(""); },
      [](SpaceTimeControlRequest& c) {
        c.tolerance = std::numeric_limits<double>::infinity();
      },
      [](SpaceTimeControlRequest& c) { c.max_cells = 31; },
      [](SpaceTimeControlRequest& c) { c.max_steps = 63; },
      [](SpaceTimeControlRequest& c) { c.estimate.coarse_cells = 0; },
      [](SpaceTimeControlRequest& c) { c.estimate.safety = 0.0; },
  };
  for (std::size_t i = 0; i < bad.size(); ++i) {
    SpaceTimeControlRequest c = BaseControl();
    bad[i](c);
    Synthetic o;
    SpaceTimeControlResult res;
    res.levels = 7;
    SpaceTimeWork w = NonDefaultWork();
    EXPECT_EQ(ControlSpaceTime(c, o, ws, res, w).code(),
              ErrorCode::kInvalidArgument)
        << i;
    EXPECT_TRUE(o.calls.empty());
    EXPECT_EQ(res.levels, 7U);
    ExpectSameWork(w, NonDefaultWork());
  }
  // The smallest budgets are accepted: one level, then not met.
  SpaceTimeControlRequest c = BaseControl();
  c.max_cells = 32;
  c.max_steps = 64;
  c.tolerance = 1e-12;
  Synthetic o;
  SpaceTimeControlResult res;
  SpaceTimeWork w;
  ASSERT_TRUE(ControlSpaceTime(c, o, ws, res, w).ok());
  EXPECT_EQ(res.outcome, SpaceTimeOutcome::kNotMet);
  EXPECT_EQ(res.levels, 1U);
}

TEST(ControlSpaceTime, FailingObservationLeavesTheResult) {
  Synthetic o;
  SpaceTimeControlRequest c = BaseControl();
  c.tolerance = 1e-6;
  // Fails on the second level's first solve (the steps double first).
  o.fail_at = {8, 128};
  const SpaceTimeWorkspace ws = MakeWorkspace();
  SpaceTimeControlResult res;
  res.levels = 7;
  SpaceTimeWork w;
  EXPECT_EQ(ControlSpaceTime(c, o, ws, res, w).code(), ErrorCode::kNumerical);
  EXPECT_EQ(res.levels, 7U);
  EXPECT_EQ(w.solves, 6U);
  EXPECT_EQ(w.assessments, 1U);
}

}  // namespace
}  // namespace imce
