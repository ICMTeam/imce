SUBJECT: 9575084b92871f957f2a129ed75e2fc26e2d4aa6c14079e48d4d9ed9c86e5af1

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `kernels/space/include/imce/kernels/space/elliptic.h:503-505` — Recovery can lose the exact right boundary value. With one cell, \(a=1\), \(f=0\), and endpoints \(2^{54},1\), evaluation at \(x=1\) returns zero through cancellation. Return the final node directly and add a regression test.

2. `research/claims/CLM-SPACE-ELLIPTIC-ORDERS.yaml:19-23` — The rounding-only interpretation is too strong. For ε = 1/4 and N = 64, the four-point quadrature itself introduces approximately −2.22e−13 in \(C_h-C\). The 1e−10 check cannot establish rounding-only error. State the measured bound and absence of a reliably measurable second-order regime in the claim, interface and test commentary.

3. `kernels/space/tests/elliptic_test.cc:253-260,318-340` — Refusals check only three of seven counters. Incorrectly charging a linear solve would pass. Numerical failures also omit applicable evaluation and unknown counts. Assert all seven counters for each case, including 12 source evaluations for the bad third cell and 8 for the NaN source.

4. `kernels/space/tests/reference_test.cc:216-221` and `elliptic_test.cc:82-84` — `std::fmax` silently discards NaN errors. A successful recovery returning NaN at one observation point can pass. Assert finiteness of every recovered value before aggregation.

5. `kernels/space/include/imce/kernels/space/elliptic.h:33-34` — The claimed exact identity \(q_h'=-f\) fails for approximate quadrature, for example midpoint quadrature with \(f(x)=x^2\). Qualify the identity by quadrature error.

6. `kernels/space/tests/elliptic_test.cc:101,139` and `reference_test.cc:247-259` — Literal tolerances violate binding `CODING_STANDARD.md` §3.11. Replace them throughout with named constants documenting their origins.

**Non-blocking**

Clarify that `work.h:39` counts attempted cell assemblies. Narrow the exhaustive failure-coverage comment at `elliptic_test.cc:8-9`, or add the remaining failure cases.

The conservative balance, manufactured-order approach, independent reference values, digest agreement, output scope and layer dependencies otherwise look sound. This was a read-only code review. No build, configuration or tests were run.

VERDICT: return
