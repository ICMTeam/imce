# SPDX-License-Identifier: Apache-2.0
"""Command-line interface of the IMCE development operating system."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from . import ops, review
from .model import (
    CONTEXT_STATUSES, EVIDENCE_TYPES, State, StateError, load, run_cache, validate,
)

ROOT = Path(__file__).resolve().parents[2]


def _state(args: argparse.Namespace) -> State:
    return load(Path(args.root).resolve())


def _print(data: object, as_json: bool) -> None:
    if as_json:
        print(json.dumps(data, indent=2, sort_keys=True, ensure_ascii=False))


def cmd_validate(args: argparse.Namespace) -> int:
    """Validates the whole state; exit 1 on any problem."""
    state = _state(args)
    problems = validate(state)
    for problem in problems:
        print(f"ERROR {problem}", file=sys.stderr)
    if problems:
        return 1
    print(f"OK {len(state.contexts)} contexts, {len(state.covers)} covers, "
          f"{len(state.overlaps)} overlaps, {len(state.claims)} claims, "
          f"{len(state.evidence)} evidence, {len(state.modules)} modules")
    return 0


def cmd_next(args: argparse.Namespace) -> int:
    """Lists the work to take next, highest priority first."""
    taken = [t for t in (args.taken or "").split(",") if t]
    work = ops.ready_contexts(_state(args), taken)[: args.limit]
    if args.json:
        _print(work, True)
    else:
        for item in work:
            extra = f" [{item.get('claim')}: {item.get('reason')}]" if item.get("claim") else ""
            print(f"{item['action']:8} {item['context']:28} {item['gate']} "
                  f"{item['days']}d  {item['title']}{extra}")
        if not work:
            print("nothing ready")
    return 0


def cmd_status(args: argparse.Namespace) -> int:
    """Prints or writes the progress page."""
    state = _state(args)
    text = ops.status_markdown(state)
    if args.write:
        target = state.root / "docs" / "STATUS.md"
        target.write_text(text, encoding="utf-8")
        print(f"wrote {target.relative_to(state.root)}")
    else:
        print(text, end="")
    return 0


def cmd_context(args: argparse.Namespace) -> int:
    """Shows, builds (restricts) or changes the status of a context."""
    state = _state(args)
    if args.id not in state.contexts:
        raise StateError(f"unknown context {args.id}")
    if args.action == "build":
        text, _ = ops.build_context(state, args.id, args.limit)
        if args.stdout:
            print(text, end="")
            return 0
        out = state.root / ".ai" / "generated" / f"{args.id}.md"
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(text, encoding="utf-8")
        print(out.relative_to(state.root))
        return 0
    if args.action == "subject":
        print(ops.review_subject(state, args.id))
        return 0
    if args.action == "blockers":
        blockers = ops.glue_blockers(state, args.id)
        print("\n".join(blockers) or "ready to glue")
        return 0
    if args.action in CONTEXT_STATUSES:
        if args.action == "glued":
            raise StateError("use `glue` to mark a context glued")
        ops.set_status(state, args.id, args.action, args.reason, args.implementer)
        ops.log_event(state, f"status:{args.action}", args.id, note=args.reason,
                      implementer=args.implementer)
        print(f"{args.id}: {args.action}")
        return 0
    raise StateError(f"unknown action {args.action}")


def cmd_overlap(args: argparse.Namespace) -> int:
    """Checks one or all overlaps; exit 1 if any fails."""
    state = _state(args)
    ids = [args.id] if args.id else sorted(state.overlaps)
    failed = False
    results = {}
    for ovl_id in ids:
        overall, details = ops.check_overlap(state, ovl_id)
        results[ovl_id] = {"result": overall, "checks": details}
        failed |= overall == ops.FAIL
        if not args.json:
            print(f"{overall:7} {ovl_id}")
            for d in details:
                if d["result"] != ops.PASS:
                    print(f"        {d['check']}: {d['result']} {d['detail']}")
    _print(results, args.json)
    return 1 if failed else 0


def cmd_claim(args: argparse.Namespace) -> int:
    """Seals a claim's inputs or reports stale claims."""
    state = _state(args)
    if args.action == "seal":
        if args.id not in state.claims:
            raise StateError(f"unknown claim {args.id}")
        hashes = ops.seal_claim(state, args.id)
        ops.log_event(state, "claim:seal", state.claims[args.id]["context"], note=args.id)
        print(f"sealed {args.id}: {len(hashes)} inputs")
        return 0
    stale = ops.stale_claims(state)
    for claim_id, changed in stale.items():
        print(f"STALE {claim_id}: {', '.join(changed)}")
    print(f"{len(stale)} stale of {len(state.claims)} claims")
    return 3 if stale else 0


def cmd_evidence(args: argparse.Namespace) -> int:
    """Records one evidence item with hashed sources and tested inputs."""
    state = _state(args)
    if args.type != "review" and not args.gate and not args.begin:
        raise StateError("a node result needs --begin from `tools/imce-os run begin --tested "
                         "...`, taken before the command with the same --tested")
    path = ops.add_evidence(state, args.id, args.type, args.by, args.verdict,
                            args.cmd, args.source, args.tested or [],
                            args.supports or [], args.note, args.config, args.gate,
                            args.begin, dry_run=args.dry_run)
    if args.dry_run:
        print(path, end="")
        return 0
    problems = [p for p in validate(state) if args.id in p]
    for problem in problems:
        print(f"ERROR {problem}", file=sys.stderr)
    owners = {state.claims[c].get("context") for c in args.supports or [] if c in state.claims}
    ops.log_event(state, f"evidence:{args.verdict}", next(iter(owners), None),
                  note=f"{args.id} {args.type} by {args.by}", gate=args.gate)
    print(path.relative_to(state.root))
    return 1 if problems else 0


def cmd_glue(args: argparse.Namespace) -> int:
    """Glues a context after every check passes."""
    out = ops.glue(_state(args), args.id)
    print(f"glued {args.id}: {out.relative_to(Path(args.root).resolve())}")
    return 0


def cmd_cover(args: argparse.Namespace) -> int:
    """Checks the cover of a gate; exit 1 unless it passes."""
    state = _state(args)
    problems = validate(state)
    if problems:
        print("\n".join(f"ERROR {p}" for p in problems), file=sys.stderr)
        return 1
    cov_id = args.id
    if cov_id in state.gates():
        cov_id = state.gates()[cov_id]["cover"]
    if cov_id not in state.covers:
        raise StateError(f"unknown gate or cover {args.id}")
    report = ops.cover_report(state, cov_id)
    print(json.dumps(report, indent=2, sort_keys=True, ensure_ascii=False))
    return 0 if report["passed"] else 1


def cmd_run(args: argparse.Namespace) -> int:
    """Prints the digest of a node run's inputs, to take before the command."""
    print(ops.inputs_digest(_state(args), args.tested or []))
    return 0


def cmd_gate(args: argparse.Namespace) -> int:
    """Prints the digest of a gate's combined tree, to take before a run."""
    state = _state(args)
    if args.gate not in state.gates():
        raise StateError(f"unknown gate {args.gate}")
    print(ops.gate_begin(state))
    return 0


def cmd_review(args: argparse.Namespace) -> int:
    """Runs an independent Codex review of a node with a watchdog."""
    state = _state(args)
    if args.id not in state.contexts:
        raise StateError(f"unknown context {args.id}")
    head = ops.git_head(state.root)
    out = Path(args.out) if args.out else review.free_report_path(
        state.root / "research/evidence/files" / args.id, f"review-{head[:7]}")
    if args.prompt_file:
        prompt = Path(args.prompt_file).read_text(encoding="utf-8")
    else:
        notes = Path(args.notes).read_text(encoding="utf-8") if args.notes else ""
        prompt = review.build_prompt(state, args.id, ops.review_subject(state, args.id), head,
                                     notes, args.since)
    if args.print_prompt:
        print(prompt, end="")
        return 0
    effort = args.effort or review.default_effort(state, args.id)
    verdict, seconds = review.run_review(state.root, prompt, out.resolve(), effort=effort)
    print(f"{verdict} in {seconds}s -> {out}")
    return 0


def cmd_history(args: argparse.Namespace) -> int:
    """Writes or checks the ledger of digests at commits outside the history
    of HEAD (``research/history/unreachable-digests.json``)."""
    from . import history
    if args.action == "check":
        problems = history.ledger_problems(Path(args.root).resolve())
        wrong, missing = history.check_ledger(Path(args.root).resolve())
        for line in problems + wrong + missing:
            print(f"ERROR {line}", file=sys.stderr)
        if problems or wrong or missing:
            return 1
        print(f"OK {len(history.ledger(Path(args.root).resolve()))} entries recomputed "
              "from the Git objects")
        return 0
    # record: evaluate every node as status does, reading the digests the
    # compatibility rules need at unreachable commits from this clone's objects.
    root = Path(args.root).resolve()
    kept = history.ledger_entries(root, valid_only=True)  # an invalid entry is dropped
    history.RECORDING, history.UNRECOVERABLE = {}, set()
    try:
        state = _state(args)
        memo: dict[str, list[str]] = {}
        for ctx_id in sorted(state.contexts):
            ops.context_health(state, ctx_id, memo)
            ops.glue_blockers(state, ctx_id)
        ops.status_markdown(state)
        ops.ready_contexts(state, [])
        found = dict(history.RECORDING)
    finally:
        history.RECORDING = None
    new: dict = {}
    for (commit, rel), digest in found.items():
        text = history.commit_text(root, commit)
        if text is None:
            history.UNRECOVERABLE.add((commit, rel))
            continue
        new[(commit, rel)] = {"sha256": digest, "commit_object": text}
    # Where this clone holds a kept entry's commit, the objects decide: an
    # entry they do not reproduce (another digest, or no regular file at the
    # path) is refused, not written back.
    clash = sorted(k for k in kept if (k in new and kept[k] != new[k]) or
                   (k not in new and history.commit_present(root, k[0])
                    and history.digest_at_objects(root, k[0], k[1]) != kept[k]["sha256"]))
    if clash:
        raise StateError("the objects disagree with ledger entries (history check shows "
                         "them): " + ", ".join(f"{c} {p}" for c, p in clash))
    history.write_ledger(root, {**kept, **new})
    for commit, rel in sorted(history.UNRECOVERABLE):
        if (commit, rel) in kept:
            print(f"kept {commit} {rel} from the ledger: its objects are not in this clone")
        else:
            print(f"left out {commit} {rel}: no regular file at a commit object in this "
                  "clone, and no unambiguous valid ledger entry")
    print(f"wrote {history.LEDGER}: {len({**kept, **new})} entries "
          f"({len(set(new) - set(kept))} new)")
    return 0


def cmd_queue(args: argparse.Namespace) -> int:
    """The serial test queue: submit, status, wait, run, result."""
    from . import queue
    root = Path(args.root).resolve()
    if args.action == "submit":
        print(queue.submit(root, args.cmd or [], args.tested or [], args.config or "",
                           args.commit))
        return 0
    if args.action == "status":
        rows = queue.status(root)
        if args.json:
            print(json.dumps(rows, indent=2))
        for row in [] if args.json else rows:
            extra = f" {row['verdict']} (exit {row['exit_status']})" if row["state"] == "done" else ""
            print(f"{row['id']} {row['state']:<11} {row['config']:<16} {row['commit'][:12]}{extra}")
        return 0
    if args.action == "run":
        ran = queue.run(root, once=args.once, poll=args.poll)
        print(f"ran {ran} request(s)")
        return 0
    if not args.id:
        raise StateError(f"queue {args.action} needs a request ID")
    if args.action == "wait":
        try:
            res = queue.wait(root, args.id, args.timeout, poll=args.poll)
        except TimeoutError as error:
            print(f"ERROR {error}", file=sys.stderr)
            return 1
        print(json.dumps(res, indent=2, sort_keys=True))
        return 0
    if not args.save:
        raise StateError("queue result needs --save .imce-evidence/<CTX>/<name>")
    print(json.dumps(queue.result(root, args.id, args.save), indent=2, sort_keys=True))
    return 0


def cmd_remote(args: argparse.Namespace) -> int:
    """Runs one command on the remote test host at HEAD; exits with its status."""
    from . import remote
    if args.action in ("select-gpu", "gpu-identity", "pin-check"):
        return remote.gpu_command(args.action, args.values or [], args.only, args.shared,
                                  args.describe)
    if not args.cmd or not args.log or not args.tested:
        raise StateError("remote run needs --cmd, --log and --tested")
    return remote.run(Path(args.root).resolve(), args.cmd, args.log, args.tested or [],
                      begin=args.begin, echo=not args.quiet, device=args.device,
                      configure=args.configure_env or [], toolkit=args.toolkit)


def cmd_log(args: argparse.Namespace) -> int:
    """Appends a lifecycle event."""
    state = _state(args)
    ops.log_event(state, args.event, args.context, note=args.note)
    return 0


def main(argv: list[str] | None = None) -> int:
    """Parses ``argv`` and runs one command; returns the exit status."""
    parser = argparse.ArgumentParser(prog="imce-os", description=__doc__)
    parser.add_argument("--root", default=str(ROOT), help="repository root")
    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("validate", help="validate the research state").set_defaults(func=cmd_validate)
    p = sub.add_parser("next", help="work to take next")
    p.add_argument("--limit", type=int, default=10)
    p.add_argument("--json", action="store_true")
    p.add_argument("--taken", help="comma-separated nodes held by other lanes")
    p.set_defaults(func=cmd_next)
    p = sub.add_parser("status", help="progress page")
    p.add_argument("--write", action="store_true", help="write docs/STATUS.md")
    p.set_defaults(func=cmd_status)
    p = sub.add_parser("context", help="build, inspect or change a context")
    p.add_argument("action", choices=["build", "blockers", "subject", *CONTEXT_STATUSES])
    p.add_argument("id")
    p.add_argument("--reason")
    p.add_argument("--implementer")
    p.add_argument("--limit", type=int, default=60000)
    p.add_argument("--stdout", action="store_true")
    p.set_defaults(func=cmd_context)
    p = sub.add_parser("overlap", help="check overlaps")
    p.add_argument("id", nargs="?")
    p.add_argument("--json", action="store_true")
    p.set_defaults(func=cmd_overlap)
    p = sub.add_parser("claim", help="seal a claim or list stale claims")
    p.add_argument("action", choices=["seal", "stale"])
    p.add_argument("id", nargs="?")
    p.set_defaults(func=cmd_claim)
    p = sub.add_parser("evidence", help="record evidence")
    p.add_argument("action", choices=["add"])
    p.add_argument("id")
    p.add_argument("--type", required=True, choices=list(EVIDENCE_TYPES))
    p.add_argument("--by", required=True)
    p.add_argument("--verdict", required=True, choices=["pass", "fail"])
    p.add_argument("--cmd", required=True, help="the command that produced it")
    p.add_argument("--source", action="append", required=True,
                   help="raw output under .imce-evidence/, or a review or decision report "
                   "under research/evidence/files/ (repeat)")
    p.add_argument("--tested", action="append", help="path the result is about (repeat)")
    p.add_argument("--supports", action="append", help="claim id (repeat)")
    p.add_argument("--config", help="configuration, e.g. gcc-15, clang-21, cuda-sm86")
    p.add_argument("--gate", help="whole-tree result of this gate (full suite, current tree)")
    p.add_argument("--begin", help="digest from `gate begin` (whole-tree run) or `run begin` "
                                   "(node result, required), taken before the command ran")
    p.add_argument("--dry-run", action="store_true",
                   help="check and print the exact record without keeping it (scan it first)")
    p.add_argument("--note")
    p.set_defaults(func=cmd_evidence)
    p = sub.add_parser("run", help="digest a node run's inputs before the command")
    p.add_argument("action", choices=["begin"])
    p.add_argument("--tested", action="append", help="path the run consumes (repeat)")
    p.set_defaults(func=cmd_run)
    p = sub.add_parser("glue", help="glue a context")
    p.add_argument("id")
    p.set_defaults(func=cmd_glue)
    p = sub.add_parser("cover", help="check a gate or cover")
    p.add_argument("id")
    p.set_defaults(func=cmd_cover)
    p = sub.add_parser("gate", help="digest of a gate's combined tree")
    p.add_argument("action", choices=["begin"])
    p.add_argument("gate")
    p.set_defaults(func=cmd_gate)
    p = sub.add_parser("review", help="run a Codex review of a node with a watchdog")
    p.add_argument("id")
    p.add_argument("--prompt-file", help="a prompt of your own (default: the tool's "
                                         "template with the brief, the previous findings "
                                         "and the diff since the reviewed commit)")
    p.add_argument("--notes", help="file saying what changed, added to the template")
    p.add_argument("--since", help="reviewed commit to diff from (default: the previous "
                                   "review's commit)")
    p.add_argument("--print-prompt", action="store_true", help="print the prompt and stop")
    p.add_argument("--effort", help="Codex reasoning effort (default: medium for an "
                                    "incremental round, high for a first review)")
    p.add_argument("--out", help="report path, which must not exist (default: a free "
                                 "research/evidence/files/<CTX>/review-<short HEAD>[-N].md)")
    p.set_defaults(func=cmd_review)
    p = sub.add_parser("history", help="ledger of digests at unreachable commits")
    p.add_argument("action", choices=["record", "check"])
    p.set_defaults(func=cmd_history)
    p = sub.add_parser("queue", help="serial build and test queue (one runner per machine)")
    p.add_argument("action", choices=["submit", "status", "wait", "run", "result"])
    p.add_argument("id", nargs="?", help="request ID (wait, result)")
    p.add_argument("--cmd", action="append", help="command of the configuration (repeat, in order)")
    p.add_argument("--tested", action="append", help="path the run tests (repeat)")
    p.add_argument("--config", help="configuration name, as for evidence add --config")
    p.add_argument("--commit", default="HEAD", help="commit to run at (default HEAD)")
    p.add_argument("--json", action="store_true")
    p.add_argument("--once", action="store_true", help="run: stop when nothing is pending")
    p.add_argument("--poll", type=float, default=5.0, help="seconds between checks")
    p.add_argument("--timeout", type=float, help="wait: give up after this many seconds")
    p.add_argument("--save", help="result: copy the output to this new file under .imce-evidence/")
    p.set_defaults(func=cmd_queue)
    p = sub.add_parser("remote", help="run a command on the remote test host at HEAD")
    p.add_argument("action", choices=["run", "select-gpu", "gpu-identity", "pin-check"],
                   help="run; select-gpu, gpu-identity and pin-check are run on the host by a run")
    p.add_argument("values", nargs="*",
                   help="select-gpu: the three sample files; gpu-identity: N and the query file; "
                        "pin-check: tool, pinned line in hex, output and status files")
    p.add_argument("--only", help="select-gpu: choose among this GPU index alone")
    p.add_argument("--shared", help="select-gpu: GPUs that may be shared (IMCE_REMOTE_GPU_SHARED)")
    p.add_argument("--describe", action="store_true",
                   help="select-gpu: print the rule that chose the GPU, not its index")
    p.add_argument("--cmd", help="the command, as passed to evidence add --cmd")
    p.add_argument("--log", help="new output file under .imce-evidence/")
    p.add_argument("--tested", action="append",
                   help="path the run tests, as for run begin (repeat)")
    p.add_argument("--begin", help="digest from run begin; refused unless the tested "
                                   "inputs still digest to it")
    p.add_argument("--quiet", action="store_true", help="do not echo the output")
    p.add_argument("--device", action="store_true",
                   help="run through the host's GPU wrapper on an idle GPU")
    p.add_argument("--toolkit", action="store_true",
                   help="run through the host's GPU wrapper with the pinned toolkit and "
                        "no GPU visible (CUDA_VISIBLE_DEVICES empty); never device evidence")
    p.add_argument("--configure-env", action="append", metavar="NAME=VALUE",
                   help="export CFLAGS, CXXFLAGS, CUDAFLAGS or LDFLAGS for a --fresh "
                        "configure (repeat)")
    p.set_defaults(func=cmd_remote)
    p = sub.add_parser("log", help="append a lifecycle event")
    p.add_argument("event")
    p.add_argument("--context")
    p.add_argument("--note")
    p.set_defaults(func=cmd_log)

    args = parser.parse_args(argv)
    try:
        with run_cache():  # one command reads one tree (writes invalidate)
            return args.func(args)
    except StateError as error:
        print(f"imce-os: {error}", file=sys.stderr)
        return 2
