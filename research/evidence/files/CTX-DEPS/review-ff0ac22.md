SUBJECT: b96780381a5738ac54327e115ec0dc9e0d0af0b19efcf8fe4fa3318948f99e0d

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

### Findings ledger

| Previous finding | State |
|---|---|
| Previous evidence uncommitted and GCC integration pending | Fixed. GCC-20 and CLANG-22 record 432/432 passing tests. The intervening CLANG-21 failure remains recorded. |
| Incorrect SSL failure attribution | Withdrawn. The historical failures remain recorded, and the controlled TLS rejection check provides a separate diagnosis. |
| CUDA-11 log and record name different commits | Open, non-blocking. The historical discrepancy remains outside both claims’ cited evidence. |
| F1 — Unconditional dependency inventory | Fixed. The claim explicitly excludes system-discovered libraries from its scope. |
| F2 — CUDA consumer expects the wrong host compiler version | Fixed. CUDA mode uses CMake’s CUDA host compiler identification. CPU mode retains the C++ compiler expectations. Both assertions remain intact. |
| F3 — Unsupported HTTP methods escape unexpected-request detection | Fixed. The shared `send_error` override records error responses, including unsupported methods. The new control independently checks POST and BREW responses and the harness failure. |
| Loopback test repeatability | Fixed. Each case directory is removed before its run. |
| Shutdown coverage | Fixed. The status case independently attempts to connect after the harness exits. |
| Host connectivity wording | Fixed in the claim. It now identifies the inaccessible GitHub release downloads. |
| Fresh host, toolkit and workflow evidence | Open, non-blocking for this review. The proposed claim still requires current results. |

### New findings

No new blocking defects found.

### Incremental review

The generated brief matches the requested HEAD and review subject. I reviewed `git diff 1100d2a..ff0ac2283519`, the commit message, the quoted review and the available intermediate report for `1100d2a`.

**F3 verification**

`cmake/dependencies/tests/loopback_source.py:108-118,174-180` records each error through the common HTTP error handler before delegating to the standard-library implementation. An unstaged GET produces 404. Unsupported methods, including HEAD, POST and BREW, produce 501 through the inherited method dispatcher. The harness returns 1 when the recorded list is nonempty, even if the child succeeded.

The previous counterexample, a successful client consuming a 501 response to `POST /other.tar.gz`, now causes harness failure. Method rejection occurs independently of whether the requested path is staged.

`cmake/dependencies/tests/check_loopback.py:70-80,107-129` checks both 501 responses, the exact recorded request lines and the harness exit status. The existing unstaged GET control retains its 404 assertion and now requires the complete diagnostic. These expectations are independent of the handler’s implementation.

**A1 — Dependency agreement**

ADR 0003, the checked-in dependency manifest, the manifest checker and its 13 mutant cases are unchanged. The two engine libraries retain their versions, licences, consumers and alternatives.

**A2 — Pinned versions and offline caching**

The production dependency module, compiler identification checks, archive verification, offline-cache checks, TLS rejection and digest rejection controls remain unchanged. The revised loopback tests strengthen coverage of error handling and shutdown.

The committed changes are confined to `cmake/dependencies` and the node’s own claim record. No acceptance test was weakened. The layer rules and engine invariants remain intact.

### Non-blocking observations

- The reported GCC 7/7 trial is unrecorded. I have not counted it as passing evidence. The brief identifies stale results and outstanding integration evidence. Current host, CUDA 12.9 toolkit and dispatched workflow records remain necessary before gluing.
- The intermediate report `research/evidence/files/CTX-DEPS/review-1100d2a.md` is untracked and unpinned. The brief correctly identifies it as outstanding bookkeeping.
- The harness docstring and CMake comments still refer to a host without Internet access. Aligning those comments with the narrower connectivity statement in the claim would improve consistency.
- A malformed-request control would extend coverage of the documented 400 response path. The current claim expressly describes the GET and unsupported-method controls, which are covered.

No project build, ctest or test harness was run during this review.

VERDICT: accept
