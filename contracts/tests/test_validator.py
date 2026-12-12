# SPDX-License-Identifier: Apache-2.0
"""Tests of the structural validator against JSON Schema 2020-12 semantics.

The expected results are taken from the JSON Schema 2020-12 validation
specification (sections 6.1-6.5 of draft-bhutton-json-schema-validation-01
and 10.2-10.3 of draft-bhutton-json-schema-01), not from the validator.
Each case states the rule it checks.
"""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import validator  # noqa: E402

DIALECT = "https://json-schema.org/draft/2020-12/schema"


def check(schema: object, instance: object) -> list[validator.ValidationError]:
    """Validates ``instance`` against a stand-alone ``schema``."""
    registry = validator.Registry()
    registry.add({"$schema": DIALECT, "$id": "urn:test:root", **schema}
                 if isinstance(schema, dict) else schema)
    return registry.validate(instance, "urn:test:root")


class TypeKeyword(unittest.TestCase):
    """6.1.1 type; the data model of section 4.2.1 of the core spec."""

    def test_integer_accepts_a_number_with_zero_fraction(self) -> None:
        self.assertEqual(check({"type": "integer"}, 1.0), [])
        self.assertEqual(check({"type": "integer"}, 3), [])

    def test_integer_rejects_a_fraction_and_booleans(self) -> None:
        self.assertTrue(check({"type": "integer"}, 1.5))
        self.assertTrue(check({"type": "integer"}, True))

    def test_number_rejects_booleans_and_strings(self) -> None:
        self.assertTrue(check({"type": "number"}, False))
        self.assertTrue(check({"type": "number"}, "1"))
        self.assertEqual(check({"type": "number"}, 2), [])

    def test_type_list_accepts_any_listed_type(self) -> None:
        schema = {"type": ["number", "null"]}
        self.assertEqual(check(schema, None), [])
        self.assertEqual(check(schema, 0.5), [])
        self.assertTrue(check(schema, "x"))

    def test_object_array_string_null_boolean(self) -> None:
        self.assertEqual(check({"type": "object"}, {}), [])
        self.assertTrue(check({"type": "object"}, []))
        self.assertEqual(check({"type": "array"}, []), [])
        self.assertTrue(check({"type": "array"}, {}))
        self.assertEqual(check({"type": "string"}, ""), [])
        self.assertEqual(check({"type": "null"}, None), [])
        self.assertTrue(check({"type": "null"}, 0))
        self.assertEqual(check({"type": "boolean"}, True), [])
        self.assertTrue(check({"type": "boolean"}, 1))


class EqualityKeywords(unittest.TestCase):
    """6.1.2 enum and 6.1.3 const use JSON equality (4.2.2 of the core spec)."""

    def test_numbers_compare_by_value(self) -> None:
        self.assertEqual(check({"const": 1}, 1.0), [])
        self.assertEqual(check({"enum": [2.0]}, 2), [])

    def test_booleans_are_not_numbers(self) -> None:
        self.assertTrue(check({"const": 1}, True))
        self.assertTrue(check({"enum": [0]}, False))

    def test_strings_compare_exactly(self) -> None:
        self.assertEqual(check({"enum": ["Posterior estimate"]}, "Posterior estimate"), [])
        self.assertTrue(check({"enum": ["Posterior estimate"]}, "posterior_estimate"))
        self.assertTrue(check({"const": "a"}, "a "))

    def test_structures_compare_deeply(self) -> None:
        self.assertEqual(check({"const": {"a": [1, 2]}}, {"a": [1.0, 2]}), [])
        self.assertTrue(check({"const": {"a": [1, 2]}}, {"a": [2, 1]}))
        self.assertTrue(check({"const": {"a": 1}}, {"a": 1, "b": 2}))


class NumericKeywords(unittest.TestCase):
    """6.2 numeric keywords; they ignore non-numbers."""

    def test_exclusive_minimum(self) -> None:
        self.assertTrue(check({"exclusiveMinimum": 0}, 0))
        self.assertEqual(check({"exclusiveMinimum": 0}, 1e-300), [])

    def test_minimum_and_maximum_are_inclusive(self) -> None:
        self.assertEqual(check({"minimum": 0, "maximum": 2}, 0), [])
        self.assertEqual(check({"minimum": 0, "maximum": 2}, 2), [])
        self.assertTrue(check({"minimum": 0}, -1))
        self.assertTrue(check({"maximum": 2}, 2.5))

    def test_ignored_for_other_types(self) -> None:
        self.assertEqual(check({"minimum": 0}, "-1"), [])


class StringKeywords(unittest.TestCase):
    """6.3 string keywords; pattern is an unanchored ECMA-262 regex (6.3.3)."""

    def test_pattern_is_unanchored_search(self) -> None:
        self.assertEqual(check({"pattern": "b"}, "abc"), [])
        self.assertTrue(check({"pattern": "^b"}, "abc"))

    def test_dollar_is_end_of_input_only(self) -> None:
        # ECMA-262 without the m flag: $ does not match before a final newline.
        self.assertEqual(check({"pattern": "^[0-9a-f]{3}$"}, "abc"), [])
        self.assertTrue(check({"pattern": "^[0-9a-f]{3}$"}, "abc\n"))
        self.assertTrue(check({"pattern": "^a$|^b$"}, "a\n"))
        self.assertEqual(check({"pattern": "^a$|^b$"}, "b"), [])

    def test_dollar_inside_a_class_is_a_literal(self) -> None:
        self.assertEqual(check({"pattern": "^[$]+$"}, "$$"), [])

    def test_class_escapes_are_ascii(self) -> None:
        # ECMA-262 \d is [0-9]; ARABIC-INDIC DIGIT THREE is not a match.
        self.assertTrue(check({"pattern": "^\\d$"}, "\u0663"))
        self.assertEqual(check({"pattern": "^\\d$"}, "3"), [])
        self.assertTrue(check({"pattern": "^\\w$"}, "\u00e9"))
        self.assertEqual(check({"pattern": "^[.]\\.$"}, ".."), [])

    def test_portable_grammar(self) -> None:
        # Quantifiers {n}, {n,}, {n,m}; groups; alternation; escaped syntax.
        self.assertEqual(check({"pattern": "^(ab){2}c{1,}d{0,1}$"}, "ababcc"), [])
        self.assertTrue(check({"pattern": "^(ab){2}$"}, "ab"))
        self.assertEqual(check({"pattern": "^\\{\\}\\($"}, "{}("), [])
        self.assertEqual(check({"pattern": "^[a\\-z]+$"}, "-az"), [])
        self.assertTrue(check({"pattern": "^[a\\-z]+$"}, "b"))
        self.assertEqual(check({"pattern": "^[^0-9]$"}, "x"), [])

    def test_matching_is_by_code_point(self) -> None:
        # ECMA-262 with the u flag: an astral character is one character.
        self.assertEqual(check({"pattern": "^[^a]$"}, "\U0001F600"), [])
        self.assertEqual(check({"minLength": 2}, "\U0001F600a"), [])
        self.assertTrue(check({"minLength": 2}, "\U0001F600"))

    def test_stated_pattern_limits(self) -> None:
        self.assertEqual(check({"pattern": "^a{1000}$"}, "a" * 1000), [])
        for pattern in ("a{1001}", "a{0,1001}", "a{01}", "a{1,02}", "(" * 33 + "a" + ")" * 33,
                        "(" * 350 + "a" + ")" * 350, "a" * 1001):
            with self.subTest(pattern=pattern[:12]), self.assertRaises(validator.SchemaError):
                check({"pattern": pattern}, "a")
        nested = "(" * 32 + "a" + ")" * 32
        self.assertEqual(check({"pattern": nested}, "a"), [])

    def test_non_portable_patterns_are_refused(self) -> None:
        for pattern in ("^a++$", "^a*?$", "^a{,2}$", "^a{2,1}$", "a{", "a}", "^*", "$+",
                        "(a", "a)", "[a", "[z-a]", "[a-]", "[-a]", "\\-", "(?<=a)b", "(?i)a", "\\Aa", "a\\Z", "\\bword", "(a)\\1",
                        "\\p{L}", "[]a]", "a.b", "\\s", "\\S"):
            with self.subTest(pattern=pattern), self.assertRaises(validator.SchemaError):
                check({"pattern": pattern}, "a")

    def test_min_length_counts_characters(self) -> None:
        self.assertTrue(check({"minLength": 1}, ""))
        self.assertEqual(check({"minLength": 1}, "ε"), [])


class ArrayKeywords(unittest.TestCase):
    """6.4 array keywords and 10.3.1 items / contains."""

    def test_items_applies_to_every_element(self) -> None:
        errors = check({"items": {"type": "number"}}, [1, "x", 3])
        self.assertEqual([e.pointer for e in errors], ["/1"])

    def test_min_and_max_items(self) -> None:
        self.assertTrue(check({"minItems": 1}, []))
        self.assertTrue(check({"maxItems": 2}, [1, 2, 3]))
        self.assertEqual(check({"maxItems": 2}, [1, 2]), [])

    def test_unique_items_uses_json_equality(self) -> None:
        self.assertTrue(check({"uniqueItems": True}, [1, 1.0]))
        self.assertEqual(check({"uniqueItems": True}, [1, True]), [])

    def test_contains_needs_one_match(self) -> None:
        schema = {"contains": {"const": False}}
        self.assertEqual(check(schema, [True, False]), [])
        self.assertTrue(check(schema, [True, None]))
        self.assertTrue(check(schema, []))


class ObjectKeywords(unittest.TestCase):
    """6.5 required, 10.3.2 properties and additionalProperties."""

    def test_required_reports_the_object(self) -> None:
        errors = check({"required": ["a"]}, {"b": 1})
        self.assertEqual([(e.pointer, e.keyword) for e in errors], [("", "required")])

    def test_additional_properties_false(self) -> None:
        schema = {"properties": {"a": {}}, "additionalProperties": False}
        self.assertEqual(check(schema, {"a": 1}), [])
        errors = check(schema, {"a": 1, "b": 2})
        self.assertEqual([(e.pointer, e.keyword) for e in errors],
                         [("/b", "additionalProperties")])

    def test_properties_report_nested_pointers(self) -> None:
        schema = {"properties": {"a/b": {"properties": {"c~d": {"type": "string"}}}}}
        errors = check(schema, {"a/b": {"c~d": 1}})
        self.assertEqual([e.pointer for e in errors], ["/a~1b/c~0d"])


class ExactNumbers(unittest.TestCase):
    """Numbers are compared by mathematical value (4.2.1 of the core spec)."""

    def doc(self, text: str) -> object:
        return validator.loads(text)

    def test_seventeen_digit_fraction_is_not_an_integer(self) -> None:
        self.assertTrue(check({"type": "integer"}, self.doc("1.00000000000000001")))
        self.assertEqual(check({"type": "integer"}, self.doc("1.0")), [])
        self.assertEqual(check({"type": "integer"}, self.doc("1e2")), [])

    def test_tiny_positive_number_stays_positive(self) -> None:
        self.assertEqual(check({"exclusiveMinimum": 0}, self.doc("1e-400")), [])
        self.assertTrue(check({"exclusiveMinimum": 0}, self.doc("-1e-400")))

    def test_huge_number_is_finite_and_integral(self) -> None:
        value = self.doc("1e400")
        self.assertEqual(check({"type": "integer", "maximum": 1e308}, value)[0].keyword,
                         "maximum")
        self.assertEqual(check({"type": "integer"}, value), [])

    def test_close_decimals_stay_distinct(self) -> None:
        # Both operands come from JSON text, so neither side is rounded.
        self.assertTrue(check({"maximum": 1}, self.doc("1.0000000000000000000001")))
        const = self.doc('{"const": 0.1}')
        self.assertTrue(check(const, self.doc("0.10000000000000001")))
        self.assertEqual(check(const, self.doc("0.1")), [])
        self.assertEqual(check(const, self.doc("1e-1")), [])
        self.assertEqual(check(self.doc('{"const": 1}'), self.doc("1.000")), [])

    def test_numbers_outside_the_supported_range_are_unreadable(self) -> None:
        # ADR 0005: at most 100 characters, exponent within +-9999; beyond
        # that the reader refuses the document instead of approximating.
        for text in ("9" * 101, "1e10000", "1e-10000", "1e1000000000000000000",
                     "0." + "1" * 99):
            with self.subTest(text=text[:20]), self.assertRaises(validator.DocumentError):
                self.doc(text)
        self.assertEqual(self.doc("9" * 100), int("9" * 100))
        self.assertEqual(check({"type": "integer"}, self.doc("1e9999")), [])
        self.assertTrue(check({"exclusiveMinimum": 0}, self.doc("-1e-9999")))

    def test_decoded_non_finite_values_are_not_numbers(self) -> None:
        for value in (float("inf"), float("-inf"), float("nan")):
            with self.subTest(value=value):
                self.assertTrue(check({"type": "number"}, value))


class KeywordOperands(unittest.TestCase):
    """Operands that must be non-negative integers accept 1.0, not 1.5 or true."""

    def test_integral_operands(self) -> None:
        for keyword, good, bad in (("minItems", [1], []), ("maxItems", [1], [1, 2]),
                                   ("minLength", "a", "")):
            with self.subTest(keyword=keyword):
                schema = {keyword: validator.loads("1.0")}
                self.assertEqual(check(schema, good), [])
                self.assertTrue(check(schema, bad))

    def test_fractional_negative_and_boolean_operands_are_refused(self) -> None:
        for operand in (1.5, -1, True):
            with self.subTest(operand=operand), self.assertRaises(validator.SchemaError):
                check({"minItems": operand}, [])


class Applicators(unittest.TestCase):
    """10.2 applicators: allOf, anyOf, oneOf, not, if/then/else."""

    def test_one_of_rejects_zero_and_two_matches(self) -> None:
        schema = {"oneOf": [{"type": "integer"}, {"minimum": 2}]}
        self.assertEqual(check(schema, 1), [])
        self.assertTrue(check(schema, 3))
        self.assertTrue(check(schema, 1.5))

    def test_any_of_and_all_of(self) -> None:
        self.assertEqual(check({"anyOf": [{"type": "string"}, {"minimum": 2}]}, 3), [])
        self.assertTrue(check({"anyOf": [{"type": "string"}, {"minimum": 2}]}, 1))
        self.assertTrue(check({"allOf": [{"type": "number"}, {"minimum": 2}]}, 1))

    def test_not(self) -> None:
        self.assertTrue(check({"not": {"const": "Reference error"}}, "Reference error"))
        self.assertEqual(check({"not": {"const": "Reference error"}}, "Indicator"), [])

    def test_if_then_else(self) -> None:
        schema = {"if": {"properties": {"k": {"const": "a"}}},
                  "then": {"required": ["x"]}, "else": {"required": ["y"]}}
        self.assertEqual(check(schema, {"k": "a", "x": 1}), [])
        self.assertTrue(check(schema, {"k": "a", "y": 1}))
        self.assertEqual(check(schema, {"k": "b", "y": 1}), [])
        self.assertTrue(check(schema, {"k": "b", "x": 1}))

    def test_then_without_if_is_ignored(self) -> None:
        self.assertEqual(check({"then": {"required": ["x"]}}, {}), [])

    def test_boolean_schemas(self) -> None:
        self.assertEqual(check({"properties": {"a": True}}, {"a": 1}), [])
        self.assertTrue(check({"properties": {"a": False}}, {"a": 1}))


class References(unittest.TestCase):
    """8.2.3.1 $ref: local and cross-document by $id, applied with siblings."""

    def test_local_ref(self) -> None:
        schema = {"$defs": {"p": {"exclusiveMinimum": 0}}, "$ref": "#/$defs/p"}
        self.assertEqual(check(schema, 1), [])
        self.assertTrue(check(schema, 0))

    def test_ref_applies_together_with_siblings(self) -> None:
        schema = {"$defs": {"n": {"type": "number"}}, "$ref": "#/$defs/n", "maximum": 1}
        self.assertTrue(check(schema, 2))
        self.assertTrue(check(schema, "a"))

    def test_cross_document_ref(self) -> None:
        registry = validator.Registry()
        registry.add({"$schema": DIALECT, "$id": "urn:test:a",
                      "$defs": {"pos": {"exclusiveMinimum": 0}}})
        registry.add({"$schema": DIALECT, "$id": "urn:test:b",
                      "properties": {"x": {"$ref": "urn:test:a#/$defs/pos"}}})
        self.assertEqual(registry.validate({"x": 1}, "urn:test:b"), [])
        errors = registry.validate({"x": -1}, "urn:test:b")
        self.assertEqual([(e.pointer, e.keyword) for e in errors], [("/x", "exclusiveMinimum")])

    def test_pointer_fragments_with_indices_and_escapes(self) -> None:
        schema = {"$defs": {"a b": {"type": "string"}, "alt": {"anyOf": [{"type": "null"}, {"type": "boolean"}]}},
                  "properties": {"x": {"$ref": "#/$defs/a%20b"},
                                 "y": {"$ref": "#/$defs/alt/anyOf/0"}}}
        self.assertEqual(check(schema, {"x": "s", "y": None}), [])
        self.assertEqual({e.pointer for e in check(schema, {"x": 1, "y": 1})}, {"/x", "/y"})

    def test_ref_targets_only_checked_schema_locations(self) -> None:
        # Literal data under const, enum or a keyword operand is never a
        # schema, so a pointer into it is refused rather than applied.
        for ref in ("#/$defs/h/const", "#/$defs/h/const/minProperties", "#/$defs/e/enum/0",
                    "#/$defs/h/required", "#/$defs/missing"):
            schema = {"$defs": {"h": {"const": {"minProperties": 1}, "required": ["a"]},
                                "e": {"enum": [{"type": "string"}]}}, "$ref": ref}
            with self.subTest(ref=ref), self.assertRaises(validator.SchemaError):
                check(schema, {})

    def test_malformed_fragments_are_refused(self) -> None:
        for ref in ("#/$defs/~2", "#/$defs/a~", "#/$defs/%ZZ", "#/$defs/%2", "#$defs/a",
                    "#/$defs/a b", "#/$defs/a#b", "#/$defs/a\"b"):
            schema = {"$defs": {"~2": {}, "a~": {}, "%ZZ": {}, "%2": {}, "a": {},
                                "a b": {}, "a#b": {}, 'a"b': {}},
                      "$ref": ref}
            with self.subTest(ref=ref), self.assertRaises(validator.SchemaError):
                check(schema, 1)
        schema = {"$defs": {"a~b/c": {"type": "null"}}, "$ref": "#/$defs/a~0b~1c"}
        self.assertEqual(check(schema, None), [])
        for key, ref in (("a b", "#/$defs/a%20b"), ("a#b", "#/$defs/a%23b")):
            schema = {"$defs": {key: {"type": "null"}}, "$ref": ref}
            with self.subTest(ref=ref):
                self.assertEqual(check(schema, None), [])
                self.assertTrue(check(schema, 1))

    def test_every_reference_is_checked_even_if_unused(self) -> None:
        for ref in ("#/$defs/missing", "#/$defs/h/const", "urn:test:nowhere"):
            schema = {"$defs": {"h": {"const": {"type": "string"}}, "bad": {"$ref": ref}}}
            with self.subTest(ref=ref), self.assertRaises(validator.SchemaError):
                check(schema, 42)

    def test_document_dispatch_checks_references_first(self) -> None:
        # Whatever the document (even one dispatch refuses), a broken
        # reference anywhere in the registry is reported first.
        registry = validator.Registry()
        registry.add({"$schema": DIALECT, "$id": "urn:imce:contract:x:0.1.0",
                      "properties": {"contract": {"const": "x"}}})
        registry.add({"$schema": DIALECT, "$id": "urn:test:broken", "$ref": "urn:missing"})
        for document in ({"contract": "x", "version": "0.2.0"}, {"contract": "y"}, []):
            with self.subTest(document=document), self.assertRaises(validator.SchemaError):
                registry.validate_document(document)

    def test_forward_references_across_documents(self) -> None:
        registry = validator.Registry()
        registry.add({"$schema": DIALECT, "$id": "urn:test:first",
                      "$ref": "urn:test:second#/$defs/n"})
        registry.add({"$schema": DIALECT, "$id": "urn:test:second",
                      "$defs": {"n": {"type": "null"}}})
        self.assertEqual(registry.validate(None, "urn:test:first"), [])
        self.assertTrue(registry.validate(1, "urn:test:first"))

    def test_embedded_resources_are_refused(self) -> None:
        # Resource-relative resolution is outside the profile, so a nested
        # $id or $schema is refused rather than resolved against the root.
        for nested in ({"$id": "urn:test:inner"},
                       {"$schema": "http://json-schema.org/draft-07/schema#"}):
            with self.subTest(nested=nested), self.assertRaises(validator.SchemaError):
                check({"$defs": {"inner": nested}}, 1)

    def test_unresolvable_ref_is_a_schema_error(self) -> None:
        with self.assertRaises(validator.SchemaError):
            check({"$ref": "urn:test:missing"}, 1)


class SchemaDiscipline(unittest.TestCase):
    """The validator refuses what it would otherwise silently ignore."""

    def test_annotations_carry_no_assertion(self) -> None:
        schema = {"$comment": "c", "title": "t", "description": "d",
                  "$defs": {"unused": {"type": "string"}}}
        self.assertEqual(check(schema, 1), [])
        self.assertEqual(check(schema, {"any": [None]}), [])

    def test_additional_properties_schema_form(self) -> None:
        schema = {"properties": {"a": {}}, "additionalProperties": {"type": "integer"}}
        self.assertEqual(check(schema, {"a": "s", "b": 2}), [])
        self.assertEqual([(e.pointer, e.keyword) for e in check(schema, {"b": "s"})],
                         [("/b", "type")])

    def test_unknown_keyword_is_refused(self) -> None:
        for keyword in ("format", "propertyNames", "dependentRequired", "prefixItems",
                        "unevaluatedProperties", "minContains", "exclusiveMaximumm"):
            with self.subTest(keyword=keyword), self.assertRaises(validator.SchemaError):
                check({keyword: 1}, 1)

    def test_unknown_keyword_is_refused_when_nested(self) -> None:
        with self.assertRaises(validator.SchemaError):
            check({"properties": {"a": {"items": {"format": "date-time"}}}}, {})

    def test_other_dialects_are_refused(self) -> None:
        registry = validator.Registry()
        with self.assertRaises(validator.SchemaError):
            registry.add({"$schema": "http://json-schema.org/draft-07/schema#",
                          "$id": "urn:test:old"})


class StrictJson(unittest.TestCase):
    """Documents are read as strict JSON (RFC 8259)."""

    def read(self, text: str) -> object:
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "doc.json"
            path.write_text(text, encoding="utf-8")
            return validator.load_json(path)

    def test_duplicate_keys_are_refused(self) -> None:
        with self.assertRaises(validator.DocumentError):
            self.read('{"a": 1, "a": 2}')

    def test_non_finite_numbers_are_refused(self) -> None:
        for text in ('{"a": NaN}', '{"a": Infinity}', '{"a": -Infinity}'):
            with self.subTest(text=text), self.assertRaises(validator.DocumentError):
                self.read(text)

    def test_large_and_small_numbers_are_kept_exactly(self) -> None:
        self.assertEqual(str(validator.loads("1e400")), "1E+400")
        self.assertEqual(str(validator.loads("1e-400")), "1E-400")

    def test_plain_json_reads(self) -> None:
        self.assertEqual(self.read('{"a": [1, 2.5, null, true]}'),
                         json.loads('{"a": [1, 2.5, null, true]}'))


if __name__ == "__main__":
    unittest.main()
