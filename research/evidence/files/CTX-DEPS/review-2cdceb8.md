SUBJECT: 9e42133a7281fc5d1cca53eafc3fd6b369b4f5e3acfb7b347fd69812742596b3

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

### Findings ledger

| Finding | State |
|---|---|
| Previous evidence uncommitted and GCC integration pending | Fixed. The evidence is committed, including GCC's 349-test pass. |
| Incorrect SSL failure attribution | Withdrawn. The committed records preserve the actual failures, and the integration commit makes no incorrect attribution. |
| CUDA-11 log and record name different commits | Open, non-blocking. The intervening changes affect only CTX-PORTMAP. |
| New finding F1 — unconditional dependency inventory | Open, blocking. |

### F1 — CLM-DEPS-FETCH excludes an existing dependency

`research/claims/CLM-DEPS-FETCH.yaml:27-29` states that the layers consume only GoogleTest and nlohmann_json.

**Failing scenario.** `foundation/runtime/exec2/CMakeLists.txt:39-44` discovers OpenMP and links `OpenMP::OpenMP_CXX` publicly into `imce_foundation` when `IMCE_WITH_OPENMP=ON`. This configuration has already passed a recorded GCC build (`research/evidence/EVD-EXEC2-OPENMP-2.yaml:5-11`).

ADR 0016 explicitly identifies OpenMP as a provider and requires its dependency record (`docs/decisions/0016-numerical-providers.md:59,80-84`). The outstanding inventory decision is acknowledged in `research/runs/CTX-F-EXEC-2.jsonl:2`.

The default `cpu-debug` configuration disables OpenMP, but the claim's layer inventory is unqualified. Passing both default presets cannot establish that broader statement.

**Fix.** Scope the inventory statement explicitly to the recorded default `cpu-debug` configurations or to libraries fetched through `imce_dependency()`. Record fresh evidence against the revised claim specification. Resolve the OpenMP manifest entry through the existing ADR 0016 follow-up.

### Remaining review

A1 retains its acceptance coverage. ADR 0003, the dependency manifest, implementation and standalone tests are unchanged. Expected versions remain independently read from the manifest.

A2 retains its pinned-version and offline-cache coverage. The new scalar, banded and execution modules obtain GoogleTest through `imce_dependency(GoogleTest)`. `foundation.io` continues to obtain nlohmann_json privately through the same mechanism.

The preset definitions and module discovery implementation are unchanged across the reviewed range. The tidy-job changes control concurrency without changing dependency selection. No dependency test was weakened. The current CTX-DEPS branch commit changes only its lifecycle and run records.

### Non-blocking observations

- The standalone GCC, Clang and CUDA records have matching source hashes and report six, six and four passing tests respectively.
- Both fresh integration results remain uncommitted at the reviewed HEAD. The available GCC log is incomplete. Neither current integration pass is established by the committed records yet.

VERDICT: return
