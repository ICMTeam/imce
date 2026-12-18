// SPDX-License-Identifier: Apache-2.0
// engine.catalog: method card loading and the applicability filter (see
// imce/engine/catalog/catalog.h).
#include "imce/engine/catalog/catalog.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/file.h"
#include "imce/foundation/records/contracts.h"
#include "imce/foundation/records/schema.h"
#include "imce/foundation/records/value.h"

namespace imce {
namespace internal_engine_catalog {
namespace {

std::string Describe(const RecordViolation& violation) {
  return (violation.pointer.empty() ? std::string("/") : violation.pointer) +
         ": " + violation.keyword + ": " + violation.message;
}

Status OutOfMemory() {
  return Status(ErrorCode::kAllocation, "engine.catalog: out of memory");
}

std::string At(std::string_view prefix, std::size_t index) {
  return std::string(prefix) + "/" + std::to_string(index);
}

// A JSON number token as sign, significant digits and the decimal
// exponent of the first digit: the value is 0.d1d2... * 10^point.
struct Decimal {
  bool negative = false;
  std::string digits;  // No leading or trailing zero; empty for zero.
  std::int64_t point = 0;
};

// Splits a number token of the JSON grammar (RFC 8259), which
// ReadRecordText() has checked, or the scientific text std::to_chars()
// writes, exactly. The exponent of a record number
// has at most kMaxRecordExponent in magnitude.
Decimal ParseDecimal(std::string_view text) {
  Decimal out;
  std::size_t i = 0;
  if (i < text.size() && text[i] == '-') {
    out.negative = true;
    ++i;
  }
  std::string all;
  std::int64_t integer_digits = 0;
  bool fraction = false;
  for (; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '.') {
      fraction = true;
    } else if (c >= '0' && c <= '9') {
      all.push_back(c);
      integer_digits += fraction ? 0 : 1;
    } else {
      break;  // The exponent.
    }
  }
  std::int64_t exponent = 0;
  if (i < text.size()) {
    ++i;  // 'e' or 'E'.
    bool minus = false;
    if (i < text.size() && (text[i] == '+' || text[i] == '-')) {
      minus = text[i] == '-';
      ++i;
    }
    for (; i < text.size(); ++i) {
      exponent = std::min<std::int64_t>((exponent * 10) + (text[i] - '0'),
                                        std::int64_t{1} << 40U);
    }
    exponent = minus ? -exponent : exponent;
  }
  const std::size_t first = all.find_first_not_of('0');
  if (first == std::string::npos) {
    out.negative = false;  // -0 is 0.
    return out;
  }
  const std::size_t last = all.find_last_not_of('0');
  out.digits = all.substr(first, last - first + 1);
  out.point = integer_digits - static_cast<std::int64_t>(first) + exponent;
  return out;
}

// The order of two magnitudes: -1, 0 or 1.
int CompareMagnitude(const Decimal& a, const Decimal& b) {
  if (a.digits.empty() || b.digits.empty()) {
    return (a.digits.empty() ? 0 : 1) - (b.digits.empty() ? 0 : 1);
  }
  if (a.point != b.point) {
    return a.point < b.point ? -1 : 1;
  }
  const int order = a.digits.compare(b.digits);
  if (order == 0) {
    return 0;
  }
  return order < 0 ? -1 : 1;
}

// The sign of a number: -1, 0 or 1.
int Sign(const Decimal& value) {
  if (value.digits.empty()) {
    return 0;
  }
  return value.negative ? -1 : 1;
}

// The exact order of two numbers by their mathematical values (ADR 0005:
// a reader decides from the number's text where a double would change the
// decision): -1, 0 or 1. The same as in engine.request, which this module
// does not depend on (docs/architecture/modules.csv).
int CompareExact(std::string_view a_text, std::string_view b_text) {
  const Decimal a = ParseDecimal(a_text);
  const Decimal b = ParseDecimal(b_text);
  const int sign_a = Sign(a);
  const int sign_b = Sign(b);
  if (sign_a != sign_b) {
    return sign_a < sign_b ? -1 : 1;
  }
  const int magnitude = CompareMagnitude(a, b);
  return sign_a < 0 ? -magnitude : magnitude;
}

// The exact decimal text of a finite double: every double is a dyadic
// rational with at most 767 significant decimal digits, so std::to_chars()
// with 800 digits after the point writes it exactly.
std::string ExactText(double value) {
  std::array<char, 832> buffer{};
  const std::to_chars_result written =
      std::to_chars(buffer.data(), buffer.data() + buffer.size(), value,
                    std::chars_format::scientific, 800);
  return {buffer.data(), written.ptr};
}

// Reads the fields of a schema-valid method card and collects the semantic
// violations. A field the schema guarantees but that is missing or of
// another kind marks the reader broken: a defect of the build.
class Reader {
 public:
  explicit Reader(std::vector<RecordViolation>& found) : found_(found) {}

  [[nodiscard]] bool broken() const { return broken_; }

  void Add(std::string pointer, std::string_view keyword,
           std::string_view message) {
    found_.emplace_back(std::move(pointer), std::string(keyword),
                        std::string(message));
  }

  const RecordValue& Child(const RecordValue& object, std::string_view key) {
    const Result<const RecordValue*> found = object.Find(key);
    if (!found.ok()) {
      broken_ = true;
      return null_;
    }
    return **found;
  }

  const RecordValue& Element(const RecordValue& array, std::size_t index) {
    const Result<const RecordValue*> found = array.At(index);
    if (!found.ok()) {
      broken_ = true;
      return null_;
    }
    return **found;
  }

  std::string Text(const RecordValue& value) {
    const Result<std::string_view> text = value.AsString();
    if (!text.ok()) {
      broken_ = true;
      return {};
    }
    return std::string(*text);
  }

  std::vector<std::string> Texts(const RecordValue& array) {
    std::vector<std::string> out;
    out.reserve(array.size());
    for (std::size_t i = 0; i < array.size(); ++i) {
      out.push_back(Text(Element(array, i)));
    }
    return out;
  }

  double Real(const RecordValue& value, const std::string& pointer) {
    const Result<double> number = value.AsDouble();
    if (number.ok()) {
      return *number;
    }
    if (number.status().code() == ErrorCode::kOverflow) {
      Add(pointer, "representable",
          "the number is not a finite double other than zero");
    } else {
      broken_ = true;
    }
    return 0.0;
  }

  std::uint64_t Count(const RecordValue& value, const std::string& pointer) {
    const Result<std::uint64_t> count = value.AsUint64();
    if (count.ok()) {
      return *count;
    }
    if (count.status().code() == ErrorCode::kOverflow) {
      Add(pointer, "representable", "the integer is above 2^64 - 1");
    } else {
      broken_ = true;
    }
    return 0;
  }

 private:
  std::vector<RecordViolation>& found_;
  bool broken_ = false;
  RecordValue null_;
};

PredicateRelation RelationOf(std::string_view name) {
  if (name == "lt") {
    return PredicateRelation::kLt;
  }
  if (name == "le") {
    return PredicateRelation::kLe;
  }
  if (name == "ge") {
    return PredicateRelation::kGe;
  }
  return PredicateRelation::kGt;
}

CardEstimator ReadEstimator(Reader& reader, const RecordValue& json,
                            const std::string& pointer) {
  CardEstimator estimator;
  estimator.id = reader.Text(reader.Child(json, "id"));
  estimator.evidence_class = reader.Text(reader.Child(json, "evidence_class"));
  estimator.safety_factor = reader.Real(reader.Child(json, "safety_factor"),
                                        pointer + "/safety_factor");
  const RecordValue& conditions = reader.Child(json, "applicability");
  for (std::size_t j = 0; j < conditions.size(); ++j) {
    const std::string at = At(pointer + "/applicability", j);
    const RecordValue& condition = reader.Element(conditions, j);
    CardPredicate predicate;
    predicate.id = reader.Text(reader.Child(condition, "id"));
    for (const CardPredicate& earlier : estimator.applicability) {
      if (earlier.id == predicate.id) {
        reader.Add(at + "/id", "unique",
                   "an earlier condition of the predicate has the same id");
        break;
      }
    }
    predicate.quantity =
        reader.Text(reader.Child(condition, "quantity")) == "steps"
            ? PredicateQuantity::kSteps
            : PredicateQuantity::kStepOverScale;
    predicate.relation =
        RelationOf(reader.Text(reader.Child(condition, "relation")));
    const RecordValue& value = reader.Child(condition, "value");
    predicate.value = reader.Real(value, at + "/value");
    const Result<std::string_view> text = value.AsNumberText();
    if (text.ok() && std::isfinite(predicate.value)) {
      predicate.rounding = static_cast<std::int8_t>(
          CompareExact(*text, ExactText(predicate.value)));
    }
    estimator.applicability.push_back(std::move(predicate));
  }
  return estimator;
}

// The fields of a schema-valid card other than its estimators.
MethodCard ReadFields(Reader& reader, const RecordValue& document) {
  MethodCard card;
  card.version = reader.Text(reader.Child(document, "version"));
  card.id = reader.Text(reader.Child(document, "id"));
  card.name = reader.Text(reader.Child(document, "name"));
  card.models = reader.Texts(reader.Child(document, "models"));
  card.implicit = reader.Text(reader.Child(document, "scheme")) == "implicit";
  card.order = reader.Count(reader.Child(document, "order"), "/order");
  const RecordValue& stability = reader.Child(document, "stability");
  if (reader.Text(reader.Child(stability, "kind")) == "conditional") {
    card.max_step_over_scale =
        reader.Real(reader.Child(stability, "max_step_over_scale"),
                    "/stability/max_step_over_scale");
  }
  const Result<const RecordValue*> control = document.Find("step_control");
  if (control.ok()) {
    const std::uint64_t embedded =
        reader.Count(reader.Child(**control, "embedded_order"),
                     "/step_control/embedded_order");
    card.embedded_order = embedded;
    if (embedded == card.order && embedded != 0) {
      reader.Add("/step_control/embedded_order", "differs_from_order",
                 "an embedded difference needs an order other than the "
                 "method's");
    }
  }
  const RecordValue& work = reader.Child(document, "work_per_step");
  card.work_per_step.rhs_evaluations = reader.Count(
      reader.Child(work, "rhs_evaluations"), "/work_per_step/rhs_evaluations");
  card.work_per_step.jacobian_evaluations =
      reader.Count(reader.Child(work, "jacobian_evaluations"),
                   "/work_per_step/jacobian_evaluations");
  card.work_per_step.nonlinear_solves =
      reader.Count(reader.Child(work, "nonlinear_solves"),
                   "/work_per_step/nonlinear_solves");
  return card;
}

// The fields of a schema-valid card.
MethodCard ReadCard(Reader& reader, const RecordValue& document) {
  MethodCard card = ReadFields(reader, document);
  const RecordValue& estimators = reader.Child(document, "estimators");
  for (std::size_t k = 0; k < estimators.size(); ++k) {
    const std::string pointer = At("/estimators", k);
    CardEstimator estimator =
        ReadEstimator(reader, reader.Element(estimators, k), pointer);
    for (const CardEstimator& earlier : card.estimators) {
      if (earlier.id == estimator.id) {
        reader.Add(pointer + "/id", "unique",
                   "an earlier estimator of the card has the same id");
        break;
      }
    }
    card.estimators.push_back(std::move(estimator));
  }
  card.devices = reader.Texts(reader.Child(document, "devices"));
  return card;
}

Result<MethodCard> Normalise(const RecordValue& document,
                             std::vector<RecordViolation>& found) {
  const Result<const SchemaRegistry*> registry = ContractSchemas();
  if (!registry.ok()) {
    return registry.status();
  }
  Result<std::vector<RecordViolation>> schema =
      (*registry)->ValidateDocument(document);
  if (!schema.ok()) {
    return schema.status();
  }
  if (!schema->empty()) {
    found = std::move(*schema);
    const RecordViolation& first = found.front();
    const ErrorCode code =
        first.keyword == "version" && first.pointer == "/version"
            ? ErrorCode::kVersion
            : ErrorCode::kInvalidArgument;
    return Status(code, Describe(first));
  }
  Reader reader(found);
  const std::string contract = reader.Text(reader.Child(document, "contract"));
  if (!reader.broken() && contract != ContractName(ContractKind::kMethodCard)) {
    reader.Add("/contract", "const",
               "the document is a " + contract + ", not a method card");
    return Status(ErrorCode::kInvalidArgument, Describe(found.front()));
  }
  MethodCard card = ReadCard(reader, document);
  if (reader.broken()) {
    found.clear();
    return Status(ErrorCode::kInternal,
                  "a schema-valid method card lacks a field its schema "
                  "requires");
  }
  if (!found.empty()) {
    return Status(ErrorCode::kInvalidArgument, Describe(found.front()));
  }
  return card;
}

// Whether an estimator of this class can establish a target (R8, R9).
bool EstablishesTargets(std::string_view evidence_class) {
  return evidence_class == "Posterior estimate" ||
         evidence_class == "Certified bound";
}

bool Usable(double value) { return std::isfinite(value) && value > 0.0; }

// The smallest n in [lo, hi] at which `holds` is true, for `holds` false
// below some n and true from it on; nothing if it is false at hi.
template <typename Holds>
std::optional<std::uint64_t> FirstTrue(std::uint64_t lo, std::uint64_t hi,
                                       const Holds& holds) {
  if (!holds(hi)) {
    return std::nullopt;
  }
  while (lo < hi) {
    const std::uint64_t mid = lo + ((hi - lo) / 2);
    if (holds(mid)) {
      hi = mid;
    } else {
      lo = mid + 1;
    }
  }
  return lo;
}

// The largest n in [lo, hi] at which `holds` is true, for `holds` true up
// to some n and false after it; nothing if it is false at lo.
template <typename Holds>
std::optional<std::uint64_t> LastTrue(std::uint64_t lo, std::uint64_t hi,
                                      const Holds& holds) {
  if (!holds(lo)) {
    return std::nullopt;
  }
  while (lo < hi) {
    const std::uint64_t mid = lo + ((hi - lo + 1) / 2);
    if (holds(mid)) {
      lo = mid;
    } else {
      hi = mid - 1;
    }
  }
  return lo;
}

std::optional<std::uint64_t> FirstSteps(const CardEstimator& estimator,
                                        double length, double epsilon) {
  // Each condition holds on an interval of n: a condition on n directly,
  // or on the step over the scale, which does not increase with n. So the
  // set where `<` or `<=` holds is an initial segment for steps and a
  // final segment for the step over the scale, and the reverse for `>=`
  // and `>`. The intersection is [lo, hi].
  std::uint64_t lo = 1;
  std::uint64_t hi = kMaxUniformSteps;
  for (const CardPredicate& predicate : estimator.applicability) {
    const auto holds = [&](std::uint64_t n) {
      return PredicateHolds(predicate, n, StepOverScale(length, epsilon, n));
    };
    const bool below = predicate.relation == PredicateRelation::kLt ||
                       predicate.relation == PredicateRelation::kLe;
    const bool final_segment =
        (predicate.quantity == PredicateQuantity::kStepOverScale) == below;
    if (final_segment) {
      const std::optional<std::uint64_t> first =
          FirstTrue(1, kMaxUniformSteps, holds);
      if (!first) {
        return std::nullopt;
      }
      lo = std::max(lo, *first);
    } else {
      const std::optional<std::uint64_t> last =
          LastTrue(1, kMaxUniformSteps, holds);
      if (!last) {
        return std::nullopt;
      }
      hi = std::min(hi, *last);
    }
  }
  if (lo > hi) {
    return std::nullopt;
  }
  for (const CardPredicate& predicate : estimator.applicability) {
    if (!PredicateHolds(predicate, lo, StepOverScale(length, epsilon, lo))) {
      return std::nullopt;  // Not reached for the monotone conditions.
    }
  }
  return lo;
}

std::string Join(const std::vector<std::string>& names) {
  std::string out;
  for (const std::string& name : names) {
    out += out.empty() ? "" : ", ";
    out += name;
  }
  return out;
}

CardDecision Decide(const MethodCard& card, const CardQuery& query) {
  CardDecision decision;
  decision.card = card.id;
  if (std::find(card.models.begin(), card.models.end(), query.model) ==
      card.models.end()) {
    decision.reason = CardFilterReason::kModel;
    decision.explanation = "the card applies to the models " +
                           Join(card.models) + ", not to " +
                           std::string(query.model);
    return decision;
  }
  const bool device = std::any_of(
      card.devices.begin(), card.devices.end(), [&](const std::string& name) {
        return std::find(query.devices.begin(), query.devices.end(), name) !=
               query.devices.end();
      });
  if (!device) {
    decision.reason = CardFilterReason::kDevice;
    decision.explanation = "the card runs on " + Join(card.devices) +
                           ", none of which the budget allows";
    return decision;
  }
  bool any_class = false;
  std::vector<std::string> failed;
  for (const CardEstimator& estimator : card.estimators) {
    if (!EstablishesTargets(estimator.evidence_class)) {
      continue;
    }
    any_class = true;
    const std::optional<std::uint64_t> steps =
        FirstSteps(estimator, query.interval_length, query.epsilon);
    if (steps) {
      decision.first_applicable_steps =
          decision.first_applicable_steps
              ? std::min(*decision.first_applicable_steps, *steps)
              : *steps;
      continue;
    }
    std::vector<std::string> conditions;
    conditions.reserve(estimator.applicability.size());
    for (const CardPredicate& predicate : estimator.applicability) {
      conditions.push_back(predicate.id);
    }
    failed.push_back(estimator.id + " (" + Join(conditions) + ")");
  }
  if (!any_class) {
    decision.reason = CardFilterReason::kNoTargetEvidence;
    decision.explanation =
        "no estimator of the card is a posterior estimate or a certified "
        "bound, so none can establish a target";
    return decision;
  }
  if (!decision.first_applicable_steps) {
    decision.reason = CardFilterReason::kNoApplicableEstimator;
    decision.explanation =
        "no applicability predicate holds together for any uniform number "
        "of steps from 1 to 2^53 on this interval and scale: " +
        Join(failed);
  }
  return decision;
}

// The regular `.json` files directly in a directory, in increasing byte
// order of their names.
Result<std::vector<std::filesystem::path>> ListCardFiles(
    const std::filesystem::path& directory,
    std::vector<CatalogViolation>& found) {
  std::error_code error;
  std::filesystem::directory_iterator it(directory, error);
  if (error) {
    return Status(ErrorCode::kIo,
                  "the catalog directory cannot be read: " + error.message());
  }
  std::vector<std::filesystem::path> files;
  for (; it != std::filesystem::directory_iterator(); it.increment(error)) {
    const std::filesystem::directory_entry& entry = *it;
    if (entry.path().extension() == ".json") {
      std::error_code kind;
      const bool regular = entry.is_regular_file(kind);
      if (kind) {
        const std::string name = entry.path().filename().string();
        found.push_back({name, RecordViolation(std::string(), "readable",
                                               "its type cannot be read: " +
                                                   kind.message())});
        return Status(ErrorCode::kIo,
                      name + ": its type cannot be read: " + kind.message());
      }
      if (regular) {
        files.push_back(entry.path());
      }
    }
    if (error) {
      break;
    }
  }
  if (error) {
    return Status(ErrorCode::kIo,
                  "the catalog directory cannot be read: " + error.message());
  }
  std::sort(files.begin(), files.end(),
            [](const std::filesystem::path& a, const std::filesystem::path& b) {
              return a.filename().string() < b.filename().string();
            });
  return files;
}

Result<std::vector<MethodCard>> Load(const std::filesystem::path& directory,
                                     std::vector<CatalogViolation>& found) {
  Result<std::vector<std::filesystem::path>> listed =
      ListCardFiles(directory, found);
  if (!listed.ok()) {
    return listed.status();
  }
  const std::vector<std::filesystem::path>& files = *listed;
  if (files.empty()) {
    found.push_back(
        {std::string(), RecordViolation(std::string(), "nonempty",
                                        "the directory holds no card file")});
    return Status(ErrorCode::kInvalidArgument,
                  "the catalog directory holds no card file");
  }
  std::vector<MethodCard> cards;
  bool io = false;
  bool other = false;
  for (const std::filesystem::path& file : files) {
    const std::string name = file.filename().string();
    const Result<std::string> text = ReadTextFile(file, kMaxMethodCardBytes);
    if (!text.ok()) {
      if (text.status().code() == ErrorCode::kAllocation) {
        return text.status();
      }
      io = true;
      found.push_back(
          {name, RecordViolation(std::string(), "readable",
                                 std::string(text.status().message()))});
      continue;
    }
    std::vector<RecordViolation> violations;
    Result<MethodCard> card = ReadMethodCard(*text, &violations);
    if (!card.ok()) {
      if (card.status().code() == ErrorCode::kAllocation ||
          card.status().code() == ErrorCode::kInternal) {
        return card.status();
      }
      other = other || card.status().code() != ErrorCode::kVersion;
      for (RecordViolation& violation : violations) {
        found.push_back({name, std::move(violation)});
      }
      continue;
    }
    const bool repeated = std::any_of(
        cards.begin(), cards.end(),
        [&](const MethodCard& earlier) { return earlier.id == card->id; });
    if (repeated) {
      other = true;
      found.push_back({name, RecordViolation("/id", "unique",
                                             "an earlier card file has the "
                                             "same id")});
      continue;
    }
    cards.push_back(std::move(card).value());
  }
  if (!found.empty()) {
    const CatalogViolation& first = found.front();
    ErrorCode code = ErrorCode::kVersion;
    if (io) {
      code = ErrorCode::kIo;
    } else if (other) {
      code = ErrorCode::kInvalidArgument;
    }
    return Status(code, first.file + ": " + Describe(first.violation));
  }
  std::sort(
      cards.begin(), cards.end(),
      [](const MethodCard& a, const MethodCard& b) { return a.id < b.id; });
  return cards;
}

}  // namespace
}  // namespace internal_engine_catalog

Result<MethodCard> NormaliseMethodCard(
    const RecordValue& document,
    std::vector<RecordViolation>* violations) noexcept {
  try {
    std::vector<RecordViolation> found;
    Result<MethodCard> card =
        internal_engine_catalog::Normalise(document, found);
    if (violations != nullptr) {
      *violations = std::move(found);
    }
    return card;
  } catch (const std::bad_alloc&) {
    if (violations != nullptr) {
      violations->clear();
    }
    return internal_engine_catalog::OutOfMemory();
  }
}

Result<MethodCard> ReadMethodCard(
    std::string_view text, std::vector<RecordViolation>* violations) noexcept {
  if (violations != nullptr) {
    violations->clear();
  }
  const Result<RecordValue> document = ReadRecordText(text);
  if (!document.ok()) {
    if (document.status().code() == ErrorCode::kAllocation) {
      return document.status();
    }
    try {
      if (violations != nullptr) {
        violations->emplace_back(std::string(), std::string("readable"),
                                 std::string(document.status().message()));
      }
      return Status(ErrorCode::kEncoding,
                    "/: readable: " + std::string(document.status().message()));
    } catch (const std::bad_alloc&) {
      if (violations != nullptr) {
        violations->clear();
      }
      return internal_engine_catalog::OutOfMemory();
    }
  }
  return NormaliseMethodCard(*document, violations);
}

Result<std::vector<MethodCard>> LoadMethodCatalog(
    const std::filesystem::path& directory,
    std::vector<CatalogViolation>* violations) noexcept {
  if (violations != nullptr) {
    violations->clear();
  }
  try {
    std::vector<CatalogViolation> found;
    Result<std::vector<MethodCard>> cards =
        internal_engine_catalog::Load(directory, found);
    if (violations != nullptr) {
      *violations = std::move(found);
    }
    return cards;
  } catch (const std::bad_alloc&) {
    if (violations != nullptr) {
      violations->clear();
    }
    return internal_engine_catalog::OutOfMemory();
  }
}

double StepOverScale(double interval_length, double epsilon,
                     std::uint64_t steps) noexcept {
  return (interval_length / static_cast<double>(steps)) / epsilon;
}

bool PredicateHolds(const CardPredicate& predicate, std::uint64_t steps,
                    double step_over_scale) noexcept {
  double quantity = 0.0;
  if (predicate.quantity == PredicateQuantity::kSteps) {
    quantity = static_cast<double>(steps);
  } else if (predicate.quantity == PredicateQuantity::kStepOverScale) {
    quantity = step_over_scale;
  } else {
    return false;
  }
  if (predicate.rounding < -1 || predicate.rounding > 1 ||
      std::isnan(quantity)) {
    return false;
  }
  // The order of the quantity and the exact value v. The exact value lies
  // within half a unit in the last place of its nearest double `value`, so
  // a double other than `value` compares with v as with `value`; `value`
  // itself compares with v by the sign of the rounding.
  int order = 0;  // The sign of quantity - v.
  if (quantity != predicate.value) {
    order = quantity < predicate.value ? -1 : 1;
  } else {
    order = -predicate.rounding;
  }
  switch (predicate.relation) {
    case PredicateRelation::kLt:
      return order < 0;
    case PredicateRelation::kLe:
      return order <= 0;
    case PredicateRelation::kGe:
      return order >= 0;
    case PredicateRelation::kGt:
      return order > 0;
  }
  return false;
}

std::optional<std::uint64_t> FirstApplicableSteps(
    const CardEstimator& estimator, double interval_length,
    double epsilon) noexcept {
  if (!internal_engine_catalog::Usable(interval_length) ||
      !internal_engine_catalog::Usable(epsilon)) {
    return std::nullopt;
  }
  return internal_engine_catalog::FirstSteps(estimator, interval_length,
                                             epsilon);
}

std::string_view CardFilterReasonName(CardFilterReason reason) noexcept {
  switch (reason) {
    case CardFilterReason::kAdmitted:
      return "";
    case CardFilterReason::kModel:
      return "model";
    case CardFilterReason::kDevice:
      return "device";
    case CardFilterReason::kNoTargetEvidence:
      return "no_target_evidence";
    case CardFilterReason::kNoApplicableEstimator:
      return "no_applicable_estimator";
  }
  return "";
}

Result<std::vector<CardDecision>> FilterMethodCards(
    std::span<const MethodCard> cards, const CardQuery& query) noexcept {
  if (query.model.empty() || !internal_engine_catalog::Usable(query.epsilon) ||
      !internal_engine_catalog::Usable(query.interval_length) ||
      query.devices.empty()) {
    return Status(ErrorCode::kInvalidArgument,
                  "a query needs a model, a finite positive epsilon and "
                  "interval length, and a device");
  }
  try {
    std::vector<CardDecision> decisions;
    decisions.reserve(cards.size());
    for (const MethodCard& card : cards) {
      decisions.push_back(internal_engine_catalog::Decide(card, query));
    }
    return decisions;
  } catch (const std::bad_alloc&) {
    return internal_engine_catalog::OutOfMemory();
  }
}

}  // namespace imce
