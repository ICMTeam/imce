// SPDX-License-Identifier: Apache-2.0
// The portable pattern grammar of ADR 0005 and a Thompson-NFA search (see
// pattern.h). The parser follows _PatternParser of contracts/validator.py
// step by step, so that a pattern is refused here exactly where it is
// refused there, with the same limits.
#include "pattern.h"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce::internal_foundation_records_pattern {
namespace {

constexpr int kUnbounded = -1;

// The syntax characters, written escaped outside a class.
constexpr std::u32string_view kSyntax = U"\\^$.|?*+()[]{}";
// The characters an escape may name outside a class, and inside one.
constexpr std::u32string_view kLiteralEscapes = U"\\^$.|?*+()[]{}/";
constexpr std::u32string_view kClassLiteralEscapes = U"\\^$.|?*+()[]{}/-";
constexpr std::u32string_view kClassEscapes = U"dwDW";

bool In(std::u32string_view set, char32_t c) {
  return set.find(c) != std::u32string_view::npos;
}

// Decodes valid UTF-8.
std::u32string Decode(std::string_view text) {
  std::u32string out;
  out.reserve(text.size());
  std::size_t i = 0;
  while (i < text.size()) {
    const auto lead = static_cast<std::uint8_t>(text[i]);
    std::size_t length = 1;
    std::uint32_t value = lead;
    if (lead >= 0xF0U) {
      length = 4;
      value = lead & 0x07U;
    } else if (lead >= 0xE0U) {
      length = 3;
      value = lead & 0x0FU;
    } else if (lead >= 0xC0U) {
      length = 2;
      value = lead & 0x1FU;
    }
    for (std::size_t k = 1; k < length && i + k < text.size(); ++k) {
      value = (value << 6U) | (static_cast<std::uint8_t>(text[i + k]) & 0x3FU);
    }
    out.push_back(static_cast<char32_t>(value));
    i += length;
  }
  return out;
}

struct Node;
using Sequence = std::vector<Node>;
using Alternation = std::vector<Sequence>;

// One element of a sequence: an anchor, a class (literals and escapes are
// classes of one member) or a group, with its repetition bounds.
struct Node {
  enum class Kind : std::uint8_t { kStart, kEnd, kClass, kGroup };
  Kind kind = Kind::kClass;
  std::uint32_t class_index = 0;
  Alternation group;
  int minimum = 1;
  int maximum = 1;  // kUnbounded for no bound
};

// The parser of _PatternParser (contracts/validator.py), building the tree.
class Parser {
 public:
  Parser(std::u32string_view text, std::vector<CharacterClass>& classes)
      : text_(text), classes_(classes) {}

  // Returns false and sets `refusal` for a pattern outside the grammar.
  bool Parse(Alternation& out, std::string& refusal) {
    if (!Alternative(out)) {
      refusal = refusal_;
      return false;
    }
    if (index_ != text_.size()) {
      refusal = Refuse("unbalanced ')'");
      return false;
    }
    return true;
  }

 private:
  std::string Refuse(std::string_view reason) {
    refusal_ = "pattern at " + std::to_string(index_) + ": ";
    refusal_ += reason;
    return refusal_;
  }

  [[nodiscard]] char32_t Peek() const {
    return index_ < text_.size() ? text_[index_] : U'\0';
  }
  [[nodiscard]] bool AtEnd() const { return index_ >= text_.size(); }

  bool Alternative(Alternation& out) {
    out.emplace_back();
    if (!SequenceOf(out.back())) {
      return false;
    }
    while (!AtEnd() && Peek() == U'|') {
      ++index_;
      out.emplace_back();
      if (!SequenceOf(out.back())) {
        return false;
      }
    }
    return true;
  }

  static bool StartsQuantifier(char32_t c) {
    return c == U'*' || c == U'+' || c == U'?' || c == U'{';
  }

  bool SequenceOf(Sequence& out) {
    while (!AtEnd() && Peek() != U'|' && Peek() != U')') {
      const char32_t c = Peek();
      if (c == U'^' || c == U'$') {
        ++index_;
        Node anchor;
        anchor.kind = c == U'^' ? Node::Kind::kStart : Node::Kind::kEnd;
        out.push_back(std::move(anchor));
        if (!AtEnd() && StartsQuantifier(Peek())) {
          Refuse("an anchor cannot be quantified");
          return false;
        }
        continue;
      }
      Node node;
      if (!Atom(node) || !Quantifier(node)) {
        return false;
      }
      out.push_back(std::move(node));
    }
    return true;
  }

  std::uint32_t AddClass(CharacterClass cls) {
    classes_.push_back(std::move(cls));
    return static_cast<std::uint32_t>(classes_.size() - 1);
  }

  // After a reverse solidus: the escaped character, refused unless it is
  // in `allowed` or a class escape.
  bool Escape(std::u32string_view allowed, char32_t* escaped) {
    ++index_;
    if (AtEnd() || (!In(allowed, Peek()) && !In(kClassEscapes, Peek()))) {
      Refuse("escape outside the portable subset");
      return false;
    }
    *escaped = Peek();
    ++index_;
    return true;
  }

  static ClassMember MemberOf(char32_t escaped_or_literal, bool escape) {
    ClassMember member;
    if (escape && In(kClassEscapes, escaped_or_literal)) {
      member.escape = static_cast<char>(escaped_or_literal);
      return member;
    }
    member.low = static_cast<std::uint32_t>(escaped_or_literal);
    member.high = member.low;
    return member;
  }

  bool Atom(Node& node) {
    const char32_t c = Peek();
    if (c == U'\\') {
      char32_t escaped = 0;
      if (!Escape(kLiteralEscapes, &escaped)) {
        return false;
      }
      CharacterClass cls;
      cls.members.push_back(MemberOf(escaped, true));
      node.kind = Node::Kind::kClass;
      node.class_index = AddClass(std::move(cls));
      return true;
    }
    if (c == U'[') {
      return Class(node);
    }
    if (c == U'(') {
      ++index_;
      if (!AtEnd() && Peek() == U'?') {
        Refuse("'(?' groups are outside the portable subset");
        return false;
      }
      ++depth_;
      if (depth_ > kMaxGroupDepth) {
        Refuse("groups nested deeper than 32");
        return false;
      }
      node.kind = Node::Kind::kGroup;
      if (!Alternative(node.group)) {
        return false;
      }
      --depth_;
      if (AtEnd() || Peek() != U')') {
        Refuse("unbalanced group");
        return false;
      }
      ++index_;
      return true;
    }
    if (In(kSyntax, c)) {
      Refuse("an unescaped syntax character is outside the portable subset");
      return false;
    }
    ++index_;
    CharacterClass cls;
    cls.members.push_back(MemberOf(c, false));
    node.kind = Node::Kind::kClass;
    node.class_index = AddClass(std::move(cls));
    return true;
  }

  // Reads decimal digits "0" or "[1-9][0-9]*" at the index; false if none.
  // The value saturates above kMaxRepeat (only the comparison with it
  // matters).
  bool Bound(std::int64_t* value) {
    if (AtEnd() || Peek() < U'0' || Peek() > U'9') {
      return false;
    }
    if (Peek() == U'0') {
      ++index_;
      *value = 0;
      return true;
    }
    std::int64_t result = 0;
    while (!AtEnd() && Peek() >= U'0' && Peek() <= U'9') {
      result = (result * 10) + static_cast<std::int64_t>(Peek() - U'0');
      if (result > kMaxRepeat) {
        result = kMaxRepeat + 1;
      }
      ++index_;
    }
    *value = result;
    return true;
  }

  bool Quantifier(Node& node) {
    const char32_t c = Peek();
    if (AtEnd()) {
      return true;
    }
    if (c == U'*' || c == U'+' || c == U'?') {
      ++index_;
      node.minimum = c == U'+' ? 1 : 0;
      node.maximum = c == U'?' ? 1 : kUnbounded;
    } else if (c == U'{') {
      // \{(0|[1-9][0-9]*)(,(0|[1-9][0-9]*)?)?\} at the index.
      const std::size_t start = index_;
      ++index_;
      std::int64_t low = 0;
      std::int64_t high = 0;
      bool has_comma = false;
      bool has_high = false;
      bool ok = Bound(&low);
      if (ok && !AtEnd() && Peek() == U',') {
        has_comma = true;
        ++index_;
        has_high = Bound(&high);
      }
      ok = ok && !AtEnd() && Peek() == U'}';
      if (!ok) {
        index_ = start;
        Refuse("malformed quantifier");
        return false;
      }
      ++index_;
      if (low > kMaxRepeat || (has_high && high > kMaxRepeat)) {
        index_ = start;
        Refuse("repeat bound above 1000");
        return false;
      }
      if (has_high && high < low) {
        index_ = start;
        Refuse("quantifier bounds out of order");
        return false;
      }
      node.minimum = static_cast<int>(low);
      if (!has_comma) {
        node.maximum = static_cast<int>(low);
      } else {
        node.maximum = has_high ? static_cast<int>(high) : kUnbounded;
      }
    } else {
      return true;
    }
    if (!AtEnd() && StartsQuantifier(Peek())) {
      Refuse("lazy, possessive or repeated quantifiers are not portable");
      return false;
    }
    return true;
  }

  // One class member: sets `member`, and `literal` to its character, or
  // clears `has_literal` for a class escape.
  bool ClassChar(ClassMember* member, char32_t* literal, bool* has_literal) {
    const char32_t c = Peek();
    if (!AtEnd() && c == U'\\') {
      char32_t escaped = 0;
      if (!Escape(kClassLiteralEscapes, &escaped)) {
        return false;
      }
      *member = MemberOf(escaped, true);
      *has_literal = !In(kClassEscapes, escaped);
      *literal = escaped;
      return true;
    }
    if (AtEnd() || c == U'[' || c == U']' || c == U'^' || c == U'-') {
      Refuse("this character is written escaped in a class");
      return false;
    }
    ++index_;
    *member = MemberOf(c, false);
    *has_literal = true;
    *literal = c;
    return true;
  }

  bool Class(Node& node) {
    ++index_;
    CharacterClass cls;
    if (!AtEnd() && Peek() == U'^') {
      ++index_;
      cls.negated = true;
    }
    while (AtEnd() || Peek() != U']') {
      ClassMember member;
      char32_t low = 0;
      bool low_literal = false;
      if (!ClassChar(&member, &low, &low_literal)) {
        return false;
      }
      if (!AtEnd() && Peek() == U'-' &&
          (index_ + 1 >= text_.size() || text_[index_ + 1] != U']')) {
        ++index_;
        char32_t high = 0;
        bool high_literal = false;
        ClassMember upper;
        if (!ClassChar(&upper, &high, &high_literal)) {
          return false;
        }
        if (!low_literal || !high_literal || high < low) {
          Refuse("malformed class range");
          return false;
        }
        member.escape = 0;
        member.low = static_cast<std::uint32_t>(low);
        member.high = static_cast<std::uint32_t>(high);
      }
      cls.members.push_back(member);
    }
    if (cls.members.empty()) {
      Refuse("empty class");
      return false;
    }
    ++index_;
    node.kind = Node::Kind::kClass;
    node.class_index = AddClass(std::move(cls));
    return true;
  }

  std::u32string_view text_;
  std::vector<CharacterClass>& classes_;
  std::size_t index_ = 0;
  int depth_ = 0;
  std::string refusal_;
};

// The number of instructions the Emitter emits for a tree, saturating at
// kMaxProgram + 1; computed from the tree, without expanding it.
constexpr std::uint64_t kTooLarge = std::uint64_t{kMaxProgram} + 1;

std::uint64_t Saturate(std::uint64_t value) {
  return value > kTooLarge ? kTooLarge : value;
}

std::uint64_t SizeOf(const Alternation& alternation);

std::uint64_t SizeOnce(const Node& node) {
  return node.kind == Node::Kind::kGroup ? SizeOf(node.group) : 1;
}

std::uint64_t SizeRepeated(const Node& node) {
  const std::uint64_t once = SizeOnce(node);
  if (once == 0) {
    return 0;
  }
  const auto minimum = static_cast<std::uint64_t>(node.minimum);
  if (node.maximum == kUnbounded) {
    return Saturate(1 + once + (minimum * once));
  }
  const auto optional = static_cast<std::uint64_t>(node.maximum) - minimum;
  // once <= kTooLarge and the counts are at most 1000: no overflow.
  return Saturate((optional * (once + 1)) + (minimum * once));
}

std::uint64_t SizeOf(const Alternation& alternation) {
  std::uint64_t size = alternation.size() - 1;  // the splits
  for (const Sequence& sequence : alternation) {
    for (const Node& node : sequence) {
      size = Saturate(size + SizeRepeated(node));
    }
  }
  return size;
}

// Drops the items that emit no instruction (groups that match only the
// empty text, however repeated): they match the empty text only, so the
// search is the same without them, and expanding them would cost work
// without bound (`((((()){1000}){1000}){1000}){1000}`).
void Prune(Alternation& alternation) {
  for (Sequence& sequence : alternation) {
    std::erase_if(sequence,
                  [](const Node& node) { return SizeRepeated(node) == 0; });
    for (Node& node : sequence) {
      if (node.kind == Node::Kind::kGroup) {
        Prune(node.group);
      }
    }
  }
}

// Emits the program backwards: each Emit*() returns the entry of code that
// continues at `next`.
class Emitter {
 public:
  explicit Emitter(std::vector<Instruction>& program) : program_(program) {}

  // Fails (returns false) once the program would pass kMaxProgram.
  bool Alternative(const Alternation& alternation, std::uint32_t next,
                   std::uint32_t* entry) {
    std::uint32_t result = 0;
    for (std::size_t i = alternation.size(); i-- > 0;) {
      std::uint32_t branch = 0;
      if (!SequenceOf(alternation[i], next, &branch)) {
        return false;
      }
      if (i + 1 == alternation.size()) {
        result = branch;
      } else if (!Add({Op::kSplit, 0, branch, result}, &result)) {
        return false;
      }
    }
    *entry = result;
    return true;
  }

 private:
  bool Add(Instruction instruction, std::uint32_t* index) {
    if (program_.size() >= kMaxProgram) {
      return false;
    }
    program_.push_back(instruction);
    *index = static_cast<std::uint32_t>(program_.size() - 1);
    return true;
  }

  bool SequenceOf(const Sequence& sequence, std::uint32_t next,
                  std::uint32_t* entry) {
    std::uint32_t at = next;
    for (std::size_t i = sequence.size(); i-- > 0;) {
      if (!Repeated(sequence[i], at, &at)) {
        return false;
      }
    }
    *entry = at;
    return true;
  }

  bool Once(const Node& node, std::uint32_t next, std::uint32_t* entry) {
    switch (node.kind) {
      case Node::Kind::kStart:
        return Add({Op::kAssertStart, 0, next, 0}, entry);
      case Node::Kind::kEnd:
        return Add({Op::kAssertEnd, 0, next, 0}, entry);
      case Node::Kind::kClass:
        return Add({Op::kClass, node.class_index, next, 0}, entry);
      case Node::Kind::kGroup:
        return Alternative(node.group, next, entry);
    }
    return false;
  }

  bool Repeated(const Node& node, std::uint32_t next, std::uint32_t* entry) {
    std::uint32_t at = next;
    if (node.maximum == kUnbounded) {
      std::uint32_t loop = 0;
      if (!Add({Op::kSplit, 0, 0, next}, &loop)) {
        return false;
      }
      std::uint32_t body = 0;
      if (!Once(node, loop, &body)) {
        return false;
      }
      program_[loop].next = body;
      at = loop;
    } else {
      for (int k = node.minimum; k < node.maximum; ++k) {
        std::uint32_t body = 0;
        if (!Once(node, at, &body) || !Add({Op::kSplit, 0, body, next}, &at)) {
          return false;
        }
      }
    }
    for (int k = 0; k < node.minimum; ++k) {
      if (!Once(node, at, &at)) {
        return false;
      }
    }
    *entry = at;
    return true;
  }

  std::vector<Instruction>& program_;
};

bool InClass(const CharacterClass& cls, char32_t c) {
  const bool digit = c >= U'0' && c <= U'9';
  const bool word = digit || (c >= U'a' && c <= U'z') ||
                    (c >= U'A' && c <= U'Z') || c == U'_';
  bool found = false;
  for (const ClassMember& member : cls.members) {
    switch (member.escape) {
      case 'd':
        found = digit;
        break;
      case 'D':
        found = !digit;
        break;
      case 'w':
        found = word;
        break;
      case 'W':
        found = !word;
        break;
      default:
        found = static_cast<std::uint32_t>(c) >= member.low &&
                static_cast<std::uint32_t>(c) <= member.high;
    }
    if (found) {
      break;
    }
  }
  return found != cls.negated;
}

// The state of one search: the threads at the current and next position.
class SearchState {
 public:
  SearchState(const Pattern& pattern, std::u32string_view text)
      : pattern_(pattern), text_(text), marks_(pattern.program.size(), 0) {
    current_.reserve(pattern.program.size());
    next_.reserve(pattern.program.size());
    stack_.reserve(pattern.program.size());
  }

  bool Run() {
    ++generation_;
    if (Add(current_, pattern_.start, 0)) {
      return true;
    }
    for (std::size_t position = 0; position < text_.size(); ++position) {
      next_.clear();
      ++generation_;
      for (const std::uint32_t pc : current_) {
        const Instruction& instruction = pattern_.program[pc];
        if (InClass(pattern_.classes[instruction.argument], text_[position]) &&
            Add(next_, instruction.next, position + 1)) {
          return true;
        }
      }
      // A match may also start at the next position.
      if (Add(next_, pattern_.start, position + 1)) {
        return true;
      }
      std::swap(current_, next_);
    }
    return false;
  }

 private:
  // Adds the threads reachable from `pc` without consuming input at
  // `position` to `list`; returns true if one of them matches.
  bool Add(std::vector<std::uint32_t>& list, std::uint32_t pc,
           std::size_t position) {
    stack_.clear();
    stack_.push_back(pc);
    while (!stack_.empty()) {
      const std::uint32_t at = stack_.back();
      stack_.pop_back();
      if (marks_[at] == generation_) {
        continue;
      }
      marks_[at] = generation_;
      const Instruction& instruction = pattern_.program[at];
      switch (instruction.op) {
        case Op::kMatch:
          return true;
        case Op::kJump:
          stack_.push_back(instruction.next);
          break;
        case Op::kSplit:
          stack_.push_back(instruction.other);
          stack_.push_back(instruction.next);
          break;
        case Op::kAssertStart:
          if (position == 0) {
            stack_.push_back(instruction.next);
          }
          break;
        case Op::kAssertEnd:
          if (position == text_.size()) {
            stack_.push_back(instruction.next);
          }
          break;
        case Op::kClass:
          list.push_back(at);
          break;
      }
    }
    return false;
  }

  const Pattern& pattern_;
  std::u32string_view text_;
  std::vector<std::uint64_t> marks_;
  std::uint64_t generation_ = 0;
  std::vector<std::uint32_t> current_;
  std::vector<std::uint32_t> next_;
  std::vector<std::uint32_t> stack_;
};

}  // namespace

Result<bool> Pattern::Search(std::string_view text) const noexcept {
  try {
    const std::u32string decoded = Decode(text);
    SearchState search(*this, decoded);
    return search.Run();
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation,
                  "the pattern search cannot be allocated");
  }
}

Result<Pattern> CompilePattern(std::string_view pattern) noexcept {
  try {
    const std::u32string text = Decode(pattern);
    if (text.size() > kMaxPatternLength) {
      return Status(ErrorCode::kInvalidArgument,
                    "a pattern has at most 1000 characters");
    }
    Pattern compiled;
    Alternation tree;
    std::string refusal;
    Parser parser(text, compiled.classes);
    if (!parser.Parse(tree, refusal)) {
      return Status(ErrorCode::kInvalidArgument, refusal);
    }
    // The match instruction is the one more.
    if (SizeOf(tree) >= kMaxProgram) {
      return Status(ErrorCode::kInvalidArgument,
                    "the pattern's program would have more than 2^20 "
                    "instructions");
    }
    Prune(tree);
    compiled.program.reserve(SizeOf(tree) + 1);
    compiled.program.push_back({Op::kMatch, 0, 0, 0});
    Emitter emitter(compiled.program);
    if (!emitter.Alternative(tree, 0, &compiled.start)) {
      return Status(ErrorCode::kInvalidArgument,
                    "the pattern's program would have more than 2^20 "
                    "instructions");
    }
    return compiled;
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "the pattern cannot be allocated");
  }
}

}  // namespace imce::internal_foundation_records_pattern
