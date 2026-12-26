SUBJECT: a81266f96683dfd013ec59d69f83eeab6984a466c5c7dbaa54613fe9b2e80c09

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

1. **The stored reference allowance can understate the actual error.** `benchmarks/references/D/reference_d.py:413–418,635–639` accepts stored amplitudes within relative `1e-13`, then checks the allowance against the stored `rel_error` fields without recomputing those errors from the stored amplitudes. For example, change `expected.json:34` from `0.29121008727578207` to `0.2912100872757966` and refresh the checksums and digest. The recomputation comparison passes, but the amplitude's relative error becomes approximately `4.96e-14`, exceeding both the advertised allowance and `2e-15`. This is weaker than CLM-REFD-SCATTERING's allowance claim. Recompute each stored amplitude's error against the fresh high-precision reference, verify the maximum and tolerance, and add this mutation.

2. **The specification checks omit claimed benchmark definitions.** `benchmarks/references/D/reference_d.py:462–470` checks selected fields but ignores `cases.json:15–18,30–32`'s scheme formulas and sampling rules. For example, reversing the sign of the Lax–Wendroff quadratic term in `cases.json` or changing the sweep description to a linear grid passes after refreshing the hashes. The computations still use the original formulas. Both claims say the script establishes that the frozen specification matches its implementation. Check these fields against independently fixed definitions, add mutations for them, or narrow the claims to the fields actually checked.

## Non-blocking observations

- The 361 D2 rows represent 357 distinct binary64 ε values because four named values also occur in the sweep. The specified coverage is present.
- The recorded runs reproduce both D1 errors and establish a maximum D2 evaluator error of `8.0612e-16`. The matrix exponential and closed form agree within `7.24e-74`. All 20 listed mutations triggered their required failures.
- The three evidence records added in `6e1763b` bind the reviewed commit and unchanged subject. Their output hashes and tested inputs agree. The directory digest matches the interface.
- No existing tests were weakened, no out-of-scope edits were found, and the layer and engine invariants are preserved. There were no previous findings.

VERDICT: return
