// SPDX-License-Identifier: Apache-2.0
// What the validator of foundation.records (schema.cc) needs of value.cc
// beyond the public interface: exact comparison of numbers, the UTF-8
// check and the length of a string in code points.
#ifndef IMCE_FOUNDATION_RECORDS_SRC_VALUE_INTERNAL_H_
#define IMCE_FOUNDATION_RECORDS_SRC_VALUE_INTERNAL_H_

#include <cstddef>
#include <string_view>

#include "imce/foundation/records/value.h"

namespace imce::internal_foundation_records_value {

// -1, 0 or 1 as the exact value of number `a` is below, equal to or above
// that of number `b` (both RecordKind::kNumber; 0 and -0 are equal).
int CompareNumbers(const RecordValue& a, const RecordValue& b) noexcept;

// Whether `text` is valid UTF-8 (no surrogates, nothing above U+10FFFF).
bool IsUtf8(std::string_view text) noexcept;

// The number of code points of valid UTF-8 text.
std::size_t CodePointCount(std::string_view utf8) noexcept;

}  // namespace imce::internal_foundation_records_value

#endif  // IMCE_FOUNDATION_RECORDS_SRC_VALUE_INTERNAL_H_
