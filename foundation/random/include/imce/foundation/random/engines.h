// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Random engines: Philox4x32-10, PCG32, SplitMix64 and
 *   xoroshiro128++, each with a state that can be saved and restored.
 *
 * Each engine is written from its published algorithm and produces the
 * published sequence:
 *
 * - **Philox4x32** (Salmon, Moraes, Dror and Shaw, "Parallel random
 *   numbers: as easy as 1, 2, 3", SC 2011; Random123): the counter-based
 *   bijection of ten rounds on a 128-bit counter of four 32-bit words with
 *   a 64-bit key of two words. The engine returns the four words of the
 *   block of its counter in order, then the block of the counter plus 1
 *   (word 0 least significant, carried into the higher words, modulo
 *   @f$2^{128}@f$). Philox4x32(seed) takes the key {seed mod
 *   @f$2^{32}@f$, seed / @f$2^{32}@f$} and the counter 0; for a seed below
 *   @f$2^{32}@f$ this is the engine `philox4x32` of C++26
 *   ([rand.predef]). Discard() and At() reach any word in constant time.
 * - **Pcg32** (O'Neill, "PCG: A family of simple fast space-efficient
 *   statistically good algorithms for random number generation", 2014;
 *   pcg32 of pcg-c-basic): the 64-bit linear congruential state with the
 *   XSH RR output of 32 bits; Pcg32(seed, sequence) seeds as
 *   `pcg32_srandom_r(seed, sequence)`.
 * - **SplitMix64** (Steele, Lea and Flood, "Fast splittable pseudorandom
 *   number generators", OOPSLA 2014; Vigna's splitmix64.c): a Weyl
 *   sequence of increment 0x9e3779b97f4a7c15 with a 64-bit mix.
 * - **Xoroshiro128PlusPlus** (Blackman and Vigna, "Scrambled linear
 *   pseudorandom number generators", ACM TOMS 2021;
 *   xoroshiro128plusplus.c): 128 bits of state, 64-bit outputs;
 *   Xoroshiro128PlusPlus(seed) fills the state with the first two outputs
 *   of SplitMix64(seed), as the authors recommend.
 *
 * Every engine satisfies RandomEngine (a std::uniform_random_bit_generator
 * whose outputs are all values of a 32-bit or 64-bit unsigned type). Its
 * `State` is a trivially copyable aggregate of unsigned words; `state()`
 * returns it and `FromState()` restores the engine from it, refusing with
 * ErrorCode::kInvalidArgument a state the engine cannot be in (a Philox
 * word position above 4, an even PCG increment, the all-zero xoroshiro
 * state). A restored engine continues the sequence where the saved one
 * stood. The generation functions are annotated IMCE_HOST_DEVICE and use
 * only integer arithmetic; `FromState()` is host code.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RANDOM_ENGINES_H_
#define IMCE_FOUNDATION_RANDOM_ENGINES_H_

#include <concepts>
#include <cstdint>
#include <limits>
#include <random>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/runtime/annotations.h"

namespace imce {

/**
 * @brief An engine whose outputs are uniformly distributed over every value
 *   of `std::uint32_t` or of `std::uint64_t`.
 * @ingroup imce_foundation
 */
template <class G>
concept RandomEngine =
    std::uniform_random_bit_generator<G> &&
    (std::same_as<typename G::result_type, std::uint32_t> ||
     std::same_as<typename G::result_type, std::uint64_t>) &&
    (G::min() == 0) &&
    (G::max() == std::numeric_limits<typename G::result_type>::max());

/**
 * @brief The key of Philox4x32: two 32-bit words.
 * @ingroup imce_foundation
 */
struct PhiloxKey {
  std::uint32_t words[2] = {0, 0};  ///< Key words 0 and 1.
};

/**
 * @brief A 128-bit Philox4x32 counter, or an output block: four 32-bit
 *   words, word 0 least significant.
 * @ingroup imce_foundation
 */
struct PhiloxCounter {
  std::uint32_t words[4] = {0, 0, 0, 0};  ///< Words 0 to 3.
};

namespace internal_random_engines {

/**
 * @brief `counter` plus `blocks`, modulo @f$2^{128}@f$.
 * @param[in] counter A counter.
 * @param[in] blocks The increment.
 * @return The sum.
 * @ingroup imce_foundation
 */
IMCE_HOST_DEVICE constexpr PhiloxCounter Advance(PhiloxCounter counter,
                                                 std::uint64_t blocks) {
  const std::uint64_t low =
      counter.words[0] | (std::uint64_t{counter.words[1]} << 32U);
  const std::uint64_t high =
      counter.words[2] | (std::uint64_t{counter.words[3]} << 32U);
  const std::uint64_t sum = low + blocks;
  const std::uint64_t carried = high + (sum < low ? 1U : 0U);
  return PhiloxCounter{{static_cast<std::uint32_t>(sum),
                        static_cast<std::uint32_t>(sum >> 32U),
                        static_cast<std::uint32_t>(carried),
                        static_cast<std::uint32_t>(carried >> 32U)}};
}

}  // namespace internal_random_engines

/**
 * @brief The Philox4x32-10 bijection: the output block of `counter` under
 *   `key` (ten rounds with the multipliers 0xD2511F53 and 0xCD9E8D57 and
 *   the key increments 0x9E3779B9 and 0xBB67AE85).
 * @param[in] counter The counter.
 * @param[in] key The key.
 * @return The four output words.
 * @ingroup imce_foundation
 */
[[nodiscard]] IMCE_HOST_DEVICE constexpr PhiloxCounter Philox4x32Block(
    PhiloxCounter counter, PhiloxKey key) noexcept {
  constexpr std::uint64_t kMultiplier0 = 0xD2511F53U;
  constexpr std::uint64_t kMultiplier1 = 0xCD9E8D57U;
  constexpr std::uint32_t kIncrement0 = 0x9E3779B9U;
  constexpr std::uint32_t kIncrement1 = 0xBB67AE85U;
  for (int round = 0; round < 10; ++round) {
    const std::uint64_t product0 = kMultiplier0 * counter.words[0];
    const std::uint64_t product1 = kMultiplier1 * counter.words[2];
    const PhiloxCounter next{{static_cast<std::uint32_t>(product1 >> 32U) ^
                                  counter.words[1] ^ key.words[0],
                              static_cast<std::uint32_t>(product1),
                              static_cast<std::uint32_t>(product0 >> 32U) ^
                                  counter.words[3] ^ key.words[1],
                              static_cast<std::uint32_t>(product0)}};
    counter = next;
    key.words[0] += kIncrement0;
    key.words[1] += kIncrement1;
  }
  return counter;
}

/**
 * @brief The counter-based engine Philox4x32-10 (see the file).
 * @ingroup imce_foundation
 */
class Philox4x32 {
 public:
  /// The type of an output.
  using result_type = std::uint32_t;

  /**
   * @brief The saved state: key, counter of the current block, and how
   *   many of its four words have been returned (0 to 4).
   * @ingroup imce_foundation
   */
  struct State {
    PhiloxKey key;           ///< The key.
    PhiloxCounter counter;   ///< The counter of the current block.
    std::uint32_t used = 0;  ///< Words of that block returned, 0 to 4.
  };

  /**
   * @brief The smallest output.
   * @return 0.
   */
  IMCE_HOST_DEVICE static constexpr result_type min() noexcept { return 0; }

  /**
   * @brief The largest output.
   * @return @f$2^{32} - 1@f$.
   */
  IMCE_HOST_DEVICE static constexpr result_type max() noexcept {
    return 0xFFFFFFFFU;
  }

  /**
   * @brief The engine of key {seed mod @f$2^{32}@f$, seed / @f$2^{32}@f$}
   *   at counter 0.
   * @param[in] seed The seed.
   */
  IMCE_HOST_DEVICE explicit constexpr Philox4x32(std::uint64_t seed) noexcept
      : Philox4x32(PhiloxKey{{static_cast<std::uint32_t>(seed),
                              static_cast<std::uint32_t>(seed >> 32U)}},
                   PhiloxCounter{}) {}

  /**
   * @brief The engine whose next output is word 0 of the block of
   *   `counter` under `key`.
   * @param[in] key The key.
   * @param[in] counter The first counter.
   */
  IMCE_HOST_DEVICE constexpr Philox4x32(PhiloxKey key,
                                        PhiloxCounter counter) noexcept
      : key_(key), counter_(counter), block_(Philox4x32Block(counter, key)) {}

  /**
   * @brief The next word.
   * @return The word.
   */
  IMCE_HOST_DEVICE constexpr result_type operator()() noexcept {
    if (used_ == 4) {
      counter_ = internal_random_engines::Advance(counter_, 1);
      block_ = Philox4x32Block(counter_, key_);
      used_ = 0;
    }
    // used_ < 4 here, so the mask changes nothing.
    return block_.words[(used_++) & 3U];
  }

  /**
   * @brief Skips `n` words, as `n` calls would.
   * @param[in] n The number of words.
   */
  IMCE_HOST_DEVICE constexpr void Discard(std::uint64_t n) noexcept {
    std::uint64_t blocks = n / 4;
    std::uint32_t used = used_ + static_cast<std::uint32_t>(n % 4);
    if (used > 4) {
      ++blocks;
      used -= 4;
    }
    if (blocks != 0) {
      counter_ = internal_random_engines::Advance(counter_, blocks);
      block_ = Philox4x32Block(counter_, key_);
    }
    used_ = used;
  }

  /**
   * @brief The word that the call after the next `i` calls would return,
   *   without changing the engine.
   * @param[in] i How many words to skip.
   * @return The word.
   */
  [[nodiscard]] IMCE_HOST_DEVICE constexpr result_type At(
      std::uint64_t i) const noexcept {
    // The word follows the `used_` words of the current block and `i` more.
    std::uint64_t blocks = i / 4;
    std::uint32_t word = used_ + static_cast<std::uint32_t>(i % 4);
    if (word >= 4) {
      ++blocks;
      word -= 4;
    }
    if (blocks == 0) {
      return block_.words[word & 3U];
    }
    return Philox4x32Block(internal_random_engines::Advance(counter_, blocks),
                           key_)
        .words[word & 3U];
  }

  /**
   * @brief The state, to be restored with FromState().
   * @return The state.
   */
  [[nodiscard]] IMCE_HOST_DEVICE constexpr State state() const noexcept {
    return State{key_, counter_, used_};
  }

  /**
   * @brief The engine of a saved state.
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] state The state.
   * @return The engine, or ErrorCode::kInvalidArgument when `state.used`
   *   exceeds 4.
   */
  template <class Self = Philox4x32>
  [[nodiscard]] static Result<Self> FromState(const State& state) {
    if (state.used > 4) {
      return Status(ErrorCode::kInvalidArgument,
                    "a Philox4x32 state uses at most 4 words of its block");
    }
    Philox4x32 engine(state.key, state.counter);
    engine.used_ = state.used;
    return engine;
  }

 private:
  PhiloxKey key_;
  PhiloxCounter counter_;
  PhiloxCounter block_;
  std::uint32_t used_ = 0;
};

/**
 * @brief The engine pcg32 (PCG XSH RR 64/32; see the file).
 * @ingroup imce_foundation
 */
class Pcg32 {
 public:
  /// The type of an output.
  using result_type = std::uint32_t;

  /**
   * @brief The saved state: the 64-bit state and the odd increment.
   * @ingroup imce_foundation
   */
  struct State {
    std::uint64_t state = 0;      ///< The LCG state.
    std::uint64_t increment = 1;  ///< The LCG increment (odd).
  };

  /**
   * @brief The smallest output.
   * @return 0.
   */
  IMCE_HOST_DEVICE static constexpr result_type min() noexcept { return 0; }

  /**
   * @brief The largest output.
   * @return @f$2^{32} - 1@f$.
   */
  IMCE_HOST_DEVICE static constexpr result_type max() noexcept {
    return 0xFFFFFFFFU;
  }

  /**
   * @brief Seeds as `pcg32_srandom_r(seed, sequence)`: increment
   *   @f$2 \cdot \mathrm{sequence} + 1@f$ (mod @f$2^{64}@f$), state 0,
   *   one step, plus `seed`, one step.
   * @param[in] seed The initial state.
   * @param[in] sequence The stream.
   */
  IMCE_HOST_DEVICE constexpr Pcg32(std::uint64_t seed,
                                   std::uint64_t sequence) noexcept
      : increment_((sequence << 1U) | 1U) {
    Step();
    state_ += seed;
    Step();
  }

  /**
   * @brief The next output.
   * @return The output of the state before the step.
   */
  IMCE_HOST_DEVICE constexpr result_type operator()() noexcept {
    const std::uint64_t old = state_;
    Step();
    const auto shifted =
        static_cast<std::uint32_t>(((old >> 18U) ^ old) >> 27U);
    const auto rotation = static_cast<std::uint32_t>(old >> 59U);
    return (shifted >> rotation) | (shifted << ((32U - rotation) & 31U));
  }

  /**
   * @brief The state, to be restored with FromState().
   * @return The state.
   */
  [[nodiscard]] IMCE_HOST_DEVICE constexpr State state() const noexcept {
    return State{state_, increment_};
  }

  /**
   * @brief The engine of a saved state.
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] state The state.
   * @return The engine, or ErrorCode::kInvalidArgument when the increment
   *   is even.
   */
  template <class Self = Pcg32>
  [[nodiscard]] static Result<Self> FromState(const State& state) {
    if ((state.increment & 1U) == 0) {
      return Status(ErrorCode::kInvalidArgument,
                    "a Pcg32 increment must be odd");
    }
    Pcg32 engine(0, 0);
    engine.state_ = state.state;
    engine.increment_ = state.increment;
    return engine;
  }

 private:
  IMCE_HOST_DEVICE constexpr void Step() noexcept {
    state_ = (state_ * 6364136223846793005ULL) + increment_;
  }

  std::uint64_t state_ = 0;
  std::uint64_t increment_ = 1;
};

/**
 * @brief The engine SplitMix64 (see the file).
 * @ingroup imce_foundation
 */
class SplitMix64 {
 public:
  /// The type of an output.
  using result_type = std::uint64_t;

  /**
   * @brief The saved state: the Weyl sequence's current value.
   * @ingroup imce_foundation
   */
  struct State {
    std::uint64_t state = 0;  ///< The current value.
  };

  /**
   * @brief The smallest output.
   * @return 0.
   */
  IMCE_HOST_DEVICE static constexpr result_type min() noexcept { return 0; }

  /**
   * @brief The largest output.
   * @return @f$2^{64} - 1@f$.
   */
  IMCE_HOST_DEVICE static constexpr result_type max() noexcept {
    return 0xFFFFFFFFFFFFFFFFULL;
  }

  /**
   * @brief The engine whose state is `seed`.
   * @param[in] seed The seed.
   */
  IMCE_HOST_DEVICE explicit constexpr SplitMix64(std::uint64_t seed) noexcept
      : state_(seed) {}

  /**
   * @brief The next output.
   * @return The mix of the advanced state.
   */
  IMCE_HOST_DEVICE constexpr result_type operator()() noexcept {
    state_ += 0x9e3779b97f4a7c15ULL;
    std::uint64_t z = state_;
    z = (z ^ (z >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27U)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31U);
  }

  /**
   * @brief The state, to be restored with FromState().
   * @return The state.
   */
  [[nodiscard]] IMCE_HOST_DEVICE constexpr State state() const noexcept {
    return State{state_};
  }

  /**
   * @brief The engine of a saved state (every state is valid).
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] state The state.
   * @return The engine.
   */
  template <class Self = SplitMix64>
  [[nodiscard]] static Result<Self> FromState(const State& state) {
    return SplitMix64(state.state);
  }

 private:
  std::uint64_t state_;
};

/**
 * @brief The engine xoroshiro128++ (see the file).
 * @ingroup imce_foundation
 */
class Xoroshiro128PlusPlus {
 public:
  /// The type of an output.
  using result_type = std::uint64_t;

  /**
   * @brief The saved state: the two 64-bit words, not both zero.
   * @ingroup imce_foundation
   */
  struct State {
    std::uint64_t s0 = 0;  ///< Word 0.
    std::uint64_t s1 = 0;  ///< Word 1.
  };

  /**
   * @brief The smallest output.
   * @return 0.
   */
  IMCE_HOST_DEVICE static constexpr result_type min() noexcept { return 0; }

  /**
   * @brief The largest output.
   * @return @f$2^{64} - 1@f$.
   */
  IMCE_HOST_DEVICE static constexpr result_type max() noexcept {
    return 0xFFFFFFFFFFFFFFFFULL;
  }

  /**
   * @brief The engine whose words are the first two outputs of
   *   SplitMix64(seed) (never both zero).
   * @param[in] seed The seed.
   */
  IMCE_HOST_DEVICE explicit constexpr Xoroshiro128PlusPlus(
      std::uint64_t seed) noexcept {
    SplitMix64 mix(seed);
    s0_ = mix();
    s1_ = mix();
  }

  /**
   * @brief The next output.
   * @return @f$\mathrm{rotl}(s_0 + s_1, 17) + s_0@f$ of the state before
   *   the step.
   */
  IMCE_HOST_DEVICE constexpr result_type operator()() noexcept {
    const std::uint64_t s0 = s0_;
    std::uint64_t s1 = s1_;
    const std::uint64_t result = RotateLeft(s0 + s1, 17) + s0;
    s1 ^= s0;
    s0_ = RotateLeft(s0, 49) ^ s1 ^ (s1 << 21U);
    s1_ = RotateLeft(s1, 28);
    return result;
  }

  /**
   * @brief The state, to be restored with FromState().
   * @return The state.
   */
  [[nodiscard]] IMCE_HOST_DEVICE constexpr State state() const noexcept {
    return State{s0_, s1_};
  }

  /**
   * @brief The engine of a saved state.
   * @tparam Self The class itself (a template parameter, so that Result
   *   is formed only once the class is complete).
   * @param[in] state The state.
   * @return The engine, or ErrorCode::kInvalidArgument when both words are
   *   zero.
   */
  template <class Self = Xoroshiro128PlusPlus>
  [[nodiscard]] static Result<Self> FromState(const State& state) {
    if (state.s0 == 0 && state.s1 == 0) {
      return Status(ErrorCode::kInvalidArgument,
                    "a xoroshiro128++ state must not be all zero");
    }
    Xoroshiro128PlusPlus engine(0);
    engine.s0_ = state.s0;
    engine.s1_ = state.s1;
    return engine;
  }

 private:
  IMCE_HOST_DEVICE static constexpr std::uint64_t RotateLeft(
      std::uint64_t x, unsigned k) noexcept {
    return (x << k) | (x >> (64U - k));
  }

  std::uint64_t s0_ = 0;
  std::uint64_t s1_ = 0;
};

}  // namespace imce

#endif  // IMCE_FOUNDATION_RANDOM_ENGINES_H_
