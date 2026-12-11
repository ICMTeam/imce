# SPDX-License-Identifier: Apache-2.0
"""Independent Codex review with a watchdog.

``codex exec`` can stall without a word. The runner reads the invocation's
own event stream (``--json`` on standard output, written to a file; its
diagnostics go to another file, never to an unread pipe): an attempt that
emits no event within ``start`` seconds, then none for ``idle`` seconds,
or runs past ``total``, is stopped and retried, and a report from an
attempt that emitted no event is not trusted. The finished report (local
paths shortened, reviewer named) must start with its ``SUBJECT:`` line
and pass the recorder's own check; it is created exclusively, so a
recorded report is never overwritten.
"""

from __future__ import annotations

import os
import signal
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path

from .model import StateError
from .model import SUBJECT_LINE, review_report_problem


@dataclass(frozen=True)
class Watchdog:
    """Limits, in seconds, for one attempt, and the number of retries."""
    start: float = 120     # the first event must arrive by then
    idle: float = 600      # and events must keep arriving this often
    total: float = 2400    # the whole attempt
    retries: int = 2
    poll: float = 5


def free_report_path(directory: Path, stem: str) -> Path:
    """``<stem>.md`` in ``directory``, or ``<stem>-2.md``, ... if taken."""
    path, n = directory / f"{stem}.md", 2
    while path.exists():
        path, n = directory / f"{stem}-{n}.md", n + 1
    return path


def run_review(root: Path, prompt: str, out: Path, effort: str = "high",
               codex: str = "codex", watchdog: Watchdog = Watchdog()) -> tuple[str, int]:
    """Runs the review; returns (verdict line, seconds) of the attempt
    that produced the report created at ``out``."""
    if out.exists():
        raise StateError(f"{out} exists; a report is never overwritten")
    for attempt in range(watchdog.retries + 1):
        with tempfile.TemporaryDirectory() as tmp:
            report, events, log = (Path(tmp) / n for n in ("report.md", "events.jsonl", "log"))
            started = time.monotonic()
            with events.open("w", encoding="utf-8") as stream, \
                    log.open("w", encoding="utf-8") as diagnostics:
                proc = subprocess.Popen(
                    [codex, "exec", "--json", "--sandbox", "read-only", "-C", str(root),
                     "-c", f'model_reasoning_effort="{effort}"', "-o", str(report), prompt],
                    stdin=subprocess.DEVNULL, stdout=stream, stderr=diagnostics,
                    start_new_session=True)
                stalled = _watch(proc, events, started, watchdog)
            seconds = round(time.monotonic() - started)
            if stalled:
                _stop(proc)
                problem = stalled
            elif proc.returncode != 0 or not report.is_file():
                problem = f"codex exited {proc.returncode}: {_tail(log)}"
            elif events.stat().st_size == 0:
                problem = "codex emitted no event"
            else:
                text = _finish(report.read_text(encoding="utf-8"), root, effort)
                problem = report_problem(text)
                if not problem:
                    out.parent.mkdir(parents=True, exist_ok=True)
                    with out.open("x", encoding="utf-8") as handle:  # never replaces
                        handle.write(text)
                    return _lines(text)[-1].strip(), seconds
            print(f"imce-os review: attempt {attempt} ({seconds}s): {problem}", file=sys.stderr)
    raise StateError(f"review failed after {watchdog.retries + 1} attempts")


def report_problem(text: str) -> str | None:
    """Why a finished report cannot be published: it must start with its
    SUBJECT line and pass the recorder's check; None if it can."""
    if not SUBJECT_LINE.fullmatch(text.partition("\n")[0]):
        return "the report does not start with a SUBJECT: <64-hex digest> line"
    return review_report_problem(text)


def _watch(proc: subprocess.Popen, events: Path, started: float,
           watchdog: Watchdog) -> str | None:
    """Waits for ``proc``; returns why it stalled, or None once it ended."""
    size, grown = 0, started
    while proc.poll() is None:
        time.sleep(watchdog.poll)
        now = time.monotonic()
        current = events.stat().st_size
        if current != size:
            size, grown = current, now
        if now - started >= watchdog.total:
            return f"over {watchdog.total:g}s"
        if size == 0 and now - started >= watchdog.start:
            return f"no event after {watchdog.start:g}s"
        if size and now - grown >= watchdog.idle:
            return f"no event for {watchdog.idle:g}s"
    return None


def _stop(proc: subprocess.Popen) -> None:
    """Stops codex and the processes it started."""
    for sig in (signal.SIGTERM, signal.SIGKILL):
        try:
            os.killpg(proc.pid, sig)
            proc.wait(timeout=10)
            return
        except ProcessLookupError:
            return
        except subprocess.TimeoutExpired:
            continue


def _tail(log: Path) -> str:
    text = log.read_text(encoding="utf-8", errors="replace") if log.is_file() else ""
    return " | ".join(text.strip().splitlines()[-3:])[-600:]


def _lines(text: str) -> list[str]:
    return [line for line in text.splitlines() if line.strip()]


def _finish(text: str, root: Path, effort: str) -> str:
    """Shortens local paths and names the reviewer after the SUBJECT line."""
    text = text.replace(str(root.resolve()), "<repo>").replace(str(root), "<repo>")
    text = text.replace(str(Path.home()), "<home>")
    head, _, rest = text.lstrip().partition("\n")
    reviewer = (f"Reviewer: codex (codex exec --sandbox read-only, reasoning effort {effort}; "
                "it wrote none of the node). Local paths are shortened to <repo> and <home>.")
    return f"{head}\n\n{reviewer}\n\n{rest.lstrip(chr(10))}"
