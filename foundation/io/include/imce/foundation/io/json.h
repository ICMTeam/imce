// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief JSON values (RFC 8259), their reading from text and their writing
 *   as canonical text that keeps every number exactly.
 *
 * A Json is null, a boolean, an integer, a number, a string, an array or
 * an object. Integers are the JSON numbers written without fraction or
 * exponent, held exactly in @f$[-2^{63}, 2^{64} - 1]@f$; numbers are finite
 * IEC 559 doubles. Strings and keys are valid UTF-8. The members of an
 * object have unique keys and are kept in increasing byte order of their
 * keys.
 *
 * WriteJson() writes canonical text: no white space, members in key order,
 * integers in decimal, and each number as std::to_chars writes it with no
 * format: the shortest decimal digits that read back as the same double,
 * in fixed or scientific form, whichever is shorter (fixed on a tie; an
 * integral value in fixed form is written with all its exact digits),
 * with ".0" appended when the text has neither a point nor an exponent, so
 * that it reads back as a number rather than an integer; -0.0 keeps its
 * sign. ParseJson() of that
 * text gives back a value equal in every bit (Json::Equals()). In strings,
 * the quotation mark, the reverse solidus and the control characters below
 * U+0020 are escaped (as \\b, \\f, \\n, \\r, \\t or \\u00XX); other
 * characters are written as their UTF-8 bytes.
 *
 * ParseJson() accepts exactly RFC 8259 JSON text (no comments, no trailing
 * commas, no NaN or infinity) and refuses, with ErrorCode::kEncoding, text
 * that is not JSON (a raw NUL byte included), strings that are not valid UTF-8
 * or hold unpaired surrogate escapes, an object with a repeated key, an integer
 * outside
 * @f$[-2^{63}, 2^{64} - 1]@f$, a number outside the range of double, and
 * nesting deeper than kMaxJsonDepth. The integer "-0" reads as the integer
 * 0. Numbers are read rounded to nearest whatever the caller's
 * floating-point rounding mode, which is restored. Reading is done with
 * nlohmann_json 3.12.0 (docs/dependencies.json), which no public header
 * includes; writing is IMCE's own.
 *
 * No function throws. Functions that allocate report a failed allocation
 * as ErrorCode::kAllocation.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_IO_JSON_H_
#define IMCE_FOUNDATION_IO_JSON_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {

/**
 * @brief The deepest nesting of arrays and objects ParseJson() and
 *   WriteJson() accept (a value inside 256 containers).
 * @ingroup imce_foundation
 */
inline constexpr int kMaxJsonDepth = 256;

/**
 * @brief The kind of a Json value.
 * @ingroup imce_foundation
 */
enum class JsonKind : std::uint8_t {
  kNull,     ///< null.
  kBool,     ///< true or false.
  kInteger,  ///< An integer in @f$[-2^{63}, 2^{64} - 1]@f$.
  kNumber,   ///< A finite double.
  kString,   ///< A UTF-8 string.
  kArray,    ///< An ordered sequence of values.
  kObject,   ///< Members with unique keys, in increasing byte order of key.
};

class Json;

namespace internal_foundation_io_json {
struct JsonAccess;
struct JsonStorage;
/// Deletes the storage of a string, an array or an object.
struct StorageDeleter {
  /// @param[in] storage The storage; may be null.
  void operator()(JsonStorage* storage) const noexcept;
};
}  // namespace internal_foundation_io_json

/**
 * @brief A JSON value.
 *
 * Move-only (CloneJson() copies); a moved-from value is null. Scalars are held
 * inline; strings, arrays and objects allocate. No value nests more than
 * kMaxJsonDepth arrays and objects (counting itself), whether read or
 * built, so destroying, copying, comparing and writing a value, which
 * recurse into its elements, are bounded in depth.
 * @note One value is used by one thread at a time; const member functions
 *   may be called concurrently.
 * @ingroup imce_foundation
 */
class Json {
 public:
  /// The null value.
  Json() noexcept;
  /// @param[in,out] other The value moved from; it becomes null.
  Json(Json&& other) noexcept;
  /// @param[in,out] other The value moved from; it becomes null.
  /// @return This value.
  Json& operator=(Json&& other) noexcept;
  Json(const Json&) = delete;
  Json& operator=(const Json&) = delete;
  /// Destroys the value and its elements.
  ~Json();

  /// @return The null value.
  [[nodiscard]] static Json Null() noexcept { return {}; }
  /// @param[in] value The boolean.
  /// @return The boolean value.
  [[nodiscard]] static Json Bool(bool value) noexcept;
  /// @param[in] value The integer.
  /// @return The integer value.
  [[nodiscard]] static Json Integer(std::int64_t value) noexcept;
  /// @param[in] value The integer.
  /// @return The integer value (the same as Integer() for values up to
  ///   @f$2^{63} - 1@f$).
  [[nodiscard]] static Json Unsigned(std::uint64_t value) noexcept;

  /// @return The kind of the value.
  [[nodiscard]] JsonKind kind() const noexcept { return kind_; }

  /// @return The boolean, or kInvalidState for another kind.
  [[nodiscard]] Result<bool> AsBool() const noexcept;
  /// @return The integer, kInvalidState for another kind, or kOverflow for
  ///   an integer above @f$2^{63} - 1@f$.
  [[nodiscard]] Result<std::int64_t> AsInt64() const noexcept;
  /// @return The integer, kInvalidState for another kind, or kOverflow for
  ///   a negative integer.
  [[nodiscard]] Result<std::uint64_t> AsUint64() const noexcept;
  /// @return The number, or kInvalidState for another kind (an integer is
  ///   not converted).
  [[nodiscard]] Result<double> AsNumber() const noexcept;
  /// @return A view of the string, valid while the value is unchanged, or
  ///   kInvalidState for another kind.
  [[nodiscard]] Result<std::string_view> AsString() const noexcept;

  /// @return The number of elements of an array or members of an object;
  ///   0 for other kinds.
  [[nodiscard]] std::size_t size() const noexcept;

  /**
   * @brief The element `index` of an array, or the value of member `index`
   *   (in key order) of an object.
   * @param[in] index The position.
   * @return A pointer valid while the container is unchanged, kInvalidState
   *   for another kind, or kIndex for `index` >= size().
   */
  [[nodiscard]] Result<const Json*> At(std::size_t index) const noexcept;

  /**
   * @brief The key of member `index` (in key order) of an object.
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
  [[nodiscard]] Result<const Json*> Find(std::string_view key) const noexcept;

  /**
   * @brief Appends `value` to an array.
   * @param[in] value The element, moved in on success.
   * @return OK, kInvalidState for another kind, kInvalidArgument if
   *   `value` is this array or already nests kMaxJsonDepth arrays and
   *   objects, or kAllocation (the array unchanged).
   */
  [[nodiscard]] Status Append(Json&& value) noexcept;

  /**
   * @brief Sets the member with key `key` of an object, replacing the value
   *   of an existing member.
   * @param[in] key The key; it may view a key of this object.
   * @param[in] value The value, moved in on success.
   * @return OK, kInvalidState for another kind, kInvalidArgument if `value`
   *   is this object or already nests kMaxJsonDepth arrays and objects,
   *   kEncoding if `key` is not valid UTF-8, or kAllocation (the object
   *   unchanged).
   */
  [[nodiscard]] Status Set(std::string_view key, Json&& value) noexcept;

  /**
   * @brief Whether two values are the same: the same kind, the same
   *   integer, the same bits of a number (so -0.0 differs from 0.0), the
   *   same bytes of a string, and recursively the same elements or members.
   * @param[in] other The other value.
   * @return Whether they are equal.
   */
  [[nodiscard]] bool Equals(const Json& other) const noexcept;

 private:
  friend struct internal_foundation_io_json::JsonAccess;

  JsonKind kind_ = JsonKind::kNull;
  bool flag_ = false;         // an integer above 2^63 - 1.
  std::uint16_t height_ = 0;  // arrays and objects nested, itself included.
  std::uint64_t scalar_ = 0;  // boolean, integer bits or double bits.
  std::unique_ptr<internal_foundation_io_json::JsonStorage,
                  internal_foundation_io_json::StorageDeleter>
      storage_;
};

/**
 * @brief A number.
 * @param[in] value The double.
 * @return The number, or kInvalidArgument for NaN or an infinity, which JSON
 *   cannot hold.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Json> MakeJsonNumber(double value) noexcept;

/**
 * @brief A string; the text is copied.
 * @param[in] text The text.
 * @return The string, kEncoding if `text` is not valid UTF-8, or
 *   kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Json> MakeJsonString(std::string_view text) noexcept;

/**
 * @brief An empty array.
 * @return The array, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Json> MakeJsonArray() noexcept;

/**
 * @brief An empty object.
 * @return The object, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Json> MakeJsonObject() noexcept;

/**
 * @brief A deep copy.
 * @param[in] value The value.
 * @return The copy, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Json> CloneJson(const Json& value) noexcept;

/**
 * @brief Reads JSON text.
 * @param[in] text The text, UTF-8.
 * @return The value, kEncoding for text that is not accepted (see the file
 *   description; the message gives the reason), kAllocation, or kInternal
 *   if the C locale, rounding to nearest or the parse lock cannot be had.
 * @note Calls of ParseJson() take turns under one process-wide lock,
 *   because nlohmann_json's lexer calls localeconv(), which the C library
 *   need not make safe for concurrent calls; a call of localeconv() made
 *   elsewhere in the program on another thread while ParseJson() runs is a
 *   data race.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Json> ParseJson(std::string_view text) noexcept;

/**
 * @brief Writes canonical JSON text (see the file description).
 * @param[in] value The value.
 * @return The text, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> WriteJson(const Json& value) noexcept;

/**
 * @brief Reads a JSON file.
 * @param[in] path The file.
 * @param[in] maximum_bytes The largest file accepted.
 * @return The value, or the failure of ReadTextFile() or ParseJson().
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Json> ReadJsonFile(const std::filesystem::path& path,
                                        std::size_t maximum_bytes) noexcept;

/**
 * @brief Writes a value as canonical JSON text followed by a line feed.
 * @param[in] path The file, created or truncated.
 * @param[in] value The value.
 * @return OK, or the failure of WriteJson() or WriteTextFile().
 * @ingroup imce_foundation
 */
[[nodiscard]] Status WriteJsonFile(const std::filesystem::path& path,
                                   const Json& value) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_IO_JSON_H_
