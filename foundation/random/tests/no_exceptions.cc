// SPDX-License-Identifier: Apache-2.0
// Compiled with -fno-exceptions by imce.foundation.random.no_exceptions:
// the public headers of foundation/random, through the layer's umbrella
// header, must compile without exceptions (CODING_STANDARD 3.8). Each
// public function and class template is instantiated.
#include <cstdint>
#include <span>

#include "imce/foundation.h"

namespace imce {
namespace {

template <RandomReal T, RandomEngine G>
bool UsesEveryDistribution(G& g, std::span<T> out) {
  const T cov[] = {1};
  const T mean[] = {0};
  bool ok = UniformDistribution<T>::Make(0, 1).ok() &&
            NormalDistribution<T>::Make(0, 1).ok() &&
            ExponentialDistribution<T>::Make(1).ok() &&
            GammaDistribution<T>::Make(1, 1).ok() &&
            UnitSphereDistribution<T>::Make(1).ok();
  if (!ok) {
    return false;
  }
  T sum = UniformUnit<T>(g) + UniformDistribution<T>::Make(0, 1)->Sample(g) +
          NormalDistribution<T>::Make(0, 1)->Sample(g) +
          ExponentialDistribution<T>::Make(1)->Sample(g) +
          GammaDistribution<T>::Make(1, 1)->Sample(g);
  const auto mvn = MultivariateNormalDistribution<T>::Make(mean, cov);
  ok = mvn.ok() && mvn->Sample(g, out.first(1)).ok() &&
       UnitSphereDistribution<T>::Make(1)->Sample(g, out.first(1)).ok();
  const auto sobol = SobolSequence::Make(1);
  const auto halton = HaltonSequence::Make(1);
  const auto hammersley = HammersleySet::Make(2, 1);
  ok = ok && sobol.ok() && halton.ok() && hammersley.ok() &&
       sobol->Point(0, out.first(1)).ok() &&
       halton->Point(0, out.first(1)).ok() &&
       hammersley->Point(0, out.first(1)).ok() &&
       LatinHypercube<T>(g, 1, 1, out.first(1)).ok();
  return ok && sum >= 0;
}

[[maybe_unused]] bool UsesEveryRoutine(std::span<float> f, std::span<double> d,
                                       const ArrayView<std::uint32_t, 1>& bits,
                                       const ArrayView<double, 1>& values) {
  Philox4x32 philox(1);
  Pcg32 pcg(1, 2);
  SplitMix64 mix(3);
  Xoroshiro128PlusPlus xoroshiro(4);
  philox.Discard(3);
  bool ok =
      Philox4x32::FromState(philox.state()).ok() &&
      Pcg32::FromState(pcg.state()).ok() &&
      SplitMix64::FromState(mix.state()).ok() &&
      Xoroshiro128PlusPlus::FromState(xoroshiro.state()).ok() &&
      philox.At(2) != Philox4x32Block(PhiloxCounter{}, PhiloxKey{}).words[0];
  const auto ints = UniformIntDistribution::Make(0, 5);
  const auto poisson = PoissonDistribution::Make(3);
  ok = ok && ints.ok() && poisson.ok() && ints->Sample(pcg) >= 0 &&
       poisson->Sample(mix) >= 0;
  ok = ok && UsesEveryDistribution<float>(philox, f) &&
       UsesEveryDistribution<double>(xoroshiro, d);
  ok = ok && FillBits(philox, bits).ok() &&
       FillUniform<double>(philox, values).ok();
  return ok;
}

}  // namespace
}  // namespace imce
