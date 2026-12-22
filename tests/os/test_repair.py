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


def legacy_hash(value) -> str:
    """The tool's canonical hash, written out independently for these tests:
    SHA-256 of compact, key-sorted UTF-8 JSON."""
    import hashlib
    text = json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False,
                      default=str)
    return hashlib.sha256(text.encode("utf-8")).hexdigest()


def legacy_structure(ctx: dict) -> dict:
    """A context as records before 2026-12-23 hashed it: lifecycle fields
    dropped, scheduling kept."""
    return {k: v for k, v in ctx.items() if k not in ("status", "blocked_reason", "implementer")}


def legacy_fingerprint(state, claim_id: str) -> str:
    """The seal fingerprint of a claim as the tool recorded it before
    2026-12-23 (written out independently)."""
    claim = {k: v for k, v in state.claims[claim_id].items()
             if k not in ("input_hashes", "sealed_at", "sealed_commit", "status")}
    ctx = state.contexts[claim["context"]]
    return legacy_hash({"claim": claim, "context": legacy_structure(ctx),
                        "evidence": {e: state.evidence.get(e) for e in claim.get("evidence", [])}})


def legacy_review_subject(state, ctx_id: str) -> str:
    """The review subject as the tool recorded it before 2026-12-23, written
    out independently: the structural context, claim specifications, owned
    output hashes, owned hashes of the claims' result material (declared
    inputs, and the sources and tested paths of cited non-review results,
    bookkeeping left out) and every non-review result about the claims."""
    ctx = state.contexts[ctx_id]
    claims = sorted(c for c, v in state.claims.items() if v.get("context") == ctx_id)
    material = set()
    for c in claims:
        material |= set(state.claims[c].get("inputs") or [])
        for e in state.claims[c].get("evidence") or []:
            evd = state.evidence.get(e) or {}
            if evd.get("type") != "review":
                material |= {x["path"] for x in evd.get("sources") or []}
                material |= set(evd.get("tested_inputs") or {})
    material = sorted(p for p in material if not p.startswith("research/evidence"))
    results = {e: {"verdict": v["verdict"], "supports": sorted(v.get("supports") or []),
                   "sources": [x["sha256"] for x in v.get("sources") or []]}
               for e, v in state.evidence.items()
               if v.get("type") != "review" and set(v.get("supports") or []) & set(claims)}
    return legacy_hash({"context": legacy_structure(ctx),
                        "claims": {c: ops.claim_spec(state, c) for c in claims},
                        "outputs": {p: ops.owned_hash(state, ctx_id, p)
                                    for p in ctx["outputs"]["paths"]},
                        "material": {p: ops.owned_hash(state, ctx_id, p) for p in material},
                        "results": results})


def edit_yaml(path: Path, change) -> None:
    data = yaml.safe_load(path.read_text())
    change(data)
    path.write_text(yaml.safe_dump(data, sort_keys=False))


class P8FastBookkeeping(unittest.TestCase):
    """`status` and `validate` finish in under 60 seconds on this repository,
    with hashes equal to the uncached ones."""

    def run_tool(self, root: Path, *args: str) -> str:
        started = time.monotonic()
        done = subprocess.run([sys.executable, str(ROOT / "tools" / "imce-os"), "--root",
                               str(root), *args], capture_output=True, text=True, timeout=60)
        seconds = time.monotonic() - started
        self.assertEqual(done.returncode, 0, f"{args}: {done.stderr[-800:]}")
        self.assertLess(seconds, 60, f"{args} took {seconds:.0f} s")
        return done.stdout

    def test_status_validate_and_next_under_a_minute_on_the_repository(self) -> None:
        self.assertTrue(self.run_tool(ROOT, "validate").startswith("OK "))
        self.assertIsInstance(json.loads(self.run_tool(ROOT, "next", "--json")), list)
        self.assertTrue(self.run_tool(ROOT, "status").startswith("# IMCE progress\n"))

    def test_status_write_under_a_minute_in_a_checkout_of_head(self) -> None:
        holder = self.enterContext(__import__("tempfile").TemporaryDirectory())
        tree = Path(holder) / "head"
        subprocess.run(["git", "-C", str(ROOT), "worktree", "add", "-q", "--detach", str(tree),
                        "HEAD"], check=True, capture_output=True)
        try:
            self.assertEqual(self.run_tool(tree, "status", "--write").strip(),
                             "wrote docs/STATUS.md")
            self.assertTrue((tree / "docs/STATUS.md").read_text().startswith("# IMCE progress"))
        finally:
            subprocess.run(["git", "-C", str(ROOT), "worktree", "remove", "--force", str(tree)],
                           check=True, capture_output=True)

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

    def export_rules(self) -> None:
        commit_all(self.fx.root, "fixture")  # a checkout from the start
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text().replace("paths: [core]", "paths: [core, docs/OS.md]")
                        + "exports: [docs/OS.md#binding-rules]\n")
        write(self.fx.root, "docs/OS.md", "# OS\n\nPreface.\n\n## Binding rules\n\n- One.\n")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex",
                        reviewed=["core", "docs/OS.md"])
        ops.glue(self.fx.state(), "CTX-CORE")

    def test_a_result_testing_an_exporting_file_survives_a_change_outside_the_exports(
            self) -> None:
        self.export_rules()
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex",
                        tested=["time", "docs/OS.md"])
        ops.glue(self.fx.state(), "CTX-TIME")
        commit_all(self.fx.root, "glued")
        write(self.fx.root, "docs/OS.md", "# OS\n\nNew preface.\n\n## Binding rules\n\n- One.\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2",
                        reviewed=["core", "docs/OS.md"])
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-TIME"), [])
        write(self.fx.root, "docs/OS.md", "# OS\n\nNew preface.\n\n## Binding rules\n\n- Two.\n")
        self.assertTrue(ops.context_health(self.fx.state(), "CTX-TIME"))

    def test_an_earlier_review_subject_survives_a_change_outside_the_exports(self) -> None:
        self.export_rules()
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex",
                        tested=["time", "docs/OS.md"])
        commit_all(self.fx.root, "reviewed")
        earlier = legacy_review_subject(self.fx.state(), "CTX-TIME")  # material has OS.md
        self.assertIn(earlier, ops.accepted_subjects(self.fx.state(), "CTX-TIME"))
        write(self.fx.root, "docs/OS.md", "# OS\n\nNew preface.\n\n## Binding rules\n\n- One.\n")
        self.assertNotEqual(legacy_review_subject(self.fx.state(), "CTX-TIME"), earlier)
        self.assertIn(earlier, ops.accepted_subjects(self.fx.state(), "CTX-TIME"))
        write(self.fx.root, "docs/OS.md", "# OS\n\nNew preface.\n\n## Binding rules\n\n- Two.\n")
        self.assertNotIn(earlier, ops.accepted_subjects(self.fx.state(), "CTX-TIME"))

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

    def make_legacy_core(self) -> None:
        """CTX-CORE glued with records as the tool wrote them before
        2026-12-23, digests computed independently, and committed."""
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        state = self.fx.state()
        subject = legacy_review_subject(state, "CTX-CORE")
        report = "research/evidence/files/CTX-CORE/review-1.md"
        write(self.fx.root, report, f"Old.\n\nSUBJECT: {subject}\n\nVERDICT: accept\n")
        digest = model.sha256_bytes((self.fx.root / report).read_bytes())
        for evd in ("EVD-CORE-TEST-1", "EVD-CORE-REVIEW-1"):
            edit_yaml(self.fx.root / f"research/evidence/{evd}.yaml",
                      lambda d: (d.pop("input_exports"), d.update(context_inputs={})))
        edit_yaml(self.fx.root / "research/evidence/EVD-CORE-REVIEW-1.yaml",
                  lambda d: d.update(subject=subject, sources=[{"path": report,
                                                                "sha256": digest}]))
        fingerprint = legacy_fingerprint(self.fx.state(), "CLM-CORE")
        edit_yaml(self.fx.root / "research/claims/CLM-CORE.yaml",
                  lambda d: d["input_hashes"].update(claim=fingerprint))
        ctx = self.fx.state().contexts["CTX-CORE"]
        claim = yaml.safe_load((self.fx.root / "research/claims/CLM-CORE.yaml").read_text())
        records = {e: yaml.safe_load((self.fx.root / f"research/evidence/{e}.yaml").read_text())
                   for e in ("EVD-CORE-TEST-1", "EVD-CORE-REVIEW-1")}

        def change(data):
            data.pop("exports")
            data.pop("input_exports")
            data["inputs"] = {}
            data["context_hash"] = legacy_hash(legacy_structure(ctx))
            data["claims"]["CLM-CORE"]["input_hashes"] = claim["input_hashes"]
            for e, rec in records.items():
                data["evidence"][e]["sources"] = [x["sha256"] for x in rec["sources"]]
        rewrite_manifest(self.fx.root, "CTX-CORE", change)
        commit_all(self.fx.root, "records of the earlier format")
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])

    def test_an_earlier_context_hash_seal_and_subject_survive_rescheduling(self) -> None:
        self.make_legacy_core()
        edit_yaml(self.fx.root / "research/contexts/CTX-CORE.yaml",
                  lambda d: d.update(title="Moved", days=3))
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])

    def test_each_earlier_digest_is_refused_after_a_content_change(self) -> None:
        self.make_legacy_core()
        edit_yaml(self.fx.root / "research/contexts/CTX-CORE.yaml",
                  lambda d: d.update(question="Changed?"))
        health = ops.context_health(self.fx.state(), "CTX-CORE")
        self.assertIn("CTX-CORE: context definition changed since gluing", health)  # glue hash
        self.assertIn("CTX-CORE: claim CLM-CORE is stale: claim, context or evidence "
                      "definition", health)  # seal
        self.assertTrue(any("no independent accepting review" in h for h in health),
                        health)  # review subject

    def test_an_earlier_review_survives_a_rerun_on_unchanged_content(self) -> None:
        self.make_legacy_core()
        files = "research/evidence/files/CTX-CORE/"
        write(self.fx.root, files + "rerun.json", '{"passed": 3}')
        begin = ops.inputs_digest(self.fx.state(), ["core"])
        ops.add_evidence(self.fx.state(), "EVD-CORE-RERUN", "test", "ci", "pass", "ctest",
                         [files + "rerun.json"], ["core"], ["CLM-CORE"], begin=begin)
        self.fx.stamp("EVD-CORE-RERUN", "2099-01-01T00:00:00+00:00")  # after the review
        edit_yaml(self.fx.root / "research/claims/CLM-CORE.yaml",
                  lambda d: d["evidence"].append("EVD-CORE-RERUN"))
        self.assertFalse(any("no independent accepting review" in p for p in
                             ops.acceptance_problems(self.fx.state(), "CTX-CORE")))

    def test_an_earlier_context_matching_only_by_python_equality_does_not_count(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        path.write_text(path.read_text() + "excluded: [1]\n")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        ctx = self.fx.state().contexts["CTX-CORE"]
        rewrite_manifest(self.fx.root, "CTX-CORE", lambda d: d.update(
            context_hash=legacy_hash(legacy_structure(ctx))))
        commit_all(self.fx.root, "excluded: [1]")
        self.assertEqual(ops.context_health(self.fx.state(), "CTX-CORE"), [])
        path.write_text(path.read_text().replace("excluded: [1]", "excluded: [true]")
                        .replace("days: 2", "days: 3"))
        self.assertIn("CTX-CORE: context definition changed since gluing",
                      ops.context_health(self.fx.state(), "CTX-CORE"))

    def test_an_altered_committed_manifest_explains_no_binding(self) -> None:
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        old = to_legacy_manifest(self.fx.root, "CTX-CORE", self.fx.state())
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        record = self.fx.root / "research/evidence/EVD-TIME-TEST-1.yaml"
        edit_yaml(record, lambda d: (d.pop("input_exports"),
                                     d.update(context_inputs={"CTX-CORE": old})))
        commit_all(self.fx.root, "valid earlier manifest")
        write(self.fx.root, "core/more.h", "// new\n")
        new_core = ops.owned_hash(self.fx.state(), "CTX-CORE", "core")
        path = self.fx.root / "research/glue/CTX-CORE.json"
        data = json.loads(path.read_text())
        data["outputs"] = {"core": new_core}  # altered, keeping the old manifest_hash
        path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n")
        commit_all(self.fx.root, "altered manifest")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-CORE")
        commit_all(self.fx.root, "valid re-glue")
        evd = self.fx.state().evidence["EVD-TIME-TEST-1"]
        self.assertFalse(ops.inputs_current(self.fx.state(), "CTX-TIME", evd))

    def test_an_unchanged_directory_export_keeps_an_earlier_binding(self) -> None:
        path = self.fx.root / "research/contexts/CTX-CORE.yaml"
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        old = to_legacy_manifest(self.fx.root, "CTX-CORE", self.fx.state())
        commit_all(self.fx.root, "earlier manifest")
        path.write_text(path.read_text() + "exports: [core]\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="2")
        ops.glue(self.fx.state(), "CTX-CORE")
        state = self.fx.state()
        self.assertEqual(ops._legacy_export_digest(state, "CTX-CORE", old),
                         ops.exports_digest(state, "CTX-CORE"))
        write(self.fx.root, "core/more.h", "// new\n")
        ops.set_status(self.fx.state(), "CTX-CORE", "active")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex", tag="3")
        ops.glue(self.fx.state(), "CTX-CORE")
        state = self.fx.state()
        self.assertNotEqual(ops._legacy_export_digest(state, "CTX-CORE", old),
                            ops.exports_digest(state, "CTX-CORE"))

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

    def test_a_member_delivered_after_the_run_is_not_latched(self) -> None:
        self.fx.gate_result("M0")  # CTX-CORE is still planned, with no output
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.assertIsNone(ops.gate_latch(self.fx.state(), "M0"))

    def test_an_earlier_record_reads_the_gate_cover_from_the_project_at_its_commit(self):
        commit_all(self.fx.root, "fixture")
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.fx.deliver("CTX-TIME", "time", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-TIME")
        # At this commit COV-NEW exists but belongs to M1 and holds both nodes.
        write(self.fx.root, "research/covers/COV-NEW.yaml", """
            kind: Cover
            id: COV-NEW
            gate: M1
            target: Both
            requirements: {core: [CTX-CORE], time: [CTX-TIME]}
            """)
        commit_all(self.fx.root, "glued")
        self.fx.gate_result("M0")
        evd_id = self.fx.gate_ids("M0")[0]
        edit_yaml(self.fx.root / f"research/evidence/{evd_id}.yaml",
                  lambda d: d.pop("cover_members"))  # as recorded before 2026-12-23
        self.assertEqual(ops.gate_latch(self.fx.state(), "M0"), evd_id)
        # Now M0 uses COV-NEW (both nodes); the run covered COV-M0 (CTX-CORE).
        edit_yaml(self.fx.root / "research/covers/COV-NEW.yaml", lambda d: d.update(gate="M0"))
        edit_yaml(self.fx.root / "research/project.yaml",
                  lambda d: d["gates"][0].update(cover="COV-NEW"))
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

    def test_untracked_content_behind_a_tracked_link_does_not_count(self) -> None:
        write(self.fx.root, "data/a.txt", "a\n")
        write(self.fx.root, "data/b.txt", "b\n")
        (self.fx.root / "alias").symlink_to("data")
        (self.fx.root / "one").symlink_to("data/b.txt")
        commit_all(self.fx.root, "fixture")
        git(self.fx.root, "rm", "-q", "--cached", "data/b.txt")
        git(self.fx.root, "commit", "-qm", "b untracked")
        before = ops.gate_tree_digest(self.fx.state())
        write(self.fx.root, "data/new.txt", "untracked\n")
        write(self.fx.root, "data/b.txt", "changed, untracked\n")
        self.assertEqual(ops.gate_tree_digest(self.fx.state()), before)
        write(self.fx.root, "data/a.txt", "tracked change\n")
        self.assertNotEqual(ops.gate_tree_digest(self.fx.state()), before)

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


class P7IntegrationResultsAreFresh(FixtureCase):
    """With results out of the review subject, the integration requirement
    counts only results that verified, fresh claims cite for their current
    specification and input exports."""

    def setUp(self) -> None:
        super().setUp()
        path = self.fx.root / "research/contexts/CTX-TIME.yaml"
        path.write_text(path.read_text().replace("paths: [time]", "paths: [core/time]"))
        ovl = self.fx.root / "research/overlaps/OVL-CORE-TIME.yaml"
        ovl.write_text(ovl.read_text().replace("file: time/api.json", "file: core/time/api.json"))
        self.fx.deliver("CTX-CORE", "core", "double", "claude", "codex")
        ops.glue(self.fx.state(), "CTX-CORE")
        self.blocker = ("output core/time extends core of CTX-CORE: cite a fresh passing "
                        "integration result with --tested core")

    def aggregate(self, claim: str) -> None:
        files = "research/evidence/files/CTX-TIME/"
        write(self.fx.root, files + f"aggregate-{claim}.json", '{"passed": 9}')
        ops.add_evidence(self.fx.state(), f"EVD-AGG-{claim[4:]}", "test", "ci", "pass",
                         "ctest --preset all", [files + f"aggregate-{claim}.json"],
                         ["core", "core/time"], [claim])

    def test_a_proposed_claim_citing_an_obsolete_aggregate_does_not_count(self) -> None:
        self.fx.deliver("CTX-TIME", "core/time", "double", "claude", "codex")
        write(self.fx.root, "research/claims/CLM-TIME-AGG.yaml", """
            kind: Claim
            id: CLM-TIME-AGG
            context: CTX-TIME
            acceptance: A1
            statement: The aggregate builds.
            status: proposed
            inputs: [core/time]
            evidence: [EVD-AGG-TIME-AGG]
            """)
        self.aggregate("CLM-TIME-AGG")
        edit_yaml(self.fx.root / "research/claims/CLM-TIME-AGG.yaml",
                  lambda d: d.update(statement="Reworded."))  # the result is obsolete
        self.assertIn(self.blocker, ops.glue_blockers(self.fx.state(), "CTX-TIME"))

    def test_an_aggregate_on_stale_input_exports_does_not_count(self) -> None:
        self.fx.deliver("CTX-TIME", "core/time", "double", "claude", "codex",
                        tested=["core", "core/time"], reviewed=["core", "core/time"])
        self.assertNotIn(self.blocker, ops.glue_blockers(self.fx.state(), "CTX-TIME"))
        edit_yaml(self.fx.root / "research/evidence/EVD-TIME-TEST-1.yaml",
                  lambda d: d.update(input_exports={"CTX-CORE": "0" * 64}))
        self.assertIn(self.blocker, ops.glue_blockers(self.fx.state(), "CTX-TIME"))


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
