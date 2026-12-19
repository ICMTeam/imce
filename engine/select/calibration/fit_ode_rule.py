# SPDX-License-Identifier: Apache-2.0
"""Fits the error rule of engine.select for the relaxation ODE and freezes it
with the work weights.

Uses only the Python standard library and no IMCE code. It reads the
step-doubling estimates of the *calibration* split of benchmark A
(``benchmarks/references/A/expected.json``, cases whose ``split`` is
``calibration``) and never a case of the test split, and writes:

* ``engine/select/calibration/ode_rule.json``: the frozen rule, its work
  weights and the source of each;
* ``engine/select/src/ode_rule.inc``: the same numbers as C++ initialisers
  (hexadecimal floating literals, so the compiled table equals the JSON
  bit for bit) for ``engine/select/src/select.cc``.

The rule predicts the step-doubling estimate of the finer of the solutions
with N and 2N uniform steps on the interval of benchmark A:

    eta(N) = s * A(eps) * F(regime(r)) * (L / (2 N))^p

with s the safety factor of the method card's estimator, p the order,
r = (L / N) / eps the coarse step over the scale and the regimes of
benchmark A (non-stiff r < 1/4, near one 1/4 <= r <= 4, stiff r > 4).
A(eps) is, at each calibrated eps, the largest estimate * N_fine^p over the
calibration cases in the non-stiff regime (explicit methods: stable cases
only), and between calibrated scales the linear interpolation of log A in
log eps; F(regime) is the largest ratio estimate * N_fine^p / A(eps) over
the calibration cases (stable ones) in that regime, so F(non-stiff) = 1;
a regime with no such case has no factor and no prediction.

Usage::

    python3 -I -B fit_ode_rule.py            # write both files
    python3 -I -B fit_ode_rule.py --check    # exit 0 only if both match

The weights and the rule were frozen before any selection trial on the test
split (CTX-E-SELECT-ODE, acceptance A1); the weights are not fitted.
"""

import argparse
import hashlib
import json
import math
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
EXPECTED = "benchmarks/references/A/expected.json"
CASES = "benchmarks/references/A/cases.json"
RULE = "engine/select/calibration/ode_rule.json"
TABLE = "engine/select/src/ode_rule.inc"

# The methods of benchmark A and the ids of their method cards
# (catalog/methods/ode), in the order of the table.
METHODS = [
    ("forward_euler", "ode.forward_euler"),
    ("backward_euler", "ode.backward_euler"),
    ("heun_euler_21", "ode.heun_euler_21"),
]
QOIS = ["endpoint", "sampled_max"]
REGIMES = ["non_stiff", "near_one", "stiff"]

# Frozen before any trial (A1). Not fitted: chosen from what one unit of
# each count costs for the scalar relaxation model.
WEIGHTS = {
    "rhs_evaluations": 1,
    "jacobian_evaluations": 1,
    "linear_solves": 1,
}
WEIGHTS_SOURCE = (
    "Fixed in advance on 2026-12-19 (CTX-E-SELECT-ODE), before any "
    "selection trial, and not fitted: for the scalar relaxation model a "
    "right-hand side, a Jacobian and a 1x1 linear solve are each one "
    "closed-form evaluation of comparable cost, so each raw count weighs 1 "
    "(docs/mathematics/error-and-cost.md section 5: non-negative weights "
    "fixed in advance; the raw counts are kept)."
)
NEWTON_ITERATIONS_PER_SOLVE = 1
NEWTON_SOURCE = (
    "The stage equation of backward Euler for the relaxation model is "
    "linear in u, so one Newton iteration solves it; a nonlinear solve "
    "then takes one right-hand side for its initial residual (the card's "
    "count), and one right-hand side, one Jacobian and one linear solve "
    "per iteration (CLM-ODE-SOLVE: k iterations take N + k right-hand "
    "sides and k Jacobians)."
)
# The candidate numbers of steps: N = base * 2^k, k = 0..k_max, so that N
# and 2N are both in the step ladder of benchmark A (cases.json).
LADDER = {"base": 10, "k_max": 13}
DOMAIN = {
    "start": 0,
    "end": 1,
    "initial_value": 2,
    "observation_set": (
        "the observation set of benchmark A for sampled_max "
        "(cases.json observation_set)"
    ),
}
REGIME_BOUNDS = {"non_stiff_below": 0.25, "stiff_above": 4}


def regime(r: float) -> str:
    """The regime of benchmark A of a coarse step over the scale."""
    if r < REGIME_BOUNDS["non_stiff_below"]:
        return "non_stiff"
    if r <= REGIME_BOUNDS["stiff_above"]:
        return "near_one"
    return "stiff"


def fit(expected: dict) -> list:
    """The constants of the rule, from the calibration split only."""
    calibration = [c for c in expected["estimator_cases"]
                   if c["split"] == "calibration"]
    if not calibration or any(c["split"] != "calibration"
                              for c in calibration):
        raise SystemExit("fit: no calibration case")
    constants = []
    for method, card in METHODS:
        for qoi in QOIS:
            cases = [c for c in calibration
                     if c["method"] == method and c["observation"] == qoi
                     and c["explicit_stable"]]
            orders = {c["order"] for c in cases}
            if len(orders) != 1:
                raise SystemExit(f"fit: {method}: orders {orders}")
            order = orders.pop()
            if any(regime(c["r"]) != c["regime"] for c in cases):
                raise SystemExit(f"fit: {method}: regime mismatch")
            scaled = {}
            for c in cases:
                if c["regime"] == "non_stiff":
                    v = c["estimate"] * c["N_fine"] ** order
                    scaled[c["epsilon"]] = max(scaled.get(c["epsilon"], 0.0),
                                               v)
            nodes = sorted(((float(e), v) for e, v in scaled.items()),
                           key=lambda x: x[0])
            if len(nodes) < 2 or any(not (v > 0 and math.isfinite(v))
                                     for _, v in nodes):
                raise SystemExit(f"fit: {method} {qoi}: bad nodes {nodes}")
            factors = {}
            for c in cases:
                ratio = (c["estimate"] * c["N_fine"] ** order
                         / scaled[c["epsilon"]])
                factors[c["regime"]] = max(factors.get(c["regime"], 0.0),
                                           ratio)
            constants.append({
                "card": card,
                "qoi": qoi,
                "order": order,
                "asymptotic": [[e, v] for e, v in nodes],
                "regime_factor": {r: factors.get(r) for r in REGIMES},
                "cases": len(cases),
            })
    return constants


def rule(root: pathlib.Path) -> dict:
    """The frozen rule document."""
    raw = (root / EXPECTED).read_bytes()
    expected = json.loads(raw)
    cases = json.loads((root / CASES).read_bytes())
    ladder = cases["step_ladder"]
    if ladder["base"] != LADDER["base"] or ladder["k_max"] < LADDER["k_max"] + 1:
        raise SystemExit("fit: the ladder is not inside benchmark A's")
    if cases["problem"]["interval"] != [DOMAIN["start"], DOMAIN["end"]] or \
            cases["problem"]["initial_value"] != DOMAIN["initial_value"]:
        raise SystemExit("fit: the domain is not benchmark A's problem")
    constants = fit(expected)
    epsilons = sorted({e for c in constants for e, _ in c["asymptotic"]})
    return {
        "comment": (
            "Frozen error rule and work weights of engine.select for the "
            "relaxation ODE (CTX-E-SELECT-ODE). Generated by "
            "engine/select/calibration/fit_ode_rule.py; edit the script, "
            "never this file."
        ),
        "weights": dict(WEIGHTS, source=WEIGHTS_SOURCE),
        "newton_iterations_per_solve": NEWTON_ITERATIONS_PER_SOLVE,
        "newton_source": NEWTON_SOURCE,
        "ladder": LADDER,
        "domain": dict(DOMAIN, epsilon_min=epsilons[0],
                       epsilon_max=epsilons[-1]),
        "regimes": REGIME_BOUNDS,
        "calibration": {
            "source": EXPECTED,
            "sha256": hashlib.sha256(raw).hexdigest(),
            "split": "calibration",
            "rule": (
                "A(eps): largest estimate * N_fine^p over the calibration "
                "cases in the non-stiff regime (explicit: stable only); "
                "F(regime): largest estimate * N_fine^p / A(eps) over the "
                "stable calibration cases of the regime; log-log linear "
                "interpolation of A between calibrated eps; none outside"
            ),
        },
        "constants": constants,
    }


def hexfloat(value: float) -> str:
    """A C++ hexadecimal floating literal equal to value."""
    return float(value).hex()


def table(document: dict) -> str:
    """The C++ initialisers of the rule."""
    lines = [
        "// SPDX-License-Identifier: Apache-2.0",
        "// Generated by engine/select/calibration/fit_ode_rule.py from the",
        "// calibration split of benchmark A; equal bit for bit to",
        "// engine/select/calibration/ode_rule.json. Do not edit.",
        "// clang-format off",
    ]
    w = document["weights"]
    lines.append(
        f"#define IMCE_SELECT_ODE_WEIGHTS {hexfloat(w['rhs_evaluations'])}, "
        f"{hexfloat(w['jacobian_evaluations'])}, "
        f"{hexfloat(w['linear_solves'])}")
    lines.append("#define IMCE_SELECT_ODE_WEIGHTS_SOURCE "
                 + json.dumps(w["source"], ensure_ascii=True))
    lines.append(
        "#define IMCE_SELECT_ODE_NEWTON_ITERATIONS "
        f"{document['newton_iterations_per_solve']}")
    lines.append(
        f"#define IMCE_SELECT_ODE_LADDER {document['ladder']['base']}, "
        f"{document['ladder']['k_max']}")
    d = document["domain"]
    lines.append(
        f"#define IMCE_SELECT_ODE_DOMAIN {hexfloat(d['start'])}, "
        f"{hexfloat(d['end'])}, {hexfloat(d['initial_value'])}")
    lines.append("#define IMCE_SELECT_ODE_CONSTANTS \\")
    entries = []
    for c in document["constants"]:
        qoi = "kEndpoint" if c["qoi"] == "endpoint" else "kSampledMax"
        nodes = ", ".join(f"{{{{{hexfloat(e)}, {hexfloat(v)}}}}}"
                          for e, v in c["asymptotic"])
        factors = ", ".join(
            "kNoFactor" if c["regime_factor"][r] is None
            else hexfloat(c["regime_factor"][r]) for r in REGIMES)
        entries.append(
            f"  {{\"{c['card']}\", SelectQoi::{qoi}, {c['order']}, "
            f"{len(c['asymptotic'])}, {{{{{nodes}}}}}, {{{{{factors}}}}}}}")
    lines.append(", \\\n".join(entries))
    lines.append("// clang-format on")
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--check", action="store_true",
                        help="compare with the frozen files; write nothing")
    args = parser.parse_args()
    document = rule(ROOT)
    outputs = {
        RULE: json.dumps(document, indent=2) + "\n",
        TABLE: table(document),
    }
    if args.check:
        bad = [p for p, text in outputs.items()
               if (ROOT / p).read_bytes() != text.encode()]
        for p in bad:
            print(f"differs: {p}")
        print("fit_ode_rule: " + ("FAIL" if bad else "PASS"))
        return 1 if bad else 0
    for p, text in outputs.items():
        (ROOT / p).write_bytes(text.encode())
    return 0


if __name__ == "__main__":
    sys.exit(main())
