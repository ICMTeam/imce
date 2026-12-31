SUBJECT: ce98b6b9da87bf724bfa2b78c2247e6f8868f6320c73f36bad6366a21cb1ea5a

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Revealed JSON exceeds the input limit | Fixed | The contract qualifies the round-trip guarantee and the regression exercises an oversized revealed configuration. |
| 2. Sensitive defaults appear in help | Fixed | Sensitive rules omit bounds, choices and defaults. The exact help expectation includes both counterexamples. |
| 3. Unnamed redaction values reveal secrets | Fixed | Both renderers require explicit `kReveal`. Both exercise enumeration value 2. |
| 4. String-view lifetime | Open | Successful Apply calls are covered by the revised contract, but move assignment also invalidates views. |
| 5. Overlong text keys | Fixed | The reader checks qualified length and preserves a bounded excerpt. The nested boundary cases are present. |
| 6. Production-derived refusal names | Fixed | Independently written names supply the expected messages and enumerator checks. |
| 7. Refusal inventory and transactions | Open | The revised counts and missing cases are correct. Extracting the encoding-precedence case weakened its existing checks. |
| 8. Moving boundary expectations | Fixed | Nine literal static assertions pin the documented limits. |
| 9. Different numerical populations | Fixed | All three paths use the shared specials and deterministic sample. The text test independently checks the sample with `strtod`. |
| 10. Ignored successful assignments | Open | The locale token comparison is corrected. Several claimed starting values remain unchecked. |
| 11. Help accepts refused command lines | Fixed | Each option receives a valid argument sequence, and the test requires success, command-line origin and a changed listing. |
| 12. Incomplete state, origins and round-trip | Open | State snapshots, existing notices, file column and all ten values are covered. The shadowed notice still omits one public field. |

One additional blocking finding concerns the origin checks added to the shared numerical tests.

## Blocking findings

Paths below are relative to `foundation/io/config/`. `config.h` denotes `include/imce/foundation/io/config/config.h`. Claim references are to `research/claims/CLM-CONFIG.yaml`.

### 4. The revised string-view lifetime still excludes an invalidating operation

`config.h:420–425,443–447,458–460`, `src/config_schema.cc:291–294,366–372`.

Obtain a view from `a.GetString("output.directory")`, then execute `a = std::move(b)` with two live configurations. The defaulted move assignment releases the old `ConfigData` owned by `a`, including the string backing the view. Neither a successful Apply call nor destruction of `a` has occurred.

The revised public lifetime guarantee therefore permits use of a dangling view.

**Fix:** Include replacement by move assignment in the invalidation conditions. Specify the treatment of views when ownership transfers through a move. Retain the refused-Apply regression.

### 7. Extracting the encoding-precedence case weakened an existing test

`tests/command_line_test.cc:365–395,408–418`, previously `tests/command_line_test.cc:326–332,353–382` at `c26b2a323580`.

The previous `{"-v", "\xFF"}` case supplied a non-null `CommandLineRest` and checked the complete message, diagnostic key and line, unchanged configuration, unchanged positional arguments and unchanged help flag.

The replacement supplies a null rest pointer and checks only the status, refusal, argument and column.

An implementation that reports `kInvalidUtf8` at argument 1 but clears the caller's rest or changes the configuration on this precedence path now passes. The previous test would detect it. Separating a two-defect case from the isolated-defect inventory is appropriate, but dropping these checks violates `docs/OS.md:537–538`.

**Fix:** Extract the complete refusal assertion body into a helper and invoke it for both the 36 isolated cases and the separate precedence case. Preserve the non-null initialized rest for the latter.

### 10. The claimed starting values are not consistently established

`tests/text_test.cc:372–376,468–478`, `tests/command_line_test.cc:494–498`, `tests/render_test.cc:114–123`, claim lines 74–98.

The setup calls require success without checking that the requested starting value was stored.

For example, consider an implementation that validates inline `--mesh.offset=VALUE` assignments but silently ignores successful ones. Both `--mesh.offset=3` and `--mesh.offset=-0` succeed without changing the default zero. The final comparison passes despite the claim that `-0` replaced 3. The other successful `mesh.offset` checks use the separate-argument form.

The text zero regression has the analogous issue if both assignments are ignored. The locale test can retain its original `0.1` through the setup and subsequently record a command-line origin without assigning the value. The rendering test likewise does not verify its claimed 7.5 starting value.

**Fix:** Immediately assert the stored values 5, 3 and 7.5 after their respective setup calls, before applying the input being tested. The shared text and command-line numerical readers already demonstrate this pattern.

### 12. The shadowed notice is still not checked field by field

`config.h:236–251`, `tests/text_test.cc:561–577`, claim lines 106–111.

The shadowed notice now checks its key, note, source, name, line and column. It omits `shadowed.origin.argument`, an observable member of `ConfigOrigin`.

A change that stores argument 9 in the shadowed text notice passes this test. The complete-state snapshots do not establish its expected value either, since they compare existing state across refusals.

**Fix:** Check the expected zero argument for the shadowed text notice. A shared origin assertion covering all five fields would also prevent omissions in the other notice tests.

### 13. New finding — the numerical origin checks do not establish the claimed source

`tests/text_test.cc:412–422`, `tests/command_line_test.cc:477–485`, `tests/render_test.cc:114–123`, claim lines 87–89.

The shared numerical checks inspect only the text origin's name or the command-line origin's argument index. None checks the `source` discriminator for these assignments.

For example, a command-line conversion that stores the correct bits and argument index 1 but records `ConfigSource::kText` for a particular numerical token passes its numerical check. That origin can subsequently permit a text assignment to override the command-line value. The claim explicitly says the origin shows the new source.

**Fix:** Require `ConfigSource::kText` and `ConfigSource::kCommandLine` in the respective numerical readers alongside the existing name and argument comparisons. Check the text source on read-back as well.

## Non-blocking observations

- The committed range contains only the node output, its claim, the previous review record and report, and its run log. The previous report's SHA-256 matches its evidence record. I found no layer or engine-invariant violation.
- The refusal inventories contain the stated 77 text, 36 command-line and 41 schema cases. The separate schema-capacity check now compares help as well as size.
- `tests/text_test.cc:111–112` repeats the same column assertion.
- The temporary-directory change addresses the previous interference concern by requiring successful creation of a new directory before use.
- `CLM-CONFIG` remains proposed with empty evidence. The reported development trials concern the earlier commit and do not establish results for this subject. Fresh passing test and integration evidence covering `foundation` and `foundation/io` remains necessary before gluing.
- I reviewed the committed changes and records without building the project or running tests.

VERDICT: return
