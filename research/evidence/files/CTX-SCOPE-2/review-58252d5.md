SUBJECT: 74adb0aa7cfca516a302876401d43343eed5eb0ae7e34cb4a3850f2f1899a60a

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1 — Per-capability test coverage | Open | The original BLAS and tridiagonal cases are addressed, but unrelated tests can still satisfy a capability, and the mapping lacks an independent reference. |
| F2 — Algebra ownership | Fixed | Newton and the existing CG/tridiagonal stage solves now have their correct owners. |
| F3 — Backend targets | Open | The four cited omissions are corrected, but this revision removes CUDA from Krylov despite an explicit device requirement. |
| F4 — Split-word coverage | Fixed | Each token must fit inside a single matched item interval. The mutant exercises this condition. |
| F5 — Provenance coverage | Fixed | The missing records have findings and the checker recognises their committed paths. One new historical assertion is incorrect, reported below. |
| F6 — Sobol direction numbers | Fixed | The two datasets are distinguished and MdeCpp's unresolved provenance and exclusion are recorded. |
| F7 — Baseline decision uniqueness | Fixed | The documentation and regenerated result correctly describe coverage and second-page disjointness. |
| F8 — Provider ownership and FFTW | Fixed | The implementation output, module ownership, interface exception and FFTW release restriction are checked. |
| N1 — Unclosed CSV file | Fixed | The reader now uses a context manager. |
| N2 — Manifest header | Fixed | The entry description no longer implies one entry per owner. |

## Blocking findings

### 1. F1 — A1 still accepts a listed capability without its own test

`docs/capabilities.yaml:388–396`, `tests/capabilities/check_capabilities.py:259–277`, `research/claims/CLM-SCOPE2-MANIFEST.yaml:14–18`.

Remove `kernels/algebra/tests/newton_test.cc` from the tracked tree. The glued `CTX-K-ALGEBRA` still satisfies `kernels.newton` through `kernels/algebra/tests/dense_test.cc`. That file tests `SolveDense` exclusively. The removed file is the only test source calling `SolveNewton`.

The reverse check also trusts the manifest's own assignments. Removing `foundation.blas1` and adding its two test paths to `foundation.tridiagonal` leaves every source assigned, every remaining entry covered and every PLAN word covered through `foundation.blas23`. The checker has no independent association between the implemented BLAS capability and its ID.

**Fix:** Establish an independent inventory of implemented capability IDs and their functional test associations. Require Newton's functional test specifically, distinguish ancillary dense-solver coverage, and reject reassignment of functional tests to unrelated capabilities. Add mutants for both scenarios.

### 2. F1 — The revised test-source classifier accepts registrations that do not exist

`tests/capabilities/check_capabilities.py:104–112`, `tests/capabilities/test_check_capabilities.py:229–239`, `research/claims/CLM-SCOPE2-MANIFEST.yaml:20–22`.

A `tests/CMakeLists.txt` containing only `# add_test(NAME m COMMAND m)` satisfies the check. The implementation searches for the substring `add_test`, although the claim requires a call. A glued owner with no other test source therefore passes without registering a test.

**Fix:** Recognise actual CMake test registrations, excluding comments and unrelated identifiers. Add a commented-out registration mutant alongside the existing positive and negative fixtures.

### 3. F3 — The revised Krylov backend contradicts its owner

`docs/capabilities.yaml:415–423`, `research/contexts/CTX-K-KRYLOV.yaml:20–22`, `research/claims/CLM-SCOPE2-MANIFEST.yaml:8–9`.

The revision changes `kernels.krylov` from `[cpu, openmp, cuda]` to `[cpu]`. The owner's A2 explicitly requires device-resident PCG, GMRES and BiCGSTAB with host parity. Consequently, the committed manifest already contradicts the revised backend claim.

**Fix:** Restore CUDA for the required Krylov methods, splitting the entry if necessary to distinguish host-only methods. Add an independent regression expectation for this device requirement.

### 4. New — The exact-file assertion is false for owners with multiple capabilities

`research/claims/CLM-SCOPE2-MANIFEST.yaml:10–11`, `docs/capabilities.yaml:13–15,620–621,1034–1035,1061–1062`.

The claim and manifest header say owners with several capabilities use exact files. `CTX-K-SEMIDISCRETE` uses the existing directory `kernels/space/semidiscrete/tests` for its IMEX entry. `CTX-E-SELECT-QOI` uses three planned output directories across its two entries. The checker accepts these assignments.

**Fix:** State the actual distinction between exact functional test files and disjoint output directories, including planned owners. Enforce any retained exact-file requirement and resolve the functional coverage issue in finding 1.

### 5. New — The historical MdeCpp licence finding is incorrect

`docs/port-map-2.md:50–51`.

The new ADR 0017 finding says asc-cpp's policy was written when MdeCpp had no licence file. The MdeCpp revision identified by the adjacent provenance finding, `f6294e9079262682ce63ae7ff2d8a643e658bf5d`, contains a root `LICENSE` beginning with the GNU General Public License, version 3. At the pinned asc-cpp revision, `docs/provenance/mdecpp-review.md:63,91–96` explicitly records that file and licence. ADR 0017 itself describes GPLv3 evidence.

**Fix:** Record that asc-cpp assessed the earlier GPLv3-licensed revision conservatively as GPL-3.0-only. Preserve the distinction from IMCE's later Apache-2.0 pin and lead decision.

## Non-blocking findings

- `tests/capabilities/check_port_map_2.py:30–34` exempts root-level provenance filenames before testing their names. The current pins contain no such record. Align the predicate with the claim if future pins introduce one.
- `tests/capabilities/test_check_capabilities.py:276–279` uses `fixtures/data.txt`, which the new classifier would ignore even outside fixtures. A test-named fixture would exercise the exclusion more directly. The separate filename test still covers that exclusion.

## Evidence and scope

The brief matches HEAD `58252d58c118` and the requested subject. I reviewed the incremental commit, claims, tests, evidence records and relevant pinned Git objects. The evidence source hashes match. The recorded CTest result reports three passing tests, and the separate mutant record reports 61 passing tests. Those results do not establish the missing guarantees above.

The incremental changes stay within the node's outputs and research records. I found no additional layer or engine-invariant violation.

This was a read-only review. I did not build the project or run CTest.

VERDICT: return
