// SPDX-License-Identifier: Apache-2.0
// The validation profile of ADR 0005, following contracts/validator.py:
// schema checking (_check_schema and Registry.add), reference resolution
// (Registry._resolve and check_references), dispatch
// (Registry.validate_document) and validation (Registry._apply), each step
// in the same order and with the same outcome.
#include "imce/foundation/records/schema.h"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/records/value.h"
#include "pattern.h"
#include "value_internal.h"

namespace imce {
namespace internal_foundation_records_schema {

using internal_foundation_records_pattern::CompilePattern;
using internal_foundation_records_pattern::Pattern;
using internal_foundation_records_value::CodePointCount;
using internal_foundation_records_value::CompareNumbers;
using internal_foundation_records_value::IsUtf8;

/// The state of a SchemaRegistry.
struct Registry {
  // The schemas by $id.
  std::map<std::string, RecordValue, std::less<>> schemas;
  // For each $id, the JSON Pointers (escaped) of every checked schema
  // location, the only places a $ref may point to.
  std::map<std::string, std::set<std::string, std::less<>>, std::less<>>
      locations;
  // The compiled pattern of each `pattern` value, by its address.
  std::map<const RecordValue*, Pattern> patterns;
};

/// Makes an empty SchemaRegistry for MakeSchemaRegistry().
struct RegistryAccess {
  static SchemaRegistry Make() { return {}; }
  static void Reset(SchemaRegistry& registry, Registry* state) {
    registry.state_.reset(state);
  }
  static Registry& StateOf(SchemaRegistry& registry) {
    return *registry.state_;
  }
};

void RegistryDeleter::operator()(Registry* registry) const noexcept {
  // The deleter of the unique_ptr that owns the registry state.
  // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
  delete registry;
}

namespace {

constexpr std::string_view kAnnotations[] = {"$schema", "$id",   "$comment",
                                             "$defs",   "title", "description"};
constexpr std::string_view kSubschema[] = {
    "additionalProperties", "items", "contains", "not", "if", "then", "else"};
constexpr std::string_view kSubschemaLists[] = {"allOf", "anyOf", "oneOf"};
constexpr std::string_view kSubschemaMaps[] = {"properties", "$defs"};
constexpr std::string_view kAssertions[] = {"$ref",
                                            "type",
                                            "enum",
                                            "const",
                                            "required",
                                            "minItems",
                                            "maxItems",
                                            "uniqueItems",
                                            "minimum",
                                            "maximum",
                                            "exclusiveMinimum",
                                            "minLength",
                                            "pattern"};
constexpr std::string_view kTypes[] = {"null",   "boolean", "integer", "number",
                                       "string", "array",   "object"};

template <std::size_t N>
bool OneOf(const std::string_view (&set)[N], std::string_view name) {
  return std::ranges::any_of(
      set, [name](std::string_view item) { return item == name; });
}

bool IsKeyword(std::string_view name) {
  return OneOf(kAnnotations, name) || OneOf(kSubschema, name) ||
         OneOf(kSubschemaLists, name) || OneOf(kSubschemaMaps, name) ||
         OneOf(kAssertions, name);
}

// RFC 6901: "~" as "~0" and "/" as "~1".
std::string Escape(std::string_view token) {
  std::string out;
  out.reserve(token.size());
  for (const char c : token) {
    if (c == '~') {
      out += "~0";
    } else if (c == '/') {
      out += "~1";
    } else {
      out.push_back(c);
    }
  }
  return out;
}

Status Refuse(std::string_view where, std::string_view reason) {
  std::string message(where);
  message += ": ";
  message += reason;
  return Status(ErrorCode::kInvalidArgument, message);
}

bool IsNumber(const RecordValue& value) {
  return value.kind() == RecordKind::kNumber;
}

bool IsInteger(const RecordValue& value) {
  return IsNumber(value) && *value.IsInteger();
}

// Whether a number is >= 0: it has no minus sign, or its digits before
// the exponent are all zero (-0 is 0).
bool NonNegative(const RecordValue& number) {
  const std::string_view text = *number.AsNumberText();
  if (text.empty() || text.front() != '-') {
    return true;
  }
  const std::string_view mantissa = text.substr(0, text.find_first_of("eE"));
  return mantissa.find_first_of("123456789") == std::string_view::npos;
}

/// Checks one schema (_check_schema), collecting its locations, the
/// $ref values to resolve and its compiled patterns.
class Checker {
 public:
  Checker(Registry& registry, std::set<std::string, std::less<>>& locations,
          std::vector<const RecordValue*>& references)
      : registry_(registry), locations_(locations), references_(references) {}

  Status Check(const RecordValue& schema, const std::string& where, bool root,
               const std::string& path) {
    locations_.insert(path);
    if (schema.kind() == RecordKind::kBoolean) {
      return Status::Ok();
    }
    if (schema.kind() != RecordKind::kObject) {
      return Refuse(where, "a schema is an object or a boolean");
    }
    for (std::size_t i = 0; i < schema.size(); ++i) {
      const std::string_view keyword = *schema.KeyAt(i);
      const RecordValue& value = **schema.At(i);
      if (!IsKeyword(keyword)) {
        return Refuse(where, "unsupported keyword " + std::string(keyword));
      }
      const std::string at = where + "/" + Escape(keyword);
      const std::string here = path + "/" + Escape(keyword);
      Status status = Status::Ok();
      if (OneOf(kSubschema, keyword)) {
        status = Check(value, at, false, here);
      } else if (OneOf(kSubschemaLists, keyword)) {
        if (value.kind() != RecordKind::kArray || value.size() == 0) {
          return Refuse(at, "a non-empty list of schemas");
        }
        for (std::size_t k = 0; k < value.size() && status.ok(); ++k) {
          const std::string index = "/" + std::to_string(k);
          status = Check(**value.At(k), at + index, false, here + index);
        }
      } else if (OneOf(kSubschemaMaps, keyword)) {
        if (value.kind() != RecordKind::kObject) {
          return Refuse(at, "a map of schemas");
        }
        for (std::size_t k = 0; k < value.size() && status.ok(); ++k) {
          const std::string name = "/" + Escape(*value.KeyAt(k));
          status = Check(**value.At(k), at + name, false, here + name);
        }
      } else if (keyword == "type") {
        status = CheckType(value, at);
      } else if (keyword == "enum" && value.kind() != RecordKind::kArray) {
        return Refuse(at, "enum is a list");
      } else if (keyword == "required") {
        bool names = value.kind() == RecordKind::kArray;
        for (std::size_t k = 0; names && k < value.size(); ++k) {
          names = (*value.At(k))->kind() == RecordKind::kString;
        }
        if (!names) {
          return Refuse(at, "required is a list of names");
        }
      } else if (keyword == "minItems" || keyword == "maxItems" ||
                 keyword == "minLength") {
        if (!IsInteger(value) || !NonNegative(value)) {
          return Refuse(at, "a non-negative integer");
        }
      } else if (keyword == "minimum" || keyword == "maximum" ||
                 keyword == "exclusiveMinimum") {
        if (!IsNumber(value)) {
          return Refuse(at, "a number");
        }
      } else if (keyword == "uniqueItems") {
        if (value.kind() != RecordKind::kBoolean) {
          return Refuse(at, "a boolean");
        }
      } else if (keyword == "pattern") {
        status = CheckPattern(value, at);
      } else if (keyword == "$ref" || keyword == "$id" ||
                 keyword == "$schema") {
        if (value.kind() != RecordKind::kString) {
          return Refuse(at, "a string");
        }
      }
      if (!status.ok()) {
        return status;
      }
      if ((keyword == "$id" || keyword == "$schema") && !root) {
        return Refuse(at, "embedded schema resources are not supported");
      }
    }
    if (const Result<const RecordValue*> ref = schema.Find("$ref"); ref.ok()) {
      references_.push_back(*ref);
    }
    return Status::Ok();
  }

 private:
  static Status CheckType(const RecordValue& value, const std::string& at) {
    // A list of names, or one name; anything else is an unknown type.
    const auto known = [](const RecordValue& name) {
      return name.kind() == RecordKind::kString &&
             OneOf(kTypes, *name.AsString());
    };
    if (value.kind() == RecordKind::kArray) {
      bool ok = value.size() > 0;
      for (std::size_t k = 0; ok && k < value.size(); ++k) {
        ok = known(**value.At(k));
      }
      return ok ? Status::Ok() : Refuse(at, "unknown type");
    }
    return known(value) ? Status::Ok() : Refuse(at, "unknown type");
  }

  Status CheckPattern(const RecordValue& value, const std::string& at) {
    if (value.kind() != RecordKind::kString) {
      return Refuse(at, "a pattern is a string of at most 1000 characters");
    }
    Result<Pattern> pattern = CompilePattern(*value.AsString());
    if (!pattern.ok()) {
      if (pattern.status().code() == ErrorCode::kInvalidArgument) {
        return Refuse(at, pattern.status().message());
      }
      return pattern.status();
    }
    registry_.patterns.emplace(&value, std::move(*pattern));
    return Status::Ok();
  }

  Registry& registry_;
  std::set<std::string, std::less<>>& locations_;
  std::vector<const RecordValue*>& references_;
};

bool IsHex(char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
         (c >= 'A' && c <= 'F');
}

int HexValue(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  return c - 'A' + 10;
}

// RFC 3986 section 3.5: fragment = *( pchar / "/" / "?" ).
bool IsFragment(std::string_view fragment) {
  constexpr std::string_view kAllowed = "-._~!$&'()*+,;=:@/?";
  for (std::size_t i = 0; i < fragment.size(); ++i) {
    const char c = fragment[i];
    const bool alphanumeric = (c >= 'A' && c <= 'Z') ||
                              (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    if (alphanumeric || kAllowed.find(c) != std::string_view::npos) {
      continue;
    }
    if (c == '%' && i + 2 < fragment.size() && IsHex(fragment[i + 1]) &&
        IsHex(fragment[i + 2])) {
      i += 2;
      continue;
    }
    return false;
  }
  return true;
}

// The location a $ref names: the schema and the $id it is in.
struct Target {
  const RecordValue* schema = nullptr;
  std::string uri;
};

// Decodes the percent escapes of a fragment that IsFragment() accepted.
std::string PercentDecode(std::string_view fragment) {
  std::string decoded;
  for (std::size_t i = 0; i < fragment.size(); ++i) {
    if (fragment[i] == '%') {
      decoded.push_back(static_cast<char>((HexValue(fragment[i + 1]) * 16) +
                                          HexValue(fragment[i + 2])));
      i += 2;
    } else {
      decoded.push_back(fragment[i]);
    }
  }
  return decoded;
}

// True for a non-empty JSON Pointer whose every `~` is `~0` or `~1`.
bool IsWellFormedPointer(std::string_view pointer) {
  if (pointer.empty() || pointer[0] != '/') {
    return false;
  }
  for (std::size_t i = 0; i < pointer.size(); ++i) {
    if (pointer[i] == '~' &&
        (i + 1 >= pointer.size() ||
         (pointer[i + 1] != '0' && pointer[i + 1] != '1'))) {
      return false;
    }
  }
  return true;
}

// The unescaped tokens of a pointer that IsWellFormedPointer() accepted.
std::vector<std::string> PointerTokens(std::string_view pointer) {
  std::vector<std::string> tokens;
  std::string token;
  for (std::size_t i = 1; i <= pointer.size(); ++i) {
    if (i == pointer.size() || pointer[i] == '/') {
      tokens.push_back(token);
      token.clear();
    } else if (pointer[i] == '~') {
      token.push_back(pointer[i + 1] == '0' ? '~' : '/');
      ++i;
    } else {
      token.push_back(pointer[i]);
    }
  }
  return tokens;
}

// Registry._resolve.
Result<Target> Resolve(const Registry& registry, std::string_view ref,
                       std::string_view base) {
  const std::size_t hash = ref.find('#');
  std::string_view uri = ref.substr(0, hash);
  const std::string_view fragment = hash == std::string_view::npos
                                        ? std::string_view()
                                        : ref.substr(hash + 1);
  if (uri.empty()) {
    uri = base;
  }
  const auto found = registry.schemas.find(uri);
  if (found == registry.schemas.end()) {
    return Status(ErrorCode::kInvalidArgument,
                  "unresolvable $ref " + std::string(ref));
  }
  Target target{&found->second, found->first};
  if (fragment.empty()) {
    return target;
  }
  if (!IsFragment(fragment)) {
    return Status(
        ErrorCode::kInvalidArgument,
        "$ref fragment is not an RFC 3986 fragment: " + std::string(ref));
  }
  std::string pointer = PercentDecode(fragment);
  // The decoded bytes must be UTF-8, as Python's strict unquote() needs.
  if (!IsUtf8(pointer)) {
    return Status(ErrorCode::kInvalidArgument,
                  "malformed percent escape in $ref " + std::string(ref));
  }
  if (!IsWellFormedPointer(pointer)) {
    return Status(ErrorCode::kInvalidArgument,
                  "$ref fragment is not a JSON Pointer: " + std::string(ref));
  }
  // The tokens, unescaped, then escaped again to compare with the checked
  // locations (escaping is a bijection on well-formed tokens).
  const std::vector<std::string> tokens = PointerTokens(pointer);
  std::string path;
  for (const std::string& t : tokens) {
    path += "/" + Escape(t);
  }
  const auto locations = registry.locations.find(target.uri);
  if (locations == registry.locations.end() ||
      !locations->second.contains(path)) {
    return Status(ErrorCode::kInvalidArgument,
                  "$ref " + std::string(ref) +
                      " does not name a checked schema location");
  }
  const RecordValue* node = target.schema;
  for (const std::string& t : tokens) {
    if (node->kind() == RecordKind::kArray) {
      std::size_t index = 0;
      for (const char c : t) {
        index = (index * 10) + static_cast<std::size_t>(c - '0');
      }
      node = *node->At(index);
    } else {
      node = *node->Find(t);
    }
  }
  target.schema = node;
  return target;
}

/// Registry._apply: reports every violation of `schema` by `instance`.
class Validator {
 public:
  Validator(const Registry& registry, std::vector<RecordViolation>* out)
      : registry_(registry), out_(out) {}

  Status Apply(const RecordValue& instance, const RecordValue& schema,
               const std::string& base, const std::string& pointer) {
    if (depth_ >= kMaxSchemaNesting) {
      return Status(
          ErrorCode::kInvalidArgument,
          "validation nests more than kMaxSchemaNesting schema applications");
    }
    ++depth_;
    const Status status = ApplyHere(instance, schema, base, pointer);
    --depth_;
    return status;
  }

 private:
  void Fail(const std::string& pointer, std::string_view keyword,
            std::string_view message) {
    if (out_ != nullptr) {
      out_->emplace_back(pointer, std::string(keyword), std::string(message));
    }
    ++failures_;
  }

  // Whether `instance` is valid against `schema` (Registry._valid).
  Result<bool> Valid(const RecordValue& instance, const RecordValue& schema,
                     const std::string& base) {
    Validator probe(registry_, nullptr);
    probe.depth_ = depth_;
    const Status status = probe.Apply(instance, schema, base, "");
    if (!status.ok()) {
      return status;
    }
    return probe.failures_ == 0;
  }

  static bool HasType(const RecordValue& instance, std::string_view name) {
    const RecordKind kind = instance.kind();
    if (name == "null") {
      return kind == RecordKind::kNull;
    }
    if (name == "boolean") {
      return kind == RecordKind::kBoolean;
    }
    if (name == "number") {
      return kind == RecordKind::kNumber;
    }
    if (name == "integer") {
      return IsInteger(instance);
    }
    if (name == "string") {
      return kind == RecordKind::kString;
    }
    if (name == "array") {
      return kind == RecordKind::kArray;
    }
    return kind == RecordKind::kObject;
  }

  // -1, 0 or 1 as `count` is below, equal to or above the number `bound`.
  static Result<int> CompareCount(std::size_t count, const RecordValue& bound) {
    const Result<RecordValue> number = MakeRecordNumber(std::to_string(count));
    if (!number.ok()) {
      return number.status();
    }
    return CompareNumbers(*number, bound);
  }

  Status ApplyHere(const RecordValue& instance, const RecordValue& schema,
                   const std::string& base, const std::string& pointer) {
    if (schema.kind() == RecordKind::kBoolean) {
      if (!*schema.AsBool()) {
        Fail(pointer, "false", "no value is allowed here");
      }
      return Status::Ok();
    }
    const auto get = [&](std::string_view keyword) -> const RecordValue* {
      const Result<const RecordValue*> found = schema.Find(keyword);
      return found.ok() ? *found : nullptr;
    };
    if (const RecordValue* ref = get("$ref")) {
      const Result<Target> target = Resolve(registry_, *ref->AsString(), base);
      if (!target.ok()) {
        return target.status();
      }
      const Status status =
          Apply(instance, *target->schema, target->uri, pointer);
      if (!status.ok()) {
        return status;
      }
    }
    {
      const Status status = ApplyValue(instance, get, pointer);
      if (!status.ok()) {
        return status;
      }
    }
    if (instance.kind() == RecordKind::kArray) {
      const Status status = ApplyArray(instance, get, base, pointer);
      if (!status.ok()) {
        return status;
      }
    }
    if (instance.kind() == RecordKind::kObject) {
      const Status status = ApplyObject(instance, get, base, pointer);
      if (!status.ok()) {
        return status;
      }
    }
    return ApplyLogic(instance, get, base, pointer);
  }

  // The keywords on the value itself: type, enum, const, the number bounds,
  // minLength and pattern.
  template <typename Get>
  Status ApplyValue(const RecordValue& instance, const Get& get,
                    const std::string& pointer) {
    if (const RecordValue* type = get("type")) {
      bool any = false;
      if (type->kind() == RecordKind::kArray) {
        for (std::size_t k = 0; k < type->size() && !any; ++k) {
          any = HasType(instance, *(*type->At(k))->AsString());
        }
      } else {
        any = HasType(instance, *type->AsString());
      }
      if (!any) {
        Fail(pointer, "type", "the value has another type");
      }
    }
    if (const RecordValue* choices = get("enum")) {
      bool any = false;
      for (std::size_t k = 0; k < choices->size() && !any; ++k) {
        any = instance.Equals(**choices->At(k));
      }
      if (!any) {
        Fail(pointer, "enum", "the value is not one of the enumeration");
      }
    }
    if (const RecordValue* constant = get("const")) {
      if (!instance.Equals(*constant)) {
        Fail(pointer, "const", "the value is not the constant");
      }
    }
    if (IsNumber(instance)) {
      if (const RecordValue* bound = get("minimum");
          bound != nullptr && CompareNumbers(instance, *bound) < 0) {
        Fail(pointer, "minimum", "the number is below the minimum");
      }
      if (const RecordValue* bound = get("maximum");
          bound != nullptr && CompareNumbers(instance, *bound) > 0) {
        Fail(pointer, "maximum", "the number is above the maximum");
      }
      if (const RecordValue* bound = get("exclusiveMinimum");
          bound != nullptr && CompareNumbers(instance, *bound) <= 0) {
        Fail(pointer, "exclusiveMinimum",
             "the number is not above the exclusive minimum");
      }
    }
    if (instance.kind() == RecordKind::kString) {
      const std::string_view text = *instance.AsString();
      if (const RecordValue* bound = get("minLength")) {
        const Result<int> order = CompareCount(CodePointCount(text), *bound);
        if (!order.ok()) {
          return order.status();
        }
        if (*order < 0) {
          Fail(pointer, "minLength", "the string is too short");
        }
      }
      if (const RecordValue* pattern = get("pattern")) {
        const auto compiled = registry_.patterns.find(pattern);
        if (compiled == registry_.patterns.end()) {
          return Status(ErrorCode::kInternal, "a pattern was not compiled");
        }
        const Result<bool> found = compiled->second.Search(text);
        if (!found.ok()) {
          return found.status();
        }
        if (!*found) {
          Fail(pointer, "pattern", "the string does not match the pattern");
        }
      }
    }
    return Status::Ok();
  }

  // The keywords that apply subschemas to the same value: allOf, anyOf,
  // oneOf, not and if/then/else.
  template <typename Get>
  Status ApplyLogic(const RecordValue& instance, const Get& get,
                    const std::string& base, const std::string& pointer) {
    if (const RecordValue* all = get("allOf")) {
      for (std::size_t k = 0; k < all->size(); ++k) {
        const Status status = Apply(instance, **all->At(k), base, pointer);
        if (!status.ok()) {
          return status;
        }
      }
    }
    if (const RecordValue* any_of = get("anyOf")) {
      bool any = false;
      for (std::size_t k = 0; k < any_of->size() && !any; ++k) {
        const Result<bool> valid = Valid(instance, **any_of->At(k), base);
        if (!valid.ok()) {
          return valid.status();
        }
        any = *valid;
      }
      if (!any) {
        Fail(pointer, "anyOf", "no alternative matches");
      }
    }
    if (const RecordValue* one_of = get("oneOf")) {
      std::size_t matches = 0;
      for (std::size_t k = 0; k < one_of->size(); ++k) {
        const Result<bool> valid = Valid(instance, **one_of->At(k), base);
        if (!valid.ok()) {
          return valid.status();
        }
        matches += *valid ? 1U : 0U;
      }
      if (matches != 1) {
        Fail(pointer, "oneOf", "not exactly one alternative matches");
      }
    }
    if (const RecordValue* forbidden = get("not")) {
      const Result<bool> valid = Valid(instance, *forbidden, base);
      if (!valid.ok()) {
        return valid.status();
      }
      if (*valid) {
        Fail(pointer, "not", "the value matches a forbidden schema");
      }
    }
    if (const RecordValue* condition = get("if")) {
      const Result<bool> valid = Valid(instance, *condition, base);
      if (!valid.ok()) {
        return valid.status();
      }
      if (const RecordValue* branch = get(*valid ? "then" : "else")) {
        return Apply(instance, *branch, base, pointer);
      }
    }
    return Status::Ok();
  }

  template <typename Get>
  Status ApplyArray(const RecordValue& instance, const Get& get,
                    const std::string& base, const std::string& pointer) {
    if (const RecordValue* bound = get("minItems")) {
      const Result<int> order = CompareCount(instance.size(), *bound);
      if (!order.ok()) {
        return order.status();
      }
      if (*order < 0) {
        Fail(pointer, "minItems", "too few items");
      }
    }
    if (const RecordValue* bound = get("maxItems")) {
      const Result<int> order = CompareCount(instance.size(), *bound);
      if (!order.ok()) {
        return order.status();
      }
      if (*order > 0) {
        Fail(pointer, "maxItems", "too many items");
      }
    }
    if (const RecordValue* unique = get("uniqueItems");
        unique != nullptr && *unique->AsBool()) {
      bool repeated = false;
      for (std::size_t i = 0; i < instance.size() && !repeated; ++i) {
        for (std::size_t j = i + 1; j < instance.size() && !repeated; ++j) {
          repeated = (*instance.At(i))->Equals(**instance.At(j));
        }
      }
      if (repeated) {
        Fail(pointer, "uniqueItems", "items are not unique");
      }
    }
    if (const RecordValue* items = get("items")) {
      for (std::size_t i = 0; i < instance.size(); ++i) {
        const Status status = Apply(**instance.At(i), *items, base,
                                    pointer + "/" + std::to_string(i));
        if (!status.ok()) {
          return status;
        }
      }
    }
    if (const RecordValue* contains = get("contains")) {
      bool any = false;
      for (std::size_t i = 0; i < instance.size() && !any; ++i) {
        const Result<bool> valid = Valid(**instance.At(i), *contains, base);
        if (!valid.ok()) {
          return valid.status();
        }
        any = *valid;
      }
      if (!any) {
        Fail(pointer, "contains", "no item matches");
      }
    }
    return Status::Ok();
  }

  template <typename Get>
  Status ApplyObject(const RecordValue& instance, const Get& get,
                     const std::string& base, const std::string& pointer) {
    if (const RecordValue* required = get("required")) {
      for (std::size_t k = 0; k < required->size(); ++k) {
        const std::string_view name = *(*required->At(k))->AsString();
        if (!instance.Find(name).ok()) {
          Fail(pointer, "required", "missing " + std::string(name));
        }
      }
    }
    const RecordValue* properties = get("properties");
    const RecordValue* additional = get("additionalProperties");
    for (std::size_t k = 0; k < instance.size(); ++k) {
      const std::string_view name = *instance.KeyAt(k);
      const RecordValue& value = **instance.At(k);
      const std::string at = pointer + "/" + Escape(name);
      const Result<const RecordValue*> property =
          properties != nullptr ? properties->Find(name)
                                : Result<const RecordValue*>(Status(
                                      ErrorCode::kIndex, "no properties"));
      Status status = Status::Ok();
      if (property.ok()) {
        status = Apply(value, **property, base, at);
      } else if (additional != nullptr) {
        if (additional->kind() == RecordKind::kBoolean &&
            !*additional->AsBool()) {
          Fail(at, "additionalProperties",
               "field " + std::string(name) + " is not allowed");
        } else {
          status = Apply(value, *additional, base, at);
        }
      }
      if (!status.ok()) {
        return status;
      }
    }
    return Status::Ok();
  }

  const Registry& registry_;
  std::vector<RecordViolation>* out_;
  int depth_ = 0;
  std::size_t failures_ = 0;
};

Result<std::vector<RecordViolation>> RunValidation(const Registry& registry,
                                                   const RecordValue& instance,
                                                   std::string_view uri) {
  const Result<Target> target = Resolve(registry, uri, uri);
  if (!target.ok()) {
    return target.status();
  }
  std::vector<RecordViolation> violations;
  Validator validator(registry, &violations);
  const Status status =
      validator.Apply(instance, *target->schema, target->uri, "");
  if (!status.ok()) {
    return status;
  }
  return violations;
}

}  // namespace
}  // namespace internal_foundation_records_schema

using internal_foundation_records_schema::Registry;

SchemaRegistry::SchemaRegistry() noexcept = default;
SchemaRegistry::SchemaRegistry(SchemaRegistry&& other) noexcept = default;
SchemaRegistry& SchemaRegistry::operator=(SchemaRegistry&& other) noexcept =
    default;
SchemaRegistry::~SchemaRegistry() = default;

bool SchemaRegistry::Contains(std::string_view uri) const noexcept {
  return state_ != nullptr && state_->schemas.contains(uri);
}

Result<std::vector<RecordViolation>> SchemaRegistry::Validate(
    const RecordValue& instance, std::string_view uri) const noexcept {
  if (state_ == nullptr) {
    return Status(ErrorCode::kInvalidState, "the registry was moved from");
  }
  try {
    return internal_foundation_records_schema::RunValidation(*state_, instance,
                                                             uri);
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "the validation cannot be allocated");
  }
}

Result<std::vector<RecordViolation>> SchemaRegistry::ValidateDocument(
    const RecordValue& document) const noexcept {
  if (state_ == nullptr) {
    return Status(ErrorCode::kInvalidState, "the registry was moved from");
  }
  try {
    std::vector<RecordViolation> violations;
    if (document.kind() != RecordKind::kObject) {
      violations.emplace_back("", "type", "a contract document is an object");
      return violations;
    }
    const Result<const RecordValue*> contract = document.Find("contract");
    const Result<const RecordValue*> version = document.Find("version");
    bool known = contract.ok() && (*contract)->kind() == RecordKind::kString;
    std::string prefix;
    if (known) {
      prefix =
          "urn:imce:contract:" + std::string(*(*contract)->AsString()) + ":";
      known = false;
      for (const auto& [uri, schema] : state_->schemas) {
        known = known || uri.starts_with(prefix);
      }
    }
    if (!known) {
      violations.emplace_back("/contract", "contract", "unknown contract");
      return violations;
    }
    if (!version.ok() || (*version)->kind() != RecordKind::kString ||
        !state_->schemas.contains(prefix +
                                  std::string(*(*version)->AsString()))) {
      violations.emplace_back("/version", "version",
                              "unsupported version of the contract");
      return violations;
    }
    return internal_foundation_records_schema::RunValidation(
        *state_, document, prefix + std::string(*(*version)->AsString()));
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "the validation cannot be allocated");
  }
}

Result<SchemaRegistry> MakeSchemaRegistry(
    std::vector<RecordValue>&& schemas) noexcept {
  try {
    SchemaRegistry result =
        internal_foundation_records_schema::RegistryAccess::Make();
    internal_foundation_records_schema::RegistryAccess::Reset(
        result,
        // Owned at once by the registry's unique_ptr (Reset).
        // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
        new Registry());
    Registry& registry =
        internal_foundation_records_schema::RegistryAccess::StateOf(result);
    std::vector<std::pair<std::string, const RecordValue*>> references;
    for (RecordValue& schema : schemas) {
      const Result<const RecordValue*> dialect = schema.Find("$schema");
      if (schema.kind() != RecordKind::kObject || !dialect.ok() ||
          (*dialect)->kind() != RecordKind::kString ||
          *(*dialect)->AsString() != kSchemaDialect) {
        return Status(ErrorCode::kInvalidArgument,
                      "a schema declares $schema "
                      "https://json-schema.org/draft/2020-12/schema");
      }
      const Result<const RecordValue*> id = schema.Find("$id");
      if (!id.ok() || (*id)->kind() != RecordKind::kString ||
          (*id)->AsString()->find('#') != std::string_view::npos ||
          registry.schemas.contains(*(*id)->AsString())) {
        return Status(ErrorCode::kInvalidArgument,
                      "missing, fragment or duplicate $id");
      }
      const std::string uri(*(*id)->AsString());
      auto [entry, inserted] = registry.schemas.emplace(uri, std::move(schema));
      std::set<std::string, std::less<>>& locations = registry.locations[uri];
      std::vector<const RecordValue*> found;
      internal_foundation_records_schema::Checker checker(registry, locations,
                                                          found);
      const Status status = checker.Check(entry->second, uri, true, "");
      if (!status.ok()) {
        return status;
      }
      for (const RecordValue* ref : found) {
        references.emplace_back(uri, ref);
      }
    }
    // Registry.check_references: every $ref, used or not, once all the
    // schemas are registered.
    for (const auto& [uri, ref] : references) {
      const Result<internal_foundation_records_schema::Target> target =
          internal_foundation_records_schema::Resolve(registry,
                                                      *ref->AsString(), uri);
      if (!target.ok()) {
        return target.status();
      }
    }
    return result;
  } catch (const std::exception&) {
    return Status(ErrorCode::kAllocation, "the registry cannot be allocated");
  }
}

}  // namespace imce
