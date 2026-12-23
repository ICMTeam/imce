SUBJECT: 1643fd10f5c2ee1b1a2f0cbbc5f3c188e0db93ebec6044ae11fab283149b0dee

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

1. **A1 — Test coverage is checked per owner, leaving both failure conditions undetected.** `tests/capabilities/check_capabilities.py:92–96,189–208`. Removing `foundation.blas1` from the manifest still passes because `foundation.blas23` covers its PLAN words and `foundation.tridiagonal` retains its owner. Conversely, removing both tridiagonal functional test sources leaves the owner covered by BLAS tests and support files. Even a header alone under `tests/` qualifies. The claim explicitly narrows A1 beyond its acceptance text. Establish an independent mapping between implemented capabilities, their IDs and actual tests. Check both directions per capability, allow deferred tests for planned implementations, and add mutants for these cases.

2. **A1 — The manifest assigns existing algebra capabilities to the wrong owner.** `docs/capabilities.yaml:344–351`. The glued `CTX-K-ALGEBRA` implements Newton and dense elimination (`kernels/algebra/CMakeLists.txt:2–4`). Its outputs contain neither CG nor a tridiagonal solver. The existing CG and direct tridiagonal stage solves belong to `CTX-K-SEMIDISCRETE` (`kernels/time/semidiscrete/include/imce/kernels/time/imex.h:141–144`, `kernels/time/semidiscrete/tests/c_algebra_test.cc:74–105`). Split the entry and assign each capability to the context that actually implements and tests it, distinguishing any planned generalisation.

3. **A1 — Backend targets omit explicitly required CUDA paths.** `docs/capabilities.yaml:169,186,194,1062`. Both BLAS 1 and tridiagonal solve list only CPU despite `CTX-F-LINALG` A2 and verified `CLM-LINALG-SPACES` establishing CUDA implementations. The banded solver owner also requires a batched device path (`research/contexts/CTX-F-BANDED.yaml:17–18`), and the Python binding owner requires device arrays (`research/contexts/CTX-APP-PYTHON.yaml:17–19`). Correct the backend lists or split capabilities where device support applies to only a subset. Deferring verification of numerical behaviour does not resolve incorrect target metadata.

4. **A1 — The word-coverage check is weaker than its stated rule.** `tests/capabilities/check_capabilities.py:153–156,182–187`. Replacing the two `Development OS` items with `Development O` and `S` passes because the character coverage is combined across entries. No single item contains the word `OS`. Require each non-exempt token interval to be contained in one matched item interval and add a split-word mutant.

5. **A2 — The provenance coverage claim is false at the pins.** `tests/capabilities/check_port_map_2.py:21–23,180–183` and `docs/port-map-2.md:42–52`. The regex recognises only the exact basename `provenance.json` for provenance. MdeMat’s `buildUtilities/symbolic/basis-provenance.json` contains generated-resource provenance and source hashes but lies outside every finding. The asc-cpp provenance records under `docs/provenance/` and `docs/architecture/decisions/0017-third-party-provenance.md` are also uncovered. Add the findings, recognise these committed provenance paths and add corresponding fixture mutations.

6. **A2 — The Sobol data finding incorrectly identifies MdeCpp’s direction numbers.** `docs/port-map-2.md:45`. At the pins, MdeCpp `random/data/sobol.txt:1114` assigns `v[2][1] = 1`, whereas asc-cpp `data/random/new-joe-kuo-6.21201:3` gives dimension 3 initial values `1 3`. The datasets differ. `docs/port-map.md:96–98` also records MdeCpp’s unspecified origin. Describe MdeCpp’s data as having unresolved provenance, retain its exclusion, and identify the independently sourced Joe–Kuo dataset separately.

7. **A2 — The recorded uniqueness assertion is false.** `docs/port-map-2.md:10–13` and `tests/capabilities/check_port_map_2.py:73–85,173–176,201`. The first map already gives overlapping decisions. For example, asc-cpp `src/sparse/reference_blas.cc` falls under both `drop` and `rewrite` in `docs/port-map.md:155,159`. The checker collapses baseline paths into sets and checks existence of coverage. Its recorded success message nevertheless asserts one decision per file. State the actual guarantee of complete coverage and disjointness of the second map from baseline decisions, or establish and check a resolution rule for baseline overlaps. Regenerate the result.

8. **A2 — The provider check does not establish its claimed ownership and FFTW restrictions.** `research/claims/CLM-SCOPE2-PORTMAP.yaml:18–23` and `tests/capabilities/check_providers.py:68–71,87–96`. `CTX-F-SPARSE` and `CTX-F-EXEC-2` already have outputs under `research/interfaces/`, contradicting the unconditional foundation-only output claim. The check exempts these paths and would accept an interface-only owner. It also accepts changing OpenMP’s owner to `CTX-F-FFT` despite the implementation naming `foundation.runtime`, and deleting ADR 0016’s FFTW release restriction leaves the check unchanged. Require an actual foundation implementation output, verify the named module against its owner, document the interface exception, and either check the release restriction or explicitly designate it as review-only. Add mutants for the enforced guarantees.

## Non-blocking findings

- `tests/capabilities/check_providers.py:66–67` leaves `modules.csv` open. The recorded mutant output shows repeated `ResourceWarning` messages. Use a context manager.
- `docs/capabilities.yaml:3` says one entry per owning node, whereas the committed manifest has 139 entries and 137 owners. Update the description.

## Evidence and scope

The brief matches HEAD `40b7d9a4d629` and the requested subject. Independent inspection of the pinned Git trees found complete combined path coverage across 7,341 files. The recorded evidence source hashes match. The second CTest record resolves the first recorded failure with the same command and tested inputs. The separate CTX-OS re-verification accounts for the ADR index change. I found no weakened existing test or additional layer or engine-invariant violation.

This was a read-only review. I did not build the project or run CTest.

VERDICT: return
