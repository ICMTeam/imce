SUBJECT: 69eb92e24216f745b201855c506d7329e666106d5b0dde0ea11948c3c704f35f

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Assessment |
|---|---|---|
| Previous history correction | Fixed | The recorded history remains correct. The review-6 report matches its recorded SHA-256. |
| F1 — Incomplete refusal checks | Fixed | Both refusal tests now check preservation immediately after each call. |
| F2 — UniformMesh operation sequence | Fixed | The original functions and internal namespace are restored. The header diff against `origin/main` contains 606 additions and zero deletions. |
| Header bit-identity promise | Fixed | The stronger promise has been removed. |
| Graded-axis NaN handling | Open | `std::fmax` can still discard an isolated NaN. Non-blocking. |
| Missing GridAxis dependency | Open | The context still omits `CTX-K-MESH-GRID`. Non-blocking pending evidence replacement. |
| F3 — Gradient lookup regression coverage | Fixed | The probe now exercises gradient recovery at a non-centre point, checking the result, source evaluation and all seven counters. |
| F4 — Overstated qualification claim | New | Several internal GridAxis calls remain unqualified despite the revised claim. |

## Blocking finding

### F4 — The internal-call qualification claim is false as stated

`research/claims/CLM-SPACE-ELLIPTIC-ORDERS.yaml:78–80`  
`kernels/space/include/imce/kernels/space/elliptic.h:46–49,320–322,554–559,612–632,660–664,748`

The revised claim states that the GridAxis overloads' internal steps are called qualified. The header explicitly says every internal call is qualified.

The implementation still contains these unqualified calls within `internal_kernels_space_elliptic_axis`.

| Lines | Calls |
|---|---|
| 554–559 | `CheckVector`, `Overlap` |
| 612–632 | `MakeRule`, `CheckSolveVectors`, `SolveTridiagonal` |
| 660–664 | `MakeRule`, `CheckVector` |
| 748 | `CheckVector` |

**Failing scenario.** The existing successful `SolveOn(Graded(4), adl_probe::One{}, adl_probe::One{})` case executes unqualified `MakeRule`, `CheckSolveVectors` and `SolveTridiagonal`. The probe passes because these calls do not receive the callable as an argument. Consequently, its namespace does not participate in their argument-dependent lookup.

The callable-specific protection works. The broader assertion about every internal call does not hold.

**Fix.** Either qualify the remaining internal helper calls or narrow the claim and header comments to the internal calls involving caller-supplied callables. The latter matches the existing regression's coverage.

## Non-blocking observations

- `kernels/space/tests/elliptic_axis_test.cc:273–278` still permits an isolated NaN to disappear from the maximum-error calculation. Check each node value for finiteness.
- `research/contexts/CTX-K-SPACE-ELLIPTIC.yaml:7–10` still needs the GridAxis prerequisite when the evidence bindings are updated.
- `kernels/space/include/imce/kernels/space/elliptic.h:567,577` retains documentation describing two supported mesh types for an internal template now constrained exclusively to `GridAxis`.

## Remaining review

The brief's subject matches the requested digest at HEAD `5d2262906a1c`. The incremental node-specific implementation commit stays within its declared outputs and claim record. The other implementation commits in the range concern separately identified nodes.

The original B-reference and manufactured-solution numerical tests remain unchanged. The new refusal and gradient checks strengthen coverage. I found no additional layer or engine-invariant violation.

The space test targets do not explicitly set `-ffp-contract=off`. The revised migration claim makes no cross-implementation bit-identity assertion requiring that flag.

The deferred CPU and device evidence replacement is excluded from this verdict as requested. No build, configuration or test execution was performed.

VERDICT: return
