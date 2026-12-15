// SPDX-License-Identifier: Apache-2.0
// The `pattern` keyword of the contract schemas (ADR 0005, "Patterns are
// portable"): checks a pattern against the portable grammar, with the same
// refusals as contracts/validator.py, and searches a string for a match
// with the ECMA-262 meaning under the u flag (matching by code point; \d
// and \w ASCII; ^ the start and $ the end of the input). A pattern is
// compiled into a program for a Thompson-NFA simulation, so a search takes
// time linear in the length of the string, whatever the pattern.
#ifndef IMCE_FOUNDATION_RECORDS_SRC_PATTERN_H_
#define IMCE_FOUNDATION_RECORDS_SRC_PATTERN_H_

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "imce/foundation/core/result.h"

namespace imce::internal_foundation_records_pattern {

// The limits of ADR 0005.
inline constexpr std::size_t kMaxPatternLength = 1000;  // code points
inline constexpr int kMaxRepeat = 1000;
inline constexpr int kMaxGroupDepth = 32;
// A limit of this implementation beyond ADR 0005: the program of a pattern
// has at most this many instructions (counted repetition is expanded). A
// pattern within the grammar whose program would be larger is refused;
// the schemas of the contracts need fewer than 600.
inline constexpr std::size_t kMaxProgram = std::size_t{1} << 20U;

// One member of a character class: a range of code points, or one of the
// class escapes \d \w \D \W (`escape` is 'd', 'w', 'D' or 'W').
struct ClassMember {
  char escape = 0;
  std::uint32_t low = 0;
  std::uint32_t high = 0;
};

struct CharacterClass {
  bool negated = false;
  std::vector<ClassMember> members;
};

enum class Op : std::uint8_t {
  kClass,        // consumes a code point in classes[argument]
  kSplit,        // continues at `next` and at `other`
  kJump,         // continues at `next`
  kAssertStart,  // ^
  kAssertEnd,    // $
  kMatch,
};

struct Instruction {
  Op op = Op::kMatch;
  std::uint32_t argument = 0;
  std::uint32_t next = 0;
  std::uint32_t other = 0;
};

// A compiled pattern.
class Pattern {
 public:
  // Whether some substring of `text` (valid UTF-8) matches; kAllocation if
  // the search state cannot be allocated.
  [[nodiscard]] Result<bool> Search(std::string_view text) const noexcept;

  std::vector<CharacterClass> classes;
  std::vector<Instruction> program;
  std::uint32_t start = 0;
};

// Compiles `pattern` (valid UTF-8); kInvalidArgument with the reason for a
// pattern outside the portable grammar or its limits, or kAllocation.
[[nodiscard]] Result<Pattern> CompilePattern(std::string_view pattern) noexcept;

}  // namespace imce::internal_foundation_records_pattern

#endif  // IMCE_FOUNDATION_RECORDS_SRC_PATTERN_H_
