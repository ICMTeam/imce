// SPDX-License-Identifier: Apache-2.0
// A consumer of solvers.ode (A1): it includes the solvers layer's umbrella
// header (and kernels.time for the method enumeration) and calls Solve()
// through IMCE::solvers alone. That its link
// closure holds no engine target is checked at build time by
// imce.solvers.ode.consumer_links (solvers/ode/CMakeLists.txt).
#include <vector>

#include "gtest/gtest.h"
#include "imce/kernels/time/method.h"
#include "imce/solvers.h"
#include "ode_test_util.h"

namespace imce {
namespace {

TEST(Consumer, SolvesWithoutTheEngine) {
  RelaxationModel model;
  model.epsilon = 0.1;
  OdeStrategy strategy;
  strategy.method = OdeMethod::kHeunEuler21;
  strategy.steps = 1000;
  ode_test::HostVector at(std::vector<double>{0.5});
  ode_test::HostVector samples(1, 0.0);
  OdeContext context;
  context.sample_times = at.view();
  OdeSolution solution;
  solution.samples = samples.view();
  ASSERT_TRUE(Solve(model, strategy, context, solution).ok());
  // Second order with dt = 1e-3: error about 1e-6 of the solution.
  constexpr double kSecondOrderError = 1.0e-5;
  EXPECT_NEAR(solution.endpoint, ode_test::Exact(1.0, 0.1), kSecondOrderError);
  EXPECT_NEAR(samples.values()[0], ode_test::Exact(0.5, 0.1),
              kSecondOrderError);
}

}  // namespace
}  // namespace imce
