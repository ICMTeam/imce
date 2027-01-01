// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Structural validation of contract documents against JSON Schema
 *   2020-12 schemas, in the profile of ADR 0005.
 *
 * A SchemaRegistry holds schemas addressed by their `$id` and validates
 * RecordValue documents against them. It implements exactly the profile of
 * the contracts' reference validator, contracts/validator.py (ADR 0005,
 * docs/decisions/0005-contracts.md, section "Contracts v0.1.0"): the keywords
 * `$ref`, `type`, `enum`, `const`, `required`, `minItems`, `maxItems`,
 * `uniqueItems`, `minimum`, `maximum`, `exclusiveMinimum`, `minLength`,
 * `pattern`, `additionalProperties`, `items`, `contains`, `not`, `if`,
 * `then`, `else`, `allOf`, `anyOf`, `oneOf` and `properties`, with the
 * annotations `$schema`, `$id`, `$comment`, `$defs`, `title` and
 * `description`. MakeSchemaRegistry() refuses a schema with any other
 * keyword, a malformed keyword value, a `pattern` outside the portable
 * grammar, an embedded resource, another dialect, or a `$ref`, used or
 * not, that does not resolve to a checked schema location, so no
 * constraint is silently ignored. One limit goes beyond the reference:
 * counted repetition is expanded, and a `pattern` whose expanded program
 * would have more than 2^20 instructions is refused (kInvalidArgument),
 * although it is in the grammar; `(a{1000}b{1000}){1000}` is one. The
 * schemas of the contracts need a few hundred.
 *
 * Validation reports every violated constraint as a JSON Pointer of the
 * instance location and the keyword that failed, as the reference
 * validator reports them: numbers are compared by their exact decimal
 * value, `integer` is any number with a zero fractional part, string
 * lengths and patterns count code points, and a failed `anyOf`, `oneOf`,
 * `not` or `contains` is one violation at the location of the instance it
 * applies to.
 *
 * No function throws. Functions that allocate report a failed allocation
 * as ErrorCode::kAllocation.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RECORDS_SCHEMA_H_
#define IMCE_FOUNDATION_RECORDS_SCHEMA_H_

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/records/value.h"

namespace imce {

/**
 * @brief The dialect every schema declares in `$schema`.
 * @ingroup imce_foundation
 */
inline constexpr std::string_view kSchemaDialect =
    "https://json-schema.org/draft/2020-12/schema";

/**
 * @brief The deepest nesting of schema applications in one validation.
 *
 * Validation recurses once per nested application, so the limit bounds its
 * stack. The design target is 1 MiB at the limit; what is tested is that a
 * chain of exactly this many applications through each schema-applying
 * keyword the validator implements ($ref, allOf, anyOf, oneOf, not, if,
 * then, else, properties, additionalProperties, items, contains) validates
 * on a thread with a 2 MiB stack in every recorded configuration. Measured
 * on the recorded toolchains (M1 layer end, a `$ref` chain): about 2.9 KB
 * per application under AddressSanitizer (clang++-21), 0.7 KB with g++-15
 * Release and 0.43 KB with g++-15 Debug; these are measurements, not a
 * bound for other paths, compilers or options. Validating the shipped record
 * schemas and specification files in the records and engine tests (the
 * limit test's synthetic chains excluded) nested at most 10 applications in
 * that measurement.
 * @ingroup imce_foundation
 */
inline constexpr int kMaxSchemaNesting = 256;

/**
 * @brief One violated constraint of a document.
 *
 * Move-only, as an owning type (its moves do not throw).
 * @ingroup imce_foundation
 */
struct RecordViolation {
  /// An empty violation.
  RecordViolation() noexcept = default;
  /**
   * @brief A violation with the given parts.
   * @param pointer_in The instance location (moved from).
   * @param keyword_in The failed keyword (moved from).
   * @param message_in The explanation (moved from).
   */
  RecordViolation(std::string pointer_in, std::string keyword_in,
                  std::string message_in) noexcept
      : pointer(std::move(pointer_in)),
        keyword(std::move(keyword_in)),
        message(std::move(message_in)) {}
  RecordViolation(const RecordViolation&) = delete;
  RecordViolation& operator=(const RecordViolation&) = delete;
  /// Moves the parts; the source is left with valid, unspecified strings.
  RecordViolation(RecordViolation&&) noexcept = default;
  /// Moves the parts; the source is left with valid, unspecified strings.
  /// @return This violation.
  RecordViolation& operator=(RecordViolation&&) noexcept = default;
  ~RecordViolation() = default;

  /// The JSON Pointer (RFC 6901) of the instance location; empty for the
  /// whole document.
  std::string pointer;
  /// The schema keyword that failed; for a document whose schema cannot be
  /// chosen, `type`, `contract` or `version` (see
  /// SchemaRegistry::ValidateDocument()).
  std::string keyword;
  /// A human-readable explanation.
  std::string message;
};

namespace internal_foundation_records_schema {
struct Registry;
struct RegistryAccess;

/// Deletes the state of a SchemaRegistry.
struct RegistryDeleter {
  /// @param[in] registry The state deleted.
  void operator()(Registry* registry) const noexcept;
};
}  // namespace internal_foundation_records_schema

/**
 * @brief Checked schemas addressed by `$id`, and validation against them
 *   (see the file description).
 * @note Thread-safe: a registry is not changed after it is made.
 * @ingroup imce_foundation
 */
class SchemaRegistry {
 public:
  /// @param[in,out] other The registry moved from; it becomes empty.
  SchemaRegistry(SchemaRegistry&& other) noexcept;
  /// @param[in,out] other The registry moved from; it becomes empty.
  /// @return This registry.
  SchemaRegistry& operator=(SchemaRegistry&& other) noexcept;
  SchemaRegistry(const SchemaRegistry&) = delete;
  SchemaRegistry& operator=(const SchemaRegistry&) = delete;
  /// Destroys the registry and its schemas.
  ~SchemaRegistry();

  /**
   * @brief Whether a schema with `$id` `uri` is registered.
   * @param[in] uri The `$id`.
   * @return Whether it is.
   */
  [[nodiscard]] bool Contains(std::string_view uri) const noexcept;

  /**
   * @brief Validates `instance` against the schema with `$id` `uri`.
   * @param[in] instance The value.
   * @param[in] uri The `$id`, optionally with a fragment, as a `$ref`
   *   names a schema.
   * @return The violations (empty for a valid instance); kInvalidArgument
   *   if `uri` does not resolve to a checked schema location, or if
   *   validation nests more than kMaxSchemaNesting schema applications (a
   *   `$ref` cycle that never moves into the instance); kAllocation.
   */
  [[nodiscard]] Result<std::vector<RecordViolation>> Validate(
      const RecordValue& instance, std::string_view uri) const noexcept;

  /**
   * @brief Validates a contract document against the schema its
   *   `contract` and `version` name.
   *
   * The schema is the one with `$id`
   * `urn:imce:contract:<contract>:<version>`. A document that is not an
   * object gives the single violation (the empty pointer,
   * `type`); one whose `contract`
   * is not a string naming a registered contract (some `$id` starts with
   * `urn:imce:contract:<contract>:`) gives (`/contract`, `contract`); one
   * whose `version` is not a string naming a registered version of that
   * contract gives (`/version`, `version`).
   * @param[in] document The document.
   * @return The violations (empty for a valid document), or the failures
   *   of Validate().
   */
  [[nodiscard]] Result<std::vector<RecordViolation>> ValidateDocument(
      const RecordValue& document) const noexcept;

 private:
  friend struct internal_foundation_records_schema::RegistryAccess;
  SchemaRegistry() noexcept;

  std::unique_ptr<internal_foundation_records_schema::Registry,
                  internal_foundation_records_schema::RegistryDeleter>
      state_;
};

/**
 * @brief Checks schemas and makes a registry of them.
 *
 * Each schema must be an object declaring `$schema` kSchemaDialect and a
 * string `$id` without a fragment, unique among the schemas, and use only
 * the profile of the file description; then every `$ref` of every schema
 * must resolve, in the registry, to a checked schema location (the root, a
 * subschema of an applicator, or an entry of `properties` or `$defs`) by a
 * well-formed percent-encoded JSON Pointer fragment.
 * @param[in] schemas The schemas, moved from (also on a failure).
 * @return The registry, kInvalidArgument with the reason for a schema
 *   outside the profile or a reference that does not resolve, or
 *   kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<SchemaRegistry> MakeSchemaRegistry(
    std::vector<RecordValue>&& schemas) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_RECORDS_SCHEMA_H_
