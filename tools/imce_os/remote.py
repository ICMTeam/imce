# SPDX-License-Identifier: Apache-2.0
"""Remote test runner (lead decision of 27 December 2026: recorded test
runs execute on the remote test host, not on the local machine).

``imce-os remote run --log .imce-evidence/<CTX>/<name> --tested <path>...
[--begin <digest>] --cmd "<command>"`` runs one command on the test host
at exactly the local ``HEAD``:

1. it refuses unless the local tree is clean at ``HEAD`` for the tested
   paths, and takes the digest ``run begin`` takes for them
   (``ops.inputs_digest``: the tested bytes, every claim's specification
   and every node's prerequisites); with ``--begin`` that digest must be
   the one given;
2. it pushes ``HEAD`` over ssh to a bare repository on the host
   (``<root>/repo.git``, one ref per run) and stages the downloaded
   dependency archives for this run with rsync (the local cache the
   presets read, ``$IMCE_DEPENDENCY_CACHE`` or
   ``~/.cache/imce/dependencies``): the host holds no GitHub credentials
   and cannot download them reliably;
3. under a lock on the host (one run per remote root) it checks out
   exactly that commit in a work tree (``<root>/work``), cleaned except for
   the build trees (``build/``) and the dependency cache (``.imce/``),
   installs the staged archives (by content) into the host's cache the
   presets read (``~/.cache/imce/dependencies`` there), puts the
   host's toolchain on ``PATH``, writes a header (host, commit, compiler,
   CMake and Doxygen versions, ``nvidia-smi`` and ``nvcc`` where present)
   and computes the same digest in the work tree, which must equal the
   local one; it runs the command there with ``bash -c`` and computes the
   digest again, which must still be equal (a command that changed its
   own inputs gives nothing to record);
4. it streams the output into the new local log file (ignored by Git) and
   exits with the command's own status. The host closes the output with a
   line carrying a random per-run token and the status; a failure of the
   runner (settings, ssh, push, copy, checkout, a digest that differs, a
   missing closing line) exits 255 with a note in the log and is not a
   result of the command.

The command is the same string as without the runner, so it is passed
unchanged to ``evidence add --cmd`` (with the same ``--config``): records
taken before and after the decision compare as the same command. The host
is named only in the untracked log header.

Settings come from the environment or the untracked file
``.imce/remote.env`` (``KEY=VALUE`` lines; the environment wins); nothing
host-specific is committed:

    IMCE_REMOTE_HOST   ssh destination (an alias of ~/.ssh/config), required
    IMCE_REMOTE_ROOT   absolute directory on the host, required
    IMCE_REMOTE_PATH   directories put first on PATH there (':'-separated)
    IMCE_REMOTE_JOBS   parallelism (optional): CMAKE_BUILD_PARALLEL_LEVEL,
                       CTEST_PARALLEL_LEVEL and IMCE_TIDY_JOBS
    IMCE_REMOTE_SSH    ssh program (default ``ssh``; the tests use a fake)
    IMCE_REMOTE_OS     the digest command on the host, run in the work
                       tree (default ``python3 tools/imce-os --root .``)
    IMCE_REMOTE_CACHE  the host's dependency cache (an absolute directory;
                       default ``~/.cache/imce/dependencies`` there)
    IMCE_DEPENDENCY_CACHE  the local cache copied from (default
                       ``~/.cache/imce/dependencies``)
    IMCE_REMOTE_DEVICE_WRAPPER  the host's GPU wrapper (``--device`` and
                       ``--toolkit`` only)
    IMCE_REMOTE_GPU    restricts device runs to this GPU index (which must
                       still be idle, or usable by the shared rule)
    IMCE_REMOTE_GPU_SHARED  GPU indices, comma-separated, that a device run
                       may share with other processes when no GPU is idle
                       (user decision 2027-01-03; absent or empty: none; an
                       empty value in the environment clears the file's)

Three options shape a run (M1 layer-end change, 2027-01-01):

``--configure-env NAME=VALUE`` (repeat) exports ``CFLAGS``, ``CXXFLAGS``,
``CUDAFLAGS`` or ``LDFLAGS`` to the command, for example
``CXXFLAGS=-march=x86-64-v3`` to reproduce the CI image's instruction set,
and the header names each. A value is one or more options separated by
single spaces, each a ``-`` followed by a letter or digit and then
letters, digits and ``= , . _ : / + -``. The runner exports them and
records them; what the command does with them is the command's business
(CMake reads them only when it creates a cache, so a round that relies on
them configures with ``--fresh``). The record keeps the command as given,
and its ``--config`` names the flags (for example
``gcc-release-x86-64-v3``).

Pinned tools: ``cmake/toolchain.json`` at the commit run is the only pin
source. It maps each tool, under ``host`` for every run and under
``device`` for device runs, to ``{"version", "probe", "line"}``: before
the command a capture helper (``_PIN_CAPTURE``) runs where the command
runs (inside the wrapper for a device run, host pins included): it runs
``<tool> <probe...>`` with standard input closed and writes the tool's
standard output, unchanged, and its exit status to two files in the run's
own directory on the host (which the command's work tree, below the same
root, requires the wrapper to show); the tool's standard error goes to
the log and counts for nothing. Nothing is matched by a shell tool: the
runner's own Python (``imce-os remote pin-check`` on the host) decides on
the bytes with ``pin_verdict``: the tool must have exited 0, printed
something, printed only bytes of the closed set printable ASCII
(0x20-0x7E), tab and LF (NUL, CR, other control bytes and non-ASCII are
refused by name), and one of the LF-separated lines must equal ``line``.
Anything else is a runner failure (exit 255) before the command. A malformed file (a name given twice at any level included) is
refused before anything starts.

Trust boundary: the pins detect drift of the host toolchain (a tool whose
version changed or that is missing), on the assumption that the wrapper
executes its arguments and passes on their exit status and that the host
is not adversarial; resistance to a host or wrapper that forges output is
not claimed.

``--device`` runs the command, the toolchain probes of the header (a
fixed list: ``c++``, ``g++``, ``clang++``, CMake, CTest, Ninja, Doxygen,
Python and ``nvcc``; the command text is never inspected), the pin checks
and ``nvidia-smi`` through the host's GPU wrapper
(``IMCE_REMOTE_DEVICE_WRAPPER``, an absolute path on the host; its
directory is written ``<gpu-wrapper-dir>`` in the log). It takes three
samples of every GPU one second apart, each written to a file in the
run's own directory on the host, and chooses with ``select_gpu`` (run on
the host as ``imce-os remote select-gpu`` on those files, read as bytes of
the same closed set): every row of every
sample must parse, each index once, the same GPUs in every sample; a GPU
is idle when its utilisation is 0 and at most 512 MiB of its memory are in
use in every sample; the lowest idle index is taken (among
``IMCE_REMOTE_GPU`` alone when that is set). Only when no GPU is idle, a
GPU named in ``IMCE_REMOTE_GPU_SHARED`` may be shared with the processes
already on it: its utilisation must be 0 and its free memory (the query
then also asks for ``memory.total``) at least 16384 MiB in every sample;
the lowest such index is taken. With that setting the header says which
rule chose the GPU, for a shared one ``device: GPU n, shared with other
processes: a, b, c MiB in use, utilisation 0 % in 3 samples``. No setting
admits a GPU whose utilisation is above 0 in any sample, or an unlisted
GPU with more than 512 MiB in use. The identity query of the chosen GPU, written to a file
the same way, must give exactly one row ``index, name, driver``
(``gpu_identity``). A failing
query or any other outcome is a runner failure (exit 255) before the
command. ``CUDA_VISIBLE_DEVICES`` is set to the GPU and the header names
its index, name and driver. The host name, date and system of the header
describe the host and are read outside the wrapper.

``--toolkit`` (M1 layer-end change, 2027-01-01) runs the command, the
toolchain probes of the header and the pin checks (``host`` and
``device`` entries, as for ``--device``) through the same GPU wrapper,
each wrapped call as ``env CUDA_VISIBLE_DEVICES= <call>`` inside it, so
the setting is empty whatever the wrapper does with the one it receives
(and it is exported empty outside too): no GPU is sampled
or selected and none is made visible to the command, so it needs no idle
GPU. The runner does not inspect the command; what it guarantees is that
no CUDA device is visible to it (a CUDA program started there finds no
device), not that no test ran. The header line ``device: none, toolkit
only (CUDA_VISIBLE_DEVICES is empty)``, written by the runner before any
wrapped call so that no wrapper output can join its line, names the
mode, and ``evidence
add --type device`` refuses a source whose header carries it: a toolkit
run is never device evidence. ``--toolkit`` and ``--device`` exclude each
other.

In the local log the remote root is written ``<remote>``, so record
excerpts carry no remote path.
"""

from __future__ import annotations

import json
import os
import re
import secrets
import shlex
import subprocess
import sys
from pathlib import Path

from .model import StateError
from . import model, ops, queue

CONFIG_FILE = ".imce/remote.env"
KEYS = ("IMCE_REMOTE_HOST", "IMCE_REMOTE_ROOT", "IMCE_REMOTE_PATH", "IMCE_REMOTE_JOBS",
        "IMCE_REMOTE_SSH", "IMCE_REMOTE_OS", "IMCE_REMOTE_CACHE", "IMCE_DEPENDENCY_CACHE",
        "IMCE_REMOTE_DEVICE_WRAPPER", "IMCE_REMOTE_GPU", "IMCE_REMOTE_GPU_SHARED")
PINS = "cmake/toolchain.json"
# Variables --configure-env may set: CMake reads them when it creates a cache.
CONFIGURE_ENV = ("CFLAGS", "CXXFLAGS", "CUDAFLAGS", "LDFLAGS")
_TOOL = re.compile(r"^[A-Za-z0-9][A-Za-z0-9+._-]{0,63}$")
_VERSION = re.compile(r"^[0-9]+(?:\.[0-9]+){1,3}$")
_PROBE_ARG = re.compile(r"^-[A-Za-z0-9-]{1,40}$")
_LINE = re.compile(r"^[ -~]{1,200}$")
# A value --configure-env passes: options separated by single spaces.
_FLAG = r"-[A-Za-z0-9][A-Za-z0-9=,._:/+-]*"
_FLAGS = re.compile(rf"^{_FLAG}(?: {_FLAG})*$")
REF = "refs/imce/run-"
RUNNER_FAILURE = 255
_HOST = re.compile(r"^[A-Za-z0-9_][A-Za-z0-9._@-]{0,127}$")
_REMOTE_PATH = re.compile(r"^/[A-Za-z0-9._/+-]*$")
_DIGEST = re.compile(r"^[0-9a-f]{64}$")
# Tools named in the header when the host has them (first output line).
_PROBES = ("c++", "g++", "clang++", "cmake", "ctest", "ninja", "doxygen", "python3")
# The capture of one pin probe, run where the command runs: $1 and $2 are
# the output and status files, the rest the tool and its probe. It only
# captures (the tool's standard output redirected to the file, unchanged;
# its status, or "missing"); pin_verdict decides.
_PIN_CAPTURE = ('o=$1; s=$2; shift 2; if command -v "$1" >/dev/null 2>&1; then '
                '"$@" </dev/null >"$o"; printf %s "$?" >"$s"; '
                'else : >"$o"; printf missing >"$s"; fi')
# The bytes a probe or GPU query may print: printable ASCII, tab and LF.
_ALLOWED = frozenset(range(0x20, 0x7F)) | {0x09, 0x0A}
_PROBE_SCRIPT = ('for t in "$@"; do command -v "$t" >/dev/null 2>&1 && '
                 'echo "$t: $("$t" --version 2>&1 | head -n 1)"; done; '
                 'command -v nvcc >/dev/null 2>&1 && echo "nvcc: $(nvcc --version 2>&1 | '
                 'tail -n 1)"; true')


def settings(root: Path, env: dict[str, str] | None = None) -> dict[str, str]:
    """The runner's settings: ``.imce/remote.env`` overridden by the
    environment, checked."""
    env = os.environ if env is None else env
    found: dict[str, str] = {}
    path = root / CONFIG_FILE
    if path.is_file():
        for n, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            key, sep, value = line.partition("=")
            if not sep or key.strip() not in KEYS:
                raise StateError(f"{CONFIG_FILE}:{n}: expected KEY=VALUE with KEY one of "
                                 + ", ".join(KEYS))
            found[key.strip()] = value.strip()
    for key in KEYS:
        if env.get(key):
            found[key] = env[key]
    if "IMCE_REMOTE_GPU_SHARED" in env:
        # An environment value, empty included, replaces the file's list:
        # an empty one withdraws the permission to share for this run.
        found["IMCE_REMOTE_GPU_SHARED"] = env["IMCE_REMOTE_GPU_SHARED"]
    host, rroot = found.get("IMCE_REMOTE_HOST", ""), found.get("IMCE_REMOTE_ROOT", "")
    if not _HOST.fullmatch(host):
        raise StateError("IMCE_REMOTE_HOST: set an ssh destination (an alias) in the "
                         f"environment or {CONFIG_FILE}")
    if not _REMOTE_PATH.fullmatch(rroot) or rroot.rstrip("/") == "" or "/../" in rroot + "/":
        raise StateError("IMCE_REMOTE_ROOT: an absolute directory on the host (letters, "
                         "digits, '.', '_', '+', '-', '/')")
    found["IMCE_REMOTE_ROOT"] = rroot.rstrip("/")
    for part in filter(None, found.get("IMCE_REMOTE_PATH", "").split(":")):
        if not _REMOTE_PATH.fullmatch(part):
            raise StateError(f"IMCE_REMOTE_PATH: {part!r} is not an absolute directory")
    jobs = found.get("IMCE_REMOTE_JOBS", "")
    if jobs and not re.fullmatch(r"[1-9][0-9]{0,3}", jobs):
        raise StateError("IMCE_REMOTE_JOBS: a positive integer")
    cache = found.get("IMCE_REMOTE_CACHE", "")
    if cache and not _REMOTE_PATH.fullmatch(cache):
        raise StateError("IMCE_REMOTE_CACHE: an absolute directory on the host")
    found.setdefault("IMCE_DEPENDENCY_CACHE",
                     str(Path.home() / ".cache" / "imce" / "dependencies"))
    wrapper = found.get("IMCE_REMOTE_DEVICE_WRAPPER", "")
    if wrapper and not _REMOTE_PATH.fullmatch(wrapper):
        raise StateError("IMCE_REMOTE_DEVICE_WRAPPER: an absolute path on the host")
    gpu = found.get("IMCE_REMOTE_GPU", "")
    if gpu and not re.fullmatch(r"[0-9]{1,3}", gpu):
        raise StateError("IMCE_REMOTE_GPU: a GPU index")
    shared = found.get("IMCE_REMOTE_GPU_SHARED", "")
    if shared:
        shared_list(shared)  # refuses anything but distinct indices
    found.setdefault("IMCE_REMOTE_SSH", "ssh")
    found.setdefault("IMCE_REMOTE_OS", "python3 tools/imce-os --root .")
    return found


def _ssh(conf: dict[str, str]) -> list[str]:
    return [*shlex.split(conf["IMCE_REMOTE_SSH"]), "-o", "BatchMode=yes"]


def check_clean(root: Path, tested: list[str]) -> str:
    """Refuses unless the tree is clean at HEAD for ``tested``, untracked
    files that Git does not ignore included; returns the full HEAD commit.
    A quick first check: the digest comparison on the host decides."""
    if not tested:
        raise StateError("--tested: name the paths the run tests (as for run begin)")
    for rel in tested:
        if model._bad_path(rel):
            raise StateError(f"--tested {rel!r}: give a repository path in normal form")
    head = subprocess.run(["git", "-C", str(root), "rev-parse", "--verify", "HEAD^{commit}"],
                          capture_output=True, text=True)
    if head.returncode:
        raise StateError("no HEAD commit to run")
    out = subprocess.run(["git", "-C", str(root), "status", "--porcelain",
                          "--untracked-files=all", "--", *tested],
                         capture_output=True, text=True, check=True).stdout
    if out.strip():
        raise StateError("the tree differs from HEAD for the tested paths; commit first:\n"
                         + out.rstrip())
    return head.stdout.strip()


def _no_duplicates(pairs: list[tuple[str, object]]) -> dict[str, object]:
    names = [name for name, _ in pairs]
    if len(set(names)) != len(names):
        raise ValueError("a name is given twice: " + ", ".join(
            sorted({n for n in names if names.count(n) > 1})))
    return dict(pairs)


def pins(root: Path, commit: str, device: bool) -> list[tuple[str, list[str], str]]:
    """The pinned tools a run checks, read from ``cmake/toolchain.json`` at
    ``commit`` (the only pin source): every ``host`` entry, and the
    ``device`` entries for a device run, each as ``(tool, probe arguments,
    expected line)``. Refuses a missing or malformed file, a name given
    twice at any level included."""
    path = PINS
    shown = subprocess.run(["git", "-C", str(root), "show", f"{commit}:{path}"],
                           capture_output=True)
    if shown.returncode:
        raise StateError(f"{path}: no pinned tool versions at {commit[:12]}")
    try:
        data = json.loads(shown.stdout.decode("utf-8"), object_pairs_hook=_no_duplicates)
    except (UnicodeDecodeError, ValueError) as error:
        raise StateError(f"{path}: not valid JSON ({error})") from None
    out: list[tuple[str, list[str], str]] = []
    for part in ("host", "device") if device else ("host",):
        table = data.get(part) if isinstance(data, dict) else None
        if not isinstance(table, dict) or not table:
            raise StateError(f"{path}: {part!r} must map each tool to its pin")
        for tool, pin in table.items():
            ok = (isinstance(tool, str) and _TOOL.fullmatch(tool) and isinstance(pin, dict)
                  and set(pin) == {"version", "probe", "line"}
                  and isinstance(pin["version"], str) and _VERSION.fullmatch(pin["version"])
                  and isinstance(pin["probe"], list) and pin["probe"]
                  and all(isinstance(a, str) and _PROBE_ARG.fullmatch(a) for a in pin["probe"])
                  and isinstance(pin["line"], str) and _LINE.fullmatch(pin["line"])
                  and pin["version"] in pin["line"])
            if not ok:
                raise StateError(
                    f"{path}: {part}.{tool}: a tool name and {{\"version\": \"15.2.0\", "
                    "\"probe\": [options], \"line\": \"<the exact line the probe prints, "
                    "containing the version>\"}")
            out.append((tool, list(pin["probe"]), pin["line"]))
    return out


SAMPLES = 3  # GPU samples of a device run, one second apart
# The header line of a --toolkit run; evidence add --type device refuses it.
TOOLKIT_HEADER = "device: none, toolkit only (CUDA_VISIBLE_DEVICES is empty)"
IDLE_MIB = 512  # the most memory in use with which a GPU counts as idle
_SAMPLE_ROW = re.compile(r"^([0-9]{1,3}), ([0-9]{1,3}), ([0-9]{1,7})$")
# A sample row with the total memory, queried when IMCE_REMOTE_GPU_SHARED is set.
_SHARED_ROW = re.compile(r"^([0-9]{1,3}), ([0-9]{1,3}), ([0-9]{1,7}), ([0-9]{1,7})$")
_SHARED = re.compile(r"[0-9]{1,3}(?:,[0-9]{1,3})*")
SHARED_FREE_MIB = 16384  # the least free memory of a shared GPU in each sample
_IDENTITY = re.compile(r"^([0-9]{1,3}), ([^ ,][^,]*), ([0-9]+(?:\.[0-9]+)+)$")


def _text(data: bytes | str, what: str) -> str:
    """``data`` as text when every byte is printable ASCII, tab or LF;
    refuses the first other byte by value and offset."""
    raw = data.encode("utf-8") if isinstance(data, str) else data
    for at, byte in enumerate(raw):
        if byte not in _ALLOWED:
            raise StateError(f"{what}: byte 0x{byte:02x} at offset {at} (only printable "
                             "ASCII, tab and LF)")
    return raw.decode("ascii")


def pin_verdict(tool: str, line: str, output: bytes, status: str) -> None:
    """The verdict of one pin probe from its captured bytes: passes only
    when the tool exited 0, printed something, printed only printable ASCII,
    tab and LF, and one LF-separated line of its output equals ``line``.
    Raises StateError naming the case otherwise."""
    if status == "missing":
        raise StateError(f"pinned tool {tool} is missing on the host")
    if not re.fullmatch(r"0|[1-9][0-9]{0,2}", status):
        raise StateError(f"pinned tool {tool}: no exit status captured")
    if status != "0":
        raise StateError(f"pinned tool {tool} failed on the host (exit {status})")
    if not output:
        raise StateError(f"{tool} on the host printed nothing, not the pinned line {line!r}")
    text = _text(output, f"{tool} on the host printed")
    if line not in text.split("\n"):
        raise StateError(f"{tool} on the host does not print the pinned line {line!r}")


def shared_list(text: str) -> tuple[int, ...]:
    """The GPU indices of ``IMCE_REMOTE_GPU_SHARED``: comma-separated
    indices (one to three digits each, no spaces), each once. Raises
    StateError for anything else."""
    if not _SHARED.fullmatch(text):
        raise StateError(f"IMCE_REMOTE_GPU_SHARED {text[:40]!r}: GPU indices separated by "
                         "commas (digits only, no spaces)")
    indices = tuple(int(i) for i in text.split(","))
    if len(set(indices)) != len(indices):
        raise StateError(f"IMCE_REMOTE_GPU_SHARED {text!r}: a GPU index given twice")
    return indices


def select_gpu(samples: list[bytes | str], only: str | None = None,
               shared: tuple[int, ...] = ()) -> int:
    """The GPU a device run takes (``choose_gpu`` without its reason)."""
    return choose_gpu(samples, only, shared)[0]


def choose_gpu(samples: list[bytes | str], only: str | None = None,
               shared: tuple[int, ...] = ()) -> tuple[int, str]:
    """The GPU a device run takes and the rule that chose it, from
    ``SAMPLES`` samples of ``nvidia-smi --query-gpu=index,utilization.gpu,
    memory.used --format=csv,noheader,nounits`` (with ``,memory.total``
    after ``memory.used`` when ``shared`` names GPUs). Every row of every
    sample must be ``index, utilisation, memory`` (and ``, total``) in
    whole numbers, each index once, and every sample must list the same
    GPUs. A GPU is idle when its utilisation is 0 and its memory in use at
    most ``IDLE_MIB`` in every sample; the lowest idle index is taken. When
    none is idle, the lowest GPU of ``shared`` whose utilisation is 0 and
    whose free memory (total less used) is at least ``SHARED_FREE_MIB`` in
    every sample is taken. Both rules choose among ``only`` alone when it
    is given. Raises StateError for anything else."""
    if len(samples) != SAMPLES:
        raise StateError(f"{len(samples)} GPU samples, not {SAMPLES}")
    seen: list[dict[int, tuple[int, int, int]]] = []
    for n, sample in enumerate(samples, 1):
        rows = _text(sample, f"GPU sample {n}").split("\n")
        if rows and rows[-1] == "":
            rows.pop()  # one final newline
        if not rows:
            raise StateError(f"GPU sample {n}: no GPU")
        table: dict[int, tuple[int, int, int]] = {}
        for row in rows:
            m = (_SHARED_ROW if shared else _SAMPLE_ROW).fullmatch(row)
            if not m:
                raise StateError(f"GPU sample {n}: a malformed row {row[:80]!r}")
            index = int(m.group(1))
            if index in table:
                raise StateError(f"GPU sample {n}: GPU {index} given twice")
            table[index] = (int(m.group(2)), int(m.group(3)),
                            int(m.group(4)) if shared else 0)
        if seen and set(table) != set(seen[0]):
            raise StateError(f"GPU sample {n}: other GPUs than sample 1")
        seen.append(table)
    if only is not None and int(only) not in seen[0]:
        raise StateError(f"no GPU {only} on the host")
    allowed = sorted(i for i in seen[0] if only is None or i == int(only))
    idle = [i for i in allowed if all(t[i][0] == 0 and t[i][1] <= IDLE_MIB for t in seen)]
    if idle:
        return idle[0], (f"device rule: idle (utilisation 0 % and at most {IDLE_MIB} MiB in "
                         f"use in {SAMPLES} samples)")
    usable = [i for i in allowed if i in shared
              and all(t[i][0] == 0 and t[i][2] - t[i][1] >= SHARED_FREE_MIB for t in seen)]
    if usable:
        gpu = usable[0]
        used = ", ".join(str(t[gpu][1]) for t in seen)
        return gpu, (f"device: GPU {gpu}, shared with other processes: {used} MiB in use, "
                     f"utilisation 0 % in {SAMPLES} samples")
    text = (f"no idle GPU (utilisation 0 % and at most {IDLE_MIB} MiB in use in each of "
            f"{SAMPLES} samples)")
    if shared:
        text += (" and no shared GPU (" + ",".join(map(str, shared)) + ") with utilisation "
                 f"0 % and at least {SHARED_FREE_MIB} MiB free in each")
    raise StateError(text + "; try again later")


def gpu_identity(output: bytes | str, gpu: int) -> str:
    """The identity line of GPU ``gpu`` from ``nvidia-smi -i <gpu>
    --query-gpu=index,name,driver_version --format=csv,noheader``: exactly
    one row ``index, name, driver`` with that index, a name that does not
    start with a space or comma and a driver of dotted numbers. Raises
    StateError otherwise."""
    rows = _text(output, f"the identity query of GPU {gpu}").split("\n")
    if rows and rows[-1] == "":
        rows.pop()
    m = _IDENTITY.fullmatch(rows[0]) if len(rows) == 1 else None
    if not m or int(m.group(1)) != gpu:
        raise StateError(f"the identity query of GPU {gpu} gave no single row of index, name "
                         "and driver")
    return rows[0]


def gpu_command(action: str, args: list[str], only: str | None = None,
                shared: str | None = None, describe: bool = False) -> int:
    """``imce-os remote select-gpu [--only N] [--shared LIST] [--describe]
    FILE1 FILE2 FILE3`` (``--describe`` prints the rule's header line
    instead of the index),
    ``imce-os remote gpu-identity N FILE`` and ``imce-os remote pin-check
    TOOL LINE-HEX OUT STATUS``, run on the host by the run's script on the
    files the queries and probes wrote (absolute paths, read as bytes, so no
    output is changed by the shell or read as an option; the pinned line
    travels hex-encoded): prints the result, or the reason on standard
    error with exit 1."""
    def read(path: str) -> bytes:
        if not path.startswith("/"):
            raise StateError(f"{action}: query files are absolute paths")
        try:
            return Path(path).read_bytes()
        except OSError:
            raise StateError(f"{action}: the query file is missing") from None
    try:
        if action == "pin-check":
            if (len(args) != 4 or not _TOOL.fullmatch(args[0])
                    or not re.fullmatch(r"(?:[0-9a-f]{2}){1,200}", args[1])):
                raise StateError("pin-check: a tool, the pinned line in hex and two files")
            line = bytes.fromhex(args[1]).decode("ascii", "strict")
            pin_verdict(args[0], line, read(args[2]),
                        _text(read(args[3]), "pin-check: the status file"))
            print(f"pinned: {args[0]}: {line}")
        elif action == "select-gpu":
            if only is not None and not re.fullmatch(r"[0-9]{1,3}", only):
                raise StateError("--only: a GPU index")
            gpu, rule = choose_gpu([read(a) for a in args], only,
                                   shared_list(shared) if shared is not None else ())
            print(rule if describe else gpu)
        else:
            if len(args) != 2 or not re.fullmatch(r"[0-9]{1,3}", args[0]):
                raise StateError("gpu-identity: a GPU index and the query file")
            print(gpu_identity(read(args[1]), int(args[0])))
    except (StateError, IndexError, UnicodeDecodeError) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


def configure_env(assignments: list[str]) -> list[tuple[str, str]]:
    """Checks the ``--configure-env`` assignments (the command is not
    checked: it must configure a new cache, see the module text)."""
    out: list[tuple[str, str]] = []
    for item in assignments:
        name, sep, value = item.partition("=")
        if not sep or name not in CONFIGURE_ENV:
            raise StateError(f"--configure-env {item!r}: NAME=VALUE with NAME one of "
                             + ", ".join(CONFIGURE_ENV))
        if len(value) > 1024 or not _FLAGS.fullmatch(value):
            raise StateError(f"--configure-env {item!r}: options separated by single spaces, "
                             "each '-' and a letter or digit, then letters, digits and "
                             "= , . _ : / + -")
        if name in dict(out):
            raise StateError(f"--configure-env {name}: given twice")
        out.append((name, value))
    return out


def _run_script(conf: dict[str, str], commit: str, command: str, tested: list[str],
                digest: str, token: str, pinned: list[tuple[str, list[str], str]] = (),
                envs: list[tuple[str, str]] = (), device: bool = False,
                toolkit: bool = False) -> str:
    """The script the host runs under its lock: check out ``commit`` clean,
    install the staged archives, write the header, compare the digest, run
    ``command``, compare the digest again, close with the token line."""
    r = conf["IMCE_REMOTE_ROOT"]
    q = shlex.quote
    stage = f"{r}/stage/{token}"
    cache = (q(conf["IMCE_REMOTE_CACHE"]) if conf.get("IMCE_REMOTE_CACHE")
             else '"$HOME/.cache/imce/dependencies"')
    begin = (f"{conf['IMCE_REMOTE_OS']} run begin "
             + " ".join(f"--tested {q(t)}" for t in sorted(set(tested))))
    tools = sorted(_PROBES)  # a fixed list: the command text is not inspected
    lines = [
        "set -u",
        # A runner failure: a note, then a closing line that is not a status.
        f"fail() {{ echo; echo \"imce-os remote: $1\"; "
        f"echo '== imce-os remote {token} runner-failure'; exit {RUNNER_FAILURE}; }}",
        f"exec 9>{q(r + '/run.lock')} && flock 9 || fail 'no lock'",
        f"cd {q(r + '/work')} || fail 'no work tree'",
        f"git fetch -q {q(r + '/repo.git')} +{REF}{token}:{REF}{token} || fail 'fetch failed'",
        f"git --git-dir={q(r + '/repo.git')} update-ref -d {REF}{token}",
        f"git checkout -q -f --detach {commit} || fail 'checkout failed'",
        f"git update-ref -d {REF}{token}",
        "git clean -q -ffdx -e /build -e /.imce || fail 'clean failed'",
        f'[ "$(git rev-parse HEAD)" = {commit} ] && [ -z "$(git status --porcelain '
        f"--untracked-files=all -- . ':(exclude,top)build' ':(exclude,top).imce')\" ] || "
        f"fail 'the work tree is not clean at {commit}'",
        f"if [ -d {q(stage)} ]; then",
        f"  mkdir -p {cache} &&",
        f"  rsync -a --checksum {q(stage + '/')} {cache}/ &&",
        f"  rm -rf {q(stage)} || fail 'installing the dependency archives failed'",
        "fi",
    ]
    if conf.get("IMCE_REMOTE_PATH"):
        lines.append(f"export PATH={q(conf['IMCE_REMOTE_PATH'])}:\"$PATH\"")
    if conf.get("IMCE_REMOTE_JOBS"):
        j = conf["IMCE_REMOTE_JOBS"]
        lines.append(f"export CMAKE_BUILD_PARALLEL_LEVEL={j} CTEST_PARALLEL_LEVEL={j} "
                     f"IMCE_TIDY_JOBS={j}")
    wrap = ""
    osr = conf["IMCE_REMOTE_OS"]
    if device:
        wrap = q(conf["IMCE_REMOTE_DEVICE_WRAPPER"]) + " "
        only = conf.get("IMCE_REMOTE_GPU", "")
        shared = conf.get("IMCE_REMOTE_GPU_SHARED", "")
        g = f"{r}/probe/{token}"  # this run's query files
        query = (f"{wrap}nvidia-smi --query-gpu=index,utilization.gpu,memory.used"
                 f"{',memory.total' if shared else ''} "
                 "--format=csv,noheader,nounits </dev/null 9>&-")
        lines += [
            f"[ -x {wrap.strip()} ] || fail 'no GPU wrapper on the host'",
            f"rm -rf {q(g)} && mkdir -p {q(g)} || fail 'no directory for the queries'",
            # Each sample is the query's standard output, kept byte for byte
            # in a file; its standard error goes to the log. select-gpu
            # decides (remote.select_gpu).
        ]
        for n in range(1, SAMPLES + 1):
            lines.append(f"{query} >{q(f'{g}/sample-{n}')} || "
                         f"fail 'GPU sample {n}: nvidia-smi failed'")
            if n < SAMPLES:
                lines.append("sleep 1")
        samples = " ".join(q(f"{g}/sample-{n}") for n in range(1, SAMPLES + 1))
        select = (f"{osr} remote select-gpu {'--only ' + q(only) + ' ' if only else ''}"
                  f"{'--shared ' + q(shared) + ' ' if shared else ''}")
        lines += [
            f"gpu=$({select}{samples} 2>&1 9>&-) || fail \"$gpu\"",
            # With a shared list the header also says which rule chose the
            # GPU (the same decision on the same files).
            *([f"rule=$({select}--describe {samples} 2>&1 9>&-) || fail \"$rule\""]
              if shared else []),
            f"{wrap}nvidia-smi -i \"$gpu\" --query-gpu=index,name,driver_version "
            f"--format=csv,noheader </dev/null 9>&- >{q(g + '/identity')} || "
            "fail \"the identity query of GPU $gpu failed\"",
            f"ident=$({osr} remote gpu-identity \"$gpu\" {q(g + '/identity')} 2>&1 9>&-) || "
            "fail \"$ident\"",
            "export CUDA_VISIBLE_DEVICES=$gpu",
        ]
    elif toolkit:
        # The empty setting is made inside the wrapper, for every wrapped
        # call (probes, pin captures, command): a wrapper that supplies a
        # default GPU to an empty incoming setting cannot undo it.
        wrapper = q(conf["IMCE_REMOTE_DEVICE_WRAPPER"])
        wrap = f"{wrapper} env CUDA_VISIBLE_DEVICES= "
        lines += [
            f"[ -x {wrapper} ] || fail 'no GPU wrapper on the host'",
            "export CUDA_VISIBLE_DEVICES=",
        ]
    for name, value in envs:
        lines.append(f"export {name}={q(value)}")
    lines += [
        "echo '== imce-os remote run'",
        'echo "host: $(hostname)"',
        f"echo 'commit: {commit}'",
        "echo \"date: $(date -u +%Y-%m-%dT%H:%M:%SZ)\"",
        "echo \"system: $(uname -srm)\"",
        # The mode line comes before any wrapped call, so no wrapper output
        # can join it (it stands on a line of its own).
        *([f"echo {q(TOOLKIT_HEADER)}"] if toolkit else []),
        # The probes run where the command runs (inside the wrapper for a
        # device run), so the header names the tools the command sees.
        f"{wrap}bash -c {q(_PROBE_SCRIPT)} probe {' '.join(q(t) for t in tools)} "
        "</dev/null 9>&-",
    ]
    if device:
        lines.append("echo \"device: GPU $ident\"")
        if conf.get("IMCE_REMOTE_GPU_SHARED"):
            lines.append("printf '%s\\n' \"$rule\"")
    elif not toolkit:
        lines.append("command -v nvidia-smi >/dev/null 2>&1 && nvidia-smi --query-gpu=index,"
                     "name,driver_version --format=csv,noheader 2>&1 | sed 's/^/gpu: /'")
    for name, value in envs:
        lines.append(f"echo {q(f'configure environment: {name}={value}')}")
    pd = f"{r}/probe/{token}"
    if pinned and not device:  # a device run made the directory for its queries
        lines.append(f"rm -rf {q(pd)} && mkdir -p {q(pd)} || fail 'no directory for the queries'")
    for n, (tool, probe, line) in enumerate(pinned, 1):
        # The capture runs where the command runs and only writes files;
        # the runner's Python decides on their bytes (pin_verdict), so no
        # shell tool and none of the wrapper's output takes part.
        out, st = f"{pd}/pin-{n}.out", f"{pd}/pin-{n}.status"
        call = " ".join(q(a) for a in [out, st, tool, *probe])
        lines += [
            f"{wrap}bash -c {q(_PIN_CAPTURE)} pin {call} </dev/null 9>&- || "
            f"fail {q(f'the probe of {tool} could not be captured')}",
            f"v=$({osr} remote pin-check {q(tool)} {line.encode('ascii').hex()} {q(out)} "
            f"{q(st)} 2>&1 9>&-) || fail \"$v\"",
            'echo "$v"',
        ]
    if pinned or device:
        lines.append(f"rm -rf {q(pd)}")
    lines += [
        f"d=$({begin} 2>&1 9>&-)",
        f"[ \"$d\" = {digest} ] || fail \"the host's inputs digest differs from the local "
        f"tree's {digest}: $d\"",
        f"echo 'inputs digest: {digest}'",
        f"echo {q('command: ' + command)}",
        "echo '== command output'",
        f"{wrap}bash -c {q(command)} 9>&- </dev/null",
        "rc=$?",
        "echo",
        f"d=$({begin} 2>&1 9>&-)",
        f"[ \"$d\" = {digest} ] || fail \"the command changed its own inputs (digest now $d); "
        "nothing to record\"",
        f"echo \"== imce-os remote {token} exit $rc\"",
        "exit $rc",
    ]
    return "\n".join(lines) + "\n"


def run(root: Path, command: str, log: str, tested: list[str], begin: str | None = None,
        env: dict[str, str] | None = None, echo: bool = True, device: bool = False,
        configure: list[str] | None = None, toolkit: bool = False) -> int:
    """Runs ``command`` on the test host at HEAD; returns its exit status,
    or 255 when the runner failed before, around or after it."""
    if not isinstance(command, str) or not command.strip():
        raise StateError("--cmd: the command to run")
    if device and toolkit:
        raise StateError("--device and --toolkit exclude each other")
    conf = settings(root, env)
    for flag, on in (("--device", device), ("--toolkit", toolkit)):
        if on and not conf.get("IMCE_REMOTE_DEVICE_WRAPPER"):
            raise StateError(f"{flag}: set IMCE_REMOTE_DEVICE_WRAPPER (the host's GPU wrapper) "
                             f"in the environment or {CONFIG_FILE}")
    envs = configure_env(list(configure or []))
    commit = check_clean(root, tested)
    pinned = pins(root, commit, device or toolkit)
    digest = ops.inputs_digest(model.load(root), tested)
    if begin is not None and begin != digest:
        raise StateError(f"--begin {begin}: the tested inputs now digest to {digest}; take "
                         "run begin again")
    target = queue.raw_destination(root, log, "--log")
    host, r = conf["IMCE_REMOTE_HOST"], conf["IMCE_REMOTE_ROOT"]
    token = secrets.token_hex(16)
    q = shlex.quote
    rb = r.encode("utf-8")
    wrapper = conf.get("IMCE_REMOTE_DEVICE_WRAPPER", "")
    wb = os.path.dirname(wrapper).encode("utf-8") if wrapper else b""
    with open(target, "xb") as out:
        def write(data: bytes) -> None:
            if wb and wb != b"/":
                data = data.replace(wb, b"<gpu-wrapper-dir>")
            data = data.replace(rb, b"<remote>")
            out.write(data)
            out.flush()
            if echo:
                sys.stdout.buffer.write(data)
                sys.stdout.buffer.flush()

        def failure(what: str, detail: str = "") -> int:
            write((f"imce-os remote: {what}" + (f":\n{detail.strip()}" if detail.strip() else "")
                   + "\nimce-os remote: runner failure (exit 255), not a result of the command\n")
                  .encode("utf-8"))
            return RUNNER_FAILURE

        def call(argv: list[str], what: str, **kw) -> int | None:
            try:
                res = subprocess.run(argv, capture_output=True, stdin=subprocess.DEVNULL, **kw)
            except OSError as error:
                return failure(f"{what} could not start", str(error))
            if res.returncode:  # diagnostics are bytes: decode without failing
                return failure(f"{what} failed",
                               bytes(res.stderr or b"").decode("utf-8", errors="replace"))
            return None

        write(f"== imce-os remote: commit {commit}, tested {' '.join(sorted(set(tested)))}, "
              f"inputs digest {digest}\n".encode("utf-8"))
        ssh = _ssh(conf)
        if (rc := call([*ssh, host, "bash -c " + q(
                f"set -e; mkdir -p {q(r + '/stage')} {q(r + '/work/.imce')}; "
                f"[ -d {q(r + '/repo.git')} ] || git init -q --bare {q(r + '/repo.git')}; "
                f"[ -d {q(r + '/work/.git')} ] || git init -q {q(r + '/work')}")],
                "setting up the remote root")) is not None:
            return rc
        push_env = {**os.environ, "GIT_SSH_COMMAND": " ".join(q(a) for a in ssh)}
        if (rc := call(["git", "-C", str(root), "push", "-q", "--no-verify", "-f",
                        f"{host}:{r}/repo.git", f"{commit}:{REF}{token}"], "the push",
                       env=push_env)) is not None:
            return rc
        deps = Path(conf["IMCE_DEPENDENCY_CACHE"]).expanduser()
        if deps.is_dir() and (rc := call(
                ["rsync", "-a", "--checksum", "-e", " ".join(q(a) for a in ssh),
                 f"{deps}/", f"{host}:{r}/stage/{token}/"],
                "copying the dependency archives")) is not None:
            return rc
        try:
            proc = subprocess.Popen(
                [*ssh, host, "bash -c " + q(_run_script(conf, commit, command, tested,
                                                        digest, token, pinned, envs,
                                                        device, toolkit))],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
        except OSError as error:
            return failure("the run could not start", str(error))
        last = b""
        assert proc.stdout is not None
        try:
            with proc.stdout:
                for raw in proc.stdout:
                    write(raw)
                    if raw.strip():
                        last = raw.strip()
        except BaseException:
            proc.terminate()  # interrupted: end the ssh session
            proc.wait()
            raise
        status = proc.wait()
        if last != f"== imce-os remote {token} exit {status}".encode("utf-8"):
            return failure(f"the run did not close with its status line (ssh exit {status})")
        write(f"== imce-os remote: exit status {status}, inputs digest {digest} on the host "
              "before and after\n".encode("utf-8"))
    return status
