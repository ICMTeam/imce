# SPDX-License-Identifier: Apache-2.0
"""Intermediate overflow and per-node dependency entries.

Acceptance tests for the CTX-OS repair carrying out the lead decision of
2026-12-27 (in research/runs/CTX-OS.jsonl). Expectations come from that
decision, not from the code:

1. Numeric domain: a claim about in-domain inputs holds barring overflow or
   underflow of intermediate quantities; there the result is unspecified
   but memory-safe, a review counterexample relying on such an
   intermediate is not blocking, and no range-safe or scaled evaluation is
   required.
2. docs/dependencies.json entries bind per node: adding or changing a
   provider entry stales only the nodes that declare that provider (the
   nodes its ``consumer`` names), not every node whose results name the
   file. Records made before the decision count while the file, seen by
   their node, is unchanged.
"""

from __future__ import annotations

import hashlib
import json
import shutil
import subprocess
import sys
import unittest
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from imce_os import model, ops  # noqa: E402
from imce_os.model import (StateError, canonical_hash, content_context, hash_path,  # noqa: E402
                           validate)
from test_imce_os import Fixture, FixtureCase, context, write  # noqa: E402
import test_repair  # noqa: E402  (helpers only: no test class is imported by name)

DEPS = "docs/dependencies.json"


def record(providers: list[dict], tooling: str = "6.0.3") -> str:
    return json.dumps({
        "comment": "Accepted third-party dependencies.",
        "tooling": [{"name": "PyYAML", "version": tooling, "consumer": "tools"}],
        "providers": providers,
    }, indent=2) + "\n"


CORE_LIB = {"name": "CoreLib", "version": "1.0", "consumer": "core/lib (CTX-CORE)"}
TIME_LIB = {"name": "TimeLib", "version": "2.0", "consumer": "time/lib (CTX-TIME)"}
OTHER_LIB = {"name": "OtherLib", "version": "3.0", "consumer": "other (CTX-OTHER)"}


class PerNodeDependencyEntries(FixtureCase):
    """CTX-CORE declares CoreLib; CTX-TIME (which takes CTX-CORE as an
    input) declares TimeLib. The results of both name the record."""

    def setUp(self) -> None:
        super().setUp()
        project = self.fx.root / "research/project.yaml"
        project.write_text(project.read_text().replace(
            "shared_paths: [NOTICE, .github/workflows]",
            f"shared_paths: [NOTICE, .github/workflows, {DEPS}]"))
        write(self.fx.root, DEPS, record([CORE_LIB, TIME_LIB]))

    def deliver_both(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                        tested=["core", DEPS])
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex",
                        tested=["time", DEPS])
        ops.glue(self.fx.state(), "CTX-TIME")
        self.assertEqual(self.health(), ([], []))

    def health(self) -> tuple[list[str], list[str]]:
        state = self.fx.state()
        return (ops.context_health(state, "CTX-CORE"), ops.context_health(state, "CTX-TIME"))

    def stale(self) -> set[str]:
        return set(ops.stale_claims(self.fx.state()))

    def test_a_new_provider_of_another_node_stales_neither(self) -> None:
        self.deliver_both()
        self.add_context_other()
        write(self.fx.root, DEPS, record([CORE_LIB, TIME_LIB, OTHER_LIB]))
        self.assertEqual(validate(self.fx.state()), [])
        self.assertEqual(self.health(), ([], []))
        self.assertEqual(self.stale(), set())
        self.assertNotIn("CTX-CORE", [i.get("context") for i in self.next_repairs()])

    def test_changing_a_provider_stales_only_the_node_it_names(self) -> None:
        self.deliver_both()
        write(self.fx.root, DEPS, record([CORE_LIB, dict(TIME_LIB, version="2.1")]))
        self.assertEqual(self.stale(), {"CLM-TIME"})
        core, time = self.health()
        self.assertEqual(core, [])
        self.assertTrue(time)
        # Removing it stales its node too; the other node stays sound.
        write(self.fx.root, DEPS, record([dict(TIME_LIB)]))
        self.assertEqual(self.stale(), {"CLM-CORE"})

    def test_an_entry_naming_two_nodes_binds_both(self) -> None:
        self.deliver_both()
        both = {"name": "Both", "version": "1", "consumer": "core (CTX-CORE), time (CTX-TIME)"}
        write(self.fx.root, DEPS, record([CORE_LIB, TIME_LIB, both]))
        self.assertEqual(self.stale(), {"CLM-CORE", "CLM-TIME"})

    def test_entries_outside_the_providers_bind_every_node_naming_the_file(self) -> None:
        self.deliver_both()
        write(self.fx.root, DEPS, record([CORE_LIB, TIME_LIB], tooling="6.0.4"))
        self.assertEqual(self.stale(), {"CLM-CORE", "CLM-TIME"})

    def test_a_result_not_naming_the_file_is_not_bound_by_it(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        write(self.fx.root, DEPS, record([dict(CORE_LIB, version="9")]))
        self.assertEqual(self.stale(), set())

    def test_a_record_that_is_not_a_dependency_record_binds_whole(self) -> None:
        write(self.fx.root, DEPS, "not json\n")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                        tested=["core", DEPS])
        write(self.fx.root, DEPS, "not json either\n")
        self.assertEqual(self.stale(), {"CLM-CORE"})

    def test_a_record_made_before_the_decision_counts_while_its_view_is_unchanged(
            self) -> None:
        self.git("init", "-q")  # before any state is read: checkout roots are cached
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                        tested=["core", DEPS])
        raw = hashlib.sha256((self.fx.root / DEPS).read_bytes()).hexdigest()
        # Rewrite the records and seal of CTX-CORE as the tool wrote them
        # before the decision: the plain content hash of the file.
        for name in ("research/evidence/EVD-CORE-TEST-1.yaml",
                     "research/evidence/EVD-CORE-REVIEW-1.yaml"):
            path = self.fx.root / name
            data = yaml.safe_load(path.read_text())
            data["tested_inputs"][DEPS] = raw
            path.write_text(yaml.safe_dump(data))
        claim = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(claim.read_text())
        data["input_hashes"][DEPS] = raw
        data["input_hashes"]["claim"] = ops.claim_fingerprint(self.fx.state(), "CLM-CORE")
        claim.write_text(yaml.safe_dump(data))
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertEqual(ops.stale_claims(self.fx.state()), {})
        self.git("add", "-A")
        self.git("commit", "-qm", "before")
        # Another node's provider is added and committed: the plain hash no
        # longer equals the file, but the committed version it names shows
        # the same view for CTX-CORE.
        write(self.fx.root, DEPS, record([CORE_LIB, TIME_LIB, dict(TIME_LIB, name="T2")]))
        self.git("commit", "-qam", "after")
        self.assertNotIn("CLM-CORE", ops.stale_claims(self.fx.state()))
        self.assertEqual(self.health()[0], [])
        # Its own entry changes: the record no longer counts.
        write(self.fx.root, DEPS, record([dict(CORE_LIB, version="1.1"), TIME_LIB]))
        self.assertIn("CLM-CORE", self.stale())
        # A plain hash that no committed version has counts for nothing.
        write(self.fx.root, DEPS, record([CORE_LIB, TIME_LIB, dict(TIME_LIB, name="T2")]))
        data["input_hashes"][DEPS] = "0" * 64
        claim.write_text(yaml.safe_dump(data))
        self.assertIn("CLM-CORE", self.stale())

    def test_a_review_made_before_the_decision_counts_while_its_view_is_unchanged(
            self) -> None:
        """The record is a declared claim input, so the review subject holds
        it: a review that named the subject with the plain content hash of
        the file (the formula before the decision) still counts while the
        committed version with that hash shows the node the same entries."""
        self.check_pre_decision_core(merge=False)

    def test_a_version_a_merge_introduced_is_reconstructed(self) -> None:
        """F70 of EVD-OS-REVIEW-128: the reviewed version of the file is a
        merge resolution present in neither parent."""
        self.check_pre_decision_core(merge=True)

    def check_pre_decision_core(self, merge: bool) -> None:
        self.git("init", "-q", "-b", "main")  # before any state is read: roots are cached
        if merge:
            write(self.fx.root, DEPS, record([CORE_LIB]))
            self.git("add", "-A")
            self.git("commit", "-qm", "base")
            self.git("switch", "-qc", "side")
            write(self.fx.root, DEPS, record([CORE_LIB, dict(TIME_LIB, name="T-side")]))
            self.git("commit", "-qam", "side")
            self.git("switch", "-q", "main")
            write(self.fx.root, DEPS, record([CORE_LIB, dict(TIME_LIB, name="T-main")]))
            self.git("commit", "-qam", "main")
            subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", "merge",
                            "-q", "side"], cwd=self.fx.root, capture_output=True)
            write(self.fx.root, DEPS, record([CORE_LIB, dict(TIME_LIB, name="T-main"),
                                              dict(TIME_LIB, name="T-side")]))
            self.git("commit", "-qam", "merge")
            log = subprocess.run(["git", "log", "--format=%H", "--", DEPS], cwd=self.fx.root,
                                 capture_output=True, text=True, check=True).stdout.split()
            blob = subprocess.run(["git", "rev-parse", f"HEAD:{DEPS}"], cwd=self.fx.root,
                                  capture_output=True, text=True, check=True).stdout.strip()
            # The merged blob is in neither parent.
            for parent in ("HEAD^1", "HEAD^2"):
                self.assertNotEqual(blob, subprocess.run(
                    ["git", "rev-parse", f"{parent}:{DEPS}"], cwd=self.fx.root,
                    capture_output=True, text=True, check=True).stdout.strip())
            self.assertTrue(log)
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                        tested=["core", DEPS], reviewed=["core", DEPS], inputs=["core", DEPS])
        state = self.fx.state()
        raw = hashlib.sha256((self.fx.root / DEPS).read_bytes()).hexdigest()
        # The subject formula before the decision, written out here.
        before = canonical_hash({
            "subject": 2, "context": content_context(state.contexts["CTX-CORE"]),
            "claims": {"CLM-CORE": ops.claim_spec(state, "CLM-CORE")},
            "outputs": {"core": hash_path(self.fx.root, "core")},
            "material": {"core": hash_path(self.fx.root, "core"), DEPS: raw}})
        self.assertNotEqual(before, ops.review_subject(state, "CTX-CORE"))
        report = "research/evidence/files/CTX-CORE/review-old.md"
        write(self.fx.root, report, f"Findings: none.\n\nSUBJECT: {before}\n\nVERDICT: accept\n")
        self.fx.stamp("EVD-CORE-REVIEW-1", "2026-12-01T00:00:00+00:00")
        ops.add_evidence(state, "EVD-CORE-REVIEW-0", "review", "codex", "pass", "codex exec",
                         [report], ["core", DEPS], ["CLM-CORE"])
        # Tested inputs as the tool recorded them before the decision.
        for evd in ("EVD-CORE-TEST-1", "EVD-CORE-REVIEW-0"):
            path = self.fx.root / f"research/evidence/{evd}.yaml"
            data = yaml.safe_load(path.read_text())
            data["tested_inputs"][DEPS] = raw
            path.write_text(yaml.safe_dump(data))
        claim = self.fx.root / "research/claims/CLM-CORE.yaml"
        data = yaml.safe_load(claim.read_text())
        data["evidence"] = ["EVD-CORE-TEST-1", "EVD-CORE-REVIEW-0"]
        claim.write_text(yaml.safe_dump(data))
        self.assertEqual(self.review_blockers(), [])
        ops.seal_claim(self.fx.state(), "CLM-CORE")
        data = yaml.safe_load(claim.read_text())
        data["input_hashes"][DEPS] = raw  # the seal as written before the decision
        data["input_hashes"]["claim"] = ops.claim_fingerprint(self.fx.state(), "CLM-CORE")
        claim.write_text(yaml.safe_dump(data))
        ops.glue(self.fx.state(), "CTX-CORE")
        self.git("add", "-A")
        self.git("commit", "-qm", "before")
        self.assertEqual(self.health()[0], [])
        # Another node's provider entry is added: the records still count.
        write(self.fx.root, DEPS, record([CORE_LIB, TIME_LIB, dict(TIME_LIB, name="T2")]))
        self.git("commit", "-qam", "after")
        self.assertNotEqual(hashlib.sha256((self.fx.root / DEPS).read_bytes()).hexdigest(), raw)
        self.assertEqual(self.review_blockers(), [])
        self.assertNotIn("CLM-CORE", ops.stale_claims(self.fx.state()))
        self.assertEqual(self.health()[0], [])
        # Its own entry changes: they no longer count.
        write(self.fx.root, DEPS, record([dict(CORE_LIB, version="1.1"), TIME_LIB]))
        self.assertTrue(self.review_blockers())
        self.assertIn("CLM-CORE", ops.stale_claims(self.fx.state()))
        self.assertTrue(self.health()[0])
        # Sealing compares each cited result's tested digests (F71 of
        # EVD-OS-REVIEW-130): refused on the node's own edit, naming the
        # file and the result; accepted again on the unrelated edit.
        with self.assertRaisesRegex(StateError, f"{DEPS} changed since EVD-CORE-TEST-1"):
            ops.seal_claim(self.fx.state(), "CLM-CORE")
        write(self.fx.root, DEPS, record([CORE_LIB, TIME_LIB, dict(TIME_LIB, name="T2")]))
        ops.seal_claim(self.fx.state(), "CLM-CORE")
        self.assertNotIn("CLM-CORE", ops.stale_claims(self.fx.state()))

    def review_blockers(self) -> list[str]:
        return [b for b in ops.glue_blockers(self.fx.state(), "CTX-CORE")
                if "accepting review" in b]

    def test_validate_refuses_a_provider_naming_no_or_an_unknown_node(self) -> None:
        write(self.fx.root, DEPS, record([{"name": "X", "consumer": "somewhere"}]))
        self.assertTrue(any("provider X names no context" in p
                            for p in validate(self.fx.state())))
        write(self.fx.root, DEPS, record([{"name": "Y", "consumer": "y (CTX-NOPE)"}]))
        self.assertTrue(any("names CTX-NOPE, which is not a context" in p
                            for p in validate(self.fx.state())))
        write(self.fx.root, DEPS, record(["not an object"]))
        self.assertTrue(any("provider 0 names no context" in p
                            for p in validate(self.fx.state())))
        write(self.fx.root, DEPS, '{"providers": {}}\n')
        self.assertTrue(any("not a JSON object with a list of providers" in p
                            for p in validate(self.fx.state())))
        for missing in ("{}\n", '{"tooling": []}\n'):
            write(self.fx.root, DEPS, missing)
            self.assertTrue(any("not a JSON object with a list of providers" in p
                                for p in validate(self.fx.state())), missing)
        # A whole ID is read, not a known prefix of an unknown one.
        for consumer in ("core (CTX-CORE--UNKNOWN)", "core (CTX-CORE-X)", "core (CTX-COREX)"):
            write(self.fx.root, DEPS, record([{"name": "Z", "consumer": consumer}]))
            self.assertTrue(any("which is not a context" in p
                                for p in validate(self.fx.state())), consumer)
        write(self.fx.root, DEPS, record([{"name": "Z", "consumer": "core/x (CTX-CORE)."}]))
        self.assertEqual(validate(self.fx.state()), [])
        write(self.fx.root, DEPS, "[]\n")
        self.assertTrue(any("not a JSON object with a list of providers" in p
                            for p in validate(self.fx.state())))
        write(self.fx.root, DEPS, record([CORE_LIB, TIME_LIB]))
        self.assertEqual(validate(self.fx.state()), [])

    def test_validate_refuses_a_linked_record_whatever_its_target(self) -> None:
        """Deleting raw output never changes the answer: a link is refused
        before its target is read, valid, malformed or absent."""
        (self.fx.root / DEPS).unlink()
        target = self.fx.root / ".imce-evidence/record.json"
        (self.fx.root / DEPS).symlink_to("../.imce-evidence/record.json")
        answers = []
        for content in (record([CORE_LIB]), "not json\n", None):
            if content is None:
                shutil.rmtree(self.fx.root / ".imce-evidence")
            else:
                write(self.fx.root, ".imce-evidence/record.json", content)
            answers.append([p for p in validate(self.fx.state()) if DEPS in p])
        self.assertEqual(answers[0], [f"{DEPS}: is or lies behind a symbolic link"])
        self.assertEqual(answers[1], answers[0])
        self.assertEqual(answers[2], answers[0])
        self.assertFalse(target.exists())
        # A linked directory is refused too.
        (self.fx.root / DEPS).unlink()
        (self.fx.root / "docs").rename(self.fx.root / "real-docs")
        write(self.fx.root, "real-docs/dependencies.json", record([CORE_LIB]))
        (self.fx.root / "docs").symlink_to("real-docs")
        self.assertIn(f"{DEPS}: is or lies behind a symbolic link", validate(self.fx.state()))

    # Helpers.

    def add_context_other(self) -> None:
        write(self.fx.root, "research/contexts/CTX-OTHER.yaml",
              context("CTX-OTHER", "M1", "[]", inputs="[CTX-CORE]", outputs="[other]"))
        cover = self.fx.root / "research/covers/COV-M1.yaml"
        cover.write_text(cover.read_text().replace(
            "requirements: {time: [CTX-TIME]}",
            "requirements: {time: [CTX-TIME], other: [CTX-OTHER]}"))

    def next_repairs(self) -> list[dict]:
        return [i for i in ops.ready_contexts(self.fx.state(), [])
                if i.get("action") == "reverify"]

    def git(self, *args: str) -> None:
        subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *args],
                       cwd=self.fx.root, check=True, capture_output=True)


class EarlierSubjectFormula(FixtureCase):
    """F69 of EVD-OS-REVIEW-128: a review subject of the formula used before
    2026-12-23, computed by the pinned pre-repair tool (test_repair), holds
    the plain hash of the record among the tested paths of cited results."""

    def setUp(self) -> None:
        super().setUp()
        project = self.fx.root / "research/project.yaml"
        project.write_text(project.read_text().replace(
            "shared_paths: [NOTICE, .github/workflows]",
            f"shared_paths: [NOTICE, .github/workflows, {DEPS}]"))
        write(self.fx.root, DEPS, record([CORE_LIB, TIME_LIB]))
        test_repair.commit_all(self.fx.root, "fixture")  # a checkout from the start

    def test_an_earlier_formula_review_counts_while_its_view_is_unchanged(self) -> None:
        test_repair.P4EarlierRecordsStayValid.make_legacy_core(self, tested=["core", DEPS])
        review = "no independent accepting review of the current subject"
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])
        write(self.fx.root, DEPS, record([CORE_LIB, dict(TIME_LIB, version="2.1")]))
        test_repair.commit_all(self.fx.root, "another node's provider")
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])
        self.assertFalse(any(review in b for b in ops.glue_blockers(self.fx.state(),
                                                                    "CTX-CORE")))
        write(self.fx.root, DEPS, record([dict(CORE_LIB, version="1.1"), TIME_LIB]))
        self.assertTrue(any(review in b for b in ops.glue_blockers(self.fx.state(),
                                                                   "CTX-CORE")))
        self.assertTrue(ops.context_health(self.fx.state(), "CTX-CORE"))


def glued_naming_the_record(root: Path) -> tuple[set[str], list[str], list[str]]:
    """The nodes of the repository at ``root`` whose claims declare
    docs/dependencies.json or whose recorded results or reviews name it
    (the only nodes whose answers the per-node rule can move: every new
    path of the tool is about that file), those of them that are glued
    (examined), and the problems found: an examined node must keep an
    accepting review of its subject and no stale claim, with the records
    it had before. A node reopened for re-verification (not glued) is not
    examined; its records are judged again when it is glued."""
    state = model.load(root)
    nodes = {v.get("context") for v in state.claims.values()
             if DEPS in (v.get("inputs") or [])}
    for evd in state.evidence.values():
        if DEPS in (evd.get("tested_inputs") or {}):
            nodes |= {(state.claims.get(c) or {}).get("context")
                      for c in evd.get("supports") or []}
    nodes.discard(None)
    stale = ops.stale_claims(state)
    examined: list[str] = []
    problems: list[str] = []
    for ctx_id in sorted(nodes):
        lifecycle = root / f"research/lifecycle/{ctx_id}.yaml"
        if not lifecycle.is_file() or \
                model.safe_load(lifecycle.read_text()).get("status") != "glued":
            continue
        examined.append(ctx_id)
        problems += [f"{ctx_id}: {b}" for b in ops.glue_blockers(state, ctx_id)
                     if "review" in b and "not active or review" not in b]
        problems += [f"{ctx_id}: stale {c}" for c in stale
                     if state.claims[c].get("context") == ctx_id]
    return nodes, examined, problems


class RepositoryCompatibility(unittest.TestCase):
    def test_glued_nodes_naming_the_record_keep_their_records(self) -> None:
        """Every glued node of this repository whose claims declare
        docs/dependencies.json or whose recorded results or reviews name it
        keeps an accepting review of its subject and no stale claim, with
        the records it had before. The four nodes the decision was about
        name the record, and each of them that is glued is examined; one
        reopened by a layer-end change is judged again at its glue (the
        property is then checked on whichever of them are glued, and the
        non-vacuous case by the fixture test below)."""
        nodes, examined, problems = glued_naming_the_record(ROOT)
        self.assertEqual(problems, [])
        for expected in ("CTX-DEPS", "CTX-F-BLAS23", "CTX-F-FACTOR", "CTX-F-LINALG"):
            self.assertIn(expected, nodes)
            lifecycle = model.safe_load(
                (ROOT / f"research/lifecycle/{expected}.yaml").read_text())
            if lifecycle.get("status") == "glued":
                self.assertIn(expected, examined)


class GluedNodesKeepTheirRecords(FixtureCase):
    """The repository check above on a fixture: CTX-CORE and CTX-TIME are
    glued and their results name the record."""

    def setUp(self) -> None:
        super().setUp()
        project = self.fx.root / "research/project.yaml"
        project.write_text(project.read_text().replace(
            "shared_paths: [NOTICE, .github/workflows]",
            f"shared_paths: [NOTICE, .github/workflows, {DEPS}]"))
        write(self.fx.root, DEPS, record([CORE_LIB, TIME_LIB]))
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                        tested=["core", DEPS])
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex",
                        tested=["time", DEPS])
        ops.glue(self.fx.state(), "CTX-TIME")

    def test_glued_nodes_are_examined_and_keep_their_records(self) -> None:
        nodes, examined, problems = glued_naming_the_record(self.fx.root)
        self.assertEqual((nodes, examined, problems),
                         ({"CTX-CORE", "CTX-TIME"}, ["CTX-CORE", "CTX-TIME"], []))

    def test_a_glued_node_that_lost_its_records_is_found(self) -> None:
        write(self.fx.root, DEPS, record([CORE_LIB, dict(TIME_LIB, version="2.1")]))
        _, examined, problems = glued_naming_the_record(self.fx.root)
        self.assertEqual(examined, ["CTX-CORE", "CTX-TIME"])
        self.assertIn("CTX-TIME: stale CLM-TIME", problems)
        self.assertFalse([p for p in problems if p.startswith("CTX-CORE")])

    def test_a_reopened_node_is_not_examined(self) -> None:
        ops.set_status(self.fx.state(), "CTX-TIME", "active", implementer="claude")
        write(self.fx.root, DEPS, record([CORE_LIB, dict(TIME_LIB, version="2.1")]))
        nodes, examined, problems = glued_naming_the_record(self.fx.root)
        self.assertEqual((nodes, examined, problems),
                         ({"CTX-CORE", "CTX-TIME"}, ["CTX-CORE"], []))


class IntermediateOverflow(unittest.TestCase):
    def test_the_repository_states_the_rule_in_the_numeric_domain(self) -> None:
        text = (ROOT / "docs/OS.md").read_text(encoding="utf-8")
        section = " ".join(ops._section_text(text, "numeric-domain").split())
        for phrase in ("overflow or underflow of intermediate quantities",
                       "unspecified but memory-safe",
                       "range-safe or scaled evaluation is not required",
                       "counterexample outside the domain is non-blocking, and so is a "
                       "counterexample that relies on an intermediate overflow or "
                       "underflow"):
            self.assertIn(phrase, section)
        self.assertNotIn("intermediate", ops._section_text(text, "binding-rules"))

    def test_the_review_prompt_makes_intermediate_counterexamples_non_blocking(
            self) -> None:
        from imce_os import review
        fx = Fixture()
        self.addCleanup(fx.tmp.cleanup)
        fx.proposed_claim()
        prompt = review.build_prompt(fx.state(), "CTX-CORE",
                                     ops.review_subject(fx.state(), "CTX-CORE"),
                                     "0" * 40, "", None)
        text = " ".join(prompt.split())
        # The decision: such a counterexample is not blocking, and range-safe
        # or scaled evaluation is not required.
        self.assertIn("a counterexample outside the numeric domain of docs/OS.md (or the "
                      "domain the node's acceptance states) is non-blocking, and so is one "
                      "that relies on an intermediate overflow or underflow", text)
        self.assertIn("range-safe or scaled evaluation is not required", text)
        self.assertNotIn("intermediate overflow or underflow is blocking", text)

    def test_the_repository_states_the_per_node_dependency_rule(self) -> None:
        text = " ".join((ROOT / "docs/OS.md").read_text(encoding="utf-8").split())
        self.assertIn("stales only the nodes that declare that provider", text)


if __name__ == "__main__":
    unittest.main()
