# SPDX-License-Identifier: Apache-2.0
"""Tests of the process repair of 23 December 2026 (P1 to P12 of
research/history/2026-12-23-lead-decision.md).

Each test fails without the item it is named after. Expected outcomes follow
from the lead's instruction and docs/OS.md, not from the code.
"""

from __future__ import annotations

import glob
import json
import subprocess
import sys
import time
import unittest
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from imce_os import model, ops, review  # noqa: E402
from imce_os.model import canonical_hash, structural_context  # noqa: E402
from test_imce_os import Fixture, FixtureCase, write  # noqa: E402


def git(root: Path, *args: str) -> None:
    subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *args], cwd=root,
                   check=True, capture_output=True)


def commit_all(root: Path, message: str) -> None:
    if not (root / ".git").exists():
        git(root, "init", "-q")
    git(root, "add", "-A")
    git(root, "commit", "-q", "--allow-empty", "-m", message)


def rewrite_manifest(root: Path, ctx_id: str, change) -> str:
    """Applies ``change`` to a glue manifest and re-hashes it as the tool
    does; returns the new manifest hash (a fixture of an earlier format)."""
    path = root / "research" / "glue" / f"{ctx_id}.json"
    data = json.loads(path.read_text())
    data.pop("manifest_hash")
    change(data)
    data["manifest_hash"] = canonical_hash(data)
    path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n")
    return data["manifest_hash"]


def to_legacy_manifest(root: Path, ctx_id: str, state) -> str:
    """The manifest as the tool wrote it before 2026-12-23: input manifest
    hashes, a structural context hash (scheduling included), no exports."""
    ctx = state.contexts[ctx_id]
    inputs = {d: json.loads((root / "research" / "glue" / f"{d}.json").read_text())
              ["manifest_hash"] for d in ctx.get("inputs", [])}

    def change(data):
        data.pop("exports", None)
        data.pop("input_exports", None)
        data["inputs"] = inputs
        data["context_hash"] = canonical_hash(structural_context(ctx))
    return rewrite_manifest(root, ctx_id, change)


def edit_yaml(path: Path, change) -> None:
    data = yaml.safe_load(path.read_text())
    change(data)
    path.write_text(yaml.safe_dump(data, sort_keys=False))


class P8FastBookkeeping(unittest.TestCase):
    """`status` and `validate` finish in under 60 seconds on this repository,
    with hashes equal to the uncached ones."""

    def test_status_and_validate_under_a_minute_on_the_repository(self) -> None:
        for args in (["validate"], ["status"], ["next", "--json"]):
            started = time.monotonic()
            done = subprocess.run([sys.executable, str(ROOT / "tools" / "imce-os"), "--root",
                                   str(ROOT), *args], capture_output=True, timeout=60)
            seconds = time.monotonic() - started
            # validate may fail on a branch in progress; the time is the point.
            self.assertIn(done.returncode, (0, 1), done.stderr.decode()[-500:])
            self.assertLess(seconds, 60, f"{args} took {seconds:.0f} s")

    def test_cached_hashes_equal_fresh_hashes(self) -> None:
        fx = Fixture()
        try:
            subprocess.run(["git", "init", "-q", str(fx.root)], check=True)
            write(fx.root, "core/a.txt", "a\n")
            write(fx.root, "core/sub/b.txt", "b\n")
            write(fx.root, "time/c.txt", "c\n")
            (fx.root / "core" / "link").symlink_to("sub")
            paths = [".", "core", "core/sub", "core/link", "time", "core/a.txt", "missing"]
            fresh = {(p, raw): model.hash_path(fx.root, p, ["core/sub"] if raw else [], raw=raw)
                     for p in paths for raw in (False, True)}
            with model.run_cache():
                cached = {(p, raw): model.hash_path(fx.root, p, ["core/sub"] if raw else [],
                                                    raw=raw)
                          for p in paths for raw in (False, True)}
                again = {k: model.hash_path(fx.root, k[0], ["core/sub"] if k[1] else [],
                                            raw=k[1]) for k in cached}
            self.assertEqual(cached, fresh)
            self.assertEqual(again, fresh)
        finally:
            fx.tmp.cleanup()

    def test_writes_inside_a_run_invalidate_the_cache(self) -> None:
        fx = Fixture()
        try:
            write(fx.root, "core/a.txt", "a\n")
            with model.run_cache():
                before = model.hash_path(fx.root, "core")
                write(fx.root, "core/a.txt", "changed\n")
                self.assertEqual(model.hash_path(fx.root, "core"), before)  # memoised
                ops._dump(fx.root / "research" / "lifecycle" / "CTX-CORE.yaml",
                          {"status": "planned"})
                self.assertNotEqual(model.hash_path(fx.root, "core"), before)
        finally:
            fx.tmp.cleanup()

    def test_c_loader_reads_the_research_files_like_the_python_loader(self) -> None:
        for name in sorted(glob.glob(str(ROOT / "research" / "**" / "*.yaml"),
                                     recursive=True)):
            text = Path(name).read_text(encoding="utf-8")
            self.assertEqual(model.safe_load(text), yaml.safe_load(text), name)



class P1BindInputExports(FixtureCase):
    """A consumer binds what its input exports, not the input's manifest."""

    def test_re_gluing_unchanged_content_leaves_consumers_sound(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-TIME")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-CORE")  # new glued_at, evidence and manifest hash
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-TIME"), [])

    def test_a_changed_export_reopens_consumers(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-TIME")
        write(self.fx.root, "core/more.h", "// new\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertIn("CTX-TIME: an input's exports changed since gluing (or it lost its "
                      "manifest)", ops.context_health(self.fx.state(), "CTX-TIME"))


class P2NarrowExports(FixtureCase):
    """A node may export only part of its outputs; CTX-OS exports only its
    binding rules and the coding standard."""

    def declare(self, entries: str) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text() + f"exports: {entries}\n")

    def test_a_change_outside_the_exports_leaves_consumers_sound(self) -> None:
        self.declare("[core/api.h]")
        write(self.fx.root, "core/api.h", "int f();\n")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-TIME")
        write(self.fx.root, "core/notes.md", "tools and plans\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-TIME"), [])
        write(self.fx.root, "core/api.h", "int f(int);\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="3")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertTrue(ops.context_health(self.fx.state(), "CTX-TIME"))

    def test_a_section_export_binds_only_that_section(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text().replace("paths: [core]", "paths: [core, docs/OS.md]")
                        + "exports: [docs/OS.md#binding-rules]\n")
        exported = ops.exports(self.fx.state(), "CTX-CORE")
        write(self.fx.root, "docs/OS.md", "# OS\n\nNew preface.\n\n## Binding rules\n\n"
                                          "- Rule one.\n")
        self.assertEqual(ops.exports(self.fx.state(), "CTX-CORE"), exported)
        write(self.fx.root, "docs/OS.md", "# OS\n\n## Binding rules\n\n- Rule two.\n")
        self.assertNotEqual(ops.exports(self.fx.state(), "CTX-CORE"), exported)

    def test_exports_must_lie_in_the_node_outputs(self) -> None:
        self.declare("[time/api.json, 'core#bad slug', core/api.json, core/api.json]")
        problems = model.validate(self.fx.state())
        self.assertIn("context CTX-CORE: export time/api.json is not inside an output of the "
                      "node", problems)
        self.assertTrue(any("core#bad slug" in p for p in problems), problems)
        self.assertIn("context CTX-CORE: exports are listed twice", problems)

    def test_ctx_os_exports_only_its_binding_rules_and_the_coding_standard(self) -> None:
        ctx = yaml.safe_load((ROOT / "research/contexts/CTX-OS.yaml").read_text())
        self.assertEqual(ctx["exports"], ["docs/OS.md#binding-rules", "docs/CODING_STANDARD.md"])


class P3SchedulingIsNotContent(FixtureCase):
    """Gate, days and title are left out of the content hash, the claim
    fingerprint and the review subject."""

    def test_rescheduling_a_glued_node_reopens_nothing(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        subject = ops.review_subject(self.fx.state(), "CTX-CORE")
        edit_yaml(self.fx.root / "research/contexts/CTX-CORE.yaml",
                  lambda d: d.update(title="Renamed", days=4, gate="M1"))
        state = self.fx.state()
        self.assertEqual(ops.review_subject(state, "CTX-CORE"), subject)
        self.assertEqual(ops.claim_staleness(state, "CLM-CORE"), [])
        self.assertEqual(ops.context_health(state, "CTX-CORE"), [])

    def test_a_content_change_still_reopens_the_node(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        edit_yaml(self.fx.root / "research/contexts/CTX-CORE.yaml",
                  lambda d: d.update(question="Something else?"))
        self.assertIn("CTX-CORE: context definition changed since gluing",
                      ops.context_health(self.fx.state(), "CTX-CORE"))


class P4EarlierRecordsStayValid(FixtureCase):
    """Records made before the repair keep counting exactly when the
    content they bound is unchanged."""

    def setUp(self) -> None:
        super().setUp()
        commit_all(self.fx.root, "fixture")  # a checkout from the start

    def test_an_earlier_binding_counts_while_the_input_exports_are_unchanged(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        old = to_legacy_manifest(self.fx.root, "CTX-CORE", self.fx.state())
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        record = self.fx.root / "research/evidence/EVD-TIME-TEST-1.yaml"
        edit_yaml(record, lambda d: (d.pop("input_exports"),
                                     d.update(context_inputs={"CTX-CORE": old})))
        commit_all(self.fx.root, "records of the earlier format")
        evd = lambda: self.fx.state().evidence["EVD-TIME-TEST-1"]  # noqa: E731
        self.assertTrue(ops.inputs_current(self.fx.state(), "CTX-TIME", evd()))
        # CTX-CORE re-glued in the new format with the same exports: the old
        # manifest is now found in the history and its exports compared.
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertTrue(ops.inputs_current(self.fx.state(), "CTX-TIME", evd()))
        # A manifest hash no committed version has does not count.
        edit_yaml(record, lambda d: d.update(context_inputs={"CTX-CORE": "0" * 64}))
        self.assertFalse(ops.inputs_current(self.fx.state(), "CTX-TIME", evd()))
        edit_yaml(record, lambda d: d.update(context_inputs={"CTX-CORE": old}))
        # Different exports now: the earlier binding no longer counts.
        write(self.fx.root, "core/more.h", "// new\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="3")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertFalse(ops.inputs_current(self.fx.state(), "CTX-TIME", evd()))

    def test_a_declared_export_of_an_earlier_manifest_is_read_at_its_commit(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text().replace("paths: [core]", "paths: [core, docs/api.md]")
                        + "exports: [docs/api.md]\n")
        write(self.fx.root, "docs/api.md", "# API\n")
        (self.fx.root / "docs/api.md").chmod(0o755)  # the bit is part of the output hash
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                        reviewed=["core", "docs/api.md"])
        ops.glue(self.fx.state(), "CTX-CORE")
        old = to_legacy_manifest(self.fx.root, "CTX-CORE", self.fx.state())
        commit_all(self.fx.root, "earlier manifest")
        now = ops.exports_digest(self.fx.state(), "CTX-CORE")  # derived from the old one
        self.assertIsNotNone(now)
        write(self.fx.root, "core/other.txt", "not exported\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2",
                        reviewed=["core", "docs/api.md"])
        ops.glue(self.fx.state(), "CTX-CORE")
        state = self.fx.state()
        self.assertEqual(ops.exports_digest(state, "CTX-CORE"), now)
        self.assertEqual(ops._legacy_export_digest(state, "CTX-CORE", old), now)  # in history
        # A file inside an output directory: earlier manifests recorded no
        # hash of it, so its export cannot be established and does not count.
        path.write_text(path.read_text().replace("exports: [docs/api.md]",
                                                 "exports: [core/api.json]"))
        self.assertIsNone(ops._legacy_export_digest(self.fx.state(), "CTX-CORE", old))

    def test_an_earlier_context_hash_seal_and_subject_survive_rescheduling(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        state = self.fx.state()
        structure = structural_context(state.contexts["CTX-CORE"])
        to_legacy_manifest(self.fx.root, "CTX-CORE", state)
        legacy_subject = ops._legacy_subject(self.fx.state(), "CTX-CORE", structure)
        report = "research/evidence/files/CTX-CORE/review-1.md"
        write(self.fx.root, report, f"Old.\n\nSUBJECT: {legacy_subject}\n\nVERDICT: accept\n")
        digest = model.sha256_bytes((self.fx.root / report).read_bytes())
        edit_yaml(self.fx.root / "research/evidence/EVD-CORE-REVIEW-1.yaml",
                  lambda d: d.update(subject=legacy_subject,
                                     sources=[{"path": report, "sha256": digest}]))
        legacy_print = ops.claim_fingerprint(self.fx.state(), "CLM-CORE", structure)
        edit_yaml(self.fx.root / "research/claims/CLM-CORE.yaml",
                  lambda d: d["input_hashes"].update(claim=legacy_print))

        def resnap(data):  # the glue snapshot of the claim as it now reads
            data["claims"]["CLM-CORE"]["input_hashes"]["claim"] = legacy_print
            data["evidence"]["EVD-CORE-REVIEW-1"]["sources"] = [digest]
        rewrite_manifest(self.fx.root, "CTX-CORE", resnap)
        commit_all(self.fx.root, "records of the earlier format")
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])
        edit_yaml(self.fx.root / "research/contexts/CTX-CORE.yaml",
                  lambda d: d.update(title="Moved", days=3))
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])
        edit_yaml(self.fx.root / "research/contexts/CTX-CORE.yaml",
                  lambda d: d.update(question="Changed?"))
        health = ops.context_health(self.fx.state(), "CTX-CORE")
        self.assertIn("CTX-CORE: context definition changed since gluing", health)
        self.assertIn("CTX-CORE: claim CLM-CORE is stale: claim, context or evidence "
                      "definition", health)

    def test_an_earlier_context_hash_no_committed_version_explains_does_not_count(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        commit_all(self.fx.root, "glued")
        ctx = dict(self.fx.state().contexts["CTX-CORE"], days=5)  # never committed
        rewrite_manifest(self.fx.root, "CTX-CORE", lambda d: d.update(
            context_hash=canonical_hash(structural_context(ctx))))
        self.assertIn("CTX-CORE: context definition changed since gluing",
                      ops.context_health(self.fx.state(), "CTX-CORE"))


class P5GatesLatch(FixtureCase):
    """A whole-tree pass latches its gate (and earlier ones); `next` offers
    a run only for the earliest gate without a latch, once its members are
    glued and sound."""

    def test_a_pass_latches_and_a_new_member_needs_a_new_run(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.gate_result("M0")
        self.assertIsNotNone(ops.gate_latch(self.fx.state(), "M0"))
        write(self.fx.root, "core/changed.h", "// later\n")
        self.assertIsNotNone(ops.gate_latch(self.fx.state(), "M0"))  # stays passed
        cov = self.fx.root / "research/covers/COV-M0.yaml"
        cov.write_text(cov.read_text().replace("{core: [CTX-CORE]}",
                                               "{core: [CTX-CORE], time: [CTX-TIME]}"))
        self.assertIsNone(ops.gate_latch(self.fx.state(), "M0"))

    def test_an_earlier_record_uses_the_cover_at_its_commit(self) -> None:
        commit_all(self.fx.root, "fixture")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        commit_all(self.fx.root, "glued")
        self.fx.gate_result("M0")
        evd_id = self.fx.gate_ids("M0")[0]
        edit_yaml(self.fx.root / f"research/evidence/{evd_id}.yaml",
                  lambda d: d.pop("cover_members"))  # as recorded before 2026-12-23
        self.assertEqual(ops.gate_latch(self.fx.state(), "M0"), evd_id)
        cov = self.fx.root / "research/covers/COV-M0.yaml"
        cov.write_text(cov.read_text().replace("{core: [CTX-CORE]}",
                                               "{core: [CTX-CORE], time: [CTX-TIME]}"))
        self.assertIsNone(ops.gate_latch(self.fx.state(), "M0"))

    def test_next_offers_only_the_earliest_unlatched_gate_once_its_members_are_sound(self):
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        actions = lambda: [(w["action"], w["context"])  # noqa: E731
                           for w in ops.ready_contexts(self.fx.state())]
        self.assertIn(("gate", "M0"), actions())
        self.fx.gate_result("M0")
        self.assertNotIn(("gate", "M0"), actions())
        self.assertNotIn(("gate", "M1"), actions())  # CTX-TIME is not glued yet
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-TIME")
        self.assertIn(("gate", "M1"), actions())
        self.assertNotIn(("gate", "M0"), actions())


class P6TrackedTreeDigest(FixtureCase):
    def test_an_untracked_file_does_not_change_the_whole_tree_digest(self) -> None:
        commit_all(self.fx.root, "fixture")
        before = ops.gate_tree_digest(self.fx.state())
        write(self.fx.root, ".agents/notes.md", "scratch\n")
        write(self.fx.root, "core/untracked.txt", "scratch\n")
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)
        with self.assertRaises(model.StateError):  # but a run still refuses them
            ops.gate_begin(self.fx.state())

    def test_agents_directory_is_ignored(self) -> None:
        self.assertIn("/.agents/", (ROOT / ".gitignore").read_text().splitlines())


class P7ReviewsJudgeContent(FixtureCase):
    def test_results_are_not_part_of_the_review_subject(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        subject = ops.review_subject(self.fx.state(), "CTX-CORE")
        write(self.fx.root, "research/evidence/files/CTX-CORE/rerun.json", '{"passed": 3}')
        begin = ops.inputs_digest(self.fx.state(), ["core"])
        ops.add_evidence(self.fx.state(), "EVD-CORE-RERUN", "test", "ci", "pass", "ctest",
                         ["research/evidence/files/CTX-CORE/rerun.json"], ["core"],
                         ["CLM-CORE"], begin=begin)
        self.assertEqual(ops.review_subject(self.fx.state(), "CTX-CORE"), subject)
        self.assertFalse(any(b.startswith("no independent accepting review")
                             for b in ops.glue_blockers(self.fx.state(), "CTX-CORE")))

    def test_the_prompt_comes_from_the_template(self) -> None:
        state = self.fx.state()
        self.assertEqual(review.default_effort(state, "CTX-CORE"), "high")
        first = review.build_prompt(state, "CTX-CORE", "a" * 64, "b" * 40)
        self.assertIn("first review", first)
        self.assertIn("SUBJECT: " + "a" * 64, first)
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        state = self.fx.state()
        self.assertEqual(review.default_effort(state, "CTX-CORE"), "medium")
        prompt = review.build_prompt(state, "CTX-CORE", "c" * 64, "d" * 40, "Fixed F1.",
                                     since="e" * 40)
        self.assertIn("findings ledger", prompt)
        self.assertIn("> Findings: none (round 1).", prompt)  # previous report, quoted
        self.assertIn(f"git diff {'e' * 12}..{'d' * 12}", prompt)
        self.assertIn("Fixed F1.", prompt)
        self.assertIn("Blocking bar.", prompt)
        lines = prompt.splitlines()
        self.assertFalse(any(l.startswith(("SUBJECT", "VERDICT")) for l in lines))


class P9NoBookkeepingConflicts(FixtureCase):
    def test_events_go_to_one_file_per_node_and_gate(self) -> None:
        ops.log_event(self.fx.state(), "status:active", "CTX-CORE")
        ops.log_event(self.fx.state(), "status:active", "CTX-TIME")
        ops.log_event(self.fx.state(), "evidence:pass", None, gate="M0")
        ops.log_event(self.fx.state(), "note", None)
        runs = self.fx.root / "research" / "runs"
        self.assertEqual(sorted(p.name for p in runs.glob("*.jsonl")),
                         ["CTX-CORE.jsonl", "CTX-TIME.jsonl", "gate-M0.jsonl", "other.jsonl"])
        events = ops.recent_events(self.fx.state())
        self.assertEqual(len(events), 4)
        self.assertEqual(events, sorted(events, key=lambda e: e["time"], reverse=True))

    def test_the_status_page_is_regenerated_on_main(self) -> None:
        flow = yaml.safe_load((ROOT / ".github/workflows/ci.yml").read_text())
        job = flow["jobs"]["status-page"]
        self.assertEqual(job["permissions"], {"contents": "write"})
        script = "\n".join(step.get("run", "") for step in job["steps"])
        self.assertIn("tools/imce-os status --write", script)
        self.assertIn("git push -q origin HEAD:main", script)
        skill = (ROOT / ".claude/skills/imce-dev/SKILL.md").read_text()
        self.assertFalse("Run `tools/imce-os status --write`, commit and push." in skill,
                         "the skill still commits the status page on node branches")


class P11Loop(unittest.TestCase):
    SCRIPT = ROOT / "tools" / "autodev.sh"

    def function(self, name: str) -> str:
        text = self.SCRIPT.read_text()
        start = text.index(f"{name}() {{")
        return text[start:text.index("\n}\n", start) + 3]

    def test_the_last_gate_comes_from_the_project(self) -> None:
        gates = yaml.safe_load((ROOT / "research/project.yaml").read_text())["gates"]
        out = subprocess.run(["bash", "-c", self.function("last_gate") + f'last_gate "{ROOT}"'],
                             capture_output=True, text=True, check=True).stdout.strip()
        self.assertEqual(out, gates[-1]["id"])
        self.assertNotIn("M5", self.SCRIPT.read_text())

    def test_defaults_limit_lock_and_rotation(self) -> None:
        text = self.SCRIPT.read_text()
        self.assertIn('lanes="${IMCE_LANES:-3}"', text)
        self.assertIn('timeout --kill-after=120 "$limit" claude', text)
        self.assertIn('flock -n "$lock"', text)
        logs = Path(self.enterContext(__import__("tempfile").TemporaryDirectory()))
        for i in range(5):
            (logs / f"lane2-2026010{i}T000000Z.log").write_text("x")
        (logs / "lane1-20260101T000000Z.log").write_text("x")
        subprocess.run(["bash", "-c", f'logs="{logs}"; keep=2; ' + self.function("rotate_logs")
                        + "rotate_logs 2"], check=True)
        self.assertEqual(sorted(p.name for p in logs.iterdir()),
                         ["lane1-20260101T000000Z.log", "lane2-20260103T000000Z.log",
                          "lane2-20260104T000000Z.log"])


class P12StaleFiles(FixtureCase):
    def test_a_rule_for_a_missing_tool_and_an_unlisted_decision_are_refused(self) -> None:
        write(self.fx.root, ".claude/settings.json", json.dumps({"permissions": {"allow": [
            "Bash(tools/task.sh *)", "Bash(python3 tools/*)", "Bash(git *)"]}}))
        write(self.fx.root, "docs/decisions/README.md", "| [0001](0001-first.md) First |\n"
                                                        "| [0002](0002-gone.md) Gone |\n")
        write(self.fx.root, "docs/decisions/0001-first.md", "# 1\n")
        write(self.fx.root, "docs/decisions/0003-unlisted.md", "# 3\n")
        write(self.fx.root, "tools/run.py", "")
        problems = model.validate(self.fx.state())
        self.assertIn(".claude/settings.json: allow rule Bash(tools/task.sh *) names no file",
                      problems)
        self.assertFalse(any("python3 tools/*" in p for p in problems), problems)
        self.assertIn("docs/decisions/README.md: links 0002-gone.md, which does not exist",
                      problems)
        self.assertIn("docs/decisions/README.md: does not list the record 0003-unlisted.md",
                      problems)


if __name__ == "__main__":
    unittest.main()
