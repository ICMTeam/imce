SUBJECT: 91476a9a141fa243ef976064d6b3a9959723fbf606bb4273943c626a0f6ee25b

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| Review 18 F1 — Device test is weaker than its stated claim | Fixed in `72904ba` |
| F2 — Revised parallel claim no longer establishes A1’s GPU requirement | Open — blocking |

## F2 — GPU scope differs from acceptance

`research/contexts/CTX-F-RUNTIME.yaml:19` requires the same ParallelFor/Reduce tests to pass on CPU and on the RTX 3060.

`research/claims/CLM-RUNTIME-PARALLEL.yaml:16-21` now accepts whichever GPU the device records name. The runner selects an idle GPU, and `foundation/runtime/tests/device_test.cc:27-31` checks NVIDIA, compute capability 8.6 and positive memory.

**Failing scenario.** Both CUDA configurations pass on an RTX A6000. The proposed records establish the revised claim, but neither establishes that the tests passed on an RTX 3060. The historical RTX 3060 results are stale against the revised specification.

**Fix.** Reconcile A1 with the approved recorded-GPU scope, as CTX-EXEC-MODEL already does, or retain the RTX 3060 requirement in the parallel claim and supply corresponding fresh device evidence.

## Non-blocking observations

- The revised CUDA presets, sm_86 architecture, CUDA 12.9.86 and g++-14 host compiler agree with the committed configuration and toolchain pins.
- The toolkit/device split matches the described commands and runtime GPU test registrations.
- The revised interface wording is consistent with the build configuration. The runtime implementation and tests are unchanged in the requested diff. No new layer or engine-invariant violation was found.
- Replacement results and citations remain pending as explicitly scheduled. Their absence is not a separate finding in this wording review.

Reviewed the committed changes, brief, tests and records without building or running ctest.

VERDICT: return
