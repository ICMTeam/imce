// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.kernels.quadrature.rules.no_exceptions:
// the public headers of kernels.quadrature.rules, through the layer's
// umbrella header, must compile without exceptions (CODING_STANDARD 3.8).
// The foundation umbrella provides the foundation types the calls use.
#include <span>
#include <vector>

#include "imce/foundation.h"
#include "imce/kernels.h"

namespace imce {
namespace {

[[maybe_unused]] Status UsesEveryFunction(double& integral) {
  std::vector<CubatureRule> rules;
  for (const Result<CubatureRule>& rule :
       {MakeGaussJacobiRule(4, 0.5, -0.5), MakeGaussHermiteRule(4),
        MakeGaussLaguerreRule(4, 1.0), MakeGaussLobattoRule(4),
        MakeGaussRadauRule(4, RadauEnd::kLeft), MakeNewtonCotesRule(5),
        MakeClenshawCurtisRule(9), MakeSmolyakRule(2, 3), MakeSimplexRule(3, 2),
        MakeSphereProductRule(4, 8), MakeLebedevRule(11)}) {
    if (!rule.ok()) {
      return rule.status();
    }
    rules.push_back(*rule);
  }
  rules.push_back(ToCubatureRule(SimpsonRule()));
  Result<CubatureRule> tensor =
      MakeTensorRule(std::span<const CubatureRule>(rules).first(2));
  Result<GaussKronrodPair> pair = MakeGaussKronrodPair(7);
  if (!tensor.ok() || !pair.ok()) {
    return Status(ErrorCode::kInternal, "a rule failed");
  }
  integral = tensor->weight(0) + pair->kronrod.node(0, 0);
  QuadratureWork work;
  const auto f = [](double x) { return x * x; };
  AdaptiveResult adaptive;
  if (Status s =
          IntegrateAdaptive(f, 0.0, 1.0, AdaptiveOptions{}, adaptive, work);
      !s.ok()) {
    return s;
  }
  ExtrapolationResult extrapolated;
  if (Status s = IntegrateRomberg(f, 0.0, 1.0, 4, extrapolated, work);
      !s.ok()) {
    return s;
  }
  const std::vector<double> values = {1.0, 0.5, 0.25};
  if (Status s = RichardsonExtrapolate(values, 2.0, 1.0, 1.0, extrapolated);
      !s.ok()) {
    return s;
  }
  const std::vector<double> lower = {0.0, 0.0};
  const std::vector<double> upper = {1.0, 1.0};
  const auto g = [](std::span<const double> x) { return x[0] * x[1]; };
  SamplingResult sampled;
  if (Status s = IntegrateMonteCarlo(g, lower, upper, 16, 1, sampled, work);
      !s.ok()) {
    return s;
  }
  return IntegrateQuasiMonteCarlo(
      g, lower, upper, 16, 2, LowDiscrepancySequence::kSobol, 1, sampled, work);
}

}  // namespace
}  // namespace imce
