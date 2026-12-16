SUBJECT: f7a9b7d5529f0fcfcf4aad788cd35b53acf8e8a0640f3fe4a9d81af77a4e5d20

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `norm.h:241`, `CLM-OBSERVE-NORMS.yaml:21–23` — For one cell with \(h=2^{1023}\) and \(v=2^{-1074}\), `fraction * sum` rounds to zero before `ldexp`. The exact integral is \(2^{-51}\), violating the claimed bound. Normalize the compensated sum with `frexp` before multiplying fractions, combine all exponents, and add this regression.

2. `norm.h:27–29,221–226`, `CLM-OBSERVE-NORMS.yaml:13–15` — The no-scaling guarantee is false. For \(N=4\) and maximum magnitude \(2^{1019}\), \(4N\max|v_i|=2^{1023}\) fits, yet the formula gives \(k=1\). State the actual conservative scaling condition and its possible loss of small residuals, or implement the promised threshold.

3. `CLM-OBSERVE-INTERPOLATION.yaml:19–21`, `sample_test.cc:181–185` — Linear trials generate \(a+bt\), whose magnitude can exceed \(2^e\). Attribute the magnitude restriction to the generated coefficients and the non-linear trials.

**Non-blocking**

- `sample_test.cc:235–238` — Compute the subnormal reference and subtraction in `long double`. The current comparison rounds away the halfway error and would pass with the old bound.
- `norm_test.cc:164` — Use `VectorBound(2)` for the remaining inline tolerance.

The full-column scan, narrowed overflow contract, file-specific namespaces and portable exact-sum digits are sound. The generated digit accumulations stay below \(2^{61}\) before carries, with ample signed-integer headroom. A1 has independent references. No scope or layer violation found. Read-only review, with configuration evidence pending.

VERDICT: return
