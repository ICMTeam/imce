# SPDX-License-Identifier: Apache-2.0
"""Acceptance tests of contracts v0 (CTX-CONTRACTS, ADR 0005).

A1: the three JSON Schemas accept every family-A fixture and reject each
malformed fixture for the stated reason. A2: the six outcomes and the
evidence classes of docs/mathematics/error-and-cost.md appear verbatim in
the run-record schema. A3: ADR 0005 fixes versioning, compatibility,
migration and cancellation, and the schemas, fixtures and interface file
follow it.

Expected values come from the reference document, the ADR and the
expectation file written with the fixtures, never from the validator.
"""

from __future__ import annotations

import copy
import hashlib
import inspect
import json
import re
import subprocess
import sys
import unittest
from decimal import Decimal
from fractions import Fraction
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import validator  # noqa: E402

CONTRACTS = Path(__file__).resolve().parents[1]
ROOT = CONTRACTS.parent
VERSION = "0.1.0"
NAMES = ("problem_specification", "method_card", "run_record")
SCHEMAS = CONTRACTS / "schemas" / VERSION
FIXTURES = CONTRACTS / "fixtures" / VERSION
ADR = ROOT / "docs" / "decisions" / "0005-contracts.md"
INTERFACE = ROOT / "research" / "interfaces" / "contracts.json"
REFERENCE = ROOT / "docs" / "mathematics" / "error-and-cost.md"
BENCHMARKS = ROOT / "docs" / "mathematics" / "benchmarks.md"

# The fixture inventory the claims state.
INVENTORY = {
    ("valid", "problem_specification"): 4, ("valid", "method_card"): 3,
    ("valid", "run_record"): 7, ("invalid", "problem_specification"): 15,
    ("invalid", "method_card"): 10, ("invalid", "run_record"): 25,
}


def section(text: str, heading: str) -> str:
    """The body of the level-2 section whose heading line is ``heading``."""
    match = re.search(rf"^{re.escape(heading)}\n(.*?)(?=^## |\Z)", text, re.M | re.S)
    if match is None:
        raise AssertionError(f"section {heading!r} not found")
    return match.group(1)


def reference_outcomes() -> list[str]:
    """The six outcomes, in order, read from error-and-cost.md section 2."""
    body = section(REFERENCE.read_text(encoding="utf-8"), "## 2. Outcomes")
    sentence = re.search(r"Six outcomes:(.*?)\.\s", body, re.S)
    assert sentence is not None
    return re.findall(r"`([^`]+)`", sentence.group(1))


def reference_evidence_classes() -> list[str]:
    """The first column of the table of error-and-cost.md section 1."""
    body = section(REFERENCE.read_text(encoding="utf-8"), "## 1. Evidence classes")
    rows = [line for line in body.splitlines() if line.startswith("|")]
    cells = [row.strip("|").split("|")[0].strip() for row in rows]
    assert cells[0] == "Evidence" and set(cells[1]) <= {"-", ":"}
    return cells[2:]


def fixtures(kind: str, name: str) -> list[Path]:
    return sorted((FIXTURES / kind / name).glob("*.json"))


def expectations() -> dict:
    return validator.load_json(FIXTURES / "invalid" / "expectations.json")


class PatchError(Exception):
    """A fixture patch that is malformed, outside the subset, or fails."""


FIXTURE_OPS = {"add": {"op", "path", "value"}, "remove": {"op", "path"},
               "replace": {"op", "path", "value"}}
ARRAY_INDEX = re.compile(r"0|[1-9][0-9]{0,8}")


def _pointer_tokens(pointer: str) -> list[str]:
    if not isinstance(pointer, str) or not pointer.startswith("/") \
            or re.search(r"~(?![01])", pointer):
        raise PatchError(f"malformed JSON Pointer {pointer!r}")
    return [t.replace("~1", "/").replace("~0", "~") for t in pointer[1:].split("/")]


def _index(token: str, size: int, allow_end: bool) -> int:
    if allow_end and token == "-":
        return size
    # At most nine digits are read, so no conversion limit is reached; a
    # longer index is out of bounds for any list here.
    if not ARRAY_INDEX.fullmatch(token):
        raise PatchError(f"malformed or out-of-bounds array index {token[:20]!r}")
    index = int(token)
    if index > size or (index == size and not allow_end):
        raise PatchError(f"array index {index} out of bounds (size {size})")
    return index


def apply_patch(document: object, patch: object) -> object:
    """Applies a fixture patch to a copy of ``document``.

    A fixture patch (ADR 0005) is a non-empty JSON Patch (RFC 6902)
    restricted to the operations add, remove and replace, each an object
    with exactly the members op, path and, except for remove, value, and
    never on the whole document. Any other input, whether or not RFC 6902
    allows it, and any operation RFC 6902 says must fail (missing target,
    index out of bounds, malformed pointer) raises ``PatchError``.
    """
    if not isinstance(patch, list) or not patch:
        raise PatchError("a fixture patch is a non-empty array")
    result = copy.deepcopy(document)
    for op in patch:
        if not isinstance(op, dict):
            raise PatchError(f"an operation is an object: {op!r}")
        kind = op.get("op")
        if not isinstance(kind, str) or kind not in FIXTURE_OPS:
            raise PatchError(f"operation outside the fixture subset: {op!r}")
        if set(op) != FIXTURE_OPS[kind]:
            raise PatchError(f"members other than {sorted(FIXTURE_OPS[kind])}: {op!r}")
        tokens = _pointer_tokens(op["path"])
        parent = result
        for token in tokens[:-1]:
            if isinstance(parent, list):
                parent = parent[_index(token, len(parent), allow_end=False)]
            elif isinstance(parent, dict) and token in parent:
                parent = parent[token]
            else:
                raise PatchError(f"no member {token!r} on the path {op['path']}")
        last = tokens[-1]
        if isinstance(parent, list):
            index = _index(last, len(parent), allow_end=kind == "add")
            if kind == "add":
                parent.insert(index, copy.deepcopy(op["value"]))
            elif kind == "remove":
                del parent[index]
            else:
                parent[index] = copy.deepcopy(op["value"])
        elif isinstance(parent, dict):
            if kind != "add" and last not in parent:
                raise PatchError(f"{kind} of a missing member {op['path']}")
            if kind == "remove":
                del parent[last]
            else:
                parent[last] = copy.deepcopy(op["value"])
        else:
            raise PatchError(f"{op['path']} does not name a member of a container")
    return result


def semantic_problems(record: dict) -> list[str]:
    """The semantic rules of ADR 0005 a run record visibly breaks.

    Checks what the record itself can show; whether a listed result was
    really computed before a stop needs the engine's run.
    """
    problems = []
    problem, outcome = record["problem"], record["assessment"]["outcome"]
    requested = [q["id"] for q in problem["qois"]]
    results = [r["qoi"] for r in record["results"]]
    assessed = [q["qoi"] for q in record["assessment"]["qois"]]
    statuses = [a["status"] for a in record["attempts"]]
    if len(requested) != len(set(requested)):
        problems.append("QoI ids are not unique")
    for label, names in (("result", results), ("assessment", assessed)):
        if len(names) != len(set(names)):
            problems.append(f"{label}s: two entries for one QoI")
        if not set(names) <= set(requested):
            problems.append(f"{label}s: an entry for a QoI that was not requested")
    if outcome in ("target_met", "target_missed", "assessment_unavailable"):
        if "completed" not in statuses:
            problems.append(f"{outcome} without a completed attempt")
        if sorted(results) != sorted(requested) or sorted(assessed) != sorted(requested):
            problems.append(f"{outcome} does not cover every requested QoI")
    if (outcome == "infeasible" or not statuses) and (results or assessed):
        problems.append("a result or assessment without an attempt")
    by_id = {q["id"]: q for q in problem["qois"]}
    for result in record["results"]:
        qoi = by_id.get(result["qoi"])
        if qoi is None:
            continue
        if qoi["observation"] == "endpoint" and isinstance(result["value"], list):
            problems.append("an endpoint result is not a number")
        if qoi["observation"] == "samples" and (
                not isinstance(result["value"], list)
                or len(result["value"]) != len(qoi["times"])):
            problems.append("a samples result does not have one value per time")
    interval = problem["model"]["interval"]
    if not interval["start"] < interval["end"]:
        problems.append("the interval is not ordered")
    if any(not interval["start"] <= t <= interval["end"]
           for q in problem["qois"] for t in q.get("times", [])):
        problems.append("an observation time lies outside the interval")
    candidates = [c["id"] for c in record["selection"]["candidates"]]
    if len(candidates) != len(set(candidates)):
        problems.append("candidate ids are not unique")
    chosen = record["selection"]["chosen"]
    if chosen is not None and chosen not in candidates:
        problems.append("the chosen candidate is not a candidate")
    if any(a["candidate"] not in candidates for a in record["attempts"]):
        problems.append("an attempt names an unknown candidate")
    if "cancelled" in statuses and statuses.index("cancelled") != len(statuses) - 1:
        problems.append("a cancelled attempt is not the last")
    weights, work = record["selection"]["work_weights"], record["cost"]["work"]
    if Fraction(record["cost"]["weighted_work"]) != sum(
            Fraction(weights[k]) * Fraction(work[k]) for k in work):
        problems.append("the weighted work is not the weights times the counts")
    return problems


def exact_observation_times(epsilon: Decimal) -> list[Fraction]:
    """benchmarks.md section A: t = k/100 (0 <= k <= 100) and t = eps*j/8
    (0 <= j <= 64) within [0, 1], as exact rationals."""
    body = section(BENCHMARKS.read_text(encoding="utf-8"), "## A. Temporal relaxation at M1")
    assert "$t=k/100$ for $0\\le k\\le100$" in body
    assert "$t=\\varepsilon j/8$ for $0\\le j\\le64$ within the interval" in body
    eps = Fraction(epsilon)
    times = {Fraction(k, 100) for k in range(101)}
    times |= {eps * j / 8 for j in range(65) if eps * j / 8 <= 1}
    return sorted(times)


class FixturesA1(unittest.TestCase):
    """A1: the schemas accept the A fixtures and reject each malformed one."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.registry = validator.Registry.load(CONTRACTS / "schemas")

    def test_every_valid_fixture_validates(self) -> None:
        for name in NAMES:
            found = fixtures("valid", name)
            self.assertTrue(found, f"no valid {name} fixture")
            for path in found:
                with self.subTest(fixture=path.relative_to(FIXTURES).as_posix()):
                    document = validator.load_json(path)
                    self.assertEqual(document["contract"], name)
                    self.assertEqual(self.registry.validate_document(document), [])

    def test_valid_fixtures_cover_family_a(self) -> None:
        problems = [validator.load_json(p) for p in fixtures("valid", "problem_specification")]
        self.assertTrue(all(p["model"]["name"] == "relaxation" for p in problems))
        epsilons = {Fraction(p["model"]["epsilon"]) for p in problems}
        self.assertEqual(epsilons, {Fraction(1), Fraction(1, 10), Fraction(1, 100),
                                    Fraction(1, 1000)})
        observations = [{q["observation"] for q in p["qois"]} for p in problems]
        self.assertIn({"endpoint"}, observations)  # endpoint-only request
        self.assertIn({"endpoint", "samples"}, observations)  # joint-target request
        cards = {validator.load_json(p)["id"] for p in fixtures("valid", "method_card")}
        self.assertEqual(cards, {"ode.forward_euler", "ode.backward_euler", "ode.heun_euler_21"})
        outcomes = {validator.load_json(p)["assessment"]["outcome"]
                    for p in fixtures("valid", "run_record")}
        self.assertEqual(outcomes, set(reference_outcomes()))

    def test_joint_request_uses_the_benchmark_observation_set(self) -> None:
        sampled = 0
        for path in fixtures("valid", "problem_specification"):
            problem = validator.load_json(path)
            for qoi in problem["qois"]:
                if qoi["observation"] != "samples":
                    continue
                sampled += 1
                with self.subTest(fixture=path.name):
                    expected = exact_observation_times(problem["model"]["epsilon"])
                    self.assertEqual([Fraction(t) for t in qoi["times"]], expected)
        self.assertEqual(sampled, 2)

    def test_observation_set_sizes(self) -> None:
        # Independent count: k/100 gives 101 times; eps*j/8 adds those not
        # already among them. eps = 0.1: j/80 coincides with k/100 exactly
        # when j is a multiple of 4 (17 of 65), so 101 + 48 = 149.
        self.assertEqual(len(exact_observation_times(Decimal("0.1"))), 149)
        # eps = 0.001: j/8000 is a multiple of 1/100 only for j = 0.
        self.assertEqual(len(exact_observation_times(Decimal("0.001"))), 165)

    def test_fixture_inventory(self) -> None:
        for (kind, name), count in INVENTORY.items():
            with self.subTest(kind=kind, contract=name):
                self.assertEqual(len(fixtures(kind, name)), count)

    def test_every_malformed_fixture_is_rejected_for_its_reason(self) -> None:
        expected_all = expectations()
        listed = set(expected_all)
        present = {p.relative_to(FIXTURES / "invalid").as_posix()
                   for name in NAMES for p in fixtures("invalid", name)}
        self.assertEqual(listed, present, "expectations and invalid fixtures differ")
        for rel, expected in sorted(expected_all.items()):
            with self.subTest(fixture=rel):
                document = validator.load_json(FIXTURES / "invalid" / rel)
                # The schema diagnostic: the fixture's contract's 0.1.0 schema
                # applied directly, without dispatch.
                uri = f"urn:imce:contract:{rel.split('/')[0]}:{VERSION}"
                errors = self.registry.validate(document, uri)
                found = {(e.pointer, e.keyword) for e in errors}
                self.assertIn((expected["pointer"], expected["keyword"]), found,
                              [str(e) for e in errors])
                # Dispatch by contract and version rejects it too; where
                # dispatch itself reports, the expectation names that.
                errors = self.registry.validate_document(document)
                self.assertTrue(errors, "accepted")
                if "dispatch" in expected:
                    self.assertEqual([(e.pointer, e.keyword) for e in errors],
                                     [(expected["dispatch"]["pointer"],
                                       expected["dispatch"]["keyword"])])
                else:
                    self.assertIn((expected["pointer"], expected["keyword"]),
                                  {(e.pointer, e.keyword) for e in errors})
                self.assertTrue(expected["reason"])

    def test_patch_application_is_strict(self) -> None:
        # Every input that is not a well-formed fixture patch, or that
        # RFC 6902 says must fail, is refused, so a mistyped expectation
        # cannot reproduce a fixture by accident.
        base = {"a": [1], "b": {"c": 2}}
        for patch in ([{"op": "add", "path": "/a/99", "value": 0}],
                      [{"op": "add", "path": "/a/01", "value": 0}],
                      [{"op": "remove", "path": "/a/" + "9" * 4301}],
                      [{"op": "remove", "path": "/a/1"}],
                      [{"op": "replace", "path": "/a/-", "value": 0}],
                      [{"op": "replace", "path": "/b/x", "value": 0}],
                      [{"op": "remove", "path": "/x"}],
                      [{"op": "add", "path": "/x/y", "value": 0}],
                      [{"op": "add", "path": "/b/~2", "value": 0}],
                      [{"op": "add", "path": "/z"}],
                      [{"op": "replace", "path": "/b/c"}],
                      [{"op": "remove", "path": "/b", "value": 0}],
                      [{"op": "add", "path": "/z", "value": 0, "comment": "extra member"}],
                      [{"op": "move", "from": "/a", "path": "/z"}],
                      [{"op": "move", "from": "relative", "path": "/z"}],
                      [{"op": "copy", "from": "/a/~2", "path": "/z"}],
                      [{"op": "move", "from": "/a", "path": "/a/b"}],
                      [{"op": "test", "path": "/a", "value": [1]}],
                      [{"op": "frobnicate", "path": "/z", "value": 0}],
                      [{"op": [], "path": "/z"}],
                      [{"op": {}, "path": "/z"}],
                      [{"path": "/z", "value": 0}],
                      [{"op": "add", "path": 5, "value": 0}],
                      [{"op": "add", "path": "z", "value": 0}],
                      [{"op": "replace", "path": "", "value": {}}],
                      ["add"], [], {}, {"op": "add", "path": "/z", "value": 0}, None):
            with self.subTest(patch=str(patch)[:60]), self.assertRaises(PatchError):
                apply_patch(base, patch)
        self.assertEqual(apply_patch(base, [{"op": "add", "path": "/a/-", "value": 3},
                                            {"op": "add", "path": "/a/0", "value": 0},
                                            {"op": "replace", "path": "/b/c", "value": 4},
                                            {"op": "add", "path": "/b/d", "value": None},
                                            {"op": "remove", "path": "/a/1"}]),
                         {"a": [0, 3], "b": {"c": 4, "d": None}})
        self.assertEqual(base, {"a": [1], "b": {"c": 2}})

    def test_each_malformed_fixture_is_its_base_with_its_stated_edit(self) -> None:
        # The whole document must equal the valid base with the declared
        # patch applied, so the rejection is due to that edit alone.
        for rel, expected in sorted(expectations().items()):
            with self.subTest(fixture=rel):
                base = validator.load_json(FIXTURES / "valid" / expected["base"])
                self.assertEqual(self.registry.validate_document(base), [])
                self.assertTrue(expected["patch"])
                document = validator.load_json(FIXTURES / "invalid" / rel)
                self.assertNotEqual(base, document)
                self.assertTrue(validator.json_equal(apply_patch(base, expected["patch"]),
                                                     document))

    def test_valid_run_records_satisfy_the_semantic_rules(self) -> None:
        # The valid fixtures are meant as examples of correct records, so
        # they also meet the semantic rules ADR 0005 leaves to the engine.
        for path in fixtures("valid", "run_record"):
            with self.subTest(fixture=path.name):
                self.assertEqual(semantic_problems(validator.load_json(path)), [])

    def test_semantic_check_detects_every_rule(self) -> None:
        # Every message semantic_problems can report on a schema-valid record
        # is produced by a record that the schema alone accepts, for every
        # outcome the message can name, so no rule of the check is vacuous.
        # ("target_met/target_missed without a completed attempt" cannot
        # occur on a schema-valid record: the schema refuses it, see
        # test_outcome_prerequisites_and_cancellation_rules.)
        def load(name: str) -> dict:
            return validator.load_json(FIXTURES / "valid" / "run_record" / f"{name}.json")

        def endpoint_assessment(qoi: str) -> dict:
            return {"qoi": qoi, "tolerance": 1, "evidence_class": "Posterior estimate",
                    "estimator": "global_step_doubling", "applicable": True,
                    "estimate": 0, "met": True}

        def dup_qoi(r): r["problem"]["qois"].append(copy.deepcopy(r["problem"]["qois"][0]))
        def dup_result(r): r["results"].append(copy.deepcopy(r["results"][0]))
        def dup_assessment(r): r["assessment"]["qois"].append(endpoint_assessment("endpoint"))
        def foreign_result(r): r["results"].append({"qoi": "nope", "value": 1})
        def foreign_assessment(r): r["assessment"]["qois"].append(endpoint_assessment("nope"))
        def failed(r): r["attempts"][0]["status"] = "failed"
        def extra_qoi(r): r["problem"]["qois"].append(
            {"id": "unassessed", "observation": "endpoint", "metric": "max_abs", "tolerance": 1})
        def result_without_attempt(r):
            r["attempts"] = []
            r["results"] = [{"qoi": "endpoint", "value": 123456789}]
        def endpoint_vector(r): r["results"][0]["value"] = [r["results"][0]["value"]]
        def short_samples(r): r["results"][1]["value"] = r["results"][1]["value"][:-1]
        def reversed_interval(r): r["problem"]["model"]["interval"] = {"start": 1, "end": 0}
        def time_outside(r):
            r["problem"]["qois"][1]["times"].append(2)
            r["results"][1]["value"].append(0)
        def dup_candidate(r): r["selection"]["candidates"].append(
            copy.deepcopy(r["selection"]["candidates"][0]))
        def unknown_chosen(r): r["selection"]["chosen"] = "c9"
        def unknown_attempt(r): r["attempts"][0]["candidate"] = "c9"
        def cancelled_first(r):
            later = copy.deepcopy(r["attempts"][0])
            later["status"] = "completed"
            r["attempts"].append(later)
        def wrong_weighted_work(r): r["cost"]["weighted_work"] += 1

        cases = (
            ("target_met", dup_qoi, "QoI ids are not unique"),
            ("target_met", dup_result, "results: two entries for one QoI"),
            ("target_met", dup_assessment, "assessments: two entries for one QoI"),
            ("target_met", foreign_result, "results: an entry for a QoI that was not requested"),
            ("target_met", foreign_assessment,
             "assessments: an entry for a QoI that was not requested"),
            ("assessment_unavailable", failed,
             "assessment_unavailable without a completed attempt"),
            ("target_met", extra_qoi, "target_met does not cover every requested QoI"),
            ("target_missed", extra_qoi, "target_missed does not cover every requested QoI"),
            ("assessment_unavailable", extra_qoi,
             "assessment_unavailable does not cover every requested QoI"),
            ("failed_cancelled", result_without_attempt,
             "a result or assessment without an attempt"),
            ("target_met", endpoint_vector, "an endpoint result is not a number"),
            ("assessment_unavailable", short_samples,
             "a samples result does not have one value per time"),
            ("target_met", reversed_interval, "the interval is not ordered"),
            ("assessment_unavailable", time_outside,
             "an observation time lies outside the interval"),
            ("target_met", dup_candidate, "candidate ids are not unique"),
            ("target_met", unknown_chosen, "the chosen candidate is not a candidate"),
            ("target_met", unknown_attempt, "an attempt names an unknown candidate"),
            ("failed_cancelled", cancelled_first, "a cancelled attempt is not the last"),
            ("target_met", wrong_weighted_work,
             "the weighted work is not the weights times the counts"),
        )
        # Every append site of semantic_problems is covered (an f-string
        # site by each of its forms used above).
        source = inspect.getsource(semantic_problems)
        self.assertEqual(source.count("problems.append("), 15)
        for name, change, expected in cases:
            with self.subTest(rule=expected):
                record = load(name)
                change(record)
                self.assertEqual(self.registry.validate_document(record), [], name)
                self.assertIn(expected, semantic_problems(record))

    def test_outcome_prerequisites_and_cancellation_rules(self) -> None:
        # Direct cases for the run-record rules of ADR 0005 that the
        # malformed fixtures do not each isolate.
        def load(name: str) -> dict:
            return validator.load_json(FIXTURES / "valid" / "run_record" / f"{name}.json")

        def keywords(record: dict) -> set[tuple[str, str]]:
            return {(e.pointer, e.keyword) for e in self.registry.validate_document(record)}

        record = load("failed_cancelled")  # a cancelled attempt, other reason
        record["assessment"]["reason_code"] = "solver_failure"
        self.assertIn(("/assessment/reason_code", "const"), keywords(record))
        record = load("failed_cancelled")  # cancelled before the first attempt
        record["attempts"] = []
        self.assertEqual(keywords(record), set())
        # Structurally a result is still accepted there; that nothing was
        # computed without an attempt is a semantic rule (see the test of
        # the valid records above).
        record["results"] = [{"qoi": "endpoint", "value": 123456789}]
        self.assertEqual(keywords(record), set())
        record = load("failed_cancelled")  # a solver failure with a failed attempt
        record["assessment"]["reason_code"] = "solver_failure"
        record["attempts"][0]["status"] = "failed"
        self.assertEqual(keywords(record), set())
        for outcome in ("target_met", "target_missed"):
            record = load(outcome)
            record["attempts"][0]["status"] = "failed"
            self.assertIn(("/attempts", "contains"), keywords(record), outcome)
            record = load(outcome)
            record["attempts"] = []
            self.assertIn(("/attempts", "contains"), keywords(record), outcome)
            record = load(outcome)
            record["results"] = []
            self.assertIn(("/results", "minItems"), keywords(record), outcome)
        record = load("budget_exceeded")  # a budget stop under another outcome
        record["assessment"] = {"outcome": "failed", "reason_code": "internal_error",
                                "qois": []}
        self.assertIn(("/assessment/outcome", "const"), keywords(record))

    def test_structural_boundary_is_as_documented(self) -> None:
        # ADR 0005: that every requested QoI is assessed is semantic
        # validation, not a schema rule. A record whose request gains a QoI
        # with no result or assessment still passes the schema.
        record = validator.load_json(FIXTURES / "valid" / "run_record" / "target_met.json")
        extra = {"id": "unassessed", "observation": "endpoint", "metric": "max_abs",
                 "tolerance": 1}
        record["problem"]["qois"].append(extra)
        self.assertEqual(self.registry.validate_document(record), [])
        adr = ADR.read_text(encoding="utf-8")
        self.assertIn("For `target_met` and `target_missed` every requested QoI has exactly one "
                      "result and one assessment", " ".join(adr.split()))

    def test_command_line_agrees(self) -> None:
        valid = [str(p) for n in NAMES for p in fixtures("valid", n)]
        result = subprocess.run([sys.executable, str(CONTRACTS / "validator.py"), *valid],
                                capture_output=True, text=True, check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        for path in (p for n in NAMES for p in fixtures("invalid", n)):
            with self.subTest(fixture=path.name):
                result = subprocess.run([sys.executable, str(CONTRACTS / "validator.py"),
                                         str(path)], capture_output=True, text=True,
                                        check=False)
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)


class VocabularyA2(unittest.TestCase):
    """A2: outcomes and evidence classes verbatim in the run-record schema."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.text = (SCHEMAS / "run_record.schema.json").read_text(encoding="utf-8")
        cls.schema = json.loads(cls.text)

    def test_reference_lists_are_as_expected(self) -> None:
        # Guards the parsing of the reference itself.
        self.assertEqual(len(reference_outcomes()), 6)
        self.assertEqual(len(reference_evidence_classes()), 5)

    def test_outcomes_verbatim_and_in_order(self) -> None:
        self.assertEqual(self.schema["$defs"]["outcome"]["enum"], reference_outcomes())
        for outcome in reference_outcomes():
            self.assertIn(f'"{outcome}"', self.text)

    def test_evidence_classes_verbatim_and_in_order(self) -> None:
        self.assertEqual(self.schema["$defs"]["evidence_class"]["enum"],
                         reference_evidence_classes())
        for name in reference_evidence_classes():
            self.assertIn(f'"{name}"', self.text)

    def test_assessment_uses_these_definitions(self) -> None:
        assessment = self.schema["$defs"]["assessment"]
        self.assertEqual(assessment["properties"]["outcome"], {"$ref": "#/$defs/outcome"})
        qoi = self.schema["$defs"]["qoi_assessment"]
        self.assertEqual(qoi["properties"]["evidence_class"],
                         {"$ref": "#/$defs/evidence_class"})

    def test_method_card_uses_the_run_record_classes(self) -> None:
        card = json.loads((SCHEMAS / "method_card.schema.json").read_text(encoding="utf-8"))
        ref = card["$defs"]["estimator"]["properties"]["evidence_class"]["$ref"]
        self.assertEqual(ref, self.schema["$id"] + "#/$defs/evidence_class")

    def test_interface_lists_the_same_vocabulary(self) -> None:
        interface = json.loads(INTERFACE.read_text(encoding="utf-8"))
        self.assertEqual(interface["outcomes"], reference_outcomes())
        self.assertEqual(interface["evidence_classes"], reference_evidence_classes())


class VersioningA3(unittest.TestCase):
    """A3: ADR 0005 and the rules it fixes, as far as files can show them."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.adr = ADR.read_text(encoding="utf-8")
        cls.registry = validator.Registry.load(CONTRACTS / "schemas")
        cls.interface = json.loads(INTERFACE.read_text(encoding="utf-8"))

    def test_adr_has_the_record_structure(self) -> None:
        self.assertRegex(self.adr, r"(?m)^# 0005\. Contracts$")
        self.assertRegex(self.adr, r"(?m)^\| Status \| Accepted \|$")
        self.assertRegex(self.adr, r"(?m)^\| Node \| CTX-CONTRACTS \|$")
        for heading in ("## Context", "## Options", "## Decision", "### Versioning",
                        "### Compatibility", "### Migration", "### Cancellation",
                        "## Consequences", "## Verification"):
            self.assertRegex(self.adr, rf"(?m)^{re.escape(heading)}$")

    def test_adr_states_the_decisions_it_is_cited_for(self) -> None:
        # The decisive sentences, so deleting a policy under its heading
        # fails; whether the policy is sound is the review's judgement.
        decision = section(self.adr, "## Decision")
        parts = dict(re.findall(r"(?ms)^### (\w+)\n(.*?)(?=^### |\Z)", decision))
        flat = {k: " ".join(v.split()) for k, v in parts.items()}
        for topic, phrases in {
            "Versioning": ["share one version", "**0.1.0**", "never edited once integrated",
                           "without the `version` field of every contract document embedded in it",
                           "a migration rewrites every one of these fields",
                           "optional field of 0.1.0 gets 0.1.1",
                           "a required one gets the next free MINOR",
                           "refuses a contract or version it does not implement",
                           self.interface["schema_sha256"]],
            "Compatibility": ["`additionalProperties: false`", "A field is added only with a new version",
                              "Readers are backward compatible",
                              "Forward compatibility is not offered"],
            "Migration": ["a pure, total function", "with the same meaning",
                          "Stored run records are never rewritten",
                          "The fixtures of every version stay"],
            "Cancellation": ["`failed` with `reason_code` `cancelled`",
                             "there is no seventh outcome",
                             "A cancellation before the first attempt leaves `attempts` empty"],
        }.items():
            for phrase in phrases:
                with self.subTest(topic=topic, phrase=phrase):
                    self.assertIn(" ".join(phrase.split()), flat[topic])

    def test_adr_bump_rules_are_bound_to_their_period(self) -> None:
        decision = section(self.adr, "## Decision")
        bullets = {m.group(1): " ".join(m.group(2).split()) for m in re.finditer(
            r"(?ms)^   - (Before 1\.0\.0|From 1\.0\.0|Example):(.*?)(?=^   - |^\d\. |\Z)",
            decision)}
        self.assertEqual(set(bullets), {"Before 1.0.0", "From 1.0.0", "Example"})
        before = bullets["Before 1.0.0"]
        # The complete pre-1.0 decision, in order of precedence.
        rules = re.findall(r"\(([a-z])\) (.*?)(?:;|\. )", before)
        self.assertEqual([r[0] for r in rules], ["a", "b", "c"], before)
        self.assertEqual(rules[0][1], "a planned increment of PLAN section 3.2 (spatial, "
                         "space–time, phase-space) is **MINOR**, even when it is additive")
        self.assertEqual(rules[1][1], "otherwise a change in which every valid payload of "
                         "the old version is a valid payload of the new one with the same "
                         "meaning is **PATCH**")
        self.assertEqual(rules[2][1], "every other change is **MINOR**")
        self.assertIn("The first rule that applies decides", before)
        after = bullets["From 1.0.0"]
        self.assertIn("PATCH only when the set of valid payloads is unchanged", after)
        self.assertIn("MINOR when it only grows (additive), MAJOR otherwise", after)
        self.assertNotIn("PATCH**", after)
        example = bullets["Example"]
        self.assertIn("optional field of 0.1.0 gets 0.1.1", example)
        self.assertIn("spatial increment of M2 is a MINOR even if it only adds", example)

    def test_adr_states_the_cancellation_decision(self) -> None:
        body = section(self.adr, "## Decision")
        cancellation = body.split("### Cancellation", 1)[1].split("###", 1)[0]
        self.assertIn("`failed`", cancellation)
        self.assertIn("`cancelled`", cancellation)
        self.assertIn("no seventh outcome", cancellation)

    def test_cancellation_is_failed_with_reason_cancelled(self) -> None:
        schema = json.loads((SCHEMAS / "run_record.schema.json").read_text(encoding="utf-8"))
        self.assertNotIn("cancelled", schema["$defs"]["outcome"]["enum"])
        self.assertIn("cancelled", schema["$defs"]["reason_code"]["enum"])
        self.assertEqual(self.interface["cancellation"],
                         {"outcome": "failed", "reason_code": "cancelled"})
        self.assertEqual(self.interface["failed_reason_codes"],
                         schema["$defs"]["reason_code"]["enum"])
        cancelled = [validator.load_json(p) for p in fixtures("valid", "run_record")
                     if validator.load_json(p)["assessment"].get("reason_code") == "cancelled"]
        self.assertTrue(cancelled)
        self.assertTrue(all(r["assessment"]["outcome"] == "failed" for r in cancelled))
        # Both directions are schema rules, shown by their malformed fixtures.
        rules = {rel: e["keyword"] for rel, e in expectations().items()}
        self.assertEqual(rules["run_record/cancelled-with-completed-attempt.json"], "anyOf")
        self.assertEqual(rules["run_record/target-met-with-cancelled-attempt.json"], "const")
        self.assertEqual(rules["run_record/cancelled-as-outcome.json"], "enum")

    def test_every_schema_pins_its_contract_and_version(self) -> None:
        self.assertEqual([p.name for p in sorted((CONTRACTS / "schemas").iterdir())], [VERSION])
        self.assertEqual(sorted(p.name for p in SCHEMAS.iterdir()),
                         sorted(f"{n}.schema.json" for n in NAMES))
        for name in NAMES:
            with self.subTest(contract=name):
                schema = json.loads((SCHEMAS / f"{name}.schema.json").read_text(encoding="utf-8"))
                self.assertEqual(schema["$schema"],
                                 "https://json-schema.org/draft/2020-12/schema")
                self.assertEqual(schema["$id"], f"urn:imce:contract:{name}:{VERSION}")
                self.assertEqual(schema["properties"]["contract"], {"const": name})
                self.assertEqual(schema["properties"]["version"], {"const": VERSION})
                self.assertIn("contract", schema["required"])
                self.assertIn("version", schema["required"])
                self.assertIs(schema["additionalProperties"], False)

    def test_the_schemas_themselves_refuse_other_versions(self) -> None:
        # Not only dispatch: each 0.1.0 schema rejects a missing or other
        # version and a wrong contract name when applied directly.
        for name in NAMES:
            base = validator.load_json(fixtures("valid", name)[0])
            uri = f"urn:imce:contract:{name}:{VERSION}"
            with self.subTest(contract=name):
                self.assertEqual(self.registry.validate(base, uri), [])
                found = {(e.pointer, e.keyword)
                         for e in self.registry.validate({**base, "version": "0.2.0"}, uri)}
                self.assertIn(("/version", "const"), found)
                missing = {k: v for k, v in base.items() if k != "version"}
                found = {(e.pointer, e.keyword) for e in self.registry.validate(missing, uri)}
                self.assertIn(("", "required"), found)
                found = {(e.pointer, e.keyword)
                         for e in self.registry.validate({**base, "contract": "x"}, uri)}
                self.assertIn(("/contract", "const"), found)

    def test_unknown_versions_and_contracts_are_refused(self) -> None:
        base = validator.load_json(fixtures("valid", "method_card")[0])
        for change, pointer in (({"version": "0.2.0"}, "/version"),
                                ({"version": "1.0"}, "/version"),
                                ({"contract": "strategy"}, "/contract")):
            with self.subTest(change=change):
                errors = self.registry.validate_document({**base, **change})
                self.assertIn(pointer, {e.pointer for e in errors})
        missing = {k: v for k, v in base.items() if k != "version"}
        self.assertTrue(self.registry.validate_document(missing))

    def test_closed_objects_refuse_later_fields(self) -> None:
        # Compatibility rule: a field is added only with a new version, so a
        # 0.1.0 reader refuses it rather than ignoring it.
        for name in NAMES:
            document = validator.load_json(fixtures("valid", name)[0])
            document["mesh"] = {"cells": 64}
            with self.subTest(contract=name):
                errors = self.registry.validate_document(document)
                self.assertIn(("/mesh", "additionalProperties"),
                              {(e.pointer, e.keyword) for e in errors})

    def test_interface_names_version_schemas_and_digest(self) -> None:
        self.assertEqual(self.interface["version"], VERSION)
        self.assertEqual(self.interface["adr"], "docs/decisions/0005-contracts.md")
        self.assertEqual(self.interface["contracts"], list(NAMES))
        self.assertEqual(self.interface["schemas"],
                         {n: f"contracts/schemas/{VERSION}/{n}.schema.json" for n in NAMES})
        self.assertEqual(self.interface["schema_directory"], f"contracts/schemas/{VERSION}")
        self.assertEqual(self.interface["fixtures"], f"contracts/fixtures/{VERSION}")
        self.assertEqual(self.interface["validator"], "contracts/validator.py")
        self.assertEqual(self.interface["schema_sha256"], self.directory_digest())
        self.assertIn(self.interface["schema_sha256"], self.adr)

    def directory_digest(self) -> str:
        # The rule of ADR 0005 (Versioning), computed here from the bytes:
        # SHA-256 over the sorted lines "<repository path>\0<sha256 of the
        # file>\n" of the schema files.
        lines = []
        for path in sorted(SCHEMAS.iterdir()):
            rel = path.relative_to(ROOT).as_posix()
            lines.append(f"{rel}\0{hashlib.sha256(path.read_bytes()).hexdigest()}\n")
        self.assertFalse(any(p.stat().st_mode & 0o111 for p in SCHEMAS.iterdir()))
        return hashlib.sha256("".join(sorted(lines)).encode("utf-8")).hexdigest()


if __name__ == "__main__":
    unittest.main()
