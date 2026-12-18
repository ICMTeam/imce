# SPDX-License-Identifier: Apache-2.0
"""Mutation test of reference_b.py: each mutation must make the check fail.

Every case copies this directory and the interface file
research/interfaces/ref-B.json to a temporary directory, applies one defect
(a wrong coefficient, flux constant, flux integrand, effective solution,
mean, period set, phase count, quadrature, a tampered stored value, a stale
checksum, stored values moved by 2e-14, 5e-15 or 5e-18 with every file checksum
refreshed, or a wrong interface field), regenerates the frozen files where the
defect is in the generator or in cases.json (so the checksums agree with the
defect), and runs the check with ``--interface``. The test passes only when
the unmodified copy passes and every mutated copy fails with each check it
names.

Usage::

    python3 -I -B mutation_test.py    # JSON report on stdout; exit 0 on pass
"""

from __future__ import annotations

import hashlib
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Callable

HERE = Path(__file__).resolve().parent
INTERFACE = HERE.parents[2] / "research" / "interfaces" / "ref-B.json"


def replace(name: str, old: str, new: str) -> Callable[[Path], None]:
    """A defect that replaces one exact occurrence of ``old`` in a file."""
    def apply(root: Path) -> None:
        path = root / "B" / name
        text = path.read_text(encoding="utf-8")
        if text.count(old) != 1:
            raise AssertionError(f"{name}: {old!r} occurs {text.count(old)} times")
        path.write_text(text.replace(old, new), encoding="utf-8")
    return apply


def edit_json(name: str, edit: Callable[[dict], None]) -> Callable[[Path], None]:
    """A defect that edits a JSON file of the reference or the interface."""
    def apply(root: Path) -> None:
        path = root / name if name == "ref-B.json" else root / "B" / name
        data = json.loads(path.read_text(encoding="utf-8"))
        edit(data)
        path.write_text(json.dumps(data, indent=1) + "\n", encoding="utf-8")
    return apply


def refresh_sums(root: Path) -> None:
    """Rewrites SHA256SUMS and the interface's file hashes for the current
    bytes of the four pinned files, so only the tampered value is wrong."""
    names = ("cases.json", "expected.json", "mutation_test.py", "reference_b.py")
    sums = {n: hashlib.sha256((root / "B" / n).read_bytes()).hexdigest() for n in names}
    (root / "B" / "SHA256SUMS").write_text(
        "".join(f"{sums[n]}  {n}\n" for n in names), encoding="utf-8")
    sums["SHA256SUMS"] = hashlib.sha256((root / "B" / "SHA256SUMS").read_bytes()).hexdigest()
    edit_json("ref-B.json", lambda d: d["files"].update(sums))(root)


def tamper(index: int, delta: float, key: str = "u_eps") -> Callable[[Path], None]:
    """Adds delta to the stored observation[key][index] at eps = 1/4 and
    refreshes every file checksum (not the directory digest)."""
    def apply(root: Path) -> None:
        def edit(data: dict) -> None:
            data["periods"][0]["observation"][key][index] += delta
        edit_json("expected.json", edit)(root)
        refresh_sums(root)
    return apply


def set_u(data: dict) -> None:
    data["periods"][1]["observation"]["u_eps"][7] += 1e-9


def set_iface(data: dict) -> None:
    data["model_error_orders"]["mean"] = 1


# (name, defect, regenerate expected.json and SHA256SUMS, checks that must fail)
CASES: list[tuple[str, Callable[[Path], None], bool, list[str]]] = [
    ("coefficient amplitude", replace("reference_b.py",
     "return 2.0 + math.sin(2.0 * math.pi * x / self.eps)",
     "return 2.0 + 0.9 * math.sin(2.0 * math.pi * x / self.eps)"), True,
     ["A1-flux-constant-1/4", "A1-inverse-mean-1/4", "A2-mean-relative"]),
    ("flux constant offset", replace("reference_b.py",
     "self.c = self.first_moment / self.inverse_mean",
     "self.c = self.first_moment / self.inverse_mean + 2e-15"), True,
     ["A1-flux-constant-1/16", "A1-boundaries-1/16"]),
    ("flux integrand", replace("reference_b.py",
     "return (self.c - y) / self.a(y)",
     "return (self.c - y) / self.a(y) ** 1.0001"), True,
     ["A1-flux-1/4", "A1-boundaries-1/4"]),
    ("effective solution", replace("reference_b.py",
     "return x * (1.0 - x) / (2 * s3), (1.0 - 2 * x) / (2 * s3), 0.5 - x",
     "return x * (1.0 - x) / (2.01 * s3), (1.0 - 2 * x) / (2 * s3), 0.5 - x"), True,
     ["A2-effective-1/4", "A2-period-boundaries-1/4"]),
    ("effective mean", replace("reference_b.py",
     "mean0 = 1.0 / (12.0 * math.sqrt(3.0))",
     "mean0 = 1.0 / (12.0 * math.sqrt(3.0)) * 1.001"), True,
     ["A2-mean-relative"]),
    ("mean without the weight 1 - y", replace("reference_b.py",
     "return self.integral(lambda y: (1.0 - y) * self.flux_integrand(y))",
     "return self.integral(lambda y: self.flux_integrand(y))"), True,
     ["A2-mean-relative", "A2-order-mean"]),
    ("another period set", replace("cases.json", '"1/64"', '"1/32"'), True,
     ["cases-spec", "periods"]),
    ("fewer phases", replace("cases.json", '"phases_per_period": 16', '"phases_per_period": 4'),
     True, ["cases-spec", "A2-phases-1/4"]),
    ("coarser quadrature", replace("cases.json", '"nodes": 20', '"nodes": 3'), True,
     ["cases-spec", "A1-allowance-1/4"]),
    ("tampered stored value", edit_json("expected.json", set_u), False,
     ["recompute", "frozen-sums"]),
    ("u_eps + 2e-14, file checksums refreshed", tamper(32, 2e-14), False, ["A1-allowance-1/4"]),
    ("u_eps + 5e-15, file checksums refreshed", tamper(33, 5e-15), False, ["A1-allowance-1/4"]),
    ("u_0(0) = 5e-18, file checksums refreshed", tamper(0, 5e-18, "u_0"), False,
     ["A2-effective-1/4"]),
    ("u_0'(1/2) = 5e-18, file checksums refreshed", tamper(32, 5e-18, "du_0"), False,
     ["A2-effective-1/4"]),
    ("stale checksum", replace("cases.json", "section B (spatial", "section B  (spatial"),
     False, ["frozen-sums"]),
    ("wrong interface field", edit_json("ref-B.json", set_iface), False, ["interface"]),
]


def run(root: Path, *args: str) -> subprocess.CompletedProcess:
    """Runs the copied reference script with the given arguments."""
    return subprocess.run([sys.executable, "-I", "-B", str(root / "B" / "reference_b.py"), *args],
                          capture_output=True, text=True, timeout=600, check=False)


def failed_checks(root: Path) -> tuple[int, list[str]]:
    """Exit code and failed check ids of the copied reference's check."""
    proc = run(root, "--interface", str(root / "ref-B.json"))
    try:
        return proc.returncode, json.loads(proc.stdout)["failed"]
    except (ValueError, KeyError):
        return proc.returncode, ["unparsable report"]


def trial(defect: Callable[[Path], None] | None, regenerate: bool) -> tuple[int, list[str]]:
    """Copies the reference, applies the defect, regenerates if asked, checks."""
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        shutil.copytree(HERE, root / "B", ignore=shutil.ignore_patterns("__pycache__"))
        shutil.copy(INTERFACE, root / "ref-B.json")
        if defect is not None:
            defect(root)
        if regenerate:
            proc = run(root, "--write")
            if proc.returncode != 0:
                return -1, [f"regeneration failed: {proc.stderr.strip()[-200:]}"]
        return failed_checks(root)


def main() -> int:
    """Runs the unmodified copy and every mutation; prints a JSON report."""
    results = []
    code, failed = trial(None, False)
    results.append({"case": "unmodified", "pass": code == 0 and not failed, "failed": failed})
    for name, defect, regenerate, must in CASES:
        code, failed = trial(defect, regenerate)
        missing = [m for m in must if m not in failed]
        results.append({"case": name, "pass": code == 1 and not missing,
                        "failed": failed, "missing": missing})
    bad = [r["case"] for r in results if not r["pass"]]
    print(json.dumps({"script": "benchmarks/references/B/mutation_test.py",
                      "cases": results, "failed": bad, "verdict": "fail" if bad else "pass"},
                     indent=1))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
