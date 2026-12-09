SUBJECT: 3133574b74106e1c2700b5762f0072254b926a088445d27d60edbcc7b60b7509

**Review of `a2a6675..1162c2d` (Codex repair of review 42)**

I reviewed the four findings of review 42 against the diff and the recorded receipts.

**Findings repaired**

- **Table placement** (`tools/imce_os/model.py:704-736`). The validator now rebuilds the whole `BEGIN…END` block from `modules.csv`, in layer order and CSV order, and compares it line by line. A row moved into the wrong layer table no longer passes.
  - The marker counts are checked before `index()` is called, so a missing marker cannot raise.
  - An END marker placed before BEGIN gives an empty slice and is reported.
- **Misspelled layer.** The `target.layer in LAYERS` guard removes the `ValueError`. The module itself is still reported as having an unknown layer.
- **CI cancellation.** The `concurrency` block is removed, so a later push no longer cancels a run before all four checks finish.
- **`bash -n` check restored.** It runs in its own step. The Actions default shell is `bash -e`, so a failure in any loop iteration fails the step.

**Tests (A2)**

- Three tests were added and none were removed or loosened: 187 + 3 = 190, with the same names as before.
- `os-tests-44` is a valid red-first run. The new tests run against the unrepaired validator, and the two regression tests fail, one with exactly the `ValueError` the review reported. This shows the tests detect the bugs.
- `os-tests-45` passes all 190 tests with no skips.
- The expected values are independent of the code under test:
  - the error strings are hand-specified;
  - the README fixture's format matches the real `docs/architecture/README.md`, whose hash (`59bd…`) is unchanged since review 42, so the format is a pinned artifact and not derived from the new code;
  - the five required refusal cases are untouched.

**A1**

- `validate-44` reports OK with 27 modules.
- `modules.csv`, `README.md`, `contexts` and `covers` have the same hashes that review 42 independently checked for 27 owners.
- The only change is that the validator became stricter.

**A3**

- `ci-actions-2.json` records one `push` run and one `pull_request` run, both at `2c61d56`.
- In both runs, validation, shell syntax, the OS tests, overlap checks and stale claims all succeeded.
- The timestamps are consistent with the evidence, which was recorded at 02:16:43, after both jobs completed.
- The workflow triggers are unchanged from what review 42 verified.
- The evidence binds `ci.yml` by hash. `1162c2d` only adds records.

**Scope, layers and invariants**

- `.github/workflows/ci.yml` and `docs/STATUS.md` are outside `outputs.paths`. I treat them as shared paths, as review 42 did; I did not reopen `project.yaml` to check this.
- All other changes are in `tools/imce_os`, `tests/os` and the node's own research records.
- The claims were correctly reset to `proposed`, and the outdated TESTS-43, VALIDATE-43 and REVIEW-41 citations were dropped without deleting any files.
- The failing REVIEW-42 and TESTS-44 results are recorded honestly in the run log and on the status page.
- There is no engine code, and the layer rules are only strengthened.

**Follow-up**

The interrupted-gate follow-up (M5 resume, `ctx/repair-<date>`) is not in this diff: the `.claude/skills/imce-dev` hash is unchanged. It remains correctly scheduled after the first glue, so I did not trace it here.

**Non-blocking notes**

1. When the header is wrong, `load()` now returns early. Anything loaded after the modules block is then missing. This fails closed through `state.problems`, but commands other than `validate` should not act on that partial state.
2. The column assertion in `test_registry_requires_its_columns_and_named_modules` is loose (`"columns" in p`).
3. Independence: Claude implemented this node through `a2a6675`, and Codex reviewed that work (rounds 41 and 42). My judgment is independent for Codex's repair. However, `lifecycle.implementer` was overwritten from `claude` to `codex`. A single-valued implementer field lets an earlier implementer pass the self-review check on later rounds. A later node should record every implementer of a node.

VERDICT: accept
