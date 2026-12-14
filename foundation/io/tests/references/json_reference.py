# SPDX-License-Identifier: Apache-2.0
"""Independent references for the number writing of foundation.io's JSON
(CTX-F-IO A1).

Writes tests/json_reference.h: doubles (as 64-bit patterns) and the
canonical text json.h specifies for each, computed here without the code
under test. Python's repr gives the shortest decimal that reads back as the
same double (David Gay's algorithm); this script lays those digits out as
std::to_chars does with no format argument: the shorter of the fixed and
the scientific (printf %e style, exponent of at least two digits) forms,
fixed on a tie, where the fixed form of an integral value is its exact
integer (as printf %.0f writes it); then ".0" is appended when the text has neither a point nor
an exponent. Each text is checked here to read back (float()) as the same
double, so a wrong reference fails before it is written.

    python3 json_reference.py           writes the header
    python3 json_reference.py --check   fails unless the header is current
"""

import argparse
import decimal
import math
import pathlib
import platform
import random
import struct
import sys

SEED = 20261216
COUNT_RANDOM_BITS = 400
COUNT_RANDOM_DECIMAL = 400
HEADER = pathlib.Path(__file__).resolve().parent.parent / "json_reference.h"
VERSION_PREFIX = "// Generated with Python "


def bits_of(value):
    return struct.unpack("<Q", struct.pack("<d", value))[0]


def value_of(bits):
    return struct.unpack("<d", struct.pack("<Q", bits))[0]


def canonical(value):
    """The canonical JSON text of a finite double."""
    sign = "-" if math.copysign(1.0, value) < 0 else ""
    if value == 0:
        digits, exponent = "0", 0
    else:
        t = decimal.Decimal(repr(abs(value))).normalize().as_tuple()
        digits = "".join(str(d) for d in t.digits)
        # value = 0.digits... ; scientific exponent of the first digit
        exponent = t.exponent + len(digits) - 1
    n = len(digits)
    rest = digits[1:]
    scientific = digits[0] + ("." + rest if rest else "")
    scientific += "e" + ("-" if exponent < 0 else "+") + f"{abs(exponent):02d}"
    if exponent >= n - 1:
        # An integral value: the fixed form has all its digits, exactly.
        fixed = str(int(abs(value)))
    elif exponent >= 0:
        fixed = digits[: exponent + 1] + "." + digits[exponent + 1 :]
    else:
        fixed = "0." + "0" * (-exponent - 1) + digits
    text = sign + (fixed if len(fixed) <= len(scientific) else scientific)
    if "." not in text and "e" not in text:
        text += ".0"
    return text


def values():
    special = [
        0.0, -0.0, 1.0, -1.0, 0.1, 0.5, 2.0 / 3.0, 100.0, 1e15, 1e16,
        123456789012345680.0, 1e21, 1e22, 1e23, 1.5e-7, 1e-5, 0.0001,
        0.001, 2.0**53, 2.0**53 + 2.0, 2.0**64, 2.0**-1074, 2.0**-1022,
        sys.float_info.max, sys.float_info.epsilon, 1.7976931348623157e308,
        -2.5e-308, 299792458.0, 6.02214076e23, 1e100, 1e-100,
    ]
    generator = random.Random(SEED)
    result = list(special)
    while len(result) < len(special) + COUNT_RANDOM_BITS:
        value = value_of(generator.getrandbits(64))
        if math.isfinite(value):
            result.append(value)
    for _ in range(COUNT_RANDOM_DECIMAL):
        # Short decimals of every magnitude used by data files, where the
        # choice between fixed and scientific matters.
        digits = generator.randint(1, 10**generator.randint(1, 17))
        value = float(f"{digits}e{generator.randint(-25, 25)}")
        result.append(-value if generator.getrandbits(1) else value)
    return result


def header():
    rows = []
    for value in values():
        text = canonical(value)
        if bits_of(float(text)) != bits_of(value):
            raise SystemExit(f"{text!r} does not read back as {value!r}")
        rows.append(f'    {{0x{bits_of(value):016x}U, "{text}"}},')
    version = (f"{VERSION_PREFIX}{platform.python_version()}\n")
    return (
        "// SPDX-License-Identifier: Apache-2.0\n" + version +
        f"// by tests/references/json_reference.py (seed {SEED}); do not edit.\n"
        "// Doubles and the canonical JSON text of each, computed without the\n"
        "// code under test.\n"
        "// clang-format off\n"
        "#ifndef IMCE_FOUNDATION_IO_TESTS_JSON_REFERENCE_H_\n"
        "#define IMCE_FOUNDATION_IO_TESTS_JSON_REFERENCE_H_\n\n"
        "#include <cstdint>\n#include <string_view>\n\n"
        "namespace imce::internal_foundation_io_json_test {\n\n"
        "// A double, as its IEEE 754 binary64 bit pattern, and its text.\n"
        "struct NumberText {\n  std::uint64_t bits;\n  std::string_view text;\n};\n\n"
        "inline constexpr NumberText kNumberTexts[] = {\n" + "\n".join(rows) +
        "\n};\n\n}  // namespace imce::internal_foundation_io_json_test\n\n"
        "// clang-format on\n#endif  // IMCE_FOUNDATION_IO_TESTS_JSON_REFERENCE_H_\n"
    )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    text = header()
    if args.check:
        def strip(s):
            return [l for l in s.splitlines() if not l.startswith(VERSION_PREFIX)]
        if strip(HEADER.read_text()) != strip(text):
            raise SystemExit(f"{HEADER} is not current")
        return
    HEADER.write_text(text)


if __name__ == "__main__":
    main()
