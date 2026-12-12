# SPDX-License-Identifier: Apache-2.0
r"""Structural validator of the IMCE contracts (ADR 0005).

Validates problem specifications, method cards and run records against the
versioned JSON Schemas in ``contracts/schemas/<version>/``. It implements the
subset of JSON Schema 2020-12 that the schemas use and refuses a schema with
any other keyword, so no constraint is silently ignored. The profile is
deliberately narrow:

- one schema resource per file: ``$id`` and ``$schema`` only at the root;
- ``$ref`` to a registered ``$id``, optionally with a JSON Pointer fragment
  (RFC 6901, percent-decoded as a URI fragment);
- ``pattern`` in a portable regular-expression subset that has the same
  meaning in ECMA-262 (which JSON Schema prescribes) and here: literals,
  character classes, groups without ``(?``, alternation, quantifiers,
  ``^`` and ``$`` (end of input only, never before a final newline) and the
  ASCII escapes ``\d \w \D \W``; anything else (``.`` outside a class,
  ``\s``, whose meanings differ between the two, lookaround, flags,
  backreferences) is refused.

Documents are read as strict JSON: duplicate keys and the non-JSON tokens
``NaN`` and ``Infinity`` are refused. Numbers are kept as exact decimal
values (``decimal.Decimal`` for every number with a fraction or exponent),
so no rounding to binary floating point changes a schema decision: JSON
Schema compares numbers by their mathematical value.

Standard library only (docs/CODING_STANDARD.md section 3.13). Command line::

    python3 contracts/validator.py DOCUMENT.json [...]

Exit status 0 when every document is valid, 1 when one is invalid and 2
when one cannot be read.
"""

from __future__ import annotations

import json
import math
import re
import sys
from dataclasses import dataclass
from decimal import Decimal
from pathlib import Path
from typing import Any, Callable
from urllib.parse import unquote

DIALECT = "https://json-schema.org/draft/2020-12/schema"
SCHEMA_ROOT = Path(__file__).resolve().parent / "schemas"

# Keywords that carry no assertion.
ANNOTATIONS = frozenset({"$schema", "$id", "$comment", "$defs", "title", "description"})
# Keywords whose value is a schema, a list of schemas or a map of schemas.
SUBSCHEMA = frozenset({"additionalProperties", "items", "contains", "not", "if", "then",
                       "else"})
SUBSCHEMA_LISTS = frozenset({"allOf", "anyOf", "oneOf"})
SUBSCHEMA_MAPS = frozenset({"properties", "$defs"})
ASSERTIONS = frozenset({"$ref", "type", "enum", "const", "required", "minItems", "maxItems",
                        "uniqueItems", "minimum", "maximum", "exclusiveMinimum",
                        "minLength", "pattern"})
KEYWORDS = ANNOTATIONS | SUBSCHEMA | SUBSCHEMA_LISTS | SUBSCHEMA_MAPS | ASSERTIONS
TYPES = frozenset({"null", "boolean", "integer", "number", "string", "array", "object"})


class SchemaError(Exception):
    """A schema uses a keyword or reference this validator does not support."""


class DocumentError(Exception):
    """A document is not strict JSON."""


@dataclass(frozen=True)
class ValidationError:
    """One violated constraint.

    Attributes:
        pointer: JSON Pointer (RFC 6901) of the offending instance location.
        keyword: The schema keyword that failed.
        message: A human-readable explanation.
    """

    pointer: str
    keyword: str
    message: str

    def __str__(self) -> str:
        return f"{self.pointer or '/'}: {self.keyword}: {self.message}"


def _refuse_constant(name: str) -> Any:
    raise DocumentError(f"non-finite number {name} is not JSON")


def _no_duplicates(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise DocumentError(f"duplicate key {key!r}")
        result[key] = value
    return result


# Numbers outside this range are refused as unreadable rather than
# approximated: a number token of at most MAX_NUMBER_LENGTH characters whose
# decimal exponent, if any, is at most MAX_EXPONENT in magnitude.
MAX_NUMBER_LENGTH = 100
MAX_EXPONENT = 9999
_EXPONENT = re.compile(r"[eE]([+-]?[0-9]+)$")


def _parse_number(token: str) -> int | Decimal:
    if len(token) > MAX_NUMBER_LENGTH:
        raise DocumentError(f"number with more than {MAX_NUMBER_LENGTH} characters")
    exponent = _EXPONENT.search(token)
    if exponent is not None and abs(int(exponent.group(1))) > MAX_EXPONENT:
        raise DocumentError(f"number exponent beyond +-{MAX_EXPONENT}")
    if exponent is None and "." not in token:
        return int(token)
    return Decimal(token)


def loads(text: str) -> Any:
    """Parses strict JSON text, keeping numbers exact (see the module docstring).

    Raises:
        DocumentError: The text is not JSON, has a duplicate key, a
            non-finite token or a number outside the supported range.
    """
    try:
        return json.loads(text, object_pairs_hook=_no_duplicates,
                          parse_constant=_refuse_constant, parse_float=_parse_number,
                          parse_int=_parse_number)
    except json.JSONDecodeError as error:
        raise DocumentError(str(error)) from error


def load_json(path: Path) -> Any:
    """Reads a strict JSON document.

    Args:
        path: The file to read, UTF-8 encoded.

    Returns:
        The parsed value.

    Raises:
        DocumentError: The text is not JSON, has a duplicate key or a
            non-finite number.
    """
    try:
        return loads(Path(path).read_text(encoding="utf-8"))
    except (json.JSONDecodeError, UnicodeDecodeError) as error:
        raise DocumentError(f"{path}: {error}") from error


def _is_number(value: Any) -> bool:
    """A finite JSON number (an already-decoded inf or nan is not one)."""
    if isinstance(value, bool):
        return False
    if isinstance(value, int):
        return True
    if isinstance(value, Decimal):
        return value.is_finite()
    if isinstance(value, float):
        return math.isfinite(value)
    return False


def _is_integer(value: Any) -> bool:
    """JSON Schema integer: any number with a zero fractional part."""
    if not _is_number(value):
        return False
    if isinstance(value, int):
        return True
    if isinstance(value, float):
        return value.is_integer()
    return value == value.to_integral_value()


def _json_type(value: Any, name: str) -> bool:
    if name == "null":
        return value is None
    if name == "boolean":
        return isinstance(value, bool)
    if name == "number":
        return _is_number(value)
    if name == "integer":
        return _is_integer(value)
    if name == "string":
        return isinstance(value, str)
    if name == "array":
        return isinstance(value, list)
    return isinstance(value, dict)


def json_equal(left: Any, right: Any) -> bool:
    """JSON equality: numbers by value, booleans apart from numbers."""
    if _is_number(left) and _is_number(right):
        return left == right
    if isinstance(left, bool) or isinstance(right, bool):
        return isinstance(left, bool) and isinstance(right, bool) and left == right
    if isinstance(left, list) and isinstance(right, list):
        return len(left) == len(right) and all(map(json_equal, left, right))
    if isinstance(left, dict) and isinstance(right, dict):
        return left.keys() == right.keys() and all(json_equal(v, right[k])
                                                   for k, v in left.items())
    return type(left) is type(right) and left == right


def _escape(token: str) -> str:
    return token.replace("~", "~0").replace("/", "~1")


def _unescape(token: str) -> str:
    return token.replace("~1", "/").replace("~0", "~")


# Pattern subset (see the module docstring). Grammar:
#   alternative := sequence ("|" sequence)*
#   sequence    := (anchor | atom quantifier?)*
#   anchor      := "^" | "$"
#   atom        := literal | escape | class | "(" alternative ")"
#   quantifier  := "*" | "+" | "?" | "{" n "}" | "{" n ",}" | "{" n "," m "}"   (n <= m)
#   class       := "[" "^"? (class_char | class_char "-" class_char)+ "]"
# A quantifier may not follow another quantifier (no lazy or possessive
# forms) or an anchor. Literals exclude the syntax characters, which are
# written escaped. Repeat bounds are decimal without leading zeros and at
# most MAX_REPEAT; groups nest at most MAX_GROUP_DEPTH deep; a pattern has at
# most MAX_PATTERN_LENGTH characters. Matching is by code point, which is
# ECMA-262 with the u flag.
SYNTAX = frozenset("\\^$.|?*+()[]{}")
CLASS_ESCAPES = frozenset("dwDW")
LITERAL_ESCAPES = frozenset("\\^$.|?*+()[]{}/")
CLASS_LITERAL_ESCAPES = LITERAL_ESCAPES | {"-"}
QUANTIFIER = re.compile(r"\{(0|[1-9][0-9]*)(,(0|[1-9][0-9]*)?)?\}")
# Stated limits of the profile (ADR 0005), refused with SchemaError beyond.
MAX_PATTERN_LENGTH = 1000
MAX_REPEAT = 1000
MAX_GROUP_DEPTH = 32


class _PatternParser:
    """Checks a pattern against the portable grammar and translates it."""

    def __init__(self, pattern: str, where: str) -> None:
        self.text, self.where, self.index, self.depth = pattern, where, 0, 0

    def refuse(self, reason: str) -> SchemaError:
        return SchemaError(f"{self.where}: pattern {self.text!r} at {self.index}: {reason}")

    def peek(self) -> str:
        return self.text[self.index] if self.index < len(self.text) else ""

    def alternative(self) -> str:
        parts = [self.sequence()]
        while self.peek() == "|":
            self.index += 1
            parts.append(self.sequence())
        return "|".join(parts)

    def sequence(self) -> str:
        out = []
        while self.peek() not in ("", "|", ")"):
            char = self.peek()
            if char in "^$":
                self.index += 1
                out.append("^" if char == "^" else r"\Z")
                if self.peek() in ("*", "+", "?", "{"):
                    raise self.refuse("an anchor cannot be quantified")
                continue
            out.append(self.atom())
            out.append(self.quantifier())
        return "".join(out)

    def escape(self, allowed: frozenset[str]) -> str:
        self.index += 1
        char = self.peek()
        if char == "" or (char not in allowed and char not in CLASS_ESCAPES):
            raise self.refuse("escape outside the portable subset")
        self.index += 1
        return "\\" + char

    def atom(self) -> str:
        char = self.peek()
        if char == "\\":
            return self.escape(LITERAL_ESCAPES)
        if char == "[":
            return self.char_class()
        if char == "(":
            self.index += 1
            if self.peek() == "?":
                raise self.refuse("'(?' groups are outside the portable subset")
            self.depth += 1
            if self.depth > MAX_GROUP_DEPTH:
                raise self.refuse(f"groups nested deeper than {MAX_GROUP_DEPTH}")
            inner = self.alternative()
            self.depth -= 1
            if self.peek() != ")":
                raise self.refuse("unbalanced group")
            self.index += 1
            return f"({inner})"
        if char in SYNTAX:
            raise self.refuse(f"unescaped {char!r} is outside the portable subset")
        self.index += 1
        return re.escape(char)

    def quantifier(self) -> str:
        char = self.peek()
        if char in ("*", "+", "?"):
            self.index += 1
            quantifier = char
        elif char == "{":
            match = QUANTIFIER.match(self.text, self.index)
            if match is None:
                raise self.refuse("malformed quantifier")
            low, high = match.group(1), match.group(3)
            if max(int(low), int(high or 0)) > MAX_REPEAT:
                raise self.refuse(f"repeat bound above {MAX_REPEAT}")
            if high is not None and int(high) < int(low):
                raise self.refuse("quantifier bounds out of order")
            self.index = match.end()
            quantifier = match.group(0)
        else:
            return ""
        if self.peek() in ("*", "+", "?", "{"):
            raise self.refuse("lazy, possessive or repeated quantifiers are not portable")
        return quantifier

    def class_char(self) -> tuple[str, str | None]:
        """One class member: (translated text, literal character or None)."""
        char = self.peek()
        if char == "\\":
            text = self.escape(CLASS_LITERAL_ESCAPES)
            return text, None if text[1] in CLASS_ESCAPES else text[1]
        if char in ("", "[", "]", "^", "-"):
            raise self.refuse("this character is written escaped in a class")
        self.index += 1
        return re.escape(char), char

    def char_class(self) -> str:
        self.index += 1
        out = ["["]
        if self.peek() == "^":
            self.index += 1
            out.append("^")
        members = 0
        while self.peek() != "]":
            text, low = self.class_char()
            if self.peek() == "-" and self.text[self.index + 1:self.index + 2] != "]":
                self.index += 1
                high_text, high = self.class_char()
                if low is None or high is None or ord(high) < ord(low):
                    raise self.refuse("malformed class range")
                text = f"{text}-{high_text}"
            out.append(text)
            members += 1
        if members == 0:
            raise self.refuse("empty class")
        self.index += 1
        out.append("]")
        return "".join(out)


def _compile_pattern(pattern: Any, where: str) -> "re.Pattern[str]":
    """Compiles a pattern of the portable subset with its ECMA-262 meaning.

    Raises:
        SchemaError: The pattern is outside the portable grammar.
    """
    if not isinstance(pattern, str) or len(pattern) > MAX_PATTERN_LENGTH:
        raise SchemaError(f"{where}: a pattern is a string of at most "
                          f"{MAX_PATTERN_LENGTH} characters")
    parser = _PatternParser(pattern, where)
    translated = parser.alternative()
    if parser.index != len(pattern):
        raise parser.refuse("unbalanced ')'")
    try:
        return re.compile(translated, re.ASCII)
    except re.error as error:
        raise SchemaError(f"{where}: {error}") from error


# RFC 3986 section 3.5: fragment = *( pchar / "/" / "?" ).
FRAGMENT = re.compile(r"(?:[A-Za-z0-9\-._~!$&'()*+,;=:@/?]|%[0-9A-Fa-f]{2})*")


def _check_schema(schema: Any, where: str, root: bool = False,
                  locations: set[tuple[str, ...]] | None = None,
                  path: tuple[str, ...] = ()) -> None:
    """Refuses a schema that uses anything outside the supported subset.

    Collects in ``locations`` the JSON Pointer token paths of every checked
    schema, the only places a ``$ref`` may point to.
    """
    if locations is None:
        locations = set()
    locations.add(path)
    if isinstance(schema, bool):
        return
    if not isinstance(schema, dict):
        raise SchemaError(f"{where}: a schema is an object or a boolean")
    for keyword, value in schema.items():
        if keyword not in KEYWORDS:
            raise SchemaError(f"{where}: unsupported keyword {keyword!r}")
        at = f"{where}/{_escape(keyword)}"
        here = path + (keyword,)
        if keyword in SUBSCHEMA:
            _check_schema(value, at, False, locations, here)
        elif keyword in SUBSCHEMA_LISTS:
            if not isinstance(value, list) or not value:
                raise SchemaError(f"{at}: a non-empty list of schemas")
            for index, item in enumerate(value):
                _check_schema(item, f"{at}/{index}", False, locations, here + (str(index),))
        elif keyword in SUBSCHEMA_MAPS:
            if not isinstance(value, dict):
                raise SchemaError(f"{at}: a map of schemas")
            for name, item in value.items():
                _check_schema(item, f"{at}/{_escape(name)}", False, locations, here + (name,))
        elif keyword == "type":
            names = value if isinstance(value, list) else [value]
            if not names or any(n not in TYPES for n in names):
                raise SchemaError(f"{at}: unknown type {value!r}")
        elif keyword == "enum" and not isinstance(value, list):
            raise SchemaError(f"{at}: enum is a list")
        elif keyword == "required" and not (isinstance(value, list)
                                            and all(isinstance(v, str) for v in value)):
            raise SchemaError(f"{at}: required is a list of names")
        elif keyword in {"minItems", "maxItems", "minLength"} and not (
                _is_integer(value) and value >= 0):
            raise SchemaError(f"{at}: a non-negative integer")
        elif keyword in {"minimum", "maximum", "exclusiveMinimum"} and not _is_number(value):
            raise SchemaError(f"{at}: a number")
        elif keyword == "uniqueItems" and not isinstance(value, bool):
            raise SchemaError(f"{at}: a boolean")
        elif keyword == "pattern":
            _compile_pattern(value, at)
        elif keyword in {"$ref", "$id", "$schema"} and not isinstance(value, str):
            raise SchemaError(f"{at}: a string")
        if keyword in {"$id", "$schema"} and not root:
            raise SchemaError(f"{at}: embedded schema resources are not supported")


class Registry:
    """A set of schemas addressed by their ``$id``."""

    def __init__(self) -> None:
        self._schemas: dict[str, Any] = {}
        self._locations: dict[str, set[tuple[str, ...]]] = {}
        self._references_checked = False

    @classmethod
    def load(cls, root: Path = SCHEMA_ROOT) -> "Registry":
        """Loads every ``<version>/<contract>.schema.json`` below ``root``."""
        registry = cls()
        for path in sorted(Path(root).glob("*/*.schema.json")):
            registry.add(load_json(path))
        return registry

    def add(self, schema: dict[str, Any]) -> None:
        """Adds a schema after checking it uses only the supported subset."""
        if not isinstance(schema, dict) or schema.get("$schema") != DIALECT:
            raise SchemaError(f"a schema declares $schema {DIALECT}")
        uri = schema.get("$id")
        if not isinstance(uri, str) or "#" in uri or uri in self._schemas:
            raise SchemaError(f"missing, fragment or duplicate $id {uri!r}")
        locations: set[tuple[str, ...]] = set()
        _check_schema(schema, uri, True, locations)
        self._schemas[uri] = schema
        self._locations[uri] = locations
        self._references_checked = False

    def check_references(self) -> None:
        """Resolves every ``$ref`` of every registered schema, used or not.

        Runs before any validation, once all schemas are registered, so a
        reference to a schema registered later is allowed.

        Raises:
            SchemaError: A reference does not resolve to a checked schema
                location.
        """
        for uri, locations in self._locations.items():
            for path in locations:
                node: Any = self._schemas[uri]
                for token in path:
                    node = node[int(token)] if isinstance(node, list) else node[token]
                if isinstance(node, dict) and "$ref" in node:
                    self._resolve(node["$ref"], uri)
        self._references_checked = True

    def _resolve(self, ref: str, base: str) -> tuple[Any, str]:
        uri, _, fragment = ref.partition("#")
        uri = uri or base
        if uri not in self._schemas:
            raise SchemaError(f"unresolvable $ref {ref!r}")
        target: Any = self._schemas[uri]
        if not fragment:
            return target, uri
        # A URI fragment (RFC 3986): only well-formed percent escapes, then a
        # JSON Pointer (RFC 6901): "~" only as "~0" or "~1".
        if not FRAGMENT.fullmatch(fragment):
            raise SchemaError(f"$ref fragment is not an RFC 3986 fragment: {ref!r}")
        try:
            pointer = unquote(fragment, errors="strict")
        except UnicodeDecodeError as error:
            raise SchemaError(f"malformed percent escape in $ref {ref!r}") from error
        if not pointer.startswith("/") or re.search(r"~(?![01])", pointer):
            raise SchemaError(f"$ref fragment is not a JSON Pointer: {ref!r}")
        tokens = tuple(_unescape(t) for t in pointer[1:].split("/"))
        if tokens not in self._locations[uri]:
            raise SchemaError(f"$ref {ref!r} does not name a checked schema location")
        for token in tokens:
            target = target[int(token)] if isinstance(target, list) else target[token]
        return target, uri

    def validate(self, instance: Any, uri: str) -> list[ValidationError]:
        """Validates ``instance`` against the schema with ``$id`` ``uri``.

        Raises:
            SchemaError: A registered schema has an unresolvable reference.
        """
        if not self._references_checked:
            self.check_references()
        schema, base = self._resolve(uri, uri)
        errors: list[ValidationError] = []
        self._apply(instance, schema, base, "", errors.append)
        return errors

    def validate_document(self, document: Any) -> list[ValidationError]:
        """Validates a contract document against the schema it names.

        The schema is chosen by the document's ``contract`` and ``version``.
        An unknown contract or version is reported as an error at that field.

        Raises:
            SchemaError: A registered schema has an unresolvable reference
                (checked first, whatever the document).
        """
        if not self._references_checked:
            self.check_references()
        if not isinstance(document, dict):
            return [ValidationError("", "type", "a contract document is an object")]
        contract, version = document.get("contract"), document.get("version")
        if not isinstance(contract, str) or not any(
                u.startswith(f"urn:imce:contract:{contract}:") for u in self._schemas):
            return [ValidationError("/contract", "contract", f"unknown contract {contract!r}")]
        uri = f"urn:imce:contract:{contract}:{version}"
        if not isinstance(version, str) or uri not in self._schemas:
            return [ValidationError("/version", "version",
                                    f"unsupported version {version!r} of {contract}")]
        return self.validate(document, uri)

    def _valid(self, instance: Any, schema: Any, base: str) -> bool:
        errors: list[ValidationError] = []
        self._apply(instance, schema, base, "", errors.append)
        return not errors

    def _apply(self, instance: Any, schema: Any, base: str, pointer: str,
               report: Callable[[ValidationError], None]) -> None:
        def fail(keyword: str, message: str, at: str = pointer) -> None:
            report(ValidationError(at, keyword, message))

        if schema is True:
            return
        if schema is False:
            fail("false", "no value is allowed here")
            return
        if "$ref" in schema:
            target, target_base = self._resolve(schema["$ref"], base)
            self._apply(instance, target, target_base, pointer, report)
        if "type" in schema:
            names = schema["type"] if isinstance(schema["type"], list) else [schema["type"]]
            if not any(_json_type(instance, n) for n in names):
                fail("type", f"expected {' or '.join(names)}")
        if "enum" in schema and not any(json_equal(instance, v) for v in schema["enum"]):
            fail("enum", f"{instance!r} is not one of {schema['enum']!r}")
        if "const" in schema and not json_equal(instance, schema["const"]):
            fail("const", f"{instance!r} is not {schema['const']!r}")
        if _is_number(instance):
            if "minimum" in schema and instance < schema["minimum"]:
                fail("minimum", f"{instance!r} < {schema['minimum']!r}")
            if "maximum" in schema and instance > schema["maximum"]:
                fail("maximum", f"{instance!r} > {schema['maximum']!r}")
            if "exclusiveMinimum" in schema and instance <= schema["exclusiveMinimum"]:
                fail("exclusiveMinimum", f"{instance!r} <= {schema['exclusiveMinimum']!r}")
        if isinstance(instance, str):
            if "minLength" in schema and len(instance) < schema["minLength"]:
                fail("minLength", f"shorter than {schema['minLength']}")
            if "pattern" in schema and _compile_pattern(schema["pattern"], "pattern").search(
                    instance) is None:
                fail("pattern", f"{instance!r} does not match {schema['pattern']!r}")
        if isinstance(instance, list):
            if "minItems" in schema and len(instance) < schema["minItems"]:
                fail("minItems", f"fewer than {schema['minItems']} items")
            if "maxItems" in schema and len(instance) > schema["maxItems"]:
                fail("maxItems", f"more than {schema['maxItems']} items")
            if schema.get("uniqueItems") and any(
                    json_equal(a, b) for i, a in enumerate(instance) for b in instance[i + 1:]):
                fail("uniqueItems", "items are not unique")
            if "items" in schema:
                for index, item in enumerate(instance):
                    self._apply(item, schema["items"], base, f"{pointer}/{index}", report)
            if "contains" in schema and not any(self._valid(item, schema["contains"], base)
                                                for item in instance):
                fail("contains", "no item matches")
        if isinstance(instance, dict):
            for name in schema.get("required", []):
                if name not in instance:
                    fail("required", f"missing {name!r}")
            properties = schema.get("properties", {})
            for name, value in instance.items():
                at = f"{pointer}/{_escape(name)}"
                if name in properties:
                    self._apply(value, properties[name], base, at, report)
                elif "additionalProperties" in schema:
                    if schema["additionalProperties"] is False:
                        fail("additionalProperties", f"field {name!r} is not allowed", at)
                    else:
                        self._apply(value, schema["additionalProperties"], base, at, report)
        for sub in schema.get("allOf", []):
            self._apply(instance, sub, base, pointer, report)
        if "anyOf" in schema and not any(self._valid(instance, s, base)
                                         for s in schema["anyOf"]):
            fail("anyOf", "no alternative matches")
        if "oneOf" in schema:
            matches = sum(self._valid(instance, s, base) for s in schema["oneOf"])
            if matches != 1:
                fail("oneOf", f"{matches} alternatives match, expected exactly 1")
        if "not" in schema and self._valid(instance, schema["not"], base):
            fail("not", "matches a forbidden schema")
        if "if" in schema:
            branch = "then" if self._valid(instance, schema["if"], base) else "else"
            if branch in schema:
                self._apply(instance, schema[branch], base, pointer, report)


def main(argv: list[str]) -> int:
    """Validates each named document; see the module docstring."""
    if not argv:
        print("usage: validator.py DOCUMENT.json [...]", file=sys.stderr)
        return 2
    registry = Registry.load()
    status = 0
    for name in argv:
        try:
            errors = registry.validate_document(load_json(Path(name)))
        except (OSError, DocumentError) as error:
            print(f"{name}: unreadable: {error}")
            return 2
        if errors:
            status = 1
            for error in errors:
                print(f"{name}: {error}")
        else:
            print(f"{name}: valid")
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
