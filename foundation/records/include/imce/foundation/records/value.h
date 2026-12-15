// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Contract documents as exact JSON values: reading, canonical
 *   writing and JSON equality, with every number kept as its text.
 *
 * A RecordValue is null, a boolean, a number, a string, an array or an
 * object, as in RFC 8259. Unlike foundation.io's Json, a number is not
 * converted to a double or an integer: it keeps the text it was read from
 * and is compared by its exact decimal value, as JSON Schema compares
 * numbers and as ADR 0005 (docs/decisions/0005-contracts.md, "Numbers are
 * exact, within a stated range") requires of a contract reader, so that
 * `1.00000000000000001` is not an integer and `1e-400` is positive.
 * Strings and keys are valid UTF-8. The members of an object keep their
 * order (the order of the text, then the order of Set()); keys are
 * unique.
 *
 * ReadRecordText() reads the strict JSON of the contracts' reference
 * reader (contracts/validator.py): exactly one RFC 8259 value with white
 * space of space, tab, line feed and carriage return around tokens; no
 * byte order mark, comments, trailing commas, NaN or infinity; no
 * control character below U+0020 inside a string; no repeated key. A
 * number token has at most kMaxRecordNumberLength characters and, when it
 * has an exponent, an exponent of at most kMaxRecordExponent in magnitude;
 * any other number makes the text unreadable, never approximated. Beyond
 * the reference reader, which reads them, the text is also refused when it
 * is not valid UTF-8 (the reference refuses such a file when decoding it),
 * when a string holds an unpaired surrogate escape (`\\ud800` alone), and
 * when values nest deeper than kMaxRecordDepth.
 *
 * WriteRecordText() writes canonical text: no white space, the members of
 * each object in increasing byte order of their keys, each number as its
 * text, and in strings the quotation mark, the reverse solidus and the
 * control characters below U+0020 escaped (as \\b, \\f, \\n, \\r, \\t or
 * \\u00XX), other characters as their UTF-8 bytes. ReadRecordText() of
 * that text gives back an equal value with the same number texts.
 *
 * No function throws. Functions that allocate report a failed allocation
 * as ErrorCode::kAllocation.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_RECORDS_VALUE_H_
#define IMCE_FOUNDATION_RECORDS_VALUE_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "imce/foundation/io/json.h"

namespace imce {

/**
 * @brief The deepest nesting of arrays and objects ReadRecordText(),
 *   Append() and Set() accept (a value inside 256 containers).
 * @ingroup imce_foundation
 */
inline constexpr int kMaxRecordDepth = 256;

/**
 * @brief The most characters of a number token (ADR 0005).
 * @ingroup imce_foundation
 */
inline constexpr std::size_t kMaxRecordNumberLength = 100;

/**
 * @brief The largest magnitude of the decimal exponent written in a number
 *   token (ADR 0005).
 * @ingroup imce_foundation
 */
inline constexpr std::int64_t kMaxRecordExponent = 9999;

/**
 * @brief The kind of a RecordValue.
 * @ingroup imce_foundation
 */
enum class RecordKind : std::uint8_t {
  kNull,     ///< null.
  kBoolean,  ///< true or false.
  kNumber,   ///< A number, kept as its text.
  kString,   ///< A string of valid UTF-8.
  kArray,    ///< An array.
  kObject,   ///< An object with unique keys.
};

class RecordValue;

namespace internal_foundation_records_value {
struct RecordAccess;
struct RecordStorage;

/// Deletes the storage of a RecordValue.
struct RecordStorageDeleter {
  /// @param[in] storage The storage deleted.
  void operator()(RecordStorage* storage) const noexcept;
};
}  // namespace internal_foundation_records_value

/**
 * @brief An exact JSON value of a contract document (see the file
 *   description).
 *
 * A RecordValue is move-only; CloneRecordValue() copies one. Only the
 * outermost value can be changed (At() and Find() give read-only access),
 * so the nesting bound checked by Append() and Set() holds for every
 * value.
 * @note A value may be read concurrently; a value being changed may not be
 *   used by another thread.
 * @ingroup imce_foundation
 */
class RecordValue {
 public:
  /// The null value.
  RecordValue() noexcept;
  /// @param[in,out] other The value moved from; it becomes null.
  RecordValue(RecordValue&& other) noexcept;
  /// @param[in,out] other The value moved from; it becomes null.
  /// @return This value.
  RecordValue& operator=(RecordValue&& other) noexcept;
  RecordValue(const RecordValue&) = delete;
  RecordValue& operator=(const RecordValue&) = delete;
  /// Destroys the value and its elements.
  ~RecordValue();

  /// @return The null value.
  [[nodiscard]] static RecordValue Null() noexcept { return {}; }
  /// @param[in] value The boolean.
  /// @return The boolean value.
  [[nodiscard]] static RecordValue Bool(bool value) noexcept;

  /// @return The kind of the value.
  [[nodiscard]] RecordKind kind() const noexcept { return kind_; }

  /// @return The boolean, or kInvalidState for another kind.
  [[nodiscard]] Result<bool> AsBool() const noexcept;

  /// @return A view of the text of a number, valid while the value is
  ///   unchanged, or kInvalidState for another kind.
  [[nodiscard]] Result<std::string_view> AsNumberText() const noexcept;

  /// @return Whether a number is an integer (its fractional part is zero,
  ///   whatever its text, as `1.0` and `1e3` are), or kInvalidState for
  ///   another kind.
  [[nodiscard]] Result<bool> IsInteger() const noexcept;

  /// @return The double nearest to a number, kInvalidState for another
  ///   kind, or kOverflow when that nearest double would be infinite or,
  ///   for a number other than zero, zero (the rounding decides:
  ///   `4.9e-324` gives the smallest positive double).
  [[nodiscard]] Result<double> AsDouble() const noexcept;

  /// @return A number with a zero fractional part as an integer,
  ///   kInvalidState for another kind, kInvalidArgument for a number with
  ///   a fractional part, or kOverflow outside @f$[-2^{63}, 2^{63} - 1]@f$.
  [[nodiscard]] Result<std::int64_t> AsInt64() const noexcept;

  /// @return A number with a zero fractional part as an integer,
  ///   kInvalidState for another kind, kInvalidArgument for a number with
  ///   a fractional part, or kOverflow outside @f$[0, 2^{64} - 1]@f$.
  [[nodiscard]] Result<std::uint64_t> AsUint64() const noexcept;

  /// @return A view of the string, valid while the value is unchanged, or
  ///   kInvalidState for another kind.
  [[nodiscard]] Result<std::string_view> AsString() const noexcept;

  /// @return The number of elements of an array or members of an object;
  ///   0 for other kinds.
  [[nodiscard]] std::size_t size() const noexcept;

  /**
   * @brief The element `index` of an array, or the value of member `index`
   *   (in member order) of an object.
   * @param[in] index The position.
   * @return A pointer valid while the container is unchanged, kInvalidState
   *   for another kind, or kIndex for `index` >= size().
   */
  [[nodiscard]] Result<const RecordValue*> At(std::size_t index) const noexcept;

  /**
   * @brief The key of member `index` (in member order) of an object.
   * @param[in] index The position.
   * @return A view valid while the object is unchanged, kInvalidState for
   *   another kind, or kIndex for `index` >= size().
   */
  [[nodiscard]] Result<std::string_view> KeyAt(
      std::size_t index) const noexcept;

  /**
   * @brief The value of the member with key `key` of an object.
   * @param[in] key The key.
   * @return A pointer valid while the object is unchanged, kInvalidState for
   *   another kind, or kIndex when there is no such member.
   */
  [[nodiscard]] Result<const RecordValue*> Find(
      std::string_view key) const noexcept;

  /**
   * @brief Appends `value` to an array.
   * @param[in] value The element, moved in on success.
   * @return OK, kInvalidState for another kind, kInvalidArgument if
   *   `value` is this array or already nests kMaxRecordDepth arrays and
   *   objects, or kAllocation (the array unchanged).
   */
  [[nodiscard]] Status Append(RecordValue&& value) noexcept;

  /**
   * @brief Sets the member with key `key` of an object: replaces the value
   *   of an existing member in its place, or adds a member at the end.
   * @param[in] key The key; it may view a key of this object.
   * @param[in] value The value, moved in on success.
   * @return OK, kInvalidState for another kind, kInvalidArgument if
   *   `value` is this object or already nests kMaxRecordDepth arrays and
   *   objects, kEncoding if `key` is not valid UTF-8, or kAllocation (the
   *   object unchanged).
   */
  [[nodiscard]] Status Set(std::string_view key, RecordValue&& value) noexcept;

  /**
   * @brief JSON equality, as JSON Schema defines it: numbers by their
   *   exact value (`1`, `1.0` and `10e-1` are equal, as are `0` and
   *   `-0`), booleans apart from numbers, strings by their bytes, arrays
   *   element by element, and objects by their keys and the values of
   *   equal keys, in any member order.
   * @param[in] other The other value.
   * @return Whether they are equal.
   */
  [[nodiscard]] bool Equals(const RecordValue& other) const noexcept;

 private:
  friend struct internal_foundation_records_value::RecordAccess;

  RecordKind kind_ = RecordKind::kNull;
  bool boolean_ = false;
  std::uint16_t height_ = 0;  // arrays and objects nested, itself included.
  std::unique_ptr<internal_foundation_records_value::RecordStorage,
                  internal_foundation_records_value::RecordStorageDeleter>
      storage_;
};

/**
 * @brief Makes a number from its text.
 * @param[in] text A JSON number token (RFC 8259) of at most
 *   kMaxRecordNumberLength characters whose exponent, if written, is at
 *   most kMaxRecordExponent in magnitude.
 * @return The number, kEncoding for any other text, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<RecordValue> MakeRecordNumber(
    std::string_view text) noexcept;

/**
 * @brief Makes a string.
 * @param[in] text The string, UTF-8.
 * @return The string, kEncoding if `text` is not valid UTF-8, or
 *   kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<RecordValue> MakeRecordString(
    std::string_view text) noexcept;

/**
 * @brief Makes an empty array.
 * @return The array, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<RecordValue> MakeRecordArray() noexcept;

/**
 * @brief Makes an empty object.
 * @return The object, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<RecordValue> MakeRecordObject() noexcept;

/**
 * @brief Copies a value with its number texts and member order.
 * @param[in] value The value.
 * @return The copy, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<RecordValue> CloneRecordValue(
    const RecordValue& value) noexcept;

/**
 * @brief Reads strict JSON text (see the file description).
 * @param[in] text The text, UTF-8.
 * @return The value, kEncoding for text that is not accepted (the message
 *   gives the reason and the byte offset), or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<RecordValue> ReadRecordText(
    std::string_view text) noexcept;

/**
 * @brief Writes canonical text (see the file description).
 * @param[in] value The value.
 * @return The text, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> WriteRecordText(
    const RecordValue& value) noexcept;

/**
 * @brief Converts a foundation.io Json, as WriteJson() writes it.
 * @param[in] value The value: its integers and doubles become numbers with
 *   the text WriteJson() gives them.
 * @return The value, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<RecordValue> RecordValueFromJson(
    const Json& value) noexcept;

/**
 * @brief Converts to a foundation.io Json, as ParseJson() reads the text
 *   WriteRecordText() writes.
 * @param[in] value The value.
 * @return The value; kEncoding for a number ParseJson() refuses (an
 *   integer outside @f$[-2^{63}, 2^{64} - 1]@f$ or a number outside the
 *   range of double), or the other failures of ParseJson().
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Json> RecordValueToJson(const RecordValue& value) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_RECORDS_VALUE_H_
