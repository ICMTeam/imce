# SPDX-License-Identifier: Apache-2.0
"""Operations on the research state: evidence, claims, overlaps, gluing,
scheduling, restriction and progress reporting.

Every operation is deterministic over the files in the repository. None of
them runs a command named in a manifest: tests are run by the developer or
CI, and their output files enter as hashed evidence.
"""

from __future__ import annotations

import datetime as dt
import json
import os
import re
import subprocess
from pathlib import Path
from typing import Any

import yaml

from . import history, model
from .model import (
    ABSENT, ID_PATTERN, SHA256, SUBJECT_LINE, _bookkeeping, bookkeeping_route,
    claim_input_problems, context_inputs, review_report_problem, unpinned_result_files, State, StateError, canonical_hash, dependents, hash_path, is_under,
    content_context, manifest_problems, norm_path, sha256_bytes, structural_context,
    topological_order, validate,
)

PENDING, PASS, FAIL = "pending", "pass", "fail"


def _outputs(ctx: dict[str, Any]) -> list[str]:
    return list((ctx.get("outputs") or {}).get("paths", []) or [])


def _later(state: State, ctx_id: str) -> set[str]:
    cache = state.__dict__.get("_dependents")
    if cache is None:
        cache = state.__dict__["_dependents"] = dependents(state)
    return cache.get(ctx_id, set())


def nested_outputs(state: State, ctx_id: str, rel: str) -> list[tuple[str, str]]:
    """(later node, path) for every output of a later node inside ``rel``."""
    return sorted((later, norm_path(out)) for later in _later(state, ctx_id)
                  for out in _outputs(state.contexts[later])
                  if is_under(out, rel) and norm_path(out) != norm_path(rel))


def _earlier(state: State, ctx_id: str) -> set[str]:
    cache = state.__dict__.setdefault("_earlier", {})
    if ctx_id not in cache:
        cache[ctx_id] = {c for c in state.contexts if ctx_id in _later(state, c)}
    return cache[ctx_id]


def owned_hash(state: State, ctx_id: str | None, rel: str) -> str | None:
    """Hash of ``rel`` as seen by ``ctx_id``: the outputs that other nodes
    declare inside ``rel`` are excluded unless they belong to ``ctx_id`` or
    to one of its (transitive) inputs. An earlier node thus never depends on
    its extensions, and an extension's integration result depends on itself
    and what it builds on, not on siblings. The shared paths inside ``rel``
    are excluded too: a node binds a shared path only by naming it (or a
    path inside it), so one node's entry in a shared file does not reopen
    another node that tested the directory around it. Plan data inside
    ``rel`` is excluded as well, and no claim may name it. Without a context
    this is the plain content hash."""
    return hash_path(state.root, rel, _not_owned(state, ctx_id, rel))


def _not_owned(state: State, ctx_id: str | None, rel: str) -> list[str]:
    """The outputs and shared paths ``owned_hash`` excludes from ``rel`` for
    ``ctx_id``."""
    if ctx_id is None or ctx_id not in state.contexts:
        return []
    cache = state.__dict__.setdefault("_not_owned", {})
    if (ctx_id, rel) not in cache:
        cache[(ctx_id, rel)] = _not_owned_now(state, ctx_id, rel)
    return cache[(ctx_id, rel)]


def _not_owned_now(state: State, ctx_id: str, rel: str) -> list[str]:
    keep = _earlier(state, ctx_id) | {ctx_id}
    inside = [norm_path(out) for other, ctx in state.contexts.items() if other not in keep
              for out in _outputs(ctx)]
    inside += [norm_path(p) for p in state.project.get("shared_paths", []) or []]
    inside += list(model.PLAN_DATA)  # lead decision of 2026-12-24
    return sorted({p for p in inside if is_under(p, rel) and p != norm_path(rel)})


def tested_hash(state: State, ctx_id: str | None, rel: str) -> str:
    """``owned_hash`` of a tested path, or ``ABSENT`` for a verified absence
    (a result may prove that an obsolete path is gone). A path inside an
    output of another node that declares ``exports`` binds only what that
    node exports there (P2): another node's result that names
    ``docs/OS.md`` binds the binding rules, not the rest of the page."""
    owner = _exporting_owner(state, ctx_id, rel)
    if owner is not None:
        return _export_view(state, owner, rel)
    view = _dependency_view(state, ctx_id, rel)
    if view is not None:
        return view
    digest = owned_hash(state, ctx_id, rel)
    return ABSENT if digest is None else digest


def _dependency_record_view(state: State, ctx_id: str, blob: bytes,
                            executable: bool) -> str | None:
    """The part of ``docs/dependencies.json`` (as ``blob``) that a result of
    ``ctx_id`` binds: everything but the provider entries that declare other
    nodes (lead decision of 2026-12-27). None when the bytes are not such a
    record."""
    try:
        data = json.loads(blob.decode("utf-8"))
    except (UnicodeDecodeError, ValueError):
        return None
    entries = model.declared_providers(data)
    if entries is None:
        return None
    own = dict(data)
    if "providers" in data:
        own["providers"] = [e for e, ids in entries if ctx_id in ids]
    return canonical_hash({"dependency_view_of": ctx_id, "path": model.DEPENDENCY_RECORD,
                           "executable": executable, "record": own})


def _dependency_view(state: State, ctx_id: str | None, rel: str) -> str | None:
    """``_dependency_record_view`` of the current file for a node's result
    that names ``docs/dependencies.json``, or None (no node, another path,
    a link, a missing or unreadable file, or not a record): adding or
    changing a provider entry stales only the nodes the entry names."""
    if ctx_id is None or ctx_id not in state.contexts or norm_path(rel) != model.DEPENDENCY_RECORD:
        return None
    path = state.root / model.DEPENDENCY_RECORD
    if path.is_symlink() or path.parent.is_symlink() or not path.is_file():
        return None
    try:
        blob = path.read_bytes()
        executable = bool(path.stat().st_mode & 0o100)
    except OSError:
        return None
    return _dependency_record_view(state, ctx_id, blob, executable)


def _exporting_owner(state: State, ctx_id: str | None, rel: str) -> str | None:
    """The node other than ``ctx_id`` whose exports narrow what a result of
    ``ctx_id`` naming ``rel`` binds, if any: it declares ``exports``, an
    output of it contains ``rel``, ``rel`` exists, at least one of its
    export entries lies at or under ``rel``, and no other node has an output
    at or under ``rel`` (an extension's own content is never narrowed away).
    Otherwise the path is hashed whole."""
    if ctx_id is None:
        return None
    for other, ctx in state.contexts.items():
        if other == ctx_id or not isinstance(ctx.get("exports"), list) or not any(
                is_under(rel, out) for out in _outputs(ctx)):
            continue
        if not (state.root / norm_path(rel)).exists() and \
                not (state.root / norm_path(rel)).is_symlink():
            return None
        if not any(is_under(str(e).partition("#")[0], rel) for e in ctx["exports"]):
            return None
        if any(is_under(out, rel) for third, c in state.contexts.items() if third != other
               for out in _outputs(c)):
            return None
        return other
    return None


def _export_view(state: State, owner: str, rel: str) -> str:
    entries = {e: d for e, d in exports(state, owner).items()
               if is_under(str(e).partition("#")[0], rel)}
    return canonical_hash({"exports_of": owner, "path": norm_path(rel), "entries": entries})


def tested_matches(state: State, ctx_id: str | None, rel: str, recorded: Any) -> bool:
    """Whether a recorded hash of a tested path binds its current content.
    For a path in an exporting node's output (``tested_hash``), a hash
    recorded before 2026-12-23 is the plain content hash: it counts when it
    equals the current one, or when it is the hash of a committed version of
    the file (in the history of HEAD) that exports exactly what the file
    exports now."""
    if recorded == tested_hash(state, ctx_id, rel):
        return True
    view = _dependency_view(state, ctx_id, rel)
    if view is not None:
        return _dependency_matches(state, ctx_id, rel, recorded, view)
    owner = _exporting_owner(state, ctx_id, rel)
    if owner is None or not isinstance(recorded, str):
        return False
    current = owned_hash(state, ctx_id, rel)
    if recorded == (ABSENT if current is None else current):
        return True
    declared = [str(e) for e in state.contexts[owner].get("exports") or []
                if str(e).partition("#")[0] == norm_path(rel)]
    if not declared or any(str(e).partition("#")[0] != norm_path(rel) for e in declared) or \
            any(is_under(str(e).partition("#")[0], rel) and str(e).partition("#")[0] != norm_path(rel)
                for e in state.contexts[owner].get("exports") or []):
        return False  # only a file whose exports are its own sections is reconstructed
    now = exports(state, owner)
    for _, blob in history.versions(state.root, norm_path(rel)):
        digest = sha256_bytes(blob)
        if recorded not in (digest, sha256_bytes(f"{digest}\0executable".encode("utf-8"))):
            continue
        text = blob.decode("utf-8", "replace")
        then = {}
        for entry in declared:
            anchor = entry.partition("#")[2]
            if not anchor:
                then[entry] = recorded
                continue
            body = _section_text(text, anchor)
            then[entry] = None if body is None else sha256_bytes(body.encode("utf-8"))
        if all(then[e] == now.get(e) for e in declared):
            return True
    return False


def _dependency_matches(state: State, ctx_id: str, rel: str, recorded: Any,
                        view: str) -> bool:
    """Whether a plain content hash of ``docs/dependencies.json``, recorded
    before the lead decision of 2026-12-27, binds the current file for
    ``ctx_id`` (``_plain_dependency_digests``)."""
    return isinstance(recorded, str) and recorded in _plain_dependency_digests(
        state, ctx_id, view)


def _plain_dependency_digests(state: State, ctx_id: str, view: str) -> list[str]:
    """Plain content hashes of ``docs/dependencies.json`` that bind the
    current file for ``ctx_id``: the current hash, and the hash of every
    version that Git's path-limited log of HEAD lists with merge diffs
    (``history.versions(..., merges=True)``: default history simplification,
    so a side branch it prunes is not searched; main is squash-only) whose
    view for ``ctx_id`` equals the current view ``view``. One rule for every record that hashed the file plainly: tested
    inputs, seals and each review-subject formula."""
    current = owned_hash(state, ctx_id, model.DEPENDENCY_RECORD)
    found = [] if current is None else [current]
    for _, blob in history.versions(state.root, model.DEPENDENCY_RECORD, merges=True):
        digest = sha256_bytes(blob)
        for executable, plain in ((False, digest),
                                  (True, sha256_bytes(f"{digest}\0executable".encode("utf-8")))):
            if plain not in found and \
                    _dependency_record_view(state, ctx_id, blob, executable) == view:
                found.append(plain)
    return found


def integration_problems(state: State, ctx_id: str) -> list[str]:
    """An output nested in an earlier node's output needs a passing
    non-review result of this node that tested the earlier output as a
    whole, by name (the aggregate with this extension integrated). It is
    bound to both nodes' content, so a later change of the extension makes
    the extension, not the earlier node, prove the aggregate again."""
    # Only a result a verified, fresh claim cites, produced for that claim's
    # current specification and the current exports of the node's inputs,
    # on the current tested content: a proposed claim, or one citing an
    # obsolete result, proves nothing.
    results = []
    for claim_id, claim in sorted(state.claims.items()):
        if claim.get("context") != ctx_id or claim.get("status") != "verified" \
                or claim_staleness(state, claim_id):
            continue
        spec = claim_spec(state, claim_id)
        for evd_id in claim.get("evidence", []) or []:
            e = state.evidence.get(evd_id) or {}
            if e.get("type") != "review" and e.get("verdict") == "pass" \
                    and (e.get("claim_specs") or {}).get(claim_id) == spec \
                    and inputs_current(state, ctx_id, e) and all(
                        tested_matches(state, ctx_id, rel, digest)
                        for rel, digest in (e.get("tested_inputs") or {}).items()):
                results.append(e)
    problems = []
    for out in _outputs(state.contexts[ctx_id]):
        for early in sorted(_earlier(state, ctx_id)):
            for parent in _outputs(state.contexts[early]):
                if is_under(out, parent) and norm_path(out) != norm_path(parent) and not any(
                        norm_path(parent) in (e.get("tested_inputs") or {}) for e in results):
                    problems.append(f"output {out} extends {parent} of {early}: cite a fresh "
                                    f"passing integration result with --tested {parent}")
    return problems


def successor_content(state: State, ctx_id: str) -> list[str]:
    """Outputs of ``ctx_id`` that already hold content in the subdirectory of
    a later node that has not started: results and gluing must not rely on it."""
    problems = []
    for rel in _outputs(state.contexts[ctx_id]):
        for later, sub in nested_outputs(state, ctx_id, rel):
            if state.contexts[later].get("status") == "planned" \
                    and os.path.lexists(state.root / sub):  # a dangling link is content
                problems.append(f"output {rel} has content in {sub}, which belongs to the "
                                f"planned node {later}")
    return problems


def _same(recorded: str | None, current: str | None) -> bool:
    return recorded == current


def reference_hashes(state: State, ctx: dict[str, Any]) -> dict[str, str | None]:
    """SHA-256 of the text of every reference section a context declares
    (``None`` when the file or section is missing)."""
    found: dict[str, str | None] = {}
    for ref in ctx.get("references", []) or []:
        rel, _, anchor = str(ref).partition("#")
        path = state.root / rel
        if not path.is_file():
            found[ref] = None
            continue
        body = _section(path, anchor) if anchor else path.read_text(encoding="utf-8")
        found[ref] = None if body is None else sha256_bytes(body.encode("utf-8"))
    return found


def claim_spec(state: State, claim_id: str) -> str:
    """Hash of what a claim asserts: its owner, statement, acceptance item
    and its text, the text of the context's reference sections, inputs (as
    written) and claim dependencies. Evidence records it when produced."""
    claim = state.claims[claim_id]
    ctx = state.contexts.get(claim.get("context"), {})
    text = next((a.get("text") for a in ctx.get("acceptance") or []
                 if a.get("id") == claim.get("acceptance")), None)
    inputs = claim.get("inputs")
    return canonical_hash({"context": claim.get("context"), "statement": claim.get("statement"),
                           "acceptance": claim.get("acceptance"), "acceptance_text": text,
                           "references": reference_hashes(state, ctx),
                           "inputs": _as_written(inputs),
                           "depends_on": {d: (state.claims.get(d) or {}).get("input_hashes")
                                          for d in sorted(claim.get("depends_on", []) or [])}})


def _as_written(inputs: Any) -> Any:
    """Claim inputs for the specification: a list of strings sorted,
    anything else with its YAML types (so 7 and "7", or a date and its
    text, differ)."""
    if isinstance(inputs, list) and all(isinstance(p, str) for p in inputs):
        return sorted(inputs)
    # Tagged, so no malformed value hashes like a valid list of paths.
    if not isinstance(inputs, list):
        return {"malformed": [type(inputs).__name__, repr(inputs)]}
    return {"malformed": ["list", [[type(p).__name__, repr(p)] for p in inputs]]}


def review_subject(state: State, ctx_id: str,
                   material_as: dict[str, str] | None = None) -> str:
    """Digest of what a review of ``ctx_id`` judges: the context without
    lifecycle and scheduling fields (acceptance items included), every claim
    specification, the owned content of every output and of every declared
    claim input. A review report must name it. Test results are not part of
    it: the tool checks mechanically that each cited result is on the
    current content and specification (seal, staleness, glue), so recording
    the test round of an accepted review, or re-running a test on unchanged
    content, needs no new review. ``material_as`` replaces the hash of the
    material paths it names (``accepted_subjects`` only)."""
    ctx = state.contexts[ctx_id]
    claims = sorted(c for c, v in state.claims.items() if v.get("context") == ctx_id)
    material = sorted({p for c in claims for p in _declared_inputs(state.claims[c])
                       if not _bookkeeping(p)})
    subject = {"subject": 2, "context": content_context(ctx),
               "claims": {c: claim_spec(state, c) for c in claims},
               "outputs": {p: owned_hash(state, ctx_id, p) for p in _outputs(ctx)},
               "material": {p: (material_as or {}).get(p, tested_hash(state, ctx_id, p))
                            for p in material}}
    retired = {c: state.claims[c]["retired_failures"] for c in claims
               if state.claims[c].get("retired_failures")}
    if retired:  # the reviewer judges each named successor
        subject["retired_failures"] = retired
    return canonical_hash(subject)


def _declared_inputs(claim: dict[str, Any]) -> list[str]:
    inputs = claim.get("inputs")
    return [p for p in inputs if isinstance(p, str)] if isinstance(inputs, list) else []


def accepted_subjects(state: State, ctx_id: str, until: str | None = None,
                      commit: Any = None) -> set[str]:
    """Subjects a review recorded at ``until`` (on ``commit``) may name to
    count for the current content: the current subject and, for reviews
    recorded before the repair of 2026-12-23, the subject the earlier
    formula (context with scheduling fields, results included) gives for
    the current content under any committed version of the manifest that
    differs only in scheduling, with all results, or only those recorded up
    to the review (an appended rerun recorded in a later second does not
    count against it; a rerun in the same second, or a replacement of a
    cited result that tested paths beyond the declared inputs, even by an
    equivalent rerun, needs a new review). Each candidate hashes the current
    content of every output and material path, so a match means the
    reviewed content equals the current content. The one exception (P2): a
    material path another node exports from may instead be hashed as it
    was committed at the review's commit, when it exports there exactly
    what it exports now: one further candidate takes every such page whose
    committed version qualifies at the commit and leaves the others as
    they are now (no search over combinations)."""
    found = {review_subject(state, ctx_id)}
    # A review recorded before the lead decision of 2026-12-27 hashed a
    # declared docs/dependencies.json plainly: it counts while a committed
    # version with that hash shows the node the entries it sees now.
    view = _dependency_view(state, ctx_id, model.DEPENDENCY_RECORD)
    if view is not None and any(model.DEPENDENCY_RECORD in _declared_inputs(v)
                                for v in state.claims.values()
                                if v.get("context") == ctx_id):
        for digest in _plain_dependency_digests(state, ctx_id, view):
            found.add(review_subject(state, ctx_id, {model.DEPENDENCY_RECORD: digest}))
    if any(v.get("retired_failures") for v in state.claims.values()
           if v.get("context") == ctx_id):
        # Only a subject that binds the retirements counts: no earlier
        # formula held them, so no earlier review judged a successor.
        return found
    for structure in legacy_structures(state, ctx_id):
        found.update(_legacy_subject(state, ctx_id, structure))
        if until is not None:
            found.update(_legacy_subject(state, ctx_id, structure, until, commit))
    return found


def _legacy_subject(state: State, ctx_id: str, structure: dict[str, Any],
                    until: str | None = None, commit: Any = None) -> list[str]:
    """The review subject as recorded before 2026-12-23, for ``structure``,
    counting only results recorded at or before ``until`` when given; with
    ``commit``, also the variant with exporting material read at it."""
    ctx = state.contexts[ctx_id]
    claims = sorted(c for c, v in state.claims.items() if v.get("context") == ctx_id)

    def known(evd_id: str) -> bool:
        return until is None or str((state.evidence.get(evd_id) or {}).get(
            "recorded_at", "")) <= until
    # Result files are pinned by SHA-256 in their records (validate checks
    # them); they are bookkeeping, not material the review re-hashes.
    material = sorted({p for c in claims for p in result_inputs(
        state, dict(state.claims[c], evidence=[e for e in state.claims[c].get("evidence", [])
                                               or [] if known(e)]))
        if not _bookkeeping(p)})
    results = {e: {"verdict": v.get("verdict"), "supports": sorted(v.get("supports") or []),
                   "sources": [x.get("sha256") for x in v.get("sources", []) or []]}
               for e, v in state.evidence.items()
               if v.get("type") != "review" and set(v.get("supports") or []) & set(claims)
               and known(e)}
    base = {"context": structure, "claims": {c: claim_spec(state, c) for c in claims},
            "outputs": {p: owned_hash(state, ctx_id, p) for p in _outputs(ctx)},
            "results": results}
    plain = {p: owned_hash(state, ctx_id, p) for p in material}
    variants = [plain]
    if isinstance(commit, str) and commit:
        then = dict(plain)
        for p in material:
            if _exporting_owner(state, ctx_id, p) is None:
                continue
            # From the objects in the history of HEAD, or for a commit
            # outside it (a squash-merged branch) from the tracked ledger.
            digest = history.digest_at(state.root, commit, norm_path(p))
            if digest is None:
                continue
            if tested_matches(state, ctx_id, p, digest):
                then[p] = digest
        if then != plain:
            variants.append(then)
    view = _dependency_view(state, ctx_id, model.DEPENDENCY_RECORD)
    if view is not None and model.DEPENDENCY_RECORD in plain:
        # The earlier formula hashed docs/dependencies.json plainly too: the
        # same plain digests as for every other record (lead decision of
        # 2026-12-27), in each variant.
        digests = _plain_dependency_digests(state, ctx_id, view)
        variants = [dict(v, **{model.DEPENDENCY_RECORD: d}) for v in variants for d in digests]
    found = []
    for material_hashes in variants:
        digest = canonical_hash(dict(base, material=material_hashes))
        if digest not in found:
            found.append(digest)
    return found


def legacy_structures(state: State, ctx_id: str) -> list[dict[str, Any]]:
    """Structural forms (lifecycle fields dropped, scheduling kept) of every
    committed version (in the history of HEAD) of the manifest whose content
    (``content_context``, compared by canonical hash) equals the current
    one: what records made before the repair of 2026-12-23 hashed. Exact: a
    version with any other difference is not among them, and an uncommitted
    manifest explains no earlier record."""
    cache = state.__dict__.setdefault("_legacy_structures", {})
    if ctx_id in cache:
        return cache[ctx_id]
    ctx = state.contexts[ctx_id]
    # Canonical JSON, not Python equality: true, 1 and 1.0 differ here as
    # they do in every hash the tool records.
    now = canonical_hash(content_context(ctx))
    found: list[dict[str, Any]] = []
    seen: set[str] = set()
    rel = state.rel(ctx_id) if ctx_id in state.files else f"research/contexts/{ctx_id}.yaml"
    for _, blob in history.versions(state.root, rel):  # committed versions only
        try:
            data = model.safe_load(blob.decode("utf-8"))
        except (UnicodeDecodeError, yaml.YAMLError):
            continue
        if isinstance(data, dict) and canonical_hash(content_context(data)) == now:
            structure = structural_context(data)
            key = canonical_hash(structure)
            if key not in seen:
                seen.add(key)
                found.append(structure)
    cache[ctx_id] = found
    return found


def context_hash_matches(state: State, ctx_id: str, recorded: Any) -> bool:
    """Whether a glue manifest's ``context_hash`` binds the current content:
    the hash of ``content_context``, or (manifests made before 2026-12-23)
    the structural hash of a version that differs only in scheduling."""
    ctx = state.contexts[ctx_id]
    if recorded == canonical_hash(content_context(ctx)):
        return True
    return any(recorded == canonical_hash(s) for s in legacy_structures(state, ctx_id))


def exports(state: State, ctx_id: str) -> dict[str, str | None]:
    """What a node exports to the nodes that take it as an input, as it is
    now: by default the owned content of each output (interface files are
    outputs); a context may narrow it with ``exports``, a list of its own
    output paths or ``path#section`` entries (the text of one Markdown
    section of an output file)."""
    ctx = state.contexts[ctx_id]
    declared = ctx.get("exports")
    if declared is None:
        return {p: owned_hash(state, ctx_id, p) for p in _outputs(ctx)}
    found: dict[str, str | None] = {}
    for entry in declared:
        rel, _, anchor = str(entry).partition("#")
        if anchor:
            path = state.root / rel
            body = _section(path, anchor) if path.is_file() and not path.is_symlink() else None
            found[entry] = None if body is None else sha256_bytes(body.encode("utf-8"))
        else:
            found[entry] = owned_hash(state, ctx_id, rel)
    return found


def _manifest_exports(state: State, ctx_id: str, manifest: dict[str, Any],
                      commit: str | None) -> dict[str, str | None] | None:
    """What a glue manifest exported. A manifest made since 2026-12-23
    records it. For an earlier one it is derived exactly from what the
    manifest recorded: its outputs (default exports), or for a declared
    export the file at the manifest's commit (``commit``, or the working
    tree for the current manifest), counted only when its SHA-256 equals
    the output hash the manifest recorded for it. None when that cannot be
    established."""
    if isinstance(manifest.get("exports"), dict):
        return manifest["exports"]
    outputs = manifest.get("outputs") or {}
    ctx = state.contexts[ctx_id]
    declared = ctx.get("exports")
    if declared is None:
        return dict(outputs) if sorted(outputs) == sorted(_outputs(ctx)) else None
    found: dict[str, str | None] = {}
    for entry in declared:
        rel, _, anchor = str(entry).partition("#")
        if rel not in outputs:
            return None
        if not anchor:
            found[entry] = outputs[rel]  # the hash the manifest recorded
            continue
        if commit is None:
            path = state.root / rel
            found_file = (path.read_bytes(), bool(path.stat().st_mode & 0o100)) \
                if path.is_file() and not path.is_symlink() else None
        else:
            found_file = history.file_at(state.root, commit, rel)
        if found_file is None:
            return None
        data, executable = found_file
        digest = sha256_bytes(data)
        if executable:  # as ``hash_path`` hashes an executable file
            digest = sha256_bytes(f"{digest}\0executable".encode("utf-8"))
        if digest != outputs[rel]:
            return None
        body = _section_text(data.decode("utf-8", "replace"), anchor)
        found[entry] = None if body is None else sha256_bytes(body.encode("utf-8"))
    return found


def _glue_data(state: State, ctx_id: str) -> dict[str, Any] | None:
    path = state.glue_manifest(ctx_id)
    try:
        data = json.loads(path.read_text(encoding="utf-8")) if path.is_file() else None
    except ValueError as err:
        raise StateError(f"{path}: not a glue manifest ({err})") from err
    if data is not None and not isinstance(data, dict):
        raise StateError(f"{path}: not a glue manifest")
    return data


def exports_digest(state: State, ctx_id: str) -> str | None:
    """Digest of what a glued node exports now (None if it is not glued or
    its exports cannot be established)."""
    cache = state.__dict__.setdefault("_exports_digest", {})
    if ctx_id not in cache:
        manifest = _glue_data(state, ctx_id)
        found = None if manifest is None else _manifest_exports(state, ctx_id, manifest, None)
        cache[ctx_id] = None if found is None else canonical_hash(found)
    return cache[ctx_id]


def input_exports(state: State, ctx_id: str) -> dict[str, str | None]:
    """Current export digests of a context's inputs (``None`` if unglued)."""
    inputs = state.contexts[ctx_id].get("inputs", [])  # only an omitted field defaults
    if not isinstance(inputs, list) or not all(isinstance(d, str) for d in inputs):
        raise StateError(f"{ctx_id}: inputs must be a list of context IDs")
    return {str(dep): exports_digest(state, dep) if dep in state.contexts else None
            for dep in inputs}


def _legacy_export_digest(state: State, dep: str, manifest_hash: Any) -> str | None:
    """The export digest of the manifest of ``dep`` whose ``manifest_hash``
    an earlier record bound: the current manifest, or a committed version of
    it found in the history of HEAD. None when no version has that hash."""
    if manifest_hash is None or dep not in state.contexts:
        return None
    cache = state.__dict__.setdefault("_legacy_export", {})
    if (dep, manifest_hash) in cache:
        return cache[(dep, manifest_hash)]
    found = None
    current = _glue_data(state, dep)
    if current is not None and current.get("manifest_hash") == manifest_hash:
        found = exports_digest(state, dep)
    if found is None:
        for commit, blob in history.versions(state.root, f"research/glue/{dep}.json"):
            try:
                data = json.loads(blob.decode("utf-8"))
            except ValueError:
                continue
            if isinstance(data, dict) and data.get("manifest_hash") == manifest_hash \
                    and _intact_manifest(data, dep):
                exported = _manifest_exports(state, dep, data, commit)
                if exported is not None:
                    found = canonical_hash(exported)
                    break
    cache[(dep, manifest_hash)] = found
    return found


def _intact_manifest(data: dict[str, Any], ctx_id: str) -> bool:
    """Whether a glue manifest names ``ctx_id`` and its ``manifest_hash`` is
    the canonical hash of the rest (an altered committed version is not)."""
    rest = {k: v for k, v in data.items() if k != "manifest_hash"}
    return data.get("context") == ctx_id and canonical_hash(rest) == data.get("manifest_hash")


def inputs_current(state: State, ctx_id: str, record: dict[str, Any]) -> bool:
    """Whether a record (a result or a glue manifest) was made against the
    current exports of the node's inputs. A record made since 2026-12-23
    binds the export digests (``input_exports``); an earlier one bound glue
    manifest hashes (``context_inputs`` in results, ``inputs`` in glue
    manifests), and counts when the exports at each bound manifest equal
    the input's exports now (P4: exact, not permissive)."""
    now = input_exports(state, ctx_id)
    if "input_exports" in record:
        return record.get("input_exports") == now
    old = record.get("context_inputs", record.get("inputs"))
    if old is None:
        old = {}
    if not isinstance(old, dict) or sorted(old) != sorted(now):
        return False
    return all(now[dep] is not None and _legacy_export_digest(state, dep, digest) == now[dep]
               for dep, digest in old.items())


def input_manifests(state: State, ctx_id: str) -> dict[str, str | None]:
    """Current manifest hashes of a context's inputs (``None`` if unglued)."""
    result = {}
    inputs = state.contexts[ctx_id].get("inputs", [])  # only an omitted field defaults
    if not isinstance(inputs, list) or not all(isinstance(d, str) for d in inputs):
        raise StateError(f"{ctx_id}: inputs must be a list of context IDs")
    for dep in inputs:
        path = state.glue_manifest(dep)
        try:
            result[str(dep)] = (json.loads(path.read_text(encoding="utf-8"))
                                .get("manifest_hash") if path.is_file() else None)
        except (ValueError, AttributeError) as err:
            raise StateError(f"{path}: not a glue manifest ({err})") from err
    return result


def git_head(root: Path) -> str:
    """Returns the commit of HEAD, or ``unknown`` outside a Git checkout."""
    try:
        out = subprocess.run(["git", "-C", str(root), "rev-parse", "HEAD"],
                             capture_output=True, text=True, check=True)
        return out.stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return "unknown"


def now() -> str:
    """Returns the current UTC time in ISO 8601 with seconds."""
    return dt.datetime.now(dt.timezone.utc).replace(microsecond=0).isoformat()


def _dump(path: Path, data: dict[str, Any]) -> None:
    model.invalidate()
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(yaml.safe_dump(data, sort_keys=False, allow_unicode=True,
                                   width=78), encoding="utf-8")


# ---------------------------------------------------------------- evidence

def inputs_digest(state: State, tested: list[str]) -> str:
    """Digest of what a node run consumes, taken with `run begin` before the
    command and checked again when it is recorded: the content of the
    tested paths, every claim's specification and owner, and every node's
    prerequisites (IDs, glue manifests and health). A result is recorded
    against them as they were when it ran."""
    for rel in tested:
        if model._bad_path(rel):
            raise StateError(f"--tested {rel!r}: give a repository path in normal form")
    deps = sorted({d for c in state.contexts for d in input_exports(state, c)})
    # Raw bytes: a run that rewrites a context manifest changes its input.
    return canonical_hash({"tested": {rel: hash_path(state.root, rel, raw=True,
                                                     bookkeeping=False)
                                      for rel in sorted(set(tested))},
                           "claims": {c: claim_spec(state, c) for c in sorted(state.claims)},
                           "contexts": {c: input_exports(state, c)
                                        for c in sorted(state.contexts)},
                           "health": {d: context_health(state, d) for d in deps
                                      if d in state.contexts}})


def add_evidence(state: State, evd_id: str, kind: str, by: str, verdict: str,
                 command: str, sources: list[str], tested: list[str],
                 supports: list[str], note: str | None = None,
                 config: str | None = None, gate: str | None = None,
                 begin: str | None = None, dry_run: bool = False) -> Path | str:
    """Writes an evidence record with hashed sources and tested inputs.

    With ``dry_run`` every check runs, nothing is kept, and the exact
    serialized record is returned, so it can be secret-scanned before the
    immutable record is made.

    ``tested`` are the paths the result is about (code, tests, data), hashed
    now, so that a later seal can prove the result belongs to the current
    content.
    """
    if not ID_PATTERN["Evidence"].fullmatch(evd_id):
        raise StateError(f"malformed evidence id {evd_id}")
    if evd_id in state.evidence:
        raise StateError(f"{evd_id} exists; evidence is never overwritten")
    if not supports and not gate:
        raise StateError("evidence must name the claims it is about (--supports), "
                         "or be a whole-tree result of a gate (--gate)")
    if gate and (supports or kind in model.DOCUMENT_TYPES):
        raise StateError("a whole-tree gate result is a run's result (not a review or a "
                         "decision) about no claim")
    for claim_id in supports:
        if claim_id not in state.claims:
            raise StateError(f"write claim {claim_id} (status proposed) before its evidence")
        problems = claim_input_problems(state.root, state.claims[claim_id])
        problems += [f"its context: {p}" for p in model.reference_problems(
            state.root, state.contexts.get(state.claims[claim_id].get("context"), {}))]
        if problems:
            raise StateError(f"{claim_id}: " + "; ".join(problems))
    if not sources:
        raise StateError("evidence needs at least one source file")
    contexts = {state.claims[c].get("context") for c in supports}
    if len(contexts) > 1:
        raise StateError("evidence supports claims of one context only")
    ctx_id = next(iter(contexts), None)
    if verdict == "pass" and ctx_id is not None:
        unsound = input_problems(state, ctx_id) + successor_content(state, ctx_id)
        for claim_id in supports:
            for dep in state.claims[claim_id].get("depends_on", []) or []:
                if dep not in state.claims or state.claims[dep].get("status") != "verified" \
                        or claim_staleness(state, dep):
                    unsound.append(f"claim dependency {dep} is not verified and fresh")
        if unsound:
            raise StateError("a passing result needs sound prerequisites and a tree without "
                             "later nodes' content:\n  " + "\n  ".join(unsound))
    if kind == "review" and verdict == "pass" and ctx_id is not None:
        if state.contexts[ctx_id].get("implementer") == by:
            raise StateError(f"a review by the implementer {by} is not independent")
    before = set(validate(state))
    entries = []
    checkout = model._is_checkout_root(state.root.resolve())
    for rel in sources:
        rel = norm_path(rel)
        path = state.root / rel
        if model._bad_path(rel):
            raise StateError(f"source {rel!r}: give a repository path in normal form")
        if not path.is_file() or path.is_symlink() or (
                model._resolved(state.root, rel) or "") != rel:
            raise StateError(f"source {rel} is not a regular file reached without links")
        ignored = checkout and subprocess.run(
            ["git", "-C", str(state.root), "check-ignore", "-q", "--no-index", "--", rel],
            capture_output=True).returncode == 0
        data = path.read_bytes()
        digest = sha256_bytes(data)
        for other_id, other in sorted(state.evidence.items()):
            if other.get("type") == "review" and any(
                    x.get("sha256") == digest for x in other.get("sources", []) or []):
                if kind == "review":
                    raise StateError(f"the same report is already recorded as {other_id}")
                raise StateError(f"{rel} cites review report of {other_id} as a result")
        if model.raw_source({"type": kind}):
            # Raw run output (lead decision of 2026-12-24, third): kept out
            # of the repository; the record keeps digest, size and excerpt.
            area = f"{model.RAW_OUTPUT}/gates" if gate else model.RAW_OUTPUT
            if not is_under(rel, area) or rel == area:
                raise StateError(f"{rel}: a run's raw output is saved under {area}/ (untracked, "
                                 "ignored by Git); only review and decision reports are kept "
                                 "in the repository")
            if checkout and not ignored:
                raise StateError(f"{rel}: raw output must be ignored by Git (add "
                                 f"/{model.RAW_OUTPUT}/ to .gitignore)")
            if checkout and model.git_tracks(state.root, rel):
                raise StateError(f"{rel}: raw output is tracked by Git; remove it from the "
                                 "index (git rm --cached), raw output never enters the "
                                 "repository")
            if kind == "device":
                from .remote import TOOLKIT_HEADER  # remote imports ops
                header = data.split(b"\n== command output\n", 1)[0]
                if TOOLKIT_HEADER.encode("ascii") in header.split(b"\n"):
                    raise StateError(f"{rel}: a --toolkit run (no GPU visible to the command) "
                                     "is not device evidence")
            entries.append({"path": rel, "sha256": digest, "size": len(data),
                            "excerpt": model.output_excerpt(data, state.root)})
            continue
        if not is_under(rel, model.EVIDENCE_FILES):
            raise StateError(f"{rel}: a {kind} report is kept under {model.EVIDENCE_FILES}/")
        if ignored:
            raise StateError(f"source {rel} is ignored by Git and would not be committed")
        if checkout and _git_rewrites(state, rel):
            raise StateError(f"{rel}: Git may rewrite its line endings on commit, breaking "
                             "its pin; keep result files under research/evidence/files "
                             "(marked -text by research/evidence/.gitattributes)")
        entries.append({"path": rel, "sha256": digest})
    if gate is None and kind != "review" and begin is not None \
            and begin != inputs_digest(state, tested):
        raise StateError("the tested inputs, a claim specification or a node's prerequisites "
                         "changed since the run began (the command changed its own inputs, a "
                         "claim or context was edited or glued, or a different --tested than "
                         "at `run begin`): restore them and run again")
    tested_inputs = {}
    for rel in tested:
        if model._bad_path(rel):
            raise StateError(f"--tested {rel!r}: give a repository path in normal form")
        if gate is None and bookkeeping_route(state.root, rel):
            raise StateError(f"{rel} is bookkeeping (lifecycle, evidence, claims, glue, run "
                             "log or status page), which `validate` checks on every command; "
                             "a result cannot test it")
        tested_inputs[rel] = tested_hash(state, ctx_id, rel)  # ABSENT proves a path is gone
    data: dict[str, Any] = {
        "kind": "Evidence", "id": evd_id, "type": kind, "by": by,
        "verdict": verdict, "commit": git_head(state.root), "command": command,
        "recorded_at": now(), "sources": entries, "tested_inputs": tested_inputs,
        "supports": supports,
        "claim_specs": {c: claim_spec(state, c) for c in supports},
    }
    if config:
        data["config"] = config
    if gate:
        if gate not in state.gates():
            raise StateError(f"unknown gate {gate}")
        if tested:
            raise StateError("a whole-tree run has one fixed input set (every output and the "
                             "shared paths); it takes no --tested")
        digest = gate_tree_digest(state, gate)
        if begin != gate_begin(state):
            raise StateError("the tree or the commit changed since the run began (or no "
                             "--begin): take `tools/imce-os gate begin` before the first "
                             "check and run the suite again")
        data["gate"] = gate
        data["tree_digest"] = digest
        # Every whole-tree run is the full suite: it records the cover
        # membership of its gate and of every earlier gate whose members are
        # all glued and sound now, each of which its pass latches (P5). A
        # member delivered later is not in the run, so it is not latched.
        order = list(state.gates())
        data["cover_members"] = {
            g: members for g in order[:order.index(gate) + 1]
            if (members := cover_members(state, g))
            and not any(context_health(state, m) for m in members if m in state.contexts)
            and all(m in state.contexts for m in members)}
    if ctx_id is not None:
        data["input_exports"] = input_exports(state, ctx_id)
        data["subject"] = review_subject(state, ctx_id)
        if kind == "review":
            # The subject the reviewer judged, as the report names it.
            report = (state.root / entries[0]["path"]).read_text(
                encoding="utf-8", errors="replace") if entries else ""
            problem = review_report_problem(report)
            if problem:
                raise StateError(problem)
            data["subject"] = SUBJECT_LINE.findall(report)[0]
    if note:
        data["note"] = note
    path = state.root / "research" / "evidence" / f"{evd_id}.yaml"
    # Checked in memory first: nothing is written unless it is kept.
    state.evidence[evd_id] = data
    state.files[evd_id] = path
    mine = sorted(set(validate(state)) - before)
    del state.evidence[evd_id], state.files[evd_id]
    if mine:
        raise StateError("evidence not recorded:\n  " + "\n  ".join(mine))
    if dry_run:
        return yaml.safe_dump(data, sort_keys=False, allow_unicode=True, width=78)
    _dump(path, data)
    state.evidence[evd_id] = data
    state.files[evd_id] = path
    return path


# ---------------------------------------------------------------- overlaps

def _pointer(value: Any, pointer: str) -> Any:
    if not pointer:
        return value
    for raw in pointer.lstrip("/").split("/"):
        token = raw.replace("~1", "/").replace("~0", "~")
        if isinstance(value, list):
            value = value[int(token)]
        elif isinstance(value, dict):
            value = value[token]
        else:
            raise KeyError(pointer)
    return value


def _operand(state: State, spec: dict[str, Any]) -> Any:
    path = state.root / spec["file"]
    if not path.is_file():
        raise FileNotFoundError(spec["file"])
    text = path.read_text(encoding="utf-8")
    data = json.loads(text) if path.suffix == ".json" else yaml.safe_load(text)
    return _pointer(data, spec.get("pointer", ""))


def run_check(state: State, check: dict[str, Any]) -> tuple[str, str]:
    """Evaluates one declarative check; returns (result, detail).

    A check whose operand file does not exist yet is ``pending``: the
    compatibility condition is only defined once both sections exist.
    """
    kind = check["type"]
    refused = [f"{rel} {p}" for rel in model._operand_paths(check)
               for p in model.operand_problems(state.root, rel)]
    if refused:  # never read (validate refuses it too)
        return FAIL, "; ".join(refused)
    try:
        if kind == "file_exists":
            ok = (state.root / check["file"]).exists()
            return (PASS, check["file"]) if ok else (PENDING, f"{check['file']} missing")
        if kind == "claim_verified":
            claim = state.claims.get(check["claim"])
            if claim is None:
                return PENDING, f"{check['claim']} not written"
            if claim.get("status") != "verified":
                return FAIL, f"{check['claim']} is {claim.get('status')}"
            stale = claim_staleness(state, check["claim"])
            return (FAIL, f"{check['claim']} stale: {stale}") if stale else (PASS, "verified")
        if kind == "context_glued":
            status = state.contexts[check["context"]].get("status")
            return (PASS, "glued") if status == "glued" else (PENDING, status)
        if kind == "content_hash_equal":
            left = hash_path(state.root, check["left"]["file"])
            right = hash_path(state.root, check["right"]["file"])
            if left is None or right is None:
                return PENDING, "operand missing"
            return (PASS, left[:12]) if left == right else (FAIL, f"{left[:12]} != {right[:12]}")
        if kind == "digest_of":
            value = _operand(state, check)
            actual = hash_path(state.root, check["path"])
            if actual is None:
                return PENDING, f"{check['path']} missing"
            return (PASS, actual[:12]) if value == actual else (FAIL, f"{value!r} is not the "
                                                                  f"digest of {check['path']}")
        if kind == "value_is":
            value = _operand(state, check)
            if value is None or value == "" or (isinstance(value, (list, dict)) and not value):
                return FAIL, "an operand is undefined (null or empty)"
            ok = _strict(value) == _strict(check["value"])
            return (PASS, repr(value)) if ok else (FAIL, f"{value!r} is not {check['value']!r}")
        left = _operand(state, check["left"])
        right = _operand(state, check["right"])
        if check.get("format") == "sha256":
            for side in (left, right):
                if not (isinstance(side, str) and SHA256.fullmatch(side)):
                    return FAIL, f"{side!r} is not a SHA-256 digest"
        for side in (left, right) if kind != "contains" else (left,):
            if side is None or side == "" or (isinstance(side, (list, dict)) and not side):
                return FAIL, "an operand is undefined (null or empty)"
        if kind == "set_equal" and not (isinstance(left, list) and isinstance(right, list)):
            return FAIL, "set_equal compares two lists"
        if kind == "value_equal":
            tol = check.get("tolerance")
            numbers = all(isinstance(v, (int, float)) and not isinstance(v, bool)
                          for v in (left, right))
            if tol is not None and numbers:
                ok = abs(left - right) <= float(tol) * max(1.0, abs(left), abs(right))
            else:
                ok = _strict(left) == _strict(right)
        elif kind == "contains":
            ok = isinstance(right, list) and _strict(left) in [_strict(v) for v in right]
        elif kind == "set_equal":
            ok = sorted(map(json.dumps, left)) == sorted(map(json.dumps, right))
        else:
            return FAIL, f"unknown check type {kind}"
        return (PASS, "equal") if ok else (FAIL, f"{left!r} vs {right!r}")
    except FileNotFoundError as missing:
        return PENDING, f"{missing} missing"
    except (KeyError, IndexError, ValueError, TypeError) as error:
        return FAIL, f"cannot resolve operand: {error}"


def _strict(value: Any) -> str:
    """JSON text of a value: equality on it distinguishes false, 0 and 0.0."""
    return json.dumps(value, sort_keys=True)


def check_overlap(state: State, ovl_id: str) -> tuple[str, list[dict[str, str]]]:
    """Runs every check of an overlap; FAIL dominates PENDING dominates PASS."""
    ovl = state.overlaps[ovl_id]
    results = []
    for check in ovl.get("checks", []):
        result, detail = run_check(state, check)
        results.append({"check": check["id"], "result": result, "detail": detail})
    outcomes = {r["result"] for r in results}
    overall = FAIL if FAIL in outcomes else PENDING if PENDING in outcomes else PASS
    return overall, results


# ------------------------------------------------------------------ claims

def claim_inputs(state: State, claim: dict[str, Any]) -> list[str]:
    """Material inputs of a claim: its declared inputs, its evidence sources
    and everything its evidence tested."""
    paths = list(claim.get("inputs", []) or [])
    for evd_id in claim.get("evidence", []) or []:
        evd = state.evidence.get(evd_id, {})
        for source in evd.get("sources", []) or []:
            # Result files are pinned by SHA-256; raw output is not read.
            if not _bookkeeping(source["path"]) and not model.raw_source(evd):
                paths.append(source["path"])
        paths.extend((evd.get("tested_inputs") or {}).keys())
    return sorted(set(paths))


def result_inputs(state: State, claim: dict[str, Any]) -> list[str]:
    """Like ``claim_inputs`` but without review reports: what a reviewer judges."""
    paths = list(claim.get("inputs", []) or [])
    for evd_id in claim.get("evidence", []) or []:
        evd = state.evidence.get(evd_id, {})
        if evd.get("type") == "review":
            continue
        paths.extend(x["path"] for x in evd.get("sources", []) or []
                     if not is_under(x["path"], model.RAW_OUTPUT))
        paths.extend((evd.get("tested_inputs") or {}).keys())
    return sorted(set(paths))


def claim_fingerprint(state: State, claim_id: str,
                      structure: dict[str, Any] | None = None) -> str:
    """Hash of everything a claim asserts: its own fields (without seal and
    status), its context definition without lifecycle and scheduling fields
    and its evidence records. With ``structure`` it is the fingerprint seals
    made before 2026-12-23 recorded (that structural context in place of
    the content)."""
    claim = {k: v for k, v in state.claims[claim_id].items()
             if k not in ("input_hashes", "sealed_at", "sealed_commit", "status")}
    ctx = state.contexts.get(claim.get("context"), {})
    evidence = {e: state.evidence.get(e) for e in claim.get("evidence", []) or []}
    return canonical_hash({"claim": claim,
                           "context": content_context(ctx) if structure is None else structure,
                           "evidence": evidence})


def fingerprint_matches(state: State, claim_id: str, recorded: Any) -> bool:
    """Whether a seal's fingerprint binds the claim as it is now: the
    current fingerprint, or (seals made before 2026-12-23) the earlier
    formula under a version of the context that differs only in scheduling."""
    if recorded == claim_fingerprint(state, claim_id):
        return True
    ctx_id = state.claims[claim_id].get("context")
    if ctx_id not in state.contexts:
        return False
    return any(recorded == claim_fingerprint(state, claim_id, s)
               for s in legacy_structures(state, ctx_id))


def seal_claim(state: State, claim_id: str) -> dict[str, str]:
    """Records the hashes of a claim's material inputs in its manifest.

    Refuses when a passing result record (test, review, benchmark, device,
    build, reference) was produced on different content of the claim's
    declared inputs: results must be re-run after a change, not re-sealed.
    """
    claim = state.claims[claim_id]
    problems = claim_input_problems(state.root, claim)
    if problems:
        raise StateError(f"{claim_id}: " + "; ".join(problems))
    declared = list(claim.get("inputs", []) or [])
    if not declared:
        raise StateError(f"{claim_id}: declare the inputs the claim is about")
    ctx_id = claim.get("context")
    refused = [f"{rel} {p}" for rel in claim_inputs(state, claim)
               for p in model.path_problems(state.root, rel)]
    if refused:
        raise StateError(f"{claim_id}: cites results whose tested paths the plan-data rule "
                         "refuses (" + "; ".join(refused) + "); re-run them without these")
    refs = model.reference_problems(state.root, state.contexts.get(ctx_id, {}))
    if refs:
        raise StateError(f"{claim_id}: its context: " + "; ".join(refs))
    current = {}
    for rel in claim_inputs(state, claim):
        digest = tested_hash(state, ctx_id, rel)
        if digest == ABSENT and norm_path(rel) in {norm_path(d) for d in declared}:
            raise StateError(f"{claim_id}: input {rel} does not exist")
        current[rel] = digest  # a result's path may be verified absent
    failing = unresolved_failures(state, claim_id)
    if failing:
        raise StateError(f"{claim_id}: unresolved failing results {', '.join(failing)}")
    for evd_id in claim.get("evidence", []) or []:
        evd = state.evidence.get(evd_id)
        if evd is None:
            raise StateError(f"{claim_id}: unknown evidence {evd_id}")
        if claim_id not in (evd.get("supports") or []):
            raise StateError(f"{claim_id}: {evd_id} does not support this claim")
        if evd.get("verdict") != "pass":
            continue
        if (evd.get("claim_specs") or {}).get(claim_id) != claim_spec(state, claim_id):
            raise StateError(f"{claim_id}: {evd_id} was produced for another statement, "
                             "acceptance or input set; re-run it")
        tested = evd.get("tested_inputs") or {}
        for rel in declared:
            # By name: a directory's hash need not bind every path below it
            # as that path's own hash does (ignored files, other nodes'
            # outputs, links, deletions), so coverage is never inferred.
            if rel not in tested:
                raise StateError(f"{claim_id}: {evd_id} did not test {rel} (give it as "
                                 "--tested by name)")
        for rel, digest in tested.items():
            if not tested_matches(state, ctx_id, rel, digest):
                raise StateError(f"{claim_id}: {rel} changed since {evd_id}; re-run it")
    path = state.files[claim_id]
    data = model.safe_load(path.read_text(encoding="utf-8"))
    data["input_hashes"] = {"claim": claim_fingerprint(state, claim_id), **current}
    data["sealed_at"] = now()
    data["sealed_commit"] = git_head(state.root)
    _dump(path, data)
    state.claims[claim_id] = data
    return data["input_hashes"]


def claim_staleness(state: State, claim_id: str, _seen: frozenset[str] = frozenset()) -> list[str]:
    """Lists what changed since the claim was sealed; empty when fresh."""
    claim = state.claims[claim_id]
    recorded = dict(claim.get("input_hashes") or {})
    if not recorded:
        return ["never sealed"]
    changed = []
    if not fingerprint_matches(state, claim_id, recorded.pop("claim", None)):
        changed.append("claim, context or evidence definition")
    current = claim_inputs(state, claim)
    if sorted(recorded) != current:
        changed.append("set of inputs")
    for rel in current:
        if rel in recorded and not tested_matches(state, claim.get("context"), rel,
                                                  recorded[rel]):
            changed.append(rel)
    spec = claim_spec(state, claim_id)
    for evd_id in claim.get("evidence", []) or []:
        evd = state.evidence.get(evd_id, {})
        if evd.get("verdict") == "pass" and (evd.get("claim_specs") or {}).get(claim_id) != spec:
            changed.append(f"specification since {evd_id}")
        if evd.get("verdict") == "pass":
            # A seal made when a parent directory counted needs a rerun.
            for rel in claim.get("inputs", []) or []:
                if rel not in (evd.get("tested_inputs") or {}):
                    changed.append(f"{evd_id} does not test {rel} by name")
    for dep in claim.get("depends_on", []) or []:
        if dep in _seen or dep == claim_id:
            changed.append(f"dependency cycle at {dep}")
        elif dep not in state.claims:
            changed.append(f"missing dependency {dep}")
        elif state.claims[dep].get("status") != "verified":
            changed.append(f"dependency {dep} is {state.claims[dep].get('status')}")
        elif unresolved_failures(state, dep):
            changed.append(f"dependency {dep} has unresolved failing results")
        elif claim_staleness(state, dep, _seen | {claim_id}):
            changed.append(f"dependency {dep}")
    return changed


def stale_claims(state: State) -> dict[str, list[str]]:
    """Every verified claim whose inputs changed, with the changes."""
    return {cid: s for cid in sorted(state.claims)
            if state.claims[cid].get("status") == "verified"
            and (s := claim_staleness(state, cid))}


# ------------------------------------------------------------------ health

def acceptance_problems(state: State, ctx_id: str) -> list[str]:
    """Checks that each acceptance item has a verified, fresh claim backed by
    passing non-review evidence, and that the required evidence types and an
    independent review are present."""
    ctx = state.contexts[ctx_id]
    reasons = []
    claims = [c for c in state.claims.values() if c.get("context") == ctx_id]
    for item in ctx.get("acceptance") or []:
        good = []
        for claim in claims:
            if claim.get("acceptance") != item["id"] or claim.get("status") != "verified":
                continue
            stale = claim_staleness(state, claim["id"])
            if stale:
                reasons.append(f"claim {claim['id']} is stale: {', '.join(stale)}")
                continue
            failing = unresolved_failures(state, claim["id"])
            if failing:
                reasons.append(f"claim {claim['id']} has unresolved failing results: "
                               f"{', '.join(failing)}")
                continue
            if any(state.evidence.get(e, {}).get("verdict") == "pass"
                   and state.evidence.get(e, {}).get("type") != "review"
                   for e in claim.get("evidence", []) or []):
                good.append(claim["id"])
        if not good:
            reasons.append(f"acceptance {item['id']} has no verified, fresh claim "
                           "with passing evidence")
    required = set(ctx.get("required_evidence") or state.project.get(
        "default_required_evidence", ["test"])) | {"review"}
    passing = [state.evidence[e] for c in claims if c.get("status") == "verified"
               for e in c.get("evidence", []) or []
               if state.evidence.get(e, {}).get("verdict") == "pass"]
    for kind in sorted(required):
        if not any(e.get("type") == kind for e in passing):
            reasons.append(f"no passing {kind} evidence")
    implementer = ctx.get("implementer")
    if not implementer:
        reasons.append("no implementer recorded (context active --implementer)")
    for evd in passing:
        if evd.get("type") == "review" and evd.get("by") == implementer:
            reasons.append(f"review {evd['id']} is by the implementer {implementer}")
    reasons += integration_problems(state, ctx_id)
    for evd in passing:
        if not inputs_current(state, ctx_id, evd):
            reasons.append(f"{evd['id']} was produced against other input exports; re-run it")
    claim_ids = {c["id"] for c in claims}
    reviews = [e for e in state.evidence.values()
               if e.get("type") == "review" and claim_ids & set(e.get("supports") or [])]
    if reviews:
        latest = max(str(e.get("recorded_at", "")) for e in reviews)
        last = [e for e in reviews if str(e.get("recorded_at", "")) == latest]
        returned = [e["id"] for e in last if e.get("verdict") != "pass"]
        if returned:
            reasons.append(f"the latest review {', '.join(sorted(returned))} returned the work")
        subject = review_subject(state, ctx_id)
        decisive = [e for e in last if e.get("verdict") == "pass"]
        def subject_ok(e: dict[str, Any]) -> bool:
            return e.get("subject") == subject or e.get("subject") in accepted_subjects(
                state, ctx_id, str(e.get("recorded_at", "")), e.get("commit"))
        if not returned and not any(
                e.get("by") != implementer and set(e.get("supports") or []) >= claim_ids
                and subject_ok(e) and _report_subject(state, e) == e.get("subject")
                and all(any(is_under(o, t) for t in e.get("tested_inputs") or {})
                        for o in _outputs(ctx))
                for e in decisive):
            reasons.append("no independent accepting review of the current subject "
                           f"{subject[:12]} (outputs, claims and acceptance) supporting "
                           "every claim; review again")
    return reasons


def unresolved_failures(state: State, claim_id: str) -> list[str]:
    """Failing non-review results about a claim recorded after its latest
    passing non-review result: counterexamples not yet resolved by a rerun."""
    results = sorted((e for e in state.evidence.values()
                      if e.get("type") != "review" and (
                          claim_id in (e.get("supports") or [])
                          or e["id"] in (state.claims[claim_id].get("evidence") or []))),
                     key=lambda e: (str(e.get("recorded_at", "")), e.get("verdict") == "fail"))
    ctx_id = state.claims[claim_id].get("context")
    spec = claim_spec(state, claim_id)
    known = ctx_id in state.contexts

    def current(evd: dict[str, Any]) -> bool:
        # Same specification, same prerequisites and same tested content as
        # the node sees it (owned_hash): a later node's nested output does not
        # reopen the failure; that node proves the aggregate with its own
        # integration result (integration_problems), the gate with its
        # whole-tree result.
        return (evd.get("claim_specs") or {}).get(claim_id) == spec \
            and known and inputs_current(state, ctx_id, evd) and all(
            tested_matches(state, ctx_id, rel, digest)
            for rel, digest in (evd.get("tested_inputs") or {}).items())

    claim = state.claims[claim_id]
    scope = set(_declared_inputs(claim)) | set(_outputs(state.contexts.get(ctx_id) or {}))
    successors = retired_failures(claim)

    def covers(fail: dict[str, Any], e: dict[str, Any]) -> bool:
        return (e.get("verdict") == "pass" and e.get("type") == fail.get("type")
                and str(e.get("recorded_at", "")) > str(fail.get("recorded_at", ""))
                and required_retest(fail, scope) <= set(e.get("tested_inputs") or {})
                and current(e))

    def resolved(fail: dict[str, Any]) -> bool:
        if fail["id"] in successors:
            # A command the node replaced: only the successor the claim names
            # resolves it (judged by the independent review, whose subject
            # holds the naming), so a named successor that does not qualify
            # leaves the failure open even when an ordinary rerun exists.
            successor = state.evidence.get(successors[fail["id"]])
            return successor is not None and claim_id in (successor.get("supports") or []) \
                and covers(fail, successor)
        return any(e.get("command") == fail.get("command")
                   and e.get("config") == fail.get("config")
                   and covers(fail, e) for e in results)
    return [e["id"] for e in results if e.get("verdict") == "fail" and not resolved(e)]


def required_retest(fail: dict[str, Any], scope: set[str]) -> set[str]:
    """Paths a pass must test, each by name, to resolve ``fail``: every path
    the failure tested that lies in the claim's scope (its declared inputs
    and the node's outputs), and every scope path inside a directory the
    failure tested. A path outside the scope is not what the claim is about
    (P2 of the 2026-12-23 decision), so its change does not reopen the claim."""
    tested = set(fail.get("tested_inputs") or {})
    return ({p for p in tested if any(is_under(p, s) for s in scope)}
            | {s for s in scope if any(is_under(s, p) for p in tested)})


def retired_failures(claim: dict[str, Any]) -> dict[str, str]:
    """The claim's ``retired_failures``: failing result -> passing successor
    for a failure whose command the node replaced (validated by the model)."""
    entries = claim.get("retired_failures")
    if not isinstance(entries, list):
        return {}
    return {e["failure"]: e["successor"] for e in entries
            if isinstance(e, dict) and isinstance(e.get("failure"), str)
            and isinstance(e.get("successor"), str)}


def _report_subject(state: State, evd: dict[str, Any]) -> str | None:
    """The ``SUBJECT:`` digest named in a review's report."""
    sources = evd.get("sources") or []
    path = state.root / sources[0]["path"] if sources else None
    if path is None or not path.is_file():
        return None
    found = SUBJECT_LINE.findall(path.read_text(encoding="utf-8", errors="replace"))
    return found[-1] if len(set(found)) == 1 else None


def context_health(state: State, ctx_id: str, _memo: dict[str, list[str]] | None = None) -> list[str]:
    """Problems of a glued context. Empty when the context is glued and its
    manifest, outputs, claims, evidence and (recursively) inputs still hold."""
    if _memo is None and model._RUN is not None:
        # One memo per run (cleared by the tool's writes).
        _memo = model._RUN.setdefault(("health", id(state)), {})
    memo = {} if _memo is None else _memo
    if ctx_id in memo:
        return memo[ctx_id]
    memo[ctx_id] = []  # guards against cycles; validation reports them
    ctx = state.contexts[ctx_id]
    if ctx.get("status") != "glued":
        memo[ctx_id] = [f"{ctx_id} is {ctx.get('status')}"]
        return memo[ctx_id]
    problems = manifest_problems(state, ctx_id)
    if not problems:
        manifest = json.loads(state.glue_manifest(ctx_id).read_text(encoding="utf-8"))
        for claim_id in manifest.get("claims", {}):
            if claim_id not in state.claims:
                problems.append(f"claim {claim_id} of the manifest is missing")
        for evd_id in manifest.get("evidence", {}):
            if evd_id not in state.evidence:
                problems.append(f"evidence {evd_id} of the manifest is missing")
        if not context_hash_matches(state, ctx_id, manifest.get("context_hash")):
            problems.append("context definition changed since gluing")
        if "exports" in manifest and manifest["exports"] != exports(state, ctx_id):
            problems.append("exports changed since gluing")
        for rel, digest in (manifest.get("outputs") or {}).items():
            if not _same(digest, owned_hash(state, ctx_id, rel)):
                problems.append(f"output {rel} changed since gluing")
        for claim_id, snap in (manifest.get("claims") or {}).items():
            if claim_id in state.claims and snap != _claim_snapshot(state.claims[claim_id]):
                problems.append(f"claim {claim_id} changed since gluing")
        for evd_id, snap in (manifest.get("evidence") or {}).items():
            if evd_id in state.evidence and snap != _evidence_snapshot(state.evidence[evd_id]):
                problems.append(f"evidence {evd_id} changed since gluing")
        # Every record about the node's claims (failures and the passes that
        # resolve them included) keeps its review reports.
        claims = {c for c, v in state.claims.items() if v.get("context") == ctx_id}
        for evd_id, evd in sorted(state.evidence.items()):
            if not claims & set(evd.get("supports") or []):
                continue
            for source in evd.get("sources", []) or []:
                problem = model.source_problem(state.root, evd, source)
                if problem:  # review reports; raw output is never read
                    problems.append(f"evidence {evd_id}: {problem}")
        if not inputs_current(state, ctx_id, manifest):
            problems.append("an input's exports changed since gluing (or it lost its manifest)")
    for dep in context_inputs(ctx):
        if context_health(state, dep, memo):
            problems.append(f"input {dep} is not sound")
    problems += acceptance_problems(state, ctx_id)
    memo[ctx_id] = [f"{ctx_id}: {p}" for p in problems]
    return memo[ctx_id]


def input_problems(state: State, ctx_id: str) -> list[str]:
    """Every input that is not glued and sound."""
    problems = []
    for dep in context_inputs(state.contexts[ctx_id]):
        problems += [f"input {p}" for p in context_health(state, dep)]
    return problems


# ------------------------------------------------------------------ gluing

def overlaps_of(state: State, ctx_id: str) -> list[str]:
    """Overlaps that have ``ctx_id`` on either side."""
    return sorted(o for o, v in state.overlaps.items()
                  if ctx_id in (v.get("left"), v.get("right")))


def glue_blockers(state: State, ctx_id: str) -> list[str]:
    """Every reason why the context cannot be glued now; empty when it can."""
    ctx = state.contexts[ctx_id]
    reasons = []
    if ctx.get("status") not in ("active", "review"):
        reasons.append(f"status is {ctx.get('status')}, not active or review")
    reasons += input_problems(state, ctx_id)
    for rel in _outputs(ctx):
        if not (state.root / rel).exists():
            reasons.append(f"output {rel} does not exist")
    reasons += successor_content(state, ctx_id)
    reasons += [f"{rel} is not pinned by any evidence record; record or remove it"
                for rel in unpinned_result_files(state)]
    reasons += acceptance_problems(state, ctx_id)
    for ovl_id in overlaps_of(state, ctx_id):
        ovl = state.overlaps[ovl_id]
        other = ovl["right"] if ovl["left"] == ctx_id else ovl["left"]
        result, details = check_overlap(state, ovl_id)
        if result != PASS and state.contexts[other].get("status") == "glued":
            bad = "; ".join(f"{d['check']}: {d['detail']}" for d in details
                            if d["result"] != PASS)
            reasons.append(f"overlap {ovl_id} with {other}: {bad}")
    return reasons


def set_status(state: State, ctx_id: str, status: str, reason: str | None = None,
               implementer: str | None = None) -> None:
    """Writes the lifecycle fields of a context to research/lifecycle/<ID>.yaml
    (the manifest itself is content and never changes with the lifecycle)."""
    if ctx_id not in state.contexts:
        raise StateError(f"unknown context {ctx_id}")
    if status == "blocked" and not reason:
        raise StateError("blocked needs a reason")
    fields: dict[str, Any] = {"status": status}
    if status == "blocked":
        fields["blocked_reason"] = reason
    who = implementer or state.contexts[ctx_id].get("implementer")
    if who:
        fields["implementer"] = who
    _dump(state.root / "research" / "lifecycle" / f"{ctx_id}.yaml", fields)
    ctx = state.contexts[ctx_id]
    for key in ("status", "blocked_reason", "implementer"):
        ctx.pop(key, None)
    ctx.update(fields)


def _claim_snapshot(claim: dict[str, Any]) -> dict[str, Any]:
    snap = {"acceptance": claim.get("acceptance"), "status": claim.get("status"),
            "statement": claim.get("statement"), "input_hashes": claim.get("input_hashes")}
    if claim.get("retired_failures"):
        snap["retired_failures"] = claim["retired_failures"]
    return snap


def _evidence_snapshot(evd: dict[str, Any]) -> dict[str, Any]:
    return {"type": evd.get("type"), "by": evd.get("by"), "verdict": evd.get("verdict"),
            "sources": [s.get("sha256") for s in evd.get("sources", []) or []],
            "tested_inputs": evd.get("tested_inputs")}


def glue(state: State, ctx_id: str) -> Path:
    """Glues a context: writes its manifest and marks it glued.

    Raises ``StateError`` with every blocker if the context is not ready.
    """
    problems = validate(state)
    if problems:
        raise StateError("state is invalid:\n  " + "\n  ".join(problems))
    blockers = glue_blockers(state, ctx_id)
    if blockers:
        raise StateError(f"{ctx_id} cannot be glued:\n  " + "\n  ".join(blockers))
    ctx = state.contexts[ctx_id]
    own = sorted((c for c in state.claims.values() if c.get("context") == ctx_id),
                 key=lambda c: c["id"])
    evidence = sorted({e for c in own for e in c.get("evidence", []) or []})
    manifest = {
        "context": ctx_id,
        "gate": ctx.get("gate"),
        "implementer": ctx.get("implementer"),
        "glued_at": now(),
        "commit": git_head(state.root),
        "context_hash": canonical_hash(content_context(ctx)),
        "input_exports": input_exports(state, ctx_id),
        "outputs": {p: owned_hash(state, ctx_id, p) for p in _outputs(ctx)},
        "exports": exports(state, ctx_id),
        "claims": {c["id"]: _claim_snapshot(c) for c in own},
        "evidence": {e: _evidence_snapshot(state.evidence[e]) for e in evidence},
        "overlaps": {o: check_overlap(state, o)[0] for o in overlaps_of(state, ctx_id)},
    }
    manifest["manifest_hash"] = canonical_hash(manifest)
    out = state.glue_manifest(ctx_id)
    model.invalidate()
    for cache in ("_exports_digest", "_legacy_export"):
        state.__dict__.pop(cache, None)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(manifest, indent=2, sort_keys=True, ensure_ascii=False) + "\n",
                   encoding="utf-8")
    set_status(state, ctx_id, "glued")
    log_event(state, "glue", ctx_id, manifest_hash=manifest["manifest_hash"])
    return out


GATE_EXCLUDED = ("research/glue", "research/runs", "research/evidence/files/gates")


def gate_tree_digest(state: State, gate: str | None = None) -> str:
    """Digest of the whole tree a whole-tree run tests: every file of the
    checkout as ``hash_path`` lists it (tracked or new; submodules are
    refused at load; names, bytes, executable bits and links; context manifests byte
    for byte, lifecycle fields included), without the gates' own receipts,
    glue manifests, the run log and docs/STATUS.md. It is the same in every
    worktree of the same content. ``gate`` is accepted for symmetry; the
    digest does not depend on it."""
    cache = state.__dict__.setdefault("_tree_digest", {})
    if "value" not in cache:
        # Tracked files only (P6): an untracked file in a worktree (an
        # agent's scratch directory, say) does not change it. `gate begin`
        # still refuses untracked files that are not ignored, so a suite
        # never runs on content outside the commit.
        cache["value"] = hash_path(state.root, ".", _gate_receipt_paths(state), raw=True,
                                   tracked_only=True)
    return cache["value"]


def _git_rewrites(state: State, rel: str) -> bool:
    """Whether the repository's attributes let Git convert the file's line
    endings when it is committed (``text`` set or ``auto``, or an ``eol``)."""
    out = model._git(state.root.resolve(), "check-attr", "text", "eol", "--", rel).decode()
    values = dict(line.rsplit(": ", 2)[1:] for line in out.splitlines() if line.count(": ") >= 2)
    if values.get("text") == "unset":
        return False  # binary: no conversion, whatever ``eol`` says
    return values.get("text") in ("set", "auto") or values.get("eol") not in (None, "unspecified")


def gate_begin(state: State) -> str:
    """The token a whole-tree run takes before its first check: the tree
    digest and the commit checked out (``<digest>@<commit>``). Recording
    verifies both, so a receipt names the commit whose history it scanned.
    In a Git checkout the working tree must equal that commit apart from
    gate receipts, glue, run log and status page, so checks that read Git
    objects (``git archive HEAD``) and checks that read files see the same
    content."""
    root = state.root.resolve()
    if model._is_checkout_root(root):
        status = model._git(root, "status", "--porcelain", "-z", "--untracked-files=all",
                            "--no-renames")  # a move reports its source as a deletion
        allowed = _gate_receipt_paths(state)
        dirty = sorted({entry[3:] for entry in status.decode("utf-8").split("\0")
                        if len(entry) > 3 and entry[2] == " "}
                       - {""})
        dirty = [p for p in dirty if not any(is_under(p, x) for x in allowed)]
        if dirty:
            raise StateError("a whole-tree run tests a commit: commit or remove these "
                             "changes first: " + ", ".join(dirty[:10]))
    return f"{gate_tree_digest(state)}@{git_head(state.root)}"


def gate_results(state: State, gate: str | None = None) -> list[dict[str, Any]]:
    """Whole-tree results on the current tree, oldest first (a failure sorts
    after a pass recorded in the same second). Every whole-tree run is the
    full suite, so any of them speaks for every gate before the last; the
    last gate (the release, whose checks scan history) counts only its own
    runs."""
    last = list(state.gates())[-1] if state.gates() else None
    return sorted((e for e in state.evidence.values()
                   if e.get("gate") and e.get("type") not in model.DOCUMENT_TYPES
                   and (gate != last or e.get("gate") == last)
                   and e.get("tree_digest") == gate_tree_digest(state)),
                  key=lambda e: (str(e.get("recorded_at", "")), e.get("verdict") == "fail",
                                 e["id"]))


def _gate_receipt_paths(state: State) -> list[str]:
    return (list(GATE_EXCLUDED) + ["docs/STATUS.md"]
            + [state.rel(e) for e, v in state.evidence.items() if v.get("gate")])


def history_covered(state: State, commit: str) -> bool:
    """Whether a run on ``commit`` saw the current history: ``commit`` is an
    ancestor of HEAD and every later commit is an ordinary commit that
    changes only gate receipts, glue manifests, the run log or the status
    page. Outside a Git checkout there
    is no history to scan and this holds."""
    root = state.root.resolve()
    if not model._is_checkout_root(root):
        return True
    head = git_head(state.root)
    if commit == head:
        return True
    if not history.reachable(state.root, commit):
        return False  # a name, an abbreviation or a commit outside the history of HEAD
    try:
        model._git(root, "merge-base", "--is-ancestor", commit, head)
        later = model._git(root, "rev-list", "--parents", f"{commit}..{head}").decode().split("\n")
        allowed = _gate_receipt_paths(state)
        for line in filter(None, later):
            ids = line.split()
            if len(ids) != 2:
                return False  # a merge (or root) commit adds history without one diff
            raw = model._git(root, "diff-tree", "--no-commit-id", "--name-only", "-r", "-z",
                             "--no-renames", ids[1], ids[0])
            # NUL-delimited names, kept byte for byte (a newline is part of a name).
            paths = [p for p in raw.decode("utf-8", "surrogateescape").split("\0") if p]
            # An empty commit adds history (a message) without a file.
            if not paths or not all(any(is_under(p, x) for x in allowed) for p in paths):
                return False
    except (OSError, subprocess.CalledProcessError):
        return False
    return True


def cover_members(state: State, gate: str) -> list[str]:
    """The members of a gate's cover as it is now."""
    cov = state.covers.get(state.gates().get(gate, {}).get("cover"), {})
    return sorted({c for ids in (cov.get("requirements") or {}).values() for c in ids or []})


def _recorded_members(state: State, evd: dict[str, Any], gate: str) -> set[str] | None:
    """The membership of ``gate``'s cover a whole-tree result latched: its
    ``cover_members``, recorded only for a gate whose members were all
    glued and sound when it ran. A result recorded before 2026-12-23 has
    none, and whether its members were sound then cannot be established
    from the records, so it latches nothing (a new run latches the gate)."""
    members = evd.get("cover_members")
    found = members.get(gate) if isinstance(members, dict) else None
    return set(found) if isinstance(found, list) and found else None


def gate_latch(state: State, gate: str) -> str | None:
    """The passing whole-tree result that latched ``gate`` (P5): the latest
    pass (recorded for this gate or a later one) whose recorded membership
    of this gate's cover included every current member. A gate that passed stays passed: a later change or a
    later failing run does not reopen it; the next gate's whole-tree run
    finds a regression and `gate-repair` mends it. A pass recorded for a
    smaller cover (a node added to the gate later) does not latch it."""
    members = set(cover_members(state, gate))
    passes = sorted((e for e in state.evidence.values()
                     if e.get("gate") and e.get("type") not in model.DOCUMENT_TYPES
                     and e.get("verdict") == "pass"),
                    key=lambda e: (str(e.get("recorded_at", "")), e["id"]))
    for evd in reversed(passes):
        recorded = _recorded_members(state, evd, gate)
        if recorded is not None and members <= recorded:
            return evd["id"]
    return None


def gate_integration(state: State, gate: str) -> str | None:
    """The decisive whole-tree result of ``gate``. For every gate but the
    last it is the latch (``gate_latch``). For the last gate (the release,
    whose checks scan history) it is the latest result on the current
    combined tree, if it passed and its run saw the current history
    (``history_covered``); a later failure closes it until a later pass.
    Recorded with ``evidence add --gate``."""
    if gate != list(state.gates())[-1]:
        return gate_latch(state, gate)
    results = gate_results(state, gate)
    results = [r for r in results if r.get("verdict") != "pass"
               or history_covered(state, str(r.get("commit")))]
    if not results or results[-1].get("verdict") != "pass":
        return None
    return results[-1]["id"]


def cover_report(state: State, cov_id: str,
                 _memo: dict[str, Any] | None = None) -> dict[str, Any]:
    """Checks a gate's cover: every member glued and sound, every required
    overlap passing, a whole-tree result on the current combined tree, and
    every earlier gate still passing."""
    memo: dict[str, Any] = {"health": {}, "covers": {}} if _memo is None else _memo
    if cov_id in memo["covers"]:
        return memo["covers"][cov_id]
    cov = state.covers[cov_id]
    members = sorted({c for ids in cov["requirements"].values() for c in ids})
    expected = {c for c, v in state.contexts.items() if v.get("gate") == cov.get("gate")}
    missing = sorted(expected - set(members))
    is_gate_cover = state.gates().get(cov.get("gate"), {}).get("cover") == cov_id
    health = {m: context_health(state, m, memo["health"]) for m in members}
    unsound = {m: p for m, p in health.items() if p}
    overlaps = {o: check_overlap(state, o)[0] for o in cov.get("required_overlaps", []) or []}
    unmet = {k: [c for c in v if c in unsound]
             for k, v in cov["requirements"].items() if set(v) & set(unsound)}
    gates = list(state.gates())
    position = gates.index(cov["gate"]) if cov.get("gate") in gates else 0
    earlier = [g for g in gates[:position]
               if not cover_report(state, state.gates()[g]["cover"], memo)["passed"]]
    integration = gate_integration(state, cov["gate"])
    # Content a later node put inside a covered build must have been reviewed:
    # a blocked or unreviewed extension present in the tree fails the gate.
    extensions = sorted({later for m in members for out in _outputs(state.contexts[m])
                         for later, sub in nested_outputs(state, m, out)
                         if later not in members and os.path.lexists(state.root / sub)
                         and context_health(state, later, memo["health"])})
    loose = unpinned_result_files(state)
    passed = (bool(members) and is_gate_cover and not missing and not unsound
              and not earlier and integration is not None and not extensions and not loose
              and all(r == PASS for r in overlaps.values()))
    memo["covers"][cov_id] = report = {"cover": cov_id, "gate": cov["gate"], "passed": passed,
            "integration": integration,
            "tree_digest": gate_tree_digest(state, cov["gate"]),
            "is_gate_cover": is_gate_cover, "missing_members": missing,
            "earlier_gates_failing": earlier,
            "unreviewed_extensions": extensions,
            "unpinned_result_files": loose,
            "members": len(members), "glued": len(members) - len(unsound),
            "unmet_requirements": unmet,
            "problems": {m: p for m, p in unsound.items()
                         if state.contexts[m].get("status") == "glued"},
            "overlaps": overlaps}
    return report


# -------------------------------------------------------------- scheduling

def remaining_critical_path(state: State) -> tuple[float, list[str], dict[str, float]]:
    """Longest chain of unglued work in days, the chain, and each context's
    remaining downstream length (its scheduling priority)."""
    graph = {k: context_inputs(v) for k, v in state.contexts.items()}
    order, _ = topological_order(graph)
    open_ctx = {k for k, v in state.contexts.items() if v.get("status") != "glued"}
    downstream: dict[str, list[str]] = {k: [] for k in graph}
    for node, deps in graph.items():
        for dep in deps:
            if dep in downstream:
                downstream[dep].append(node)
    tail: dict[str, float] = {}
    nxt: dict[str, str | None] = {}
    for node in reversed(order):
        own = float(state.contexts[node]["days"]) if node in open_ctx else 0.0
        best, choice = 0.0, None
        for child in downstream[node]:
            if tail[child] > best:
                best, choice = tail[child], child
        tail[node], nxt[node] = own + best, choice
    if not tail:
        return 0.0, [], {}
    start = max(tail, key=lambda k: (tail[k], k))
    chain, node = [], start
    while node is not None:
        if node in open_ctx:
            chain.append(node)
        node = nxt[node]
    return tail[start], chain, tail


def _paths_overlap(a: list[str], b: list[str]) -> bool:
    def norm(p: str) -> str:
        return p.rstrip("/") + "/"
    return any(norm(x).startswith(norm(y)) or norm(y).startswith(norm(x)) for x in a for y in b)


def ready_contexts(state: State, taken: list[str] | None = None) -> list[dict[str, Any]]:
    """Work the autonomous loop should take next, highest priority first.

    Order: repair of glued nodes whose claims or evidence no longer hold,
    active and review nodes (resume), then planned nodes whose inputs are
    glued and sound, by remaining critical-path length and gate date.
    ``taken`` nodes (held by other lanes) are skipped, and so is any node
    whose outputs overlap theirs.
    """
    taken = list(taken or [])
    lanes = int(state.project.get("parallel_lanes", 1))
    _, _, tail = remaining_critical_path(state)
    gate_rank = {g: i for i, g in enumerate(state.gates())}
    order, _ = topological_order({k: context_inputs(v)
                                  for k, v in state.contexts.items()})
    rank = {c: i for i, c in enumerate(order)}
    held_paths = [p for t in taken if t in state.contexts
                  for p in (state.contexts[t].get("outputs") or {}).get("paths", []) or []]
    work = []
    for ctx_id, ctx in state.contexts.items():
        status = ctx.get("status")
        outputs = (ctx.get("outputs") or {}).get("paths", []) or []
        if ctx_id in taken or _paths_overlap(outputs, held_paths) or len(taken) >= lanes:
            continue
        if status == "glued":
            problems = context_health(state, ctx_id)
            if problems and not input_problems(state, ctx_id):
                work.append({"action": "reverify", "context": ctx_id,
                             "reason": "; ".join(problems)[:300],
                             "priority": 1e6 - rank.get(ctx_id, 0)})
        elif status in ("active", "review") and len(taken) < lanes:
            work.append({"action": "resume", "context": ctx_id, "status": status,
                         "priority": 1e5 + tail.get(ctx_id, 0)})
        elif status == "planned" and len(taken) < lanes and not input_problems(state, ctx_id):
            work.append({"action": "start", "context": ctx_id,
                         "priority": tail.get(ctx_id, 0) - gate_rank.get(ctx["gate"], 0) * 1e-3})
    memo: dict[str, Any] = {"health": {}, "covers": {}}
    for gate, spec in state.gates().items():
        if len(taken) >= lanes or spec.get("cover") not in state.covers:
            break
        if set(state.gates()) & set(taken):
            break  # one whole-tree run or repair at a time
        if gate_integration(state, gate) is not None:
            continue  # a latched gate stays passed (P5)
        # Only the earliest gate without a latched pass is offered.
        report = cover_report(state, spec["cover"], memo)
        results = gate_results(state, gate)
        if results and results[-1].get("verdict") == "fail" and not report["passed"]:
            work.append({"action": "gate-repair", "context": gate, "priority": 2.5e6,
                         "reason": f"{results[-1]['id']} failed on the current tree: find the "
                                   "failing check, reopen its owning node and repair it"})
            break  # one whole-tree run speaks for every gate
        ready = (not report["passed"] and report["integration"] is None
                 and report["is_gate_cover"] and not report["missing_members"]
                 and not report["unreviewed_extensions"]
                 and not report["unpinned_result_files"]
                 and report["glued"] == report["members"]
                 and all(r == PASS for r in report["overlaps"].values()))
        if ready:
            work.append({"action": "gate", "context": gate, "priority": 2e6,
                         "reason": "run the full suite on the merged tree and record it "
                                   f"with `evidence add --gate {gate}`"})
        break  # only the earliest gate without a latched pass
    work.sort(key=lambda w: (-w["priority"], w["context"]))
    for item in work:
        if item["action"] in ("gate", "gate-repair"):
            item.update(title=f"Whole-tree result of gate {item['context']}",
                        gate=item["context"], days=0.1)
            continue
        ctx = state.contexts[item["context"]]
        item.update(title=ctx.get("title"), gate=ctx.get("gate"), days=ctx.get("days"))
    return work


# --------------------------------------------------------------- restriction

def _section(path: Path, anchor: str) -> str | None:
    """Extracts the Markdown section whose heading slug equals ``anchor``."""
    return _section_text(path.read_text(encoding="utf-8"), anchor)


def _section_text(text: str, anchor: str) -> str | None:
    """The Markdown section of ``text`` whose heading slug equals ``anchor``."""
    # CommonMark line endings only (not U+2028 and the like).
    lines = re.split(r"\r\n|\n|\r", text)
    start, level, fence = None, 0, None
    for index, line in enumerate(lines):
        line = line.expandtabs(4)  # CommonMark tab stops: indentation in columns
        if fence is not None:
            # Only spaces and tabs may follow a closing fence (CommonMark).
            if re.fullmatch(r" {0,3}" + re.escape(fence[0]) + "{" + str(len(fence)) + r",}[ \t]*",
                            line):
                fence = None
            continue
        opener = re.match(r"^ {0,3}(`{3,}|~{3,})(.*)$", line)
        if opener and not (opener.group(1)[0] == "`" and "`" in opener.group(2)):
            fence = opener.group(1)  # a backtick info string has no backticks
            continue
        if fence is not None:
            continue  # a heading-like line inside a code fence is code
        match = re.match(r"^ {0,3}(#{1,6})(?:[ \t]+(.*?))?[ \t]*$", line)
        if not match:
            continue
        slug = re.sub(r"[^\w\- ]", "", (match.group(2) or "").lower()).strip().replace(" ", "-")
        if start is None and slug == anchor:
            start, level = index, len(match.group(1))
        elif start is not None and len(match.group(1)) <= level:
            return "\n".join(lines[start:index]).strip()
    return "\n".join(lines[start:]).strip() if start is not None else None


def build_context(state: State, ctx_id: str, limit: int = 60000) -> tuple[str, dict[str, str]]:
    """Compiles the bounded brief of one context (deterministic restriction).

    The brief holds the operating rules, the context, its inputs and their
    claims, its overlaps, the module rows it builds, its own claims and the
    declared reference sections, each with its source hash. Exceeding
    ``limit`` characters fails and names the largest sections; nothing is
    truncated. Nothing is written.
    """
    ctx = state.contexts[ctx_id]
    sources: dict[str, str] = {}
    sections: list[tuple[str, str]] = []

    def source(rel: str) -> None:
        sources[rel] = hash_path(state.root, rel.split("#", 1)[0]) or "missing"

    def add(title: str, body: str, *refs: str) -> None:
        for ref in refs:
            source(ref)
        sections.append((title, body))

    add("Review subject", "An independent review of this node judges the subject below "
        "(context, claim specifications and owned output content). Its report must "
        f"contain the line\n\nSUBJECT: {review_subject(state, ctx_id)}\n\nand end with "
        "one line `VERDICT: accept` or `VERDICT: return`.")
    rules = _section(state.root / "docs" / "OS.md", "binding-rules")
    if rules:
        add("Operating rules", rules, "docs/OS.md#binding-rules")
    domain = _section(state.root / "docs" / "OS.md", "numeric-domain")
    if domain:  # binds nodes started after the lead decision of 2026-12-24
        # The section's own heading is the brief's heading.
        add("Numeric domain", domain.split("\n", 1)[1].lstrip("\n") if domain.startswith("#")
            else domain, "docs/OS.md#numeric-domain")
    add(f"Context {ctx_id} (status: {ctx.get('status')})",
        "```yaml\n" + state.files[ctx_id].read_text(encoding="utf-8")
        + "```", state.rel(ctx_id))
    rows = [state.modules[m] for m in ctx.get("modules", []) or [] if m in state.modules]
    if rows:
        add("Modules", "\n".join(
            f"- `{m.id}` (depends on {', '.join(m.depends_on) or 'none'}): {m.responsibility}"
            for m in rows), "docs/architecture/modules.csv")
    for dep in context_inputs(ctx):
        dctx = state.contexts[dep]
        refs = [state.rel(dep)]
        if state.glue_manifest(dep).is_file():
            refs.append(f"research/glue/{dep}.json")
        lines = [f"Status {dctx.get('status')}. Outputs: "
                 f"{', '.join((dctx.get('outputs') or {}).get('paths', []) or []) or 'none'}."]
        for claim in sorted((c for c in state.claims.values() if c.get("context") == dep),
                            key=lambda c: c["id"]):
            refs.append(state.rel(claim["id"]))
            lines.append(f"- {claim['id']} [{claim.get('status')}]: {claim.get('statement')}")
        add(f"Input {dep}: {dctx.get('title')}", "\n".join(lines), *refs)
    for ovl_id in overlaps_of(state, ctx_id):
        add(f"Overlap {ovl_id}", "```yaml\n" + state.files[ovl_id].read_text(encoding="utf-8")
            + "```", state.rel(ovl_id))
    own_claims = sorted((c for c in state.claims.values() if c.get("context") == ctx_id),
                        key=lambda c: c["id"])
    if own_claims:
        add("Claims so far", "\n".join(
            f"- {c['id']} [{c.get('status')}] ({c.get('acceptance')}): {c.get('statement')}"
            for c in own_claims), *(state.rel(c["id"]) for c in own_claims))
    for ref in ctx.get("references", []) or []:
        rel, _, anchor = ref.partition("#")
        path = state.root / rel
        body = _section(path, anchor) if anchor else path.read_text(encoding="utf-8")
        if body is None:
            raise StateError(f"{ctx_id}: reference section {ref} not found")
        add(f"Reference {ref}", body, ref)
    blockers = glue_blockers(state, ctx_id)
    add("Open before gluing", "\n".join(f"- {b}" for b in blockers) or "- nothing")
    text = "\n\n".join(f"## {t}\n\n{b}" for t, b in sections)
    header = (f"# Restricted context {ctx_id}: {ctx.get('title')}\n\n"
              f"Compiled at {git_head(state.root)[:12]}. Sources:\n\n"
              + "\n".join(f"- `{s}` {h[:16]}" for s, h in sorted(sources.items()))
              + f"\n\nContent hash: {canonical_hash(text)}\n\n")
    if len(header) + len(text) > limit:
        largest = sorted(sections, key=lambda s: -len(s[1]))[:3]
        raise StateError(f"{ctx_id}: brief exceeds {limit} characters; largest sections: "
                         + ", ".join(f"{t} ({len(b)})" for t, b in largest))
    return header + text, sources


# ----------------------------------------------------------------- events

def run_log_path(state: State, ctx_id: str | None, gate: str | None = None) -> Path:
    """The run-log file of an event (P9): one per node
    (``research/runs/<CTX>.jsonl``), one per gate (``gate-<M>.jsonl``) and
    one for events about neither (``other.jsonl``), so branches working on
    different nodes never append to the same file. Files of the earlier
    monthly layout (``<YYYY-MM>.jsonl``) are kept and read."""
    if ctx_id is not None and ID_PATTERN["Context"].fullmatch(str(ctx_id)):
        name = f"{ctx_id}.jsonl"
    elif gate is not None and re.fullmatch(r"[A-Z0-9][A-Z0-9-]*", str(gate)):
        name = f"gate-{gate}.jsonl"
    else:
        name = "other.jsonl"
    return state.root / "research" / "runs" / name


def log_event(state: State, event: str, ctx_id: str | None = None, **fields: Any) -> None:
    """Appends one lifecycle event to the run log (``run_log_path``)."""
    record = {"time": now(), "event": event, "context": ctx_id,
              "commit": git_head(state.root),
              **{k: v for k, v in fields.items() if v is not None}}
    path = run_log_path(state, ctx_id, fields.get("gate"))
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("a", encoding="utf-8") as handle:
        handle.write(json.dumps(record, sort_keys=True, ensure_ascii=False) + "\n")


def recent_events(state: State, count: int = 15) -> list[dict[str, Any]]:
    """The latest lifecycle events, newest first."""
    events = []
    for path in sorted((state.root / "research" / "runs").glob("*.jsonl")):
        for line in path.read_text(encoding="utf-8").splitlines():
            if line.strip():
                events.append(json.loads(line))
    # Several files: order by time (stable, so file order breaks ties).
    events.sort(key=lambda e: str(e.get("time", "")))
    return list(reversed(events[-count:]))


# ----------------------------------------------------------------- status

def status_markdown(state: State, today: dt.date | None = None) -> str:
    """Renders the progress page ``docs/STATUS.md`` from the state."""
    today = today or dt.date.today()
    project = state.project
    end = dt.date.fromisoformat(str(project["end"]))
    total = sum(float(c["days"]) for c in state.contexts.values())
    sound = {k for k, v in state.contexts.items()
             if v.get("status") == "glued" and not context_health(state, k)}
    done = sum(float(state.contexts[k]["days"]) for k in sound)
    path_days, chain, _ = remaining_critical_path(state)
    left = max((end - today).days, 0)
    lanes = int(project.get("parallel_lanes", 1))
    forecast = max(path_days, (total - done) / lanes)
    lines = [
        "# IMCE progress",
        "",
        "Generated by `tools/imce-os status --write`. Do not edit by hand.",
        "",
        f"Updated {today.isoformat()} · target {project['title']} by {end.isoformat()} "
        f"({left} calendar days left)",
        "",
        "| Measure | Value |",
        "|---|---|",
        f"| Work glued | {done:g} of {total:g} node-days ({100 * done / total:.0f} %) |"
        if total else "| Work glued | none |",
        f"| Nodes glued | {len(sound)} of {len(state.contexts)} |",
        f"| Remaining critical path | {path_days:g} node-days |",
        f"| Remaining work over {lanes} parallel lanes | {(total - done) / lanes:.1f} days |",
        f"| Forecast | {'on track' if forecast <= left else 'AT RISK'} "
        f"({forecast:.1f} of {left} days, node-day estimates) |",
        "",
        "## Gates",
        "",
        "| Gate | Date | Cover | Nodes glued | Passed |",
        "|---|---|---|---|---|",
    ]
    for gate in project.get("gates", []):
        report = cover_report(state, gate["cover"])
        lines.append(f"| {gate['id']} {gate.get('title', '')} | {gate['date']} | "
                     f"{gate['cover']} | {report['glued']}/{report['members']} | "
                     f"{'yes' if report['passed'] else 'no'} |")
    lines += ["", "## Nodes", "",
              "| Node | Gate | Days | Status | Title |", "|---|---|---|---|---|"]
    symbol = {"glued": "✅ glued", "active": "🔨 active", "review": "🔍 review",
              "blocked": "⛔ blocked", "planned": "· planned"}
    for ctx_id in topological_order(
            {k: context_inputs(v) for k, v in state.contexts.items()})[0]:
        ctx = state.contexts[ctx_id]
        status = symbol.get(ctx.get("status"), ctx.get("status"))
        if ctx.get("status") == "glued" and ctx_id not in sound:
            status = "⚠️ glued, needs re-verification"
        lines.append(f"| {ctx_id} | {ctx['gate']} | {ctx['days']} | {status} | {ctx['title']} |")
    blocked = [(k, v.get("blocked_reason")) for k, v in state.contexts.items()
               if v.get("status") == "blocked"]
    if blocked:
        lines += ["", "## Blocked", ""] + [f"- **{k}**: {r}" for k, r in blocked]
    stale = stale_claims(state)
    if stale:
        lines += ["", "## Stale claims", ""] + [
            f"- {c}: {', '.join(s)}" for c, s in stale.items()]
    lines += ["", "## Critical path", "", " → ".join(chain) or "complete", "",
              "## Next", ""]
    lines += [f"- {w['action']} {w['context']} ({w['gate']}): {w['title']}"
              for w in ready_contexts(state)[:8]] or ["- nothing ready"]
    events = recent_events(state)
    if events:
        lines += ["", "## Recent events", "", "| Time | Event | Node | Note |",
                  "|---|---|---|---|"]
        for event in events:
            note = event.get("note") or event.get("result") or event.get("manifest_hash", "")
            lines.append(f"| {event['time']} | {event['event']} | {event.get('context') or ''} "
                         f"| {str(note)[:80]} |")
    return "\n".join(lines) + "\n"
