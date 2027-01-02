SUBJECT: 14c9a4c7387a7bad2afbb5282229f226755f329e64e7d38a7b559e468c2ef567

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

### Findings ledger

| Previous finding | State |
|---|---|
| Previous evidence uncommitted and GCC integration pending | Fixed. IMCE-GCC-22 explicitly tests `cmake` and records 615/615 passing tests. |
| Incorrect SSL failure attribution | Withdrawn. Historical failures remain preserved, and the controlled TLS rejection has separate evidence. |
| CUDA-11 log and record name different commits | Open, non-blocking. Neither claim cites CUDA-11. |
| F1 — Unconditional dependency inventory | Fixed. The claim retains its explicit exclusion of system-discovered libraries. |
| F2 — CUDA consumer expects the wrong host compiler version | Fixed. CUDA-20 confirms NVIDIA 12.9.86 with GNU 14.3.0 as host compiler and the expected major version of 14. |
| F3 — Unsupported HTTP methods escape unexpected-request detection | Fixed. All three stand-alone records confirm rejection of POST and BREW. |
| Loopback test repeatability | Fixed. The previously reviewed cleanup remains intact. |
| Shutdown coverage | Fixed. The independent connection check remains intact and the recorded status controls pass. |
| Host connectivity wording | Fixed in the claim. The broader comments remain a non-blocking observation. |
| Fresh host, toolkit and workflow evidence | Fixed. All requested rounds are recorded and cited by the relevant claims. |
| Unrecorded GCC trial | Fixed. GCC-19 records the complete 7/7 round. |
| Unpinned intermediate review | Fixed. REVIEW-12 pins `review-1100d2a.md`, whose SHA-256 matches. |
| Harness and CMake connectivity comments | Open, non-blocking. The comments remain unchanged. |
| Malformed-request control | Open, non-blocking. The claim continues to describe the covered GET and unsupported-method cases. |

### New findings

No new blocking defects found.

### Incremental review

The generated brief matches the requested HEAD and review subject. I reviewed `git diff 8b85c50..21608d5983be`, the intervening commit messages, the claim records, the failure and successor records, the available raw logs and the relevant implementation and tests.

The twelve changed files are confined to CTX-DEPS research records. Neither acceptance item, claim statement, implementation nor test changed. The FETCH status changed from `proposed` to `verified`, with sealing still outstanding.

### Retirement audit

The committed lists contain **13 retirements for ADR and 17 for FETCH**. The first 13 are identical. The four additional integration failures support FETCH alone, so their absence from ADR is correct.

I checked every retirement against its recorded commands, verdicts, evidence type, supported claims, chronology and scoped tested paths. All quoted failure and successor commands match their records.

| Failed records | Successor | Assessment |
|---|---|---|
| CLANG-2, -4, -6, -10, -11, -14, -15, -16 | CLANG-20 | Covered. Same Clang 21 stand-alone configuration, clean cache, original six tests and the added loopback test. |
| GCC-6, -7, -10, -13 | GCC-19 | Covered. Same GCC 15 stand-alone configuration and corresponding seven-test coverage. |
| CUDA-10 | CUDA-20 | Covered. CUDA compilation and all four original tests retained, with the additional loopback check and amended toolchain. |
| IMCE-GCC-19 | IMCE-GCC-22 | Covered. Full GCC 15 `cpu-debug` round, including the formerly failing capabilities manifest check. |
| IMCE-CLANG-19, -20, -21 | IMCE-CLANG-23 | Covered. Full Clang 21 `cpu-debug` round, including the capabilities manifest, factor build and tests, and tidy check. |

The historical stand-alone logs recovered from Git match their recorded digests. They show SSL connection failures during initial downloads or the cache test's download probe. The successors exercise the download, digest rejection, certificate rejection and offline-cache behavior through the documented loopback route. The claim expressly limits what this establishes about GitHub downloads.

For CUDA-10, the historical consumer contains no kernel launch or CUDA API call, and the historical project registers no GPU-labelled test. CUDA-20 retains nvcc compilation, `sm_86`, the compatibility header and the host-side execution checks. Toolkit mode adequately covers this failure.

The earlier Clang integration failures also named `cmake`. That parent directory lies outside the declared DEPS outputs and FETCH inputs. IMCE-CLANG-23 covers the relevant paths individually, while IMCE-GCC-22 supplies the separate aggregate integration evidence required by `docs/OS.md`.

### Claim and acceptance coverage

**A1 — Dependency agreement**

ADR 0003 and `docs/dependencies.json` agree on both engine libraries, versions, licences and consumers. The stand-alone logs confirm the unaltered manifest is accepted and all 13 mutants are rejected. The independent expectations and alternatives checks remain intact.

**A2 — Pinned versions and offline caching**

| Cited evidence | Verified result |
|---|---|
| GCC-19 | 7/7 passed |
| CLANG-20 | 7/7 passed |
| CUDA-20 | 5/5 passed, toolkit only |
| IMCE-GCC-22 | 615/615 passed, aggregate `cmake` included |
| IMCE-CLANG-23 | 615/615 passed |
| CI-1 | All four CPU jobs downloaded both pinned URLs and subsequently reported both cached archives with the manifest SHA-256 values. |

I checked the available raw outputs against the new records’ SHA-256 values and sizes. They match.

The CI log identifies checkout `c77b384`. CI-1 records `9e05f33` and explicitly identifies the dispatched checkout in its command. The intervening commits change only evidence and run-log bookkeeping. The tested implementation, workflow and claim specifications are unchanged.

FETCH cites CI-1 directly. ADR makes no workflow-download claim and requires no CI-1 citation. Neither claim depends on the uncited IMCE-GCC-21 result for its stated acceptance coverage.

No test was weakened. The layer rules and engine invariants remain intact.

### Non-blocking observations

- `research/claims/CLM-DEPS-FETCH.yaml:396,410–411,424–425,438–439` refers to an earlier `-R` repetition. None of those four failed commands contains `-R`. Remove the inherited parenthetical. The complete successor rounds still cover the failed checks.
- `research/claims/CLM-DEPS-ADR.yaml:232` and `research/claims/CLM-DEPS-FETCH.yaml:257` attribute the precise CUDA 12.9/GCC 14 combination to the December 28 decision. ADR 0002 distinguishes the lead's CUDA 12 decision from the specific toolchain selection in its January 1 amendment. The selected toolchain itself is correct.
- The remote host's GitHub connectivity limitation is contextual. The newly cited passing runs exercise loopback or offline operation on that host. They do not independently establish its inability to reach GitHub.
- The brief correctly reports stale seals and the outstanding current-subject review. REVIEW-13 also lacks the individually named `cmake/cuda` and `cmake/toolchain.json` paths. Record the current review with those paths and the node outputs before resealing.

No project build, ctest invocation or test harness was run during this review.

VERDICT: accept
