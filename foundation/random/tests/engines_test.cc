// SPDX-License-Identifier: Apache-2.0
// Tests of engines.h (CTX-F-RANDOM, A1): known answers of the four engines,
// Philox counter arithmetic, Discard and At, seeding, and saved states.
// The known answers are the published vectors listed in
// reference_values.py, which recomputes each constant below from the
// published algorithm (ctest imce.foundation.random.reference_values).
#include "imce/foundation/random/engines.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "random_test_support.h"

namespace imce::internal_random_test {
namespace {

// Random123 kat_vectors: philox4x32 10 with counter and key all zero, all
// ones, and the digits of pi.
constexpr std::array<std::uint32_t, 4> kPhiloxZero = {0x6627e8d5U, 0xe169c58dU,
                                                      0xbc57ac4cU, 0x9b00dbd8U};
constexpr std::array<std::uint32_t, 4> kPhiloxOnes = {0x408f276dU, 0x41c83b0eU,
                                                      0xa20bc7c6U, 0x6d5451fdU};
constexpr std::array<std::uint32_t, 4> kPhiloxPi = {0xd16cfe09U, 0x94fdccebU,
                                                    0x5001e420U, 0x24126ea1U};
// C++26 [rand.predef]: the 10000th output of a default philox4x32.
constexpr std::array<std::uint32_t, 1> kPhiloxStd10000 = {1955073260U};
// pcg-c-basic pcg32-demo, pcg32_srandom_r(42, 54).
constexpr std::array<std::uint32_t, 6> kPcg32Seed42Sequence54 = {
    0xa15c02b7U, 0x7b47f409U, 0xba1d3330U,
    0x83d2f293U, 0xbfa4784bU, 0xcbed606eU};
// splitmix64.c from the state 1234567.
constexpr std::array<std::uint64_t, 5> kSplitMix64State1234567 = {
    6457827717110365317ULL, 3203168211198807973ULL, 9817491932198370423ULL,
    4593380528125082431ULL, 16408922859458223821ULL};
// xoroshiro128plusplus.c from the state {1, 2}.
constexpr std::array<std::uint64_t, 10> kXoroshiroState12 = {
    393217ULL,
    669327710093319ULL,
    1732421326133921491ULL,
    11394790081659126983ULL,
    9555452776773192676ULL,
    3586421180005889563ULL,
    1691397964866707553ULL,
    10735626796753111697ULL,
    15216282715349408991ULL,
    14247243556711267923ULL};

static_assert(RandomEngine<Philox4x32> && RandomEngine<Pcg32> &&
              RandomEngine<SplitMix64> && RandomEngine<Xoroshiro128PlusPlus>);
static_assert(std::is_same_v<Philox4x32::result_type, std::uint32_t>);
static_assert(std::is_same_v<Pcg32::result_type, std::uint32_t>);
static_assert(std::is_same_v<SplitMix64::result_type, std::uint64_t>);
static_assert(std::is_same_v<Xoroshiro128PlusPlus::result_type, std::uint64_t>);
static_assert(std::is_trivially_copyable_v<Philox4x32::State> &&
              std::is_trivially_copyable_v<Pcg32::State> &&
              std::is_trivially_copyable_v<SplitMix64::State> &&
              std::is_trivially_copyable_v<Xoroshiro128PlusPlus::State>);
static_assert(!RandomEngine<Scripted<std::uint16_t>>);

void ExpectBlock(const PhiloxCounter& block,
                 const std::array<std::uint32_t, 4>& expected) {
  for (std::size_t w = 0; w < 4; ++w) {
    EXPECT_EQ(block.words[w], expected[w]) << "word " << w;
  }
}

PhiloxCounter Counter(std::uint32_t w0, std::uint32_t w1, std::uint32_t w2,
                      std::uint32_t w3) {
  return PhiloxCounter{{w0, w1, w2, w3}};
}

TEST(Philox4x32, BlocksMatchRandom123) {
  ExpectBlock(Philox4x32Block(Counter(0, 0, 0, 0), PhiloxKey{{0, 0}}),
              kPhiloxZero);
  ExpectBlock(
      Philox4x32Block(Counter(~0U, ~0U, ~0U, ~0U), PhiloxKey{{~0U, ~0U}}),
      kPhiloxOnes);
  ExpectBlock(Philox4x32Block(
                  Counter(0x243f6a88U, 0x85a308d3U, 0x13198a2eU, 0x03707344U),
                  PhiloxKey{{0xa4093822U, 0x299f31d0U}}),
              kPhiloxPi);
  static_assert(Philox4x32Block(PhiloxCounter{}, PhiloxKey{}).words[0] ==
                0x6627e8d5U);
}

TEST(Philox4x32, EngineReturnsTheWordsOfEachBlockInOrder) {
  Philox4x32 engine(
      PhiloxKey{{0xa4093822U, 0x299f31d0U}},
      Counter(0x243f6a88U, 0x85a308d3U, 0x13198a2eU, 0x03707344U));
  for (std::size_t w = 0; w < 4; ++w) {
    EXPECT_EQ(engine(), kPhiloxPi[w]);
  }
  const PhiloxCounter next = Philox4x32Block(
      Counter(0x243f6a89U, 0x85a308d3U, 0x13198a2eU, 0x03707344U),
      PhiloxKey{{0xa4093822U, 0x299f31d0U}});
  for (const std::uint32_t word : next.words) {
    EXPECT_EQ(engine(), word);
  }
}

TEST(Philox4x32, SeedOfTheStandardGivesItsOutput10000) {
  Philox4x32 engine(20111115U);
  std::uint32_t last = 0;
  for (int i = 0; i < 10000; ++i) {
    last = engine();
  }
  EXPECT_EQ(last, kPhiloxStd10000[0]);
  Philox4x32 skipped(20111115U);
  skipped.Discard(9999);
  EXPECT_EQ(skipped(), kPhiloxStd10000[0]);
  EXPECT_EQ(Philox4x32(20111115U).At(9999), kPhiloxStd10000[0]);
}

TEST(Philox4x32, SeedSplitsIntoTheTwoKeyWords) {
  const Philox4x32::State s = Philox4x32(0x0123456789abcdefULL).state();
  EXPECT_EQ(s.key.words[0], 0x89abcdefU);
  EXPECT_EQ(s.key.words[1], 0x01234567U);
  for (const std::uint32_t w : s.counter.words) {
    EXPECT_EQ(w, 0U);
  }
  EXPECT_EQ(s.used, 0U);
}

TEST(Philox4x32, CounterCarriesAcrossWordsAndWraps) {
  const PhiloxKey key{{7, 11}};
  struct Case {
    PhiloxCounter start;
    PhiloxCounter next;
  };
  for (const Case& c :
       {Case{Counter(~0U, 0, 0, 0), Counter(0, 1, 0, 0)},
        Case{Counter(~0U, ~0U, 0, 5), Counter(0, 0, 1, 5)},
        Case{Counter(~0U, ~0U, ~0U, 0), Counter(0, 0, 0, 1)},
        Case{Counter(~0U, ~0U, ~0U, ~0U), Counter(0, 0, 0, 0)}}) {
    Philox4x32 engine(key, c.start);
    engine.Discard(4);
    const PhiloxCounter expected = Philox4x32Block(c.next, key);
    for (const std::uint32_t word : expected.words) {
      EXPECT_EQ(engine(), word);
    }
  }
}

TEST(Philox4x32, DiscardAndAtAgreeWithStepping) {
  const PhiloxKey key{{0x12345678U, 0x9abcdef0U}};
  const PhiloxCounter start = Counter(0xfffffff0U, ~0U, 3, 0);
  std::vector<std::uint32_t> stream;
  stream.reserve(64);
  Philox4x32 stepper(key, start);
  for (int i = 0; i < 64; ++i) {
    stream.push_back(stepper());
  }
  for (std::uint64_t skip_first = 0; skip_first < 5; ++skip_first) {
    for (std::uint64_t n = 0; n + skip_first < 60; ++n) {
      Philox4x32 engine(key, start);
      engine.Discard(skip_first);
      EXPECT_EQ(engine.At(n), stream[skip_first + n]);
      engine.Discard(n);
      EXPECT_EQ(engine(), stream[skip_first + n]);
      EXPECT_EQ(engine(), stream[skip_first + n + 1]);
    }
  }
  // Word 2^40 + 3 of the stream is word 3 of the block at counter 2^38.
  Philox4x32 far(key, PhiloxCounter{});
  far.Discard((std::uint64_t{1} << 40U) + 3);
  EXPECT_EQ(far(), Philox4x32Block(Counter(0, 0x40U, 0, 0), key).words[3]);
}

TEST(Pcg32, MatchesTheDemo) {
  Pcg32 engine(42, 54);
  for (const std::uint32_t expected : kPcg32Seed42Sequence54) {
    EXPECT_EQ(engine(), expected);
  }
}

TEST(SplitMix64, MatchesTheReference) {
  SplitMix64 engine(1234567);
  for (const std::uint64_t expected : kSplitMix64State1234567) {
    EXPECT_EQ(engine(), expected);
  }
}

TEST(Xoroshiro128PlusPlus, MatchesTheReference) {
  Result<Xoroshiro128PlusPlus> engine = Xoroshiro128PlusPlus::FromState({1, 2});
  ASSERT_TRUE(engine.ok());
  for (const std::uint64_t expected : kXoroshiroState12) {
    EXPECT_EQ((*engine)(), expected);
  }
}

TEST(Xoroshiro128PlusPlus, SeedTakesTwoSplitMix64Outputs) {
  SplitMix64 mix(1234567);
  const Xoroshiro128PlusPlus::State s = Xoroshiro128PlusPlus(1234567).state();
  EXPECT_EQ(s.s0, kSplitMix64State1234567[0]);
  EXPECT_EQ(s.s1, kSplitMix64State1234567[1]);
  EXPECT_EQ(s.s0, mix());
}

// Draws `before` outputs, saves the state, and checks that an engine
// restored from it (directly and through the state's bytes) continues with
// the same 40 outputs as the original.
template <class Engine>
void ExpectRestoredContinues(Engine engine, int before) {
  for (int i = 0; i < before; ++i) {
    static_cast<void>(engine());
  }
  const typename Engine::State saved = engine.state();
  std::array<unsigned char, sizeof(saved)> bytes{};
  std::memcpy(bytes.data(), &saved, sizeof(saved));
  typename Engine::State copied{};
  std::memcpy(&copied, bytes.data(), sizeof(saved));
  Result<Engine> restored = Engine::FromState(saved);
  Result<Engine> from_bytes = Engine::FromState(copied);
  ASSERT_TRUE(restored.ok()) << restored.status().message();
  ASSERT_TRUE(from_bytes.ok());
  for (int i = 0; i < 40; ++i) {
    const auto expected = engine();
    EXPECT_EQ((*restored)(), expected) << "output " << i;
    EXPECT_EQ((*from_bytes)(), expected) << "output " << i;
  }
}

TEST(SavedState, RestoredEnginesContinueTheSequence) {
  for (int before = 0; before < 9; ++before) {
    ExpectRestoredContinues(Philox4x32(99), before);
    ExpectRestoredContinues(Pcg32(42, 54), before);
    ExpectRestoredContinues(SplitMix64(1234567), before);
    ExpectRestoredContinues(Xoroshiro128PlusPlus(5), before);
  }
  Philox4x32 discarded(99);
  discarded.Discard(1000003);
  ExpectRestoredContinues(discarded, 0);
}

TEST(SavedState, StatesHoldTheDocumentedWords) {
  Philox4x32 philox(PhiloxKey{{1, 2}}, Counter(3, 4, 5, 6));
  static_cast<void>(philox());
  const Philox4x32::State p = philox.state();
  EXPECT_EQ(p.key.words[0], 1U);
  EXPECT_EQ(p.key.words[1], 2U);
  EXPECT_EQ(p.counter.words[0], 3U);
  EXPECT_EQ(p.counter.words[3], 6U);
  EXPECT_EQ(p.used, 1U);
  EXPECT_EQ(SplitMix64(77).state().state, 77U);
  // pcg32_srandom_r(42, 54): increment 2 * 54 + 1.
  EXPECT_EQ(Pcg32(42, 54).state().increment, 109U);
}

TEST(SavedState, ImpossibleStatesAreRefused) {
  Philox4x32::State p = Philox4x32(1).state();
  p.used = 5;
  EXPECT_EQ(Philox4x32::FromState(p).status().code(),
            ErrorCode::kInvalidArgument);
  p.used = 4;
  EXPECT_TRUE(Philox4x32::FromState(p).ok());
  EXPECT_EQ(Pcg32::FromState({1, 2}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_TRUE(Pcg32::FromState({1, 3}).ok());
  EXPECT_EQ(Xoroshiro128PlusPlus::FromState({0, 0}).status().code(),
            ErrorCode::kInvalidArgument);
  EXPECT_TRUE(Xoroshiro128PlusPlus::FromState({0, 1}).ok());
  EXPECT_TRUE(SplitMix64::FromState({0}).ok());
}

}  // namespace
}  // namespace imce::internal_random_test
