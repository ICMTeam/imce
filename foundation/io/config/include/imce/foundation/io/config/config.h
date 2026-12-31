// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief Configuration: a schema of typed keys with defaults, bounds,
 *   deprecated and sensitive keys; configuration text and command lines
 *   validated against it before any value is applied; the origin of every
 *   value; redacted rendering and help generated from the schema.
 *
 * **Keys.** A key is one or more segments joined by '.', each segment a
 * lower-case ASCII letter followed by lower-case letters, digits and '_',
 * at most kMaxConfigKeyBytes bytes and kMaxConfigSegments segments in all.
 * The key "help" is reserved for the command line. No key is a section of
 * another (the schema cannot hold both "a" and "a.b"). Keys are compared
 * byte for byte; there are no aliases and no abbreviations.
 *
 * **Types.** A key holds a boolean, an integer in
 * @f$[-2^{63}, 2^{63} - 1]@f$, a finite double, a UTF-8 string, or a
 * choice (a string from a declared list). Integers and numbers have closed
 * bounds @f$[\mathrm{minimum}, \mathrm{maximum}]@f$; strings a largest
 * length in bytes.
 *
 * **Configuration text** (ApplyConfigText(), ApplyConfigFile()) is the
 * subset of RFC 8259 JSON below, in UTF-8, at most kMaxConfigBytes bytes:
 *
 *     text    = ws object ws
 *     object  = "{" ws [ member *( ws "," ws member ) ] ws "}"
 *     member  = string ws ":" ws value
 *     value   = object / string / number / "true" / "false"
 *     number  = [ "-" ] int [ "." 1*digit ] [ ( "e" / "E" ) [ "+" / "-" ]
 *               1*digit ],   int = "0" / digit1-9 *digit
 *     string  = '"' *( char / escape ) '"', where char is a UTF-8 character
 *               other than '"', '\' and U+0000 to U+001F, and escape is
 *               one of \" \\ \/ \b \f \n \r \t \uXXXX (four hexadecimal
 *               digits of either case; a high surrogate must be followed
 *               by an escaped low surrogate)
 *     ws      = *( space / tab / line feed / carriage return )
 *
 * There are no comments, no trailing commas, no byte order mark, no arrays
 * and no null. A member's key is one segment; an object value is a section
 * and holds the next segments, so `{"solver":{"tolerance":1e-8}}` sets the
 * key "solver.tolerance". A number written without fraction or exponent is
 * an integer token; an integer key takes only integer tokens, a number key
 * takes both. A number is read with std::from_chars, which is independent
 * of the locale and rounds to the nearest double; reading back a number
 * written by WriteConfigJson() gives the same 64 bits. Numbers are not
 * restricted to the numeric domain of the project: finite doubles,
 * subnormals included, are accepted.
 *
 * **Command line** (ApplyCommandLine()), arguments without the program
 * name, each valid UTF-8 and at most kMaxConfigBytes bytes, at most
 * kMaxConfigArguments of them (these limits and the encoding of every
 * argument are checked first), then read from the first:
 *
 * - "--" ends the options; every later argument is positional.
 * - "--help" asks for help (CommandLineRest::help). It takes no value.
 * - "--KEY=VALUE" sets KEY to VALUE (which may be empty or start with
 *   '-').
 * - "--KEY" for a boolean key sets it to true and takes no next argument;
 *   "--KEY=true" and "--KEY=false" set it.
 * - "--KEY" for any other key takes the next argument as its value,
 *   whatever it is ("-5", "--", "--x" included), so a negative number
 *   after such an option is read as its value.
 * - Another argument starting with '-' (other than "-" alone) is refused
 *   as a short option; every other argument is positional.
 *
 * VALUE is read as the whole of the configuration text's value would be:
 * "true" or "false" for a boolean, an integer token for an integer, a
 * number token for a number (no white space, no "+"), and the bytes as
 * they are for a string or a choice.
 *
 * **Validation, transaction and precedence.** Each Apply function reads
 * its whole input and checks it against the schema before it changes
 * anything; on any refusal the configuration is left exactly as it was
 * (values, origins and notices). The size and the UTF-8 encoding of the
 * whole input are checked first; after them, the first refusal in input
 * order is reported. In a text, a string with no closing quotation mark
 * before the end of its line or of the text is unterminated. A key may be named
 * once per input: a key repeated in one text (as a member or as a section) or
 * one command line is refused. Values have ranks: default < configuration text
 * < command line. A value replaces the current one only when its rank is at
 * least the current one's, whatever the order of the calls, so a later text
 * replaces an earlier text, and a text applied after the command line is
 * checked in full but does not replace command-line values. Each named
 * deprecated key adds a ConfigNotice when its input is applied, shadowed or
 * not.
 *
 * **Refusals.** A refused input returns ErrorCode::kConfiguration; the
 * optional ConfigDiagnostic names the ConfigRefusal, the line and column
 * (for text: line feeds count lines from 1, bytes count columns from 1)
 * or the argument (from 0) and column, and an excerpt of at most
 * kMaxConfigExcerptBytes bytes of the key. Neither the diagnostic nor the
 * message holds any value, given or current.
 *
 * **Rendering.** WriteConfigJson() writes the configuration as canonical
 * JSON (foundation.io WriteJson(): sections nested, members in byte order
 * of key). With sensitive values revealed, ApplyConfigText() reads that
 * text back to the same values when it is at most kMaxConfigBytes bytes
 * long; a longer text (possible for schemas with long strings) is refused
 * as kTooLarge. RenderConfig() lists each key in byte order with its value
 * and origin. RenderConfigHelp() writes the help from the schema. The value
 * of a sensitive key is written as `"<redacted>"` unless the redaction
 * argument is ConfigRedaction::kReveal (any other value redacts); the help
 * shows a sensitive key's type but not its bounds, choices or default.
 *
 * No function throws. Functions that allocate report a failed allocation
 * as ErrorCode::kAllocation.
 * @ingroup imce_foundation
 */
#ifndef IMCE_FOUNDATION_IO_CONFIG_CONFIG_H_
#define IMCE_FOUNDATION_IO_CONFIG_CONFIG_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"

namespace imce {

/// @brief Largest configuration text, file or command-line argument, in
///   bytes (1 MiB). @ingroup imce_foundation
inline constexpr std::size_t kMaxConfigBytes = std::size_t{1} << 20U;
/// @brief Largest number of command-line arguments. @ingroup imce_foundation
inline constexpr std::size_t kMaxConfigArguments = 4096;
/// @brief Longest key, in bytes. @ingroup imce_foundation
inline constexpr std::size_t kMaxConfigKeyBytes = 128;
/// @brief Most segments of a key (and so most nested objects in a text).
///   @ingroup imce_foundation
inline constexpr std::size_t kMaxConfigSegments = 8;
/// @brief Most keys of a schema. @ingroup imce_foundation
inline constexpr std::size_t kMaxConfigKeys = 1024;
/// @brief Largest string length a key may declare, in bytes.
///   @ingroup imce_foundation
inline constexpr std::size_t kMaxConfigStringBytes = 65536;
/// @brief Longest help text, deprecation note, choice or source name, in
///   bytes. @ingroup imce_foundation
inline constexpr std::size_t kMaxConfigTextBytes = 1024;
/// @brief Most choices of a choice key. @ingroup imce_foundation
inline constexpr std::size_t kMaxConfigChoices = 64;
/// @brief Longest key excerpt in a diagnostic, in bytes.
///   @ingroup imce_foundation
inline constexpr std::size_t kMaxConfigExcerptBytes = 64;

/**
 * @brief The type of a configuration key.
 * @ingroup imce_foundation
 */
enum class ConfigType : std::uint8_t {
  kBool,     ///< true or false.
  kInteger,  ///< A 64-bit signed integer within closed bounds.
  kNumber,   ///< A finite double within closed bounds.
  kString,   ///< A UTF-8 string of bounded length.
  kChoice,   ///< One string of a declared list.
};

/**
 * @brief Where a value came from, in increasing rank.
 * @ingroup imce_foundation
 */
enum class ConfigSource : std::uint8_t {
  kDefault,      ///< The schema's default.
  kText,         ///< A configuration text or file.
  kCommandLine,  ///< The command line.
};

/**
 * @brief Why an input was refused.
 * @ingroup imce_foundation
 */
enum class ConfigRefusal : std::uint8_t {
  kNone,                ///< Not refused.
  kTooLarge,            ///< Text, argument or argument count over its limit.
  kInvalidUtf8,         ///< Bytes that are not UTF-8.
  kSyntax,              ///< Not the grammar of the file description.
  kUnterminatedString,  ///< A string with no closing quotation mark.
  kInvalidEscape,       ///< A bad escape or an unpaired surrogate.
  kTrailingContent,     ///< Text after the closing brace.
  kUnsupportedValue,    ///< An array or null.
  kKeyTooLong,          ///< A key or option name over kMaxConfigKeyBytes.
  kUnknownKey,          ///< Not a key or section of the schema.
  kDuplicateKey,        ///< A key or section named twice in one input.
  kWrongType,           ///< A value of another type than the key's.
  kIntegerOverflow,     ///< An integer outside the 64-bit signed range.
  kNumberRange,         ///< A number that rounds to infinity, or to zero
                        ///< from nonzero digits.
  kOutOfBounds,         ///< Outside the key's bounds.
  kNotAChoice,          ///< Not one of the key's choices.
  kStringTooLong,       ///< Longer than the key's largest length.
  kMissingValue,        ///< An option with no next argument as its value.
  kShortOption,         ///< An argument like "-x".
  kUnexpectedValue,     ///< A value given to "--help", or a positional
                        ///< argument or "--help" the caller takes none of.
};

/**
 * @brief The name of a refusal, for messages.
 *
 * In the order of the enumerators: "none", "too large", "invalid UTF-8",
 * "syntax", "unterminated string", "invalid escape", "trailing content",
 * "unsupported value", "key too long", "unknown key", "duplicate key",
 * "wrong type", "integer overflow", "number out of range",
 * "out of bounds", "not a choice", "string too long", "missing value",
 * "short option", "unexpected value"; "unknown refusal" for a value that
 * is no enumerator.
 * @param[in] refusal The refusal.
 * @return The name.
 * @ingroup imce_foundation
 */
[[nodiscard]] std::string_view ConfigRefusalName(
    ConfigRefusal refusal) noexcept;

/**
 * @brief Where an input was refused.
 * @ingroup imce_foundation
 */
struct ConfigDiagnostic {
  ConfigRefusal refusal = ConfigRefusal::kNone;  ///< Why.
  /// The key or option name concerned, cut to at most
  /// kMaxConfigExcerptBytes bytes at a character boundary; empty when none.
  std::string key;
  std::size_t line = 0;      ///< Line from 1 in a text; 0 otherwise.
  std::size_t column = 0;    ///< Byte column from 1 in the line or argument.
  std::size_t argument = 0;  ///< Argument index from 0 (command line).
};

/**
 * @brief Where a value came from.
 * @ingroup imce_foundation
 */
struct ConfigOrigin {
  ConfigSource source = ConfigSource::kDefault;  ///< The kind of source.
  std::string name;          ///< The text's source name; empty otherwise.
  std::size_t line = 0;      ///< Line of the member's key (text); else 0.
  std::size_t column = 0;    ///< Column of the member's key (text); else 0.
  std::size_t argument = 0;  ///< Index of the option (command line).
};

/**
 * @brief A deprecated key named by an applied input.
 * @ingroup imce_foundation
 */
struct ConfigNotice {
  std::string key;      ///< The deprecated key.
  ConfigOrigin origin;  ///< Where it was named.
  std::string note;     ///< The schema's deprecation note.
};

/**
 * @brief Whether rendering shows sensitive values.
 * @ingroup imce_foundation
 */
enum class ConfigRedaction : std::uint8_t {
  kRedact,  ///< Sensitive values are written as "<redacted>".
  kReveal,  ///< Sensitive values are written as they are.
};

/**
 * @brief Options of a key besides its type, default and bounds.
 * @ingroup imce_foundation
 */
struct ConfigKeyOptions {
  bool sensitive = false;  ///< Redacted when rendered.
  /// Non-empty: the key is deprecated, with this note.
  std::string_view deprecation;
};

class Config;

namespace internal_foundation_io_config {
struct SchemaData;
struct ConfigData;
struct Access;
/// Deletes schema data.
struct SchemaDeleter {
  /// @param[in] data The data; may be null.
  void operator()(SchemaData* data) const noexcept;
};
/// Deletes configuration data.
struct ConfigDeleter {
  /// @param[in] data The data; may be null.
  void operator()(ConfigData* data) const noexcept;
};
}  // namespace internal_foundation_io_config

/**
 * @brief The declared keys of a configuration.
 *
 * Each Add function checks its arguments and, on a refusal, returns
 * ErrorCode::kInvalidArgument and leaves the schema unchanged: a key that
 * is not of the key grammar, reserved ("help"), already declared, a section
 * of a declared key or with a declared key as a section, or one key too
 * many (kMaxConfigKeys); a help text, deprecation note or choice that is
 * not valid UTF-8, holds a byte below 0x20 or is longer than
 * kMaxConfigTextBytes; bounds that are not finite or not ordered
 * (minimum > maximum); a default outside the bounds, longer than the
 * largest length, not valid UTF-8 or not among the choices; a largest
 * length above kMaxConfigStringBytes; no choices, more than
 * kMaxConfigChoices, an empty choice or a repeated one.
 *
 * Move-only.
 * @ingroup imce_foundation
 */
class ConfigSchema {
 public:
  /// An empty schema.
  ConfigSchema() noexcept;
  /// @param[in,out] other The schema moved from; it becomes empty.
  ConfigSchema(ConfigSchema&& other) noexcept;
  /// @param[in,out] other The schema moved from; it becomes empty.
  /// @return This schema.
  ConfigSchema& operator=(ConfigSchema&& other) noexcept;
  ConfigSchema(const ConfigSchema&) = delete;
  ConfigSchema& operator=(const ConfigSchema&) = delete;
  /// Destroys the schema.
  ~ConfigSchema();

  /**
   * @brief Declares a boolean key.
   * @param[in] key The key.
   * @param[in] default_value The default.
   * @param[in] help The help text.
   * @param[in] options Sensitivity and deprecation.
   * @return OK, kInvalidArgument (see the class description) or
   *   kAllocation.
   */
  [[nodiscard]] Status AddBool(std::string_view key, bool default_value,
                               std::string_view help,
                               ConfigKeyOptions options = {}) noexcept;
  /**
   * @brief Declares an integer key.
   * @param[in] key The key.
   * @param[in] default_value The default.
   * @param[in] minimum The smallest value accepted.
   * @param[in] maximum The largest value accepted.
   * @param[in] help The help text.
   * @param[in] options Sensitivity and deprecation.
   * @return OK, kInvalidArgument or kAllocation.
   */
  [[nodiscard]] Status AddInteger(std::string_view key,
                                  std::int64_t default_value,
                                  std::int64_t minimum, std::int64_t maximum,
                                  std::string_view help,
                                  ConfigKeyOptions options = {}) noexcept;
  /**
   * @brief Declares a number key.
   * @param[in] key The key.
   * @param[in] default_value The default.
   * @param[in] minimum The smallest value accepted, finite.
   * @param[in] maximum The largest value accepted, finite.
   * @param[in] help The help text.
   * @param[in] options Sensitivity and deprecation.
   * @return OK, kInvalidArgument or kAllocation.
   */
  [[nodiscard]] Status AddNumber(std::string_view key, double default_value,
                                 double minimum, double maximum,
                                 std::string_view help,
                                 ConfigKeyOptions options = {}) noexcept;
  /**
   * @brief Declares a string key.
   * @param[in] key The key.
   * @param[in] default_value The default.
   * @param[in] maximum_bytes The longest value accepted, in bytes.
   * @param[in] help The help text.
   * @param[in] options Sensitivity and deprecation.
   * @return OK, kInvalidArgument or kAllocation.
   */
  [[nodiscard]] Status AddString(std::string_view key,
                                 std::string_view default_value,
                                 std::size_t maximum_bytes,
                                 std::string_view help,
                                 ConfigKeyOptions options = {}) noexcept;
  /**
   * @brief Declares a choice key.
   * @param[in] key The key.
   * @param[in] default_value The default, one of `choices`.
   * @param[in] choices The accepted strings, in the order help lists them.
   * @param[in] help The help text.
   * @param[in] options Sensitivity and deprecation.
   * @return OK, kInvalidArgument or kAllocation.
   */
  [[nodiscard]] Status AddChoice(std::string_view key,
                                 std::string_view default_value,
                                 std::span<const std::string_view> choices,
                                 std::string_view help,
                                 ConfigKeyOptions options = {}) noexcept;

  /// @return The number of declared keys.
  [[nodiscard]] std::size_t size() const noexcept;

 private:
  friend struct internal_foundation_io_config::Access;
  std::unique_ptr<internal_foundation_io_config::SchemaData,
                  internal_foundation_io_config::SchemaDeleter>
      data_;
};

/**
 * @brief What a command line holds besides options.
 * @ingroup imce_foundation
 */
struct CommandLineRest {
  std::vector<std::string> positional;  ///< Positional arguments, in order.
  bool help = false;                    ///< Whether "--help" was given.
};

/**
 * @brief The values of a schema's keys with their origins.
 *
 * Made by MakeConfig(). Move-only; holds its own copy of the schema.
 * @ingroup imce_foundation
 */
class Config {
 public:
  /// @param[in,out] other The configuration moved from; it may only be
  ///   destroyed or assigned to.
  Config(Config&& other) noexcept;
  /// @param[in,out] other The configuration moved from.
  /// @return This configuration.
  Config& operator=(Config&& other) noexcept;
  Config(const Config&) = delete;
  Config& operator=(const Config&) = delete;
  /// Destroys the configuration.
  ~Config();

  /// @param[in] key The key.
  /// @return The value, kInvalidArgument for a key not in the schema, or
  ///   kInvalidState for a key of another type.
  [[nodiscard]] Result<bool> GetBool(std::string_view key) const noexcept;
  /// @param[in] key The key.
  /// @return The value, kInvalidArgument or kInvalidState.
  [[nodiscard]] Result<std::int64_t> GetInteger(
      std::string_view key) const noexcept;
  /// @param[in] key The key.
  /// @return The value, kInvalidArgument or kInvalidState.
  [[nodiscard]] Result<double> GetNumber(std::string_view key) const noexcept;
  /// @param[in] key A string or choice key.
  /// @return A view valid until the next successful Apply call on this
  ///   configuration (which replaces every value, changed or not), an
  ///   assignment to it, or its destruction (a configuration moved from
  ///   passes its values, and the view, to the one it is moved into);
  ///   kInvalidArgument or kInvalidState.
  [[nodiscard]] Result<std::string_view> GetString(
      std::string_view key) const noexcept;
  /// @param[in] key The key.
  /// @return Where its value came from, kInvalidArgument or kAllocation.
  [[nodiscard]] Result<ConfigOrigin> OriginOf(
      std::string_view key) const noexcept;
  /// @return The notices of every applied input, in order.
  [[nodiscard]] const std::vector<ConfigNotice>& notices() const noexcept;

 private:
  friend struct internal_foundation_io_config::Access;
  Config() noexcept;
  std::unique_ptr<internal_foundation_io_config::ConfigData,
                  internal_foundation_io_config::ConfigDeleter>
      data_;
};

/**
 * @brief A configuration holding every default of a schema.
 * @param[in] schema The schema, copied.
 * @return The configuration, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<Config> MakeConfig(const ConfigSchema& schema) noexcept;

/**
 * @brief Validates a configuration text and applies it.
 * @param[in,out] config The configuration, unchanged when the input is
 *   refused.
 * @param[in] text The text (see the file description).
 * @param[in] source_name The name its origins carry, valid UTF-8 of at
 *   most kMaxConfigTextBytes bytes.
 * @param[out] diagnostic Where a refusal is described; may be null.
 *   Reset when the call succeeds.
 * @return OK, kConfiguration for a refused text, kInvalidArgument for a
 *   bad source name, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status ApplyConfigText(Config& config, std::string_view text,
                                     std::string_view source_name,
                                     ConfigDiagnostic* diagnostic) noexcept;

/**
 * @brief Reads a configuration file and applies it as ApplyConfigText()
 *   does, with the path as source name.
 * @param[in,out] config The configuration, unchanged when the file is
 *   refused or cannot be read.
 * @param[in] path The file.
 * @param[out] diagnostic Where a refusal is described; may be null.
 * @return OK, kConfiguration (a file over kMaxConfigBytes is kTooLarge),
 *   kInvalidArgument for a path that is not valid UTF-8, holds a NUL or
 *   is longer than kMaxConfigTextBytes, kIo, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status ApplyConfigFile(Config& config,
                                     const std::filesystem::path& path,
                                     ConfigDiagnostic* diagnostic) noexcept;

/**
 * @brief Validates a command line and applies it.
 * @param[in,out] config The configuration, unchanged when the input is
 *   refused.
 * @param[in] arguments The arguments without the program name.
 * @param[out] rest Positional arguments and the help request; may be null
 *   when the caller takes none. Written only on success.
 * @param[out] diagnostic Where a refusal is described; may be null.
 * @return OK, kConfiguration for a refused command line, or kAllocation.
 * @note With `rest` null, a positional argument or "--help" is refused as
 *   ConfigRefusal::kUnexpectedValue.
 * @ingroup imce_foundation
 */
[[nodiscard]] Status ApplyCommandLine(
    Config& config, std::span<const std::string_view> arguments,
    CommandLineRest* rest, ConfigDiagnostic* diagnostic) noexcept;

/**
 * @brief Writes the configuration as canonical JSON text (see the file
 *   description).
 * @param[in] config The configuration.
 * @param[in] redaction Whether sensitive values are shown.
 * @return The text, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> WriteConfigJson(
    const Config& config, ConfigRedaction redaction) noexcept;

/**
 * @brief Lists every key, in byte order, one line each:
 *   `KEY = VALUE (ORIGIN)` followed by a line feed, where VALUE is the
 *   value as WriteConfigJson() writes it (or "<redacted>") and ORIGIN is
 *   `default`, `text NAME line L column C` with NAME as a JSON string, or
 *   `command line argument N`.
 * @param[in] config The configuration.
 * @param[in] redaction Whether sensitive values are shown.
 * @return The text, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> RenderConfig(
    const Config& config, ConfigRedaction redaction) noexcept;

/**
 * @brief Writes the command-line help of a schema.
 *
 * The text is "Options:\n", then "  --help\n      Show this help.\n", then
 * one block per key in byte order of key:
 *
 *     "  --KEY" FORM "\n"
 *     "      " HELP "\n"
 *     "      " RULE "; default " DEFAULT "\n"   (not sensitive)
 *     "      sensitive " TYPE "; default hidden\n"   (sensitive)
 *     [ "      deprecated: " NOTE "\n" ]
 *
 * FORM is "[=true|false]" (boolean), "=<integer>", "=<number>",
 * "=<string>" or "=<choice>"; RULE is "boolean", "integer in [MIN, MAX]",
 * "number in [MIN, MAX]", "string of at most N bytes" or "one of A, B, C"
 * (choices in declared order); TYPE is "boolean", "integer", "number",
 * "string" or "choice"; values are written as WriteConfigJson() writes
 * them.
 * @param[in] schema The schema.
 * @return The text, or kAllocation.
 * @ingroup imce_foundation
 */
[[nodiscard]] Result<std::string> RenderConfigHelp(
    const ConfigSchema& schema) noexcept;

}  // namespace imce

#endif  // IMCE_FOUNDATION_IO_CONFIG_CONFIG_H_
