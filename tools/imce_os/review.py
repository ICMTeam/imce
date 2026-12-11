# SPDX-License-Identifier: Apache-2.0
"""Independent Codex review with a watchdog.

``codex exec`` can stall without a word. The runner reads the invocation's
own event stream (``--json`` on standard output, written to a file; its
diagnostics go to another file, never to an unread pipe): an attempt that
emits no complete event within ``start`` seconds, then none for ``idle`` seconds,
or runs past ``total``, is stopped and retried, and a report from an
attempt that emitted no event is not trusted. The finished report (local
paths shortened, reviewer named) must start with its ``SUBJECT:`` line
and pass the recorder's own check; it is created exclusively, so a
recorded report is never overwritten.
"""

from __future__ import annotations

import json
import os
import re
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
                seen = EventCount(events)
                stalled = _watch(proc, seen, started, watchdog)
            seconds = round(time.monotonic() - started)
            if stalled:
                _stop(proc)
                problem = stalled
            elif proc.returncode != 0 or not report.is_file():
                problem = f"codex exited {proc.returncode}: {_tail(log)}"
            elif seen.poll() == 0:
                problem = "codex emitted no complete event"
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


class EventCount:
    """Counts the complete events (JSON objects with a ``type``, one per
    line) written to ``path`` so far; blank, partial or other lines are no
    progress."""

    def __init__(self, path: Path) -> None:
        self.path, self.offset, self.partial, self.count = path, 0, b"", 0

    def poll(self) -> int:
        with self.path.open("rb") as stream:
            stream.seek(self.offset)
            data = stream.read()
        self.offset += len(data)
        *lines, self.partial = (self.partial + data).split(b"\n")
        self.count += sum(1 for line in lines if _is_event(line))
        return self.count


def _is_event(line: bytes) -> bool:
    try:
        event = json.loads(line.decode("utf-8"), parse_constant=_not_json)
    except ValueError:  # UnicodeDecodeError and JSONDecodeError included
        return False
    return isinstance(event, dict) and isinstance(event.get("type"), str)


def _watch(proc: subprocess.Popen, seen: EventCount, started: float,
           watchdog: Watchdog) -> str | None:
    """Waits for ``proc``; returns why it stalled, or None once it ended."""
    count, last = 0, started
    while proc.poll() is None:
        time.sleep(watchdog.poll)
        now = time.monotonic()
        if seen.poll() != count:
            count, last = seen.count, now
        if now - started >= watchdog.total:
            return f"over {watchdog.total:g}s"
        if count == 0 and now - started >= watchdog.start:
            return f"no event after {watchdog.start:g}s"
        if count and now - last >= watchdog.idle:
            return f"no event for {watchdog.idle:g}s"
    return None


def _not_json(constant: str) -> None:
    raise ValueError(f"{constant} is not JSON")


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
    # Blank lines before the SUBJECT go; every line keeps its indentation.
    head, _, rest = re.sub(r"\A(?:[ \t]*\n)+", "", text).partition("\n")
    reviewer = (f"Reviewer: codex (codex exec --sandbox read-only, reasoning effort {effort}; "
                "it wrote none of the node). Local paths are shortened to <repo> and <home>.")
    return f"{head}\n\n{reviewer}\n\n{rest.lstrip(chr(10)).rstrip()}\n"
