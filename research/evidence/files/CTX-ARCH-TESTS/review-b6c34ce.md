SUBJECT: e5a1fb5f356d895ed95c1e27caaab53532b4ead2f645d0a52ee677fd55a4b4ce

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

REVIEW-9 finding 4 is fixed. Findings 1–3 still have false acceptances. The fixtures for finding 5 are valid Ninja, but the escaped-dollar regression still passes with the old scanner. All four existing release consumers passed, all four mutants were rejected, and 26 parser cases passed read-only. I ran no build, configure or CTest.

1. **Manifest keywords can still escape the scan.** Ninja 1.13.2 accepts `include${f}`, `subninja${f}` and `build${out}: rule`. The judge splits the keyword at a literal space. In a read-only foundation variant, Ninja’s query showed the dyndep-added `genreview.h`, yet the full judge passed with its quoted producer command unread. The compact `build` form likewise hid an edge-local `depfile`. Recognize Ninja’s keyword boundaries and refuse unsupported spellings before inspecting bindings. `tests/architecture/judge_consumer.py:390` and `:412`

2. **A comment can make an unlogged depfile appear logged.** With a literal carriage return in `# comment\r  deps = gcc`, Ninja treats the whole line as a comment. Python’s universal-newline reader turns the suffix into a binding. The foundation judge passed while `ninja -t missingdeps` identified the generated header. Preserve physical line endings and reject lone carriage returns. `tests/architecture/judge_consumer.py:373`

3. **Rule identity is lost across scopes.** A subninja can define its own rule named `phony`. The judge exempts it by name. I confirmed that its unlogged depfile hid a generated header from the foundation judge. Separately, appending `subninja CMakeFiles/rules.ninja` to the real manifest passed despite defining its rules a second time. Reject explicit `rule phony` and check definitions on each inclusion, including repeated loads of the same file. `tests/architecture/judge_consumer.py:370` and `:429`

4. **The deps count still loses filename boundaries.** For a one-dependency record whose last filename is `a.h\n`, `deps_records()` returns `a.h`. The embedded newline becomes an extra blank line that the outer loop skips. Validate names from the length-delimited deps log and add this case. `tests/architecture/judge_consumer.py:339`

5. **Logged dependencies weakened the required-source check.** I replaced the foundation `layer.cc` compile input with `/bin/true` in the real manifest. The full judge passed because the existing deps record still named `layer.cc`. Check required archives, objects and compiled sources against `chain_inputs` alone. Use the union with logged dependencies for the above-layer check. Also compare generated dependencies against the actual inputs at line 475. Including the consumer itself in `chain` currently accepts a record such as `first.o → imce_layer_consumer`, contrary to the claim. `tests/architecture/judge_consumer.py:471`, `:564` and `:582`

6. **Two advertised regressions lack coverage.** Two build statements separate `description = trailing$$` from `dyndep` in the new fixture. I confirmed the REVIEW-9 scanner still finds that binding. Put the description immediately before `dyndep` on the same build statement and retain the Ninja query assertion. Add the claimed file-scope `deps = gcc` case as well. The continuation diagnostic names only the manifest, so align the claim’s naming promise with that diagnostic or identify the offending line. `tests/architecture/test_judge_consumer.py:289` and `:311`, `research/claims/CLM-ARCH-CONSUMERS.yaml:44`

VERDICT: return
