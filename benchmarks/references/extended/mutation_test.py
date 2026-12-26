# SPDX-License-Identifier: Apache-2.0
"""Mutation test of reference_e.py: each mutation must make the check fail.

Every case copies this directory and the interface file
research/interfaces/ref-E.json to a temporary directory and applies one
defect: a wrong formula in the method or in the cross-check of each entry,
the defects the reviews named (a doubled, shifted or harmonically perturbed
torsion solution, a doubled Prothero-Robinson transient, perturbed Sod
exponents, an early Newton stop, a doubled BGK density), a parameter,
accuracy or result set that differs from the specification, a tolerance
looser than the stated accuracy, a stated accuracy finer than the stored
digits, a wrong published figure, a defect in a shared primitive, a problem
class or a dimension dropped from the table, a tampered stored value or CRLF
line ends with every checksum refreshed, a stale checksum, an extra file (a
regular file named __pycache__ included), a zero directory digest, a
binary64 value replaced by true or another wrong interface field, or an
unterminated conflicting checksum record. A wrong Landau branch makes Newton's
method refuse to converge during regeneration; that case requires exactly this
refusal. Where the defect is in the generator, the frozen files are
regenerated (so the checksums agree with the defect). The check then runs
with ``--interface``. The test passes only when the unmodified copy passes
and every mutated copy fails with each check it names.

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
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import Callable

HERE = Path(__file__).resolve().parent
INTERFACE = HERE.parents[2] / "research" / "interfaces" / "ref-E.json"
NAMES = ("expected.json", "mutation_test.py", "reference_e.py")
SCRIPT = "reference_e.py"
REL = "benchmarks/references/extended"


def replace(old: str, new: str, count: int = 1) -> Callable[[Path], None]:
    """A defect that replaces each of exactly ``count`` occurrences of ``old``
    in reference_e.py."""
    def apply(root: Path) -> None:
        path = root / "extended" / SCRIPT
        text = path.read_text(encoding="utf-8")
        if text.count(old) != count:
            raise AssertionError(f"{old!r} occurs {text.count(old)} times, not {count}")
        path.write_text(text.replace(old, new), encoding="utf-8")
    return apply


def both(*defects: Callable[[Path], None]) -> Callable[[Path], None]:
    def apply(root: Path) -> None:
        for defect in defects:
            defect(root)
    return apply


def edit_json(name: str, edit: Callable[[dict], None]) -> Callable[[Path], None]:
    """A defect that edits expected.json or the interface."""
    def apply(root: Path) -> None:
        path = root / name if name == "ref-E.json" else root / "extended" / name
        data = json.loads(path.read_text(encoding="utf-8"))
        edit(data)
        path.write_text(json.dumps(data, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    return apply


def refresh_interface(root: Path) -> None:
    """Rewrites the interface's file hashes and directory digest only."""
    files = sorted((root / "extended").iterdir(), key=lambda p: p.name)
    sums = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in files}
    lines = "".join(f"{REL}/{name}\0{digest}\n" for name, digest in sums.items())

    def update(d: dict) -> None:
        d["files"] = sums
        d["sha256"] = hashlib.sha256(lines.encode("utf-8")).hexdigest()
    edit_json("ref-E.json", update)(root)


def conflicting_record(root: Path) -> None:
    """Appends an unterminated fourth SHA256SUMS record with another digest of
    expected.json, then refreshes the interface."""
    path = root / "extended" / "SHA256SUMS"
    path.write_bytes(path.read_bytes() + b"0" * 64 + b"  expected.json")
    refresh_interface(root)


def refresh_sums(root: Path) -> None:
    """Rewrites SHA256SUMS and the interface's file hashes and directory
    digest for the current bytes, so only the defect itself is wrong."""
    sums = {n: hashlib.sha256((root / "extended" / n).read_bytes()).hexdigest() for n in NAMES}
    (root / "extended" / "SHA256SUMS").write_text(
        "".join(f"{sums[n]}  {n}\n" for n in NAMES), encoding="utf-8")
    sums["SHA256SUMS"] = hashlib.sha256((root / "extended" / "SHA256SUMS").read_bytes()).hexdigest()
    files = sorted((root / "extended").iterdir(), key=lambda p: p.name)
    lines = "".join(f"{REL}/{p.name}\0{hashlib.sha256(p.read_bytes()).hexdigest()}\n" for p in files)
    digest = hashlib.sha256(lines.encode("utf-8")).hexdigest()

    def update(d: dict) -> None:
        d["files"].update(sums)
        d["sha256"] = digest
    edit_json("ref-E.json", update)(root)


def refreshed(defect: Callable[[Path], None]) -> Callable[[Path], None]:
    def apply(root: Path) -> None:
        defect(root)
        refresh_sums(root)
    return apply


def last_digit(data: dict) -> None:
    """Changes the last stored digit of the first value of the Sod entry."""
    entry = next(e for e in data["entries"] if e["id"] == "hyperbolic-sod")
    key = next(iter(entry["values"]))
    mantissa, exp = entry["values"][key].split("e")
    digit = "1" if mantissa[-1] != "1" else "2"
    entry["values"][key] = mantissa[:-1] + digit + "e" + exp


def add_file(name: str) -> Callable[[Path], None]:
    def apply(root: Path) -> None:
        (root / "extended" / name).write_text("extra\n", encoding="utf-8")
    return apply


def crlf(root: Path) -> None:
    """Rewrites expected.json with CRLF line ends (same text, other bytes)."""
    path = root / "extended" / "expected.json"
    path.write_bytes(path.read_bytes().replace(b"\n", b"\r\n"))


def one_as_true(data: dict) -> None:
    """Replaces a binary64 value 1.0 of the interface by JSON true (equal in Python)."""
    for entry in data["entries"].values():
        for key, value in entry["binary64"].items():
            if value == 1.0:
                entry["binary64"][key] = True
                return
    raise AssertionError("no binary64 value 1.0 in the interface")


# (name, defect, regenerate, checks that must fail)
CASES: list[tuple[str, Callable[[Path], None], bool, list[str]]] = [
    ("Prothero-Robinson: transient doubled (initial condition)",
     replace("return sin(s) + (lam * s).exp()", "return sin(s) + 2 * (lam * s).exp()"), True,
     ["cross-check:stiff-prothero-robinson"]),
    ("Prothero-Robinson: wrong transient exponent",
     replace("return sin(s) + (lam * s).exp()", "return sin(s) + (2 * lam * s).exp()"), True,
     ["cross-check:stiff-prothero-robinson"]),
    ("stiff system: wrong sign of the fast mode",
     replace("2 * e1 - e2, m[0][0]", "2 * e1 + e2, m[0][0]"), True,
     ["cross-check:stiff-linear-system"]),
    ("harmonic oscillator: wrong sign of the velocity",
     replace("= -w * s, m[1][0]", "= w * s, m[1][0]"), True,
     ["cross-check:oscillatory-harmonic"]),
    ("pendulum: wrong series coefficient of K",
     replace("coef *= D(2 * n - 1) / (2 * n)", "coef *= D(2 * n + 1) / (2 * n + 2)"), True,
     ["cross-check:oscillatory-pendulum"]),
    ("geometric Brownian motion: wrong Euler second moment",
     replace("((1 + mu * h) ** 2 + sig * sig * h) ** n",
             "((1 + mu * h) ** 2 + sig * sig * h * h) ** n"), True,
     ["cross-check:stochastic-gbm"]),
    ("Ornstein-Uhlenbeck: variance without the factor 2",
     replace("(1 - (-2 * th * t).exp()) / (2 * th)", "(1 - (-2 * th * t).exp()) / th"), True,
     ["cross-check:stochastic-ou"]),
    ("2D manufactured source: mixed term halved",
     replace("- 2 * p * p * cx * cy", "- p * p * cx * cy"), True,
     ["cross-check:elliptic-manufactured-2d"]),
    ("3D manufactured source: wrong eigenvalue",
     replace("14 * p * p * u(x, y, z)", "13 * p * p * u(x, y, z)"), True,
     ["cross-check:elliptic-manufactured-3d"]),
    ("torsion: wrong coefficient decay",
     replace("4 / (p ** 3 * n ** 3)", "4 / (p ** 3 * n ** 2)"), True,
     ["cross-check:elliptic-torsion"]),
    ("heat: wrong sign of the reflected images",
     replace("mass(D(2 * m), D(2 * m + 1)) - mass(", "mass(D(2 * m), D(2 * m + 1)) + mass("), True,
     ["cross-check:parabolic-heat"]),
    ("Burgers: wrong Bessel argument",
     replace("bessel_j(n, n * t) / (n * t)", "bessel_j(n, t) / (n * t)"), True,
     ["cross-check:hyperbolic-burgers"]),
    ("Sod: wrong shock constant in Toro's function",
     replace("a, b = 2 / ((g + 1) * rk)", "a, b = 2 / ((g - 1) * rk)"), True,
     ["cross-check:hyperbolic-sod", "published:hyperbolic-sod:p*"]),
    ("slab: wrong sign of the logarithm in E_n",
     replace("(psi - x.ln())", "(psi + x.ln())"), True,
     ["cross-check:radiation-slab"]),
    ("H function: wrong closed-form prefactor",
     replace("(-(mu / pi()) * integral).exp()", "(-(mu / (2 * pi())) * integral).exp()"), True,
     ["cross-check:radiation-h-function", "published:radiation-h-function:H(1),c=1"]),
    ("Milne: wrong constant term",
     replace("value = 6 / (p * p) +", "value = 5 / (p * p) +"), True,
     ["cross-check:radiation-milne", "published:radiation-milne:q(inf)"]),
    ("BGK: relaxation toward the initial moments",
     replace("= e * m0 + (1 - e) * mm", "= e * m0 + (1 - e) * m0"), True,
     ["cross-check:gas-bgk-relaxation"]),
    ("Landau: wrong branch of the dispersion function (Newton refuses)",
     replace("(1 + erf_complex(I * zeta))", "(1 - erf_complex(I * zeta))"), True,
     ["refused:Landau root"]),
    ("Landau: prefactor sqrt(1.0001 pi) in the series Z",
     replace("w = (-(zeta * zeta)).exp() * (1 + erf_complex(I * zeta))\n    return I * pi().sqrt() * w",
             "w = (-(zeta * zeta)).exp() * (1 + erf_complex(I * zeta))\n"
             '    return I * (pi() * D("1.0001")).sqrt() * w'), True,
     ["cross-check:plasma-landau"]),
    ("Landau: trapezoid step ten times too coarse",
     replace("h = z.im / 40", "h = z.im / 4"), True,
     ["cross-check:plasma-landau"]),
    ("two-stream: wrong constant in the closed form",
     replace('w2 = k2 + D("0.5") -', 'w2 = k2 + D("0.4") -'), True,
     ["cross-check:plasma-two-stream"]),
    ("torsion: constant added (boundary condition)",
     replace("return u_value", 'return u_value + D("0.01")'), True,
     ["cross-check:elliptic-torsion"]),
    ("torsion: symmetric harmonic term added (review 3 counterexample)",
     replace("return u_value",
             'return u_value + D("1e-4") * (4 * x - 2) * (4 * y - 2) * (3 * (4 * x - 2) ** 4'
             ' - 10 * (4 * x - 2) ** 2 * (4 * y - 2) ** 2 + 3 * (4 * y - 2) ** 4 - 11)'), True,
     ["cross-check:elliptic-torsion"]),
    ("torsion: solution doubled (source normalisation)",
     replace("return u_value", "return 2 * u_value"), True,
     ["cross-check:elliptic-torsion"]),
    ("Sod: left star density exponent perturbed by 1e-10",
     replace('"rho*L": rl * (p / pl) ** (1 / g)', '"rho*L": rl * (p / pl) ** (1 / g + D("1e-10"))'),
     True, ["cross-check:hyperbolic-sod"]),
    ("Sod: fan pressure exponent perturbed by 1e-10",
     replace("pl * base ** (2 * g / (g - 1)))", 'pl * base ** (2 * g / (g - 1) + D("1e-10")))'),
     True, ["cross-check:hyperbolic-sod"]),
    ("Landau: Newton stopped early",
     replace("eps = D(10) ** (-(prec() - 15))", 'eps = D("1e-3")'), True,
     ["cross-check:plasma-landau"]),
    ("BGK: exported density doubled",
     replace("value = f(t, v)", "value = 2 * f(t, v)"), True,
     ["cross-check:gas-bgk-relaxation"]),
    ("harmonic oscillator: frequency 99",
     replace('"oscillatory-harmonic": {"omega": "100"', '"oscillatory-harmonic": {"omega": "99"'),
     True, ["inventory"]),
    ("heat: accuracy 1e-10",
     replace('"function": parabolic_heat,\n        "rtol": "1e-45", "accuracy": "1e-29"',
             '"function": parabolic_heat,\n        "rtol": "1e-45", "accuracy": "1e-10"'), True,
     ["inventory"]),
    ("heat: 2D and 3D results dropped",
     replace('"product_dimensions": [2, 3]', '"product_dimensions": []'), True,
     ["inventory"]),
    ("pi: wrong Machin term (shared primitive)",
     replace("4 * atan_inv(239)", "4 * atan_inv(240)"), True,
     ["primitives"]),
    ("Bessel J: one series term too few (primitive)",
     replace("while abs(term) > eps * abs(total) or k <= x:", "while k < 3:"), True,
     ["primitives"]),
    ("tolerance looser than the stated accuracy",
     replace('"function": stiff_linear,\n        "rtol": "1e-45"',
             '"function": stiff_linear,\n        "rtol": "1e-20"'), True,
     ["cross-check:stiff-linear-system"]),
    ("stated accuracy finer than the stored digits",
     replace('"function": stiff_linear,\n        "rtol": "1e-45", "accuracy": "1e-29"',
             '"function": stiff_linear,\n        "rtol": "1e-45", "accuracy": "1e-31"'), True,
     ["cross-check:stiff-linear-system"]),
    ("wrong published figure",
     replace('("p*", "0.30313")', '("p*", "0.30314")'), True,
     ["published:hyperbolic-sod:p*"]),
    ("truncated figure one unit off",
     replace('(("omega_r,k=0.5", "1.4156"),', '(("omega_r,k=0.5", "1.4157"),'), True,
     ["published:plasma-landau:omega_r,k=0.5"]),
    ("a problem class dropped (stiff entries relabelled)",
     replace('"class": "stiff ODE"', '"class": "ODE"', count=2), True,
     ["classes"]),
    ("no three-dimensional entry",
     both(replace('"class": "elliptic", "dimension": 3', '"class": "elliptic", "dimension": 2'),
          replace('"class": "parabolic", "dimension": 3', '"class": "parabolic", "dimension": 1')),
     True, ["dimensions"]),
    ("tampered stored value, checksums refreshed",
     refreshed(edit_json("expected.json", last_digit)), False, ["expected"]),
    ("stale checksum", edit_json("expected.json", last_digit), False,
     ["expected", "sha256sums"]),
    ("expected.json with CRLF line ends, checksums refreshed", refreshed(crlf), False,
     ["expected"]),
    ("unterminated conflicting SHA256SUMS record, interface refreshed", conflicting_record,
     False, ["sha256sums"]),
    ("extra file", add_file("notes.txt"), False, ["directory"]),
    ("extra regular file named __pycache__", add_file("__pycache__"), False, ["directory"]),
    ("interface digest replaced by zeros",
     edit_json("ref-E.json", lambda d: d.update(sha256="0" * 64)), False, ["interface"]),
    ("interface binary64 1.0 as true", edit_json("ref-E.json", one_as_true), False,
     ["interface"]),
    ("wrong interface field",
     edit_json("ref-E.json", lambda d: d.update(independent_of="IMCE")), False, ["interface"]),
]


def run(root: Path, *args: str) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, "-I", "-B", str(root / "extended" / SCRIPT), *args],
                          capture_output=True, text=True, timeout=1800)


def failed_checks(root: Path) -> tuple[int, list[str]]:
    proc = run(root, "--interface", str(root / "ref-E.json"))
    try:
        report = json.loads(proc.stdout)
    except ValueError:
        return proc.returncode, [f"unparsable output: {proc.stderr.strip()[-200:]}"]
    return proc.returncode, report["failed"]


def trial(defect: Callable[[Path], None] | None, regenerate: bool) -> tuple[int, list[str]]:
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        shutil.copytree(HERE, root / "extended", ignore=shutil.ignore_patterns("__pycache__"))
        shutil.copy(INTERFACE, root / "ref-E.json")
        if defect is not None:
            defect(root)
        if regenerate:
            proc = run(root, "--write")
            if proc.returncode != 0:
                return -1, [f"regeneration failed: {proc.stderr.strip()[-200:]}"]
        return failed_checks(root)


def main() -> int:
    """Runs the unmodified copy and every mutation (in parallel processes);
    prints a JSON report."""
    with ThreadPoolExecutor(max_workers=4) as pool:
        unmodified = pool.submit(trial, None, False)
        mutated = [pool.submit(trial, defect, regenerate) for _, defect, regenerate, _ in CASES]
        code, failed = unmodified.result()
        results = [{"case": "unmodified", "pass": code == 0 and not failed, "failed": failed}]
        for (name, _, _, must), future in zip(CASES, mutated):
            code, failed = future.result()
            refusals = [m.removeprefix("refused:") for m in must if m.startswith("refused:")]
            if refusals:  # the generator must refuse with exactly this non-convergence
                ok = code == -1 and all(any(f"{r}: the iteration did not converge" in f
                                            for f in failed) for r in refusals)
                missing = [] if ok else must
            else:
                missing = [m for m in must if m not in failed]
                ok = code == 1 and not missing
            results.append({"case": name, "pass": ok, "failed": failed, "missing": missing})
    bad = [r["case"] for r in results if not r["pass"]]
    print(json.dumps({"script": "benchmarks/references/extended/mutation_test.py",
                      "cases": results, "failed": bad, "verdict": "fail" if bad else "pass"},
                     indent=1))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
