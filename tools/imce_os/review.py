# SPDX-License-Identifier: Apache-2.0
"""Independent Codex review with a watchdog.

``codex exec`` can stall without a word (no session started, or a session
that stops growing); a stalled attempt is stopped and retried. A finished
report must hold one ``SUBJECT:`` line and end with one ``VERDICT:`` line;
it is written with local paths shortened and the reviewer named, ready to
record with ``evidence add --type review``.
"""

from __future__ import annotations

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

SESSIONS = Path.home() / ".codex" / "sessions"
VERDICT = re.compile(r"^VERDICT: (accept|return)$")


@dataclass(frozen=True)
class Watchdog:
    """Limits, in seconds, for one attempt, and the number of retries."""
    start: float = 120     # a new session file must appear by then
    idle: float = 600      # and grow at least this often
    total: float = 2400    # the whole attempt
    retries: int = 2
    poll: float = 5


def run_review(root: Path, prompt: str, out: Path, effort: str = "high",
               codex: str = "codex", sessions: Path = SESSIONS,
               watchdog: Watchdog = Watchdog()) -> tuple[str, int]:
    """Runs the review; returns (verdict line, seconds) of the attempt
    that produced the report written to ``out``."""
    for attempt in range(watchdog.retries + 1):
        with tempfile.TemporaryDirectory() as tmp:
            report, log = Path(tmp) / "report.md", Path(tmp) / "codex.log"
            known = set(sessions.rglob("rollout-*.jsonl")) if sessions.is_dir() else set()
            started = time.monotonic()
            # Codex reports progress on standard error: it goes to a file, since
            # an unread pipe fills and blocks codex once its work is done.
            with log.open("w", encoding="utf-8") as stream:
                proc = subprocess.Popen(
                    [codex, "exec", "--sandbox", "read-only", "-C", str(root),
                     "-c", f'model_reasoning_effort="{effort}"', "-o", str(report), prompt],
                    stdin=subprocess.DEVNULL, stdout=stream, stderr=subprocess.STDOUT,
                    start_new_session=True)
                stalled = _watch(proc, sessions, known, started, watchdog)
            seconds = round(time.monotonic() - started)
            if stalled:
                _stop(proc)
                problem = stalled
            elif proc.returncode != 0 or not report.is_file():
                problem = f"codex exited {proc.returncode}: {_tail(log)}"
            else:
                text = report.read_text(encoding="utf-8")
                problem = _report_problem(text)
                if not problem:
                    out.parent.mkdir(parents=True, exist_ok=True)
                    out.write_text(_finish(text, root, effort), encoding="utf-8")
                    return _verdict(text), seconds
            print(f"imce-os review: attempt {attempt} ({seconds}s): {problem}", file=sys.stderr)
    raise StateError(f"review failed after {watchdog.retries + 1} attempts")


def _watch(proc: subprocess.Popen, sessions: Path, known: set[Path], started: float,
           watchdog: Watchdog) -> str | None:
    """Waits for ``proc``; returns why it stalled, or None once it ended."""
    session, size, grown = None, -1, started
    while proc.poll() is None:
        time.sleep(watchdog.poll)
        now = time.monotonic()
        if now - started >= watchdog.total:
            return f"over {watchdog.total:g}s"
        if session is None:
            new = set(sessions.rglob("rollout-*.jsonl")) - known if sessions.is_dir() else set()
            if new:
                session, grown = max(new, key=lambda p: p.stat().st_mtime), now
            elif now - started >= watchdog.start:
                return f"no session after {watchdog.start:g}s"
            continue
        current = session.stat().st_size if session.exists() else size
        if current != size:
            size, grown = current, now
        elif now - grown >= watchdog.idle:
            return f"session idle for {watchdog.idle:g}s"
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
    return " | ".join(text.strip().splitlines()[-3:])


def _report_problem(text: str) -> str | None:
    lines = [line for line in text.splitlines() if line.strip()]
    subjects = [line for line in lines if line.startswith("SUBJECT: ")]
    verdicts = [line for line in lines if line.startswith("VERDICT:")]
    if len(subjects) != 1 or lines[0] != subjects[0]:
        return "the report does not start with its one SUBJECT line"
    if len(verdicts) != 1 or not VERDICT.match(lines[-1]):
        return "the report does not end with its one VERDICT: accept|return line"
    return None


def _verdict(text: str) -> str:
    return [line for line in text.splitlines() if line.strip()][-1]


def _finish(text: str, root: Path, effort: str) -> str:
    """Shortens local paths and names the reviewer after the SUBJECT line."""
    text = text.replace(str(root.resolve()), "<repo>").replace(str(root), "<repo>")
    text = text.replace(str(Path.home()), "<home>")
    head, _, rest = text.lstrip("\n").partition("\n")
    reviewer = (f"Reviewer: codex (codex exec --sandbox read-only, reasoning effort {effort}; "
                "it wrote none of the node). Local paths are shortened to <repo> and <home>.")
    return f"{head}\n\n{reviewer}\n\n{rest.lstrip(chr(10))}"
