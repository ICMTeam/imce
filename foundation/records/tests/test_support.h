// SPDX-License-Identifier: Apache-2.0
// Helpers of the foundation.records tests: repository files, violations
// written as the reference cases write them, and the JSON Patch subset of
// the contract fixtures (add, remove, replace), applied by rebuilding the
// value, since only the outermost RecordValue can be changed.
#ifndef IMCE_FOUNDATION_RECORDS_TESTS_TEST_SUPPORT_H_
#define IMCE_FOUNDATION_RECORDS_TESTS_TEST_SUPPORT_H_

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/records/schema.h"
#include "imce/foundation/records/value.h"

namespace imce::records_test {

inline constexpr std::size_t kMaxFile = std::size_t{1} << 22U;

// The text of a repository file.
inline Result<std::string> RepositoryFile(std::string_view relative) {
  return ReadTextFile(
      std::string(IMCE_RECORDS_SOURCE_DIR) + "/" + std::string(relative),
      kMaxFile);
}

// Violations as lines "<pointer>\t<keyword>\n", sorted by (pointer,
// keyword) as the reference sorts them.
inline std::string ViolationsText(const std::vector<RecordViolation>& found) {
  std::vector<std::pair<std::string, std::string>> pairs;
  pairs.reserve(found.size());
  for (const RecordViolation& violation : found) {
    pairs.emplace_back(violation.pointer, violation.keyword);
  }
  std::sort(pairs.begin(), pairs.end());
  std::string text;
  for (const auto& [pointer, keyword] : pairs) {
    text.append(pointer).append("\t").append(keyword).append("\n");
  }
  return text;
}

// The tokens of a JSON Pointer (RFC 6901), unescaped.
inline std::vector<std::string> PointerTokens(std::string_view pointer) {
  std::vector<std::string> tokens;
  std::string token;
  for (std::size_t i = 1; i <= pointer.size(); ++i) {
    if (i == pointer.size() || pointer[i] == '/') {
      tokens.push_back(token);
      token.clear();
    } else if (pointer[i] == '~' && i + 1 < pointer.size()) {
      token.push_back(pointer[i + 1] == '0' ? '~' : '/');
      ++i;
    } else {
      token.push_back(pointer[i]);
    }
  }
  return tokens;
}

// A copy of `node` with one operation applied at `tokens` below it.
inline Result<RecordValue> Rebuild(const RecordValue& node,
                                   const std::vector<std::string>& tokens,
                                   std::size_t depth, std::string_view op,
                                   const RecordValue* value) {
  const std::string& token = tokens[depth];
  const bool last = depth + 1 == tokens.size();
  if (node.kind() == RecordKind::kArray) {
    Result<RecordValue> out = MakeRecordArray();
    if (!out.ok()) {
      return out.status();
    }
    const std::size_t index = token == "-" ? node.size() : std::stoul(token);
    for (std::size_t i = 0; i <= node.size(); ++i) {
      if (last && i == index && op == "add") {
        Result<RecordValue> added = CloneRecordValue(*value);
        if (!added.ok() || !out->Append(std::move(*added)).ok()) {
          return Status(ErrorCode::kInternal, "add");
        }
      }
      if (i == node.size()) {
        break;
      }
      Result<RecordValue> item = Status(ErrorCode::kInternal, "unset");
      if (i == index && last && op == "remove") {
        continue;
      }
      if (i == index && last && op == "replace") {
        item = CloneRecordValue(*value);
      } else if (i == index && !last) {
        item = Rebuild(**node.At(i), tokens, depth + 1, op, value);
      } else {
        item = CloneRecordValue(**node.At(i));
      }
      if (!item.ok() || !out->Append(std::move(*item)).ok()) {
        return Status(ErrorCode::kInternal, "item");
      }
    }
    return out;
  }
  Result<RecordValue> out = MakeRecordObject();
  if (!out.ok()) {
    return out.status();
  }
  bool found = false;
  for (std::size_t i = 0; i < node.size(); ++i) {
    const std::string_view key = *node.KeyAt(i);
    Result<RecordValue> item = Status(ErrorCode::kInternal, "unset");
    if (key == token) {
      found = true;
      if (last && op == "remove") {
        continue;
      }
      item = last ? CloneRecordValue(*value)
                  : Rebuild(**node.At(i), tokens, depth + 1, op, value);
    } else {
      item = CloneRecordValue(**node.At(i));
    }
    if (!item.ok() || !out->Set(key, std::move(*item)).ok()) {
      return Status(ErrorCode::kInternal, "member");
    }
  }
  if (!found && last && op == "add") {
    Result<RecordValue> added = CloneRecordValue(*value);
    if (!added.ok() || !out->Set(token, std::move(*added)).ok()) {
      return Status(ErrorCode::kInternal, "add");
    }
  }
  return out;
}

// `document` with the operations of `patch` (a JSON array of operations)
// applied.
inline Result<RecordValue> ApplyPatch(const RecordValue& document,
                                      std::string_view patch) {
  const Result<RecordValue> ops = ReadRecordText(patch);
  if (!ops.ok()) {
    return ops.status();
  }
  Result<RecordValue> current = CloneRecordValue(document);
  for (std::size_t k = 0; k < ops->size() && current.ok(); ++k) {
    const RecordValue& op = **ops->At(k);
    const std::string_view name = *(*op.Find("op"))->AsString();
    const std::vector<std::string> tokens =
        PointerTokens(*(*op.Find("path"))->AsString());
    const Result<const RecordValue*> value = op.Find("value");
    current = Rebuild(*current, tokens, 0, name, value.ok() ? *value : nullptr);
  }
  return current;
}

}  // namespace imce::records_test

#endif  // IMCE_FOUNDATION_RECORDS_TESTS_TEST_SUPPORT_H_
