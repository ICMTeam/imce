SUBJECT: 6051598088a36e02ea07529666fdeb5ed4d741ff0ab5edb370ee05cdd08a97dc

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Assessment |
|---|---|---|
| Review 5 — product lower bound in `norm.h` | Open, non-blocking | Now at lines 256–258. Exact cancellation still requires the qualification “for a nonzero sum.” |
| F1 — Incomplete mesh agreement coverage | New, blocking | The comparison omits meshes explicitly covered by the claim. |
| F2 — Incomplete work accounting comparison | New, blocking | Two of four work counters are unchecked. |
| F3 — Incomplete refusal checks | New, blocking | Some promised messages and refusal behaviours are unchecked. |

## Blocking findings

**F1 — `research/claims/CLM-OBSERVE-NORMS.yaml:54–58`, `kernels/observe/tests/norm_test.cc:515–526`.** The claim promises bitwise agreement on every eligible mesh from the preceding tests. The agreement table omits periodic `[0,1]` with 4, 8 and 64 cells (lines 249–250), and bounded `[0,1]` with 1, 10 and 1000 cells (lines 344–345). The bounded 2-cell refusal fixture is also absent from the agreement table.

A regression confined to periodic four-cell axes would pass every new agreement comparison. Add the missing configurations, retaining both axis constructors, all three norm kinds and the integral comparison, or narrow the claim to the configurations actually tested.

**F2 — `kernels/observe/tests/norm_test.cc:550–562`.** The agreement claim promises identical charged work. Both comparisons check only `values_read` and `calls`. `ObserveWork` also contains `samples` and `failed_calls`.

An axis overload that increments `failed_calls` on a successful periodic four-or-more-cell call would escape these comparisons. Compare all four counters for every successful norm and integral agreement case.

**F3 — `kernels/observe/tests/norm_test.cc:600–616,634–639`, `research/claims/CLM-OBSERVE-NORMS.yaml:58–60`.** The claim explicitly includes each refusal’s message. Device-memory refusals check only the code, overflow checks only the norm overload and omits its message, and the integral’s nonfinite-value test omits the unchanged result and completed-call count.

An integral overload returning an incorrect device-memory diagnostic, accepting overflowing work counts, or overwriting its output on numerical failure could pass these checks. Use the existing message-checking helper for both overloads’ memory and overflow refusals, exercise integral overflow, and verify unchanged output and all work counters on refusals and numerical failures.

## Non-blocking observations

- The new overloads compute the same rounded width as `UniformMesh` and invoke the same reduction implementation. The existing overload bodies and independent numerical references remain unchanged.
- The scale correction in `e0c9a6e` is justified. It preserves the extreme axis endpoint and the bitwise assertions while avoiding an unrepresentable result.
- The new `tensor_grid.h` dependency belongs to `CTX-K-MESH-GRID`, which is absent from the node’s declared inputs. Reconcile that dependency when refreshing the migration records.
- Phase-2 evidence replacement and claim re-pointing remain deferred as instructed.

Read-only incremental review. No configuration, compilation or tests were run.

VERDICT: return
