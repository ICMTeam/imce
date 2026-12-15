# SPDX-License-Identifier: Apache-2.0
"""Independent references for foundation.records (CTX-F-RECORDS A1).

Writes tests/records_reference.h: cases whose verdicts come from the
contracts' reference validator, contracts/validator.py, without the code
under test:

- read cases: texts, and whether the reference reader (validator.loads, on
  text decoded as UTF-8) reads them; the few texts the C++ reader refuses
  on purpose although the reference reads them (unpaired surrogate escapes,
  nesting deeper than 256, see value.h) are marked so;
- schema cases: sets of schemas, whether the reference registry accepts
  them (Registry.add, then check_references), and for accepted sets the
  violations, as sorted (pointer, keyword) pairs, of instances validated
  against the first schema; they cover every keyword of the profile, exact
  numbers and the pattern grammar (including patterns generated at random
  from the grammar, from a fixed seed);
- document cases: every fixture of contracts/fixtures/<version>/ and
  mutations of the valid ones generated from a fixed seed (a JSON Patch of
  one operation: a member removed or added, a value replaced by another of
  a palette that includes every string the schemas name, numbers at the
  edges of exactness and values of the wrong type), each with the
  violations Registry.validate_document reports.

    python3 records_reference.py           writes the header
    python3 records_reference.py --check   fails unless the header is current
"""

import argparse
import copy
import importlib.util
import json
import pathlib
import random
import sys

SEED = 20261215
MUTATIONS_PER_FIXTURE = 160
RANDOM_PATTERNS = 300
HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[3]
HEADER = HERE.parent / "records_reference.h"
DIALECT = "https://json-schema.org/draft/2020-12/schema"


def load_validator():
    path = ROOT / "contracts" / "validator.py"
    spec = importlib.util.spec_from_file_location("imce_contract_validator", path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


V = load_validator()


def cxx_string(data):
    """A C++ string literal of the bytes `data`. Printable ASCII text with
    a quote, backslash or question mark is a raw string literal (as
    modernize-raw-string-literal asks); any other text writes printable
    ASCII as itself and every other byte as an octal escape."""
    if isinstance(data, str):
        data = data.encode("utf-8")
    printable = all(0x20 <= byte < 0x7F for byte in data)
    if printable and any(chr(byte) in '"\\?' for byte in data):
        text = data.decode("ascii")
        delimiter = "imce"
        while ")" + delimiter + '"' in text:
            delimiter += "_"
        return f'R"{delimiter}({text}){delimiter}"sv'
    out = ['"']
    for byte in data:
        char = chr(byte)
        if 0x20 <= byte < 0x7F and char not in '?"\\':
            out.append(char)
        else:
            out.append("\\%03o" % byte)
    out.append('"sv')
    return "".join(out)


def violations_text(errors):
    pairs = sorted((e.pointer, e.keyword) for e in errors)
    for pointer, keyword in pairs:
        assert "\t" not in pointer and "\n" not in pointer, pointer
    return "".join(f"{p}\t{k}\n" for p, k in pairs)


# ----------------------------------------------------------------- reading

def read_cases():
    texts = [
        b"null", b"true", b"false", b"0", b"-0", b"1", b"-1.5e+3", b"1E5",
        b'"a"', b"[]", b"{}", b' \t\n\r[1, 2] \n', b'{"a": {"b": [null]}}',
        b'"\\u00e9\\ud83d\\ude00\\n\\t\\"\\\\\\/\\b\\f\\r"', "é😀".join('""').encode(),
        b"", b" ", b"nul", b"tru", b"01", b"1.", b".5", b"+1", b"1e", b"1e+",
        b"-", b"--1", b"0x10", b"NaN", b"Infinity", b"-Infinity", b"[1,]",
        b'{"a":1,}', b"[1 2]", b'{"a" 1}', b'{a:1}', b"'a'", b'"a', b"[",
        b"{", b"1 2", b'"\\x"', b'"\\u12"', b'"\\u12G4"', b'"a\nb"',
        b'"a\tb"', b'"a\x00b"', b'"a\x1fb"', b'"a\x7fb"', b'{"a":1,"a":2}',
        b'{"a":1,"b":{"a":2}}', b'{"a":1,"A":2}', b"\xef\xbb\xbf{}",
        b"[1]\x00", b"/*c*/1", b"1 // c", b'"\xff"', b'"\xc0\xaf"',
        b'"\xed\xa0\x80"', b'"\xf4\x90\x80\x80"', b'"\xe2\x82"',
        b"[" * 256 + b"]" * 256, b"[" * 255 + b"1" + b"]" * 255,
        b'{"a":' * 256 + b"1" + b"}" * 256,
        b"1" * 100, b"1" * 101, b"-" + b"1" * 99, b"-" + b"1" * 100,
        b"1e9999", b"1e-9999", b"1e10000", b"1e-10000", b"1E+09999",
        b"1e000000000000009999", b"1e000000000000010000",
        b"0." + b"0" * 98, b"0." + b"0" * 99, b"1.00000000000000001",
        b"1e400", b"-1e400", b"1e-400", b"123456789012345678901234567890",
        b'"\\ud83d\\ude00"', b'"\\uD83D\\uDE00"',
    ]
    divergent = [
        b'"\\ud800"', b'"\\udc00"', b'"\\ud800x"', b'"\\ud800\\u0041"',
        b'"\\ude00\\ud83d"', b"[" * 257 + b"]" * 257,
        b'{"a":' * 257 + b"1" + b"}" * 257,
    ]
    cases = []
    for text, cxx_refuses in [(t, False) for t in texts] + [(t, True) for t in divergent]:
        try:
            V.loads(text.decode("utf-8"))
            readable = True
        except (UnicodeDecodeError, V.DocumentError):
            readable = False
        if cxx_refuses:
            assert readable, text
        cases.append((text, readable, cxx_refuses))
    return cases


# ------------------------------------------------------------------ schemas

def schema(body, uri="urn:t:a"):
    result = {"$schema": DIALECT, "$id": uri}
    result.update(body)
    return result


NUMBERS = [
    "0", "-0", "0.0", "-0.0", "0e10", "-0e-10", "1", "1.0", "10e-1", "100e-2",
    "1.00000000000000001", "0.99999999999999999999", "1e-400", "-1e-400",
    "1e400", "-1e400", "1.5", "25e-1", "2.5", "4.9e-324", "5e-324",
    "1.7976931348623157e308", "1.8e308", "123456789012345678901234567890",
    "123456789012345678901234567890.5", "-123456789012345678901234567891",
    "1e2", "100", "1e9999", "1e-9999", "0.1", "1e-1", "-1", "-1.0",
]


def number_schema_cases():
    cases = []
    instances = [n for n in NUMBERS]
    for keyword in ["minimum", "maximum", "exclusiveMinimum"]:
        for bound in ["0", "1", "-0.0", "1e-400", "0.99999999999999999999",
                      "1.00000000000000001", "1e400", "2.5"]:
            text = json.dumps(schema({})).replace(
                '"$id": "urn:t:a"', f'"$id": "urn:t:a", "{keyword}": {bound}')
            cases.append(([text], instances))
    for keyword_schema in ['{"type": "integer"}', '{"type": "number"}',
                           '{"type": ["integer", "string"]}',
                           '{"const": 1}', '{"const": -0}', '{"const": 1e-400}',
                           '{"enum": [1, 2.5, "1", true, null]}',
                           '{"not": {"type": "integer"}}']:
        body = json.dumps(schema({}))[:-1] + ", " + keyword_schema[1:]
        cases.append(([body], instances + ['"1"', "true", "null", "[1]"]))
    # Counts against integer-valued bounds written in several ways.
    for bound in ["1", "1.0", "1e0", "10e-1", "0", "2", "1e400"]:
        for keyword in ["minItems", "maxItems", "minLength"]:
            body = json.dumps(schema({}))[:-1] + f', "{keyword}": {bound}}}'
            cases.append(([body], ['[]', '[1]', '[1, 2]', '""', '"a"', '"ab"',
                                   '"😀"', '"😀😀"', '"é"', '{}']))
    return cases


def keyword_schema_cases():
    s = json.dumps
    cases = []
    objects = ['{}', '{"a": 1}', '{"a": "x"}', '{"a": 1, "b": 2}', '{"b": null}',
               '{"a~b": 1, "c/d": 2}', '[]', '1', '"a"', 'null', 'true',
               '{"a": {"b": {"c": 1}}}', '{"a": [1, "x", null]}']
    arrays = ['[]', '[1]', '[1, 1]', '[1, 1.0]', '[0, -0]', '[{"a": 1, "b": 2}, {"b": 2, "a": 1}]',
              '[[1, 2], [1, 2.0]]', '["a", "b"]', '[true, 1]', '[null, false, 0, ""]',
              '[1, "1"]', '{}', '"s"', '[1, 2, 3, 4]', '[{"k": "x"}, {"k": "y"}]']
    cases.append(([s(schema({"type": "object", "required": ["a"],
                             "properties": {"a": {"type": "integer"}},
                             "additionalProperties": False}))], objects))
    cases.append(([s(schema({"properties": {"a": {"type": "integer"}},
                             "additionalProperties": {"type": "string"}}))], objects))
    cases.append(([s(schema({"additionalProperties": True}))], objects))
    cases.append(([s(schema({"properties": {"a~b": False, "c/d": {"const": 2}}}))], objects))
    cases.append(([s(schema({"properties": {"a": {"properties": {"b": {
        "properties": {"c": {"const": 2}}}}}}}))], objects))
    cases.append(([s(schema({"items": {"type": "integer"}, "uniqueItems": True}))], arrays))
    cases.append(([s(schema({"uniqueItems": False, "minItems": 2, "maxItems": 3}))], arrays))
    cases.append(([s(schema({"contains": {"const": 1}}))], arrays))
    cases.append(([s(schema({"contains": {"type": "object", "required": ["k"]},
                             "items": {"properties": {"k": {"enum": ["x"]}}}}))], arrays))
    cases.append(([s(schema({"allOf": [{"type": "array"}, {"minItems": 1}, {"maxItems": 1}]}))], arrays))
    cases.append(([s(schema({"anyOf": [{"type": "string"}, {"items": {"type": "integer"}, "type": "array"}]}))], arrays))
    cases.append(([s(schema({"oneOf": [{"type": "array"}, {"minItems": 2}]}))], arrays))
    cases.append(([s(schema({"oneOf": [{"type": "integer"}, {"type": "number"}]}))],
                  ['1', '1.5', '1.0', '"a"', 'null']))
    cases.append(([s(schema({"not": {"anyOf": [{"required": ["a"]}, {"required": ["b"]}]}}))], objects))
    cases.append(([s(schema({"if": {"properties": {"a": {"const": 1}}},
                             "then": {"required": ["b"]},
                             "else": {"not": {"required": ["b"]}}}))], objects))
    cases.append(([s(schema({"if": {"type": "integer"}, "then": {"minimum": 5}}))],
                  ['1', '7', '1.5', '"a"']))
    cases.append(([s(schema({"if": {"type": "integer"}, "else": {"type": "string"}}))],
                  ['1', '1.5', '"a"', 'null']))
    cases.append(([s(schema({"const": {"a": [1, {"b": None}], "c": "x"}}))],
                  ['{"c": "x", "a": [1.0, {"b": null}]}', '{"a": [1, {"b": null}]}',
                   '{"a": [1, {"b": null}], "c": "x", "d": 1}', '{"a": [{"b": null}, 1], "c": "x"}',
                   '[]', 'null']))
    cases.append(([s(schema({"const": None}))], ['null', 'false', '0', '""', '[]', '{}']))
    cases.append(([s(schema({"const": False}))], ['false', '0', 'null', 'true']))
    cases.append(([s(schema({"enum": [[1, 2], {"a": 1}, "x", 0]}))],
                  ['[1, 2]', '[1.0, 2e0]', '[2, 1]', '{"a": 1.0}', '{"a": 1, "b": 1}', '"x"', '-0', 'false']))
    cases.append(([s(schema({"type": ["null", "boolean"]}))], ['null', 'true', '0', '""']))
    for name in ["null", "boolean", "integer", "number", "string", "array", "object"]:
        cases.append(([s(schema({"type": name}))],
                      ['null', 'true', '1', '1.0', '1.5', '"a"', '[]', '{}']))
    cases.append(([s(schema({"minLength": 2, "pattern": "^a"}))],
                  ['"a"', '"ab"', '"ba"', '"a😀"', '"😀"', '1', '[]']))
    # Boolean schemas, at the root and below.
    cases.append(([s(True)], ['1', 'null']))
    cases.append(([s(schema({"items": False}))], ['[]', '[1]', '{}']))
    cases.append(([s(schema({"properties": {"a": True}, "additionalProperties": False}))], objects))
    # References: by $id, fragments, escapes, other schemas, cycles that
    # move into the instance.
    a = schema({"$defs": {"n": {"type": "integer"}, "a/b": {"const": "s"},
                          "c~d": {"minimum": 3}, "é": {"type": "string"},
                          "%": {"type": "null"}},
                "properties": {"x": {"$ref": "#/$defs/n"}, "y": {"$ref": "#/$defs/a~1b"},
                               "z": {"$ref": "#/$defs/c~0d"},
                               "w": {"$ref": "urn:t:b#/$defs/s"},
                               "v": {"$ref": "#/$defs/%C3%A9"},
                               "u": {"$ref": "#/$defs/%25"},
                               "t": {"$ref": "urn:t:b"},
                               "r": {"$ref": "#/properties/x"},
                               "q": {"$ref": "#/allOf/0"},
                               "p": {"$ref": "#"}},
                "allOf": [{"type": "object"}]})
    b = schema({"$defs": {"s": {"type": "string", "minLength": 2}},
                "type": "array", "items": {"$ref": "#/$defs/s"}}, "urn:t:b")
    refs = ['{"x": 1, "y": "s", "z": 3, "w": "ab", "v": "é", "u": null, "t": ["ab"], "r": 1, "q": {}, "p": {}}',
            '{"x": "1", "y": "t", "z": 2, "w": "a", "v": 1, "u": 0, "t": ["a", 1], "r": 1.5, "q": [], "p": []}',
            '{"p": {"p": {"x": "no"}}}', '[]']
    cases.append(([s(a), s(b)], refs))
    # Patterns of the profile.
    for pattern, strings in [
        ("^[A-Za-z0-9][A-Za-z0-9._\\-]{0,127}$", ["a", "A-1.b_c", "-a", "", "a" * 128, "a" * 129, "a\n", "é"]),
        ("^[0-9a-f]{40}$", ["0" * 40, "0" * 39, "0" * 41, "A" * 40, "0" * 40 + "\n"]),
        ("a|b", ["a", "xbx", "c", ""]), ("^(ab)+$", ["ab", "abab", "aba", ""]),
        ("^a*$", ["", "aaa", "ab"]), ("^(a|)*$", ["", "aa", "b"]), ("(a*)*b", ["aaab", "aaa"]),
        ("^\\d\\w\\D\\W$", ["1a!.", "1_x é", "a1!.", "11a!"]), ("[^a-c]", ["abc", "abcd", "é"]),
        ("^[\\d\\-]+$", ["1-2", "1a"]), ("^.?", None), ("\\s", None), ("(?:a)", None),
        ("a**", None), ("a{2,1}", None), ("a{1001}", None), ("a{01}", None), ("[]", None),
        ("[a-]", None), ("[z-a]", None), ("[\\d-z]", None), ("^*", None), ("(a", None), ("a)", None),
        ("\\q", None), ("a{1,}", ["a", "", "aaaa"]), ("^a{0}$", ["", "a"]), ("^a{2}$", ["aa", "a", "aaa"]),
        ("^😀{2}$", ["😀😀", "😀"]), ("^[é-ü]$", ["é", "ü", "e", "ñ"]), ("\\/", ["/", "a"]),
        ("$a", ["a", ""]), ("^$", ["", "a"]), ("a$|^b", ["xa", "bx", "ax", "xb"]),
        ("(" * 32 + "a" + ")" * 32, ["a", "b"]), ("(" * 33 + "a" + ")" * 33, None),
        ("a" * 1000, ["a" * 1000, "a" * 999]), ("a" * 1001, None),
        ("^(a{1000}){2}$", ["a" * 2000, "a" * 1999]),
        ("^[\\]\\[\\^\\-]+$", ["][^-", "a"]), ("\\{\\}\\(\\)\\.\\*\\+\\?\\|\\$\\^", ["{}().*+?|$^"]),
        ("a?b+c*d{1,2}", ["bd", "abbbcccdd", "ad"]),
    ]:
        if strings is None:
            cases.append(([s(schema({"pattern": pattern}))], []))
        else:
            cases.append(([s(schema({"pattern": pattern}))], [s(x) for x in strings] + ["1"]))
    return cases


def random_pattern(rng, depth=0):
    alphabet = ["a", "b", "c", "\\d", "\\w", "\\D", "\\W", "[a-c]", "[^b]", "[\\d_]", "\\.", "é"]

    def atom():
        r = rng.random()
        if r < 0.15 and depth < 3:
            return "(" + random_pattern(rng, depth + 1) + ")"
        return rng.choice(alphabet)

    def quantifier():
        return rng.choice(["", "", "", "*", "+", "?", "{2}", "{0,2}", "{1,}", "{0}"])

    branches = []
    for _ in range(rng.choice([1, 1, 1, 2, 3])):
        parts = []
        if rng.random() < 0.2:
            parts.append("^")
        for _ in range(rng.randint(0, 4)):
            parts.append(atom() + quantifier())
        if rng.random() < 0.2:
            parts.append("$")
        branches.append("".join(parts))
    return "|".join(branches)


def random_pattern_cases(rng):
    letters = ["a", "b", "c", "1", "_", ".", "é", " ", "-"]
    cases = []
    for _ in range(RANDOM_PATTERNS):
        pattern = random_pattern(rng)
        strings = ["".join(rng.choice(letters) for _ in range(rng.randint(0, 6)))
                   for _ in range(8)]
        cases.append(([json.dumps(schema({"pattern": pattern}))],
                      [json.dumps(x) for x in strings]))
    return cases


def refused_schema_cases():
    s = json.dumps
    bad_bodies = [
        {"format": "date"}, {"type": "integers"}, {"type": []}, {"type": 1},
        {"type": ["string", 1]}, {"enum": "a"}, {"required": "a"}, {"required": [1]},
        {"minItems": -1}, {"minItems": 1.5}, {"minItems": True}, {"minLength": "1"},
        {"minimum": "1"}, {"minimum": True}, {"uniqueItems": 1}, {"pattern": 1},
        {"pattern": "."}, {"pattern": "a" * 1001}, {"$ref": 1}, {"items": 1},
        {"items": [{}]}, {"allOf": []}, {"allOf": {}}, {"anyOf": [1]},
        {"properties": []}, {"properties": {"a": 1}}, {"$defs": {"a": {"$id": "urn:x"}}},
        {"$defs": {"a": {"$schema": DIALECT}}}, {"not": {"format": "x"}},
        {"$ref": "urn:t:missing"}, {"$ref": "#/$defs/none"}, {"$defs": {"a": {"$ref": "#/nowhere"}}},
        {"$ref": "#/const"}, {"const": {"type": "x"}, "$ref": "#/const/type"},
        {"$ref": "#/$defs/%zz"}, {"$ref": "#/$defs/%C3"}, {"$ref": "#$defs"},
        {"$ref": "#/$defs/a~2"}, {"$ref": "#/$defs/a b"}, {"$ref": "#/$defs/é"},
        {"enum": [1], "$defs": {"a": {"$ref": "#/enum/0"}}}, {"$comment": "fine", "title": 1, "x": 0},
    ]
    good_bodies = [
        {"title": 1, "description": [], "$comment": {}}, {"enum": []}, {"required": []},
        {"minItems": 0}, {"minItems": 1.0}, '"minItems": 1e400', '"minimum": 1e-400',
        '"minItems": 10e-1', '"minItems": 1.00000000000000001',
        {"not": {"$ref": "#"}},
        {"$defs": {"a b": {}}, "$ref": "#/$defs/a%20b"}, {"$defs": {"é": {}}, "$ref": "#/$defs/%C3%A9"},
        {"$defs": {"": {}}, "$ref": "#/$defs/"}, {"$ref": "#"}, {"$ref": "urn:t:a"},
        {"$ref": "urn:t:a#"}, {"allOf": [{"$ref": "#/allOf/1"}, True]},
    ]
    cases = []
    for body in bad_bodies + good_bodies:
        if isinstance(body, str):
            cases.append(([s(schema({}))[:-1] + ", " + body + "}"], ['[]', '[1]']))
        else:
            cases.append(([s(schema(body))], []))
    # Registry-level refusals.
    cases.append(([s({"$id": "urn:t:a"})], []))
    cases.append(([s({"$schema": "https://json-schema.org/draft-07/schema", "$id": "urn:t:a"})], []))
    cases.append(([s({"$schema": DIALECT})], []))
    cases.append(([s({"$schema": DIALECT, "$id": 1})], []))
    cases.append(([s(schema({}, "urn:t:a#x"))], []))
    cases.append(([s(schema({})), s(schema({}))], []))
    cases.append(([s(True)], []))
    cases.append(([s(schema({"$ref": "urn:t:b"})), s(schema({}, "urn:t:b"))], ['1']))
    cases.append(([s(schema({"$ref": "urn:t:b#/x"})), s(schema({"$defs": {"x": {}}}, "urn:t:b"))], []))
    return cases


def schema_cases(rng):
    cases = number_schema_cases() + keyword_schema_cases() + random_pattern_cases(rng)
    cases += refused_schema_cases()
    results = []
    for texts, instances in cases:
        registry = V.Registry()
        try:
            for text in texts:
                registry.add(V.loads(text))
            registry.check_references()
            accepted = True
        except V.SchemaError:
            accepted = False
        first = json.loads(texts[0])
        uri = first.get("$id") if isinstance(first, dict) else None
        uri = uri if isinstance(uri, str) else None
        verdicts = []
        if accepted:
            for instance in instances:
                errors = registry.validate(V.loads(instance), uri)
                verdicts.append((instance, violations_text(errors)))
        results.append((texts, accepted, uri or "", verdicts))
    return results


# ---------------------------------------------------------------- documents

def pointers(value, prefix=""):
    yield prefix, value
    if isinstance(value, dict):
        for key, item in value.items():
            yield from pointers(item, f"{prefix}/{V._escape(key)}")
    elif isinstance(value, list):
        for index, item in enumerate(value):
            yield from pointers(item, f"{prefix}/{index}")


def schema_strings():
    names = set()

    def walk(node):
        if isinstance(node, dict):
            for key, value in node.items():
                if key == "enum":
                    names.update(v for v in value if isinstance(v, str))
                elif key == "const" and isinstance(value, str):
                    names.add(value)
                walk(value)
        elif isinstance(node, list):
            for item in node:
                walk(item)

    for path in sorted((ROOT / "contracts" / "schemas").glob("*/*.schema.json")):
        walk(json.loads(path.read_text(encoding="utf-8")))
    return sorted(names)


PALETTE_LITERALS = [
    "null", "true", "false", "0", "-0", "-1", "1", "1.0", "1.5", "0.0", "-0.0",
    "1e-400", "-1e-400", "1.00000000000000001", "0.99999999999999999999",
    "1e400", "123456789012345678901234567890", "2.5e0", '""', '"x"', '"A-b"',
    '"' + "a" * 128 + '"', '"55cbfa168fe071aebed6ed3dcc74af7b73cb0377"',
    '"55CBFA168FE071AEBED6ED3DCC74AF7B73CB0377"', "[]", "{}", "[1]", '["cpu", "cpu"]',
    '["cuda"]', '["relaxation", "relaxation"]', "[null]",
]


def apply_patch(document, op):
    """RFC 6902 add, remove or replace of one operation (the fixtures' subset)."""
    document = copy.deepcopy(document)
    tokens = [t.replace("~1", "/").replace("~0", "~") for t in op["path"][1:].split("/")]
    parent = document
    for token in tokens[:-1]:
        parent = parent[int(token)] if isinstance(parent, list) else parent[token]
    last = tokens[-1]
    if isinstance(parent, list):
        index = len(parent) if last == "-" else int(last)
        if op["op"] == "add":
            parent.insert(index, op["value"])
        elif op["op"] == "remove":
            del parent[index]
        else:
            parent[index] = op["value"]
    else:
        if op["op"] == "remove":
            del parent[last]
        else:
            parent[last] = op["value"]
    return document


def document_cases(rng):
    registry = V.Registry.load(ROOT / "contracts" / "schemas")
    palette = PALETTE_LITERALS + [json.dumps(n) for n in schema_strings()]
    cases = []
    fixtures = sorted((ROOT / "contracts" / "fixtures").glob("*/*/*/*.json"))
    for path in fixtures:
        relative = path.relative_to(ROOT).as_posix()
        document = V.load_json(path)
        errors = registry.validate_document(document)
        cases.append((relative, "[]", violations_text(errors)))
    for path in fixtures:
        # contracts/fixtures/<version>/valid/<contract>/<name>.json
        if path.relative_to(ROOT / "contracts" / "fixtures").parts[1] != "valid":
            continue
        relative = path.relative_to(ROOT).as_posix()
        document = V.load_json(path)
        locations = list(pointers(document))
        for _ in range(MUTATIONS_PER_FIXTURE):
            pointer, value = rng.choice(locations)
            r = rng.random()
            if pointer == "":
                op = {"op": "add", "path": "/extra", "value": 1}
                op_text = json.dumps([op])
            elif r < 0.2:
                op_text = json.dumps([{"op": "remove", "path": pointer}])
            elif r < 0.3 and isinstance(value, (dict, list)):
                path_add = pointer + ("/extra" if isinstance(value, dict) else "/0")
                literal = rng.choice(palette)
                op_text = '[{"op": "add", "path": %s, "value": %s}]' % (json.dumps(path_add), literal)
            else:
                literal = rng.choice(palette)
                op_text = '[{"op": "replace", "path": %s, "value": %s}]' % (json.dumps(pointer), literal)
            ops = V.loads(op_text)
            mutated = document
            for op in ops:
                mutated = apply_patch(mutated, op)
            errors = registry.validate_document(mutated)
            cases.append((relative, op_text, violations_text(errors)))
    return cases


# ------------------------------------------------------------------- header

def render():
    rng = random.Random(SEED)
    reads = read_cases()
    schemas = schema_cases(rng)
    documents = document_cases(rng)
    lines = [
        "// SPDX-License-Identifier: Apache-2.0",
        "// Generated by tests/references/records_reference.py from",
        "// contracts/validator.py and the files of contracts/; do not edit.",
        f"// Seed {SEED}.",
        "// clang-format off",
        "#ifndef IMCE_FOUNDATION_RECORDS_TESTS_RECORDS_REFERENCE_H_",
        "#define IMCE_FOUNDATION_RECORDS_TESTS_RECORDS_REFERENCE_H_",
        "",
        "#include <string_view>",
        "",
        "namespace imce::records_reference {",
        "",
        "using std::string_view_literals::operator\"\"sv;",
        "",
        "// A text; whether the reference reader reads it; whether the C++",
        "// reader refuses it on purpose although the reference reads it.",
        "struct ReadCase {",
        "  std::string_view text;",
        "  bool readable;",
        "  bool refused_in_cxx;",
        "};",
        "",
        "// Schema texts (a JSON array), whether the reference registry accepts",
        "// them, and the $id of the first.",
        "struct SchemaCase {",
        "  std::string_view schemas;",
        "  bool accepted;",
        "  std::string_view uri;",
        "};",
        "",
        "// An instance validated against the first schema of schema case",
        "// `schema_case`, and the violations: lines \"<pointer>\\t<keyword>\\n\",",
        "// sorted.",
        "struct InstanceCase {",
        "  int schema_case;",
        "  std::string_view instance;",
        "  std::string_view violations;",
        "};",
        "",
        "// A fixture (repository path), a JSON Patch applied to it (\"[]\" for",
        "// none), and the violations of the result by dispatch.",
        "struct DocumentCase {",
        "  std::string_view fixture;",
        "  std::string_view patch;",
        "  std::string_view violations;",
        "};",
        "",
        "inline constexpr ReadCase kReadCases[] = {",
    ]
    for text, readable, refused in reads:
        lines.append(f"    {{{cxx_string(text)}, {str(readable).lower()}, {str(refused).lower()}}},")
    lines += ["};", "", "inline constexpr SchemaCase kSchemaCases[] = {"]
    instances = []
    for index, (texts, accepted, uri, verdicts) in enumerate(schemas):
        joined = "[" + ",".join(texts) + "]"
        lines.append(f"    {{{cxx_string(joined)}, {str(accepted).lower()}, {cxx_string(uri)}}},")
        for instance, violations in verdicts:
            instances.append((index, instance, violations))
    lines += ["};", "", "inline constexpr InstanceCase kInstanceCases[] = {"]
    for index, instance, violations in instances:
        lines.append(f"    {{{index}, {cxx_string(instance)}, {cxx_string(violations)}}},")
    lines += ["};", "", "inline constexpr DocumentCase kDocumentCases[] = {"]
    for fixture, patch, violations in documents:
        lines.append(f"    {{{cxx_string(fixture)}, {cxx_string(patch)}, {cxx_string(violations)}}},")
    lines += ["};", "", "}  // namespace imce::records_reference", "",
              "#endif  // IMCE_FOUNDATION_RECORDS_TESTS_RECORDS_REFERENCE_H_",
              "// clang-format on", ""]
    summary = {
        "read": len(reads),
        "schema sets": len(schemas),
        "refused sets": sum(1 for s in schemas if not s[1]),
        "instances": len(instances),
        "invalid instances": sum(1 for i in instances if i[2]),
        "documents": len(documents),
        "invalid documents": sum(1 for d in documents if d[2]),
    }
    return "\n".join(lines), summary


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    text, summary = render()
    if args.check:
        current = HEADER.read_text(encoding="utf-8") if HEADER.exists() else ""
        if current != text:
            print(f"{HEADER} is not current; run {pathlib.Path(__file__).name}",
                  file=sys.stderr)
            return 1
        print("current:", summary)
        return 0
    HEADER.write_text(text, encoding="utf-8")
    print("wrote", HEADER, summary)
    return 0


if __name__ == "__main__":
    sys.exit(main())
