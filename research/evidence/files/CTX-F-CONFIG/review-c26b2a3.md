SUBJECT: 3b879297d30509961c54243d5c51d303d9e2ffe02ec8fbb1d14940ebe7d7ba66

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

Paths below are relative to `foundation/io/config/`. `config.h` denotes `include/imce/foundation/io/config/config.h`. Claim references are to `research/claims/CLM-CONFIG.yaml`.

### 1. Revealed JSON does not always round-trip

`config.h:94–97,126,135–138`, `src/config_render.cc:191–199`, `src/config_text.cc:494–500`.

Declare 16 string keys, each with a 65,536-byte default consisting of ASCII letters. All declarations are legal. The values alone occupy exactly 1 MiB. `WriteConfigJson(kReveal)` adds the keys and JSON punctuation, so `ApplyConfigText()` refuses its output with `kTooLarge`. Escaping can increase the discrepancy further.

**Fix:** Qualify the round-trip guarantee by the serialized size limit, or enforce a compatible aggregate limit. Add a regression covering a valid configuration whose revealed rendering exceeds 1 MiB.

### 2. Sensitive defaults can appear in help

`config.h:99–101,546–550`, `src/config_render.cc:125–178`, `tests/render_test.cc:135–173`, claim lines 13–15 and 110–112.

Declare a sensitive choice with the sole choice and default `"private-token"`. Help prints `one of private-token; default hidden`. A sensitive integer with identical minimum, maximum and default similarly reveals the default through its bounds.

The test covers a sensitive string whose rule contains no default value.

**Fix:** Suppress revealing rule details for sensitive keys, or explicitly define which schema metadata remains public and narrow the guarantee accordingly. Test sensitive choices and constrained numeric keys.

### 3. Redaction requires an explicit redact value

`config.h:99–101,248–251`, `src/config_render.cc:39–41,219–224`, claim lines 104–109.

Both renderers reveal sensitive values for `static_cast<ConfigRedaction>(2)`. The enumeration has a fixed underlying type, and the public contract promises redaction unless `kReveal` is passed. Neither function documents a restriction to named enumerators.

**Fix:** Reveal only when `redaction == ConfigRedaction::kReveal`. Exercise an unnamed enumeration value in both renderers.

### 4. A successful no-op invalidates a documented string view

`config.h:432–436`, `src/config_common.cc:306–324`, `src/config_text.cc:507–515`, `tests/text_test.cc:83–88`.

Obtain the view returned by `GetString("output.directory")`, then successfully apply `{}`. The test itself describes this operation as changing nothing. `Commit()` nevertheless copies and swaps every slot and destroys the old storage, leaving the view dangling. An entirely shadowed input without notices has the same problem.

**Fix:** Preserve storage when nothing changes, or document that every successful Apply call invalidates outstanding views. Add coverage matching the chosen lifetime contract.

### 5. Text diagnostics lose or misclassify overlong keys

`config.h:9–11,183,214–216`, `src/config_text.cc:282–295`, `tests/text_test.cc:177–179`.

A 129-byte top-level key produces an empty diagnostic key, despite the available excerpt. The test explicitly expects that omission. The command-line equivalent supplies the excerpt.

For a declared section `solver`, a nested member of 122 ASCII letters gives a 129-byte qualified key. The reader checks only the segment length and reports `kUnknownKey`, although the documented key limit applies to the complete key.

**Fix:** Check the qualified length, retain a UTF-8-safe excerpt for overlong keys, and test both top-level and nested cases.

### 6. Refusal-message expectations depend on production code

`tests/text_test.cc:315–324`, `tests/command_line_test.cc:370–378`, `src/config_common.cc:282–287,364–407`, claim lines 18–24.

Both tests construct their expected messages using the same `ConfigRefusalName()` function that constructs the actual messages. Returning `"syntax"` for every refusal would preserve these whole-message comparisons.

This violates the independent-reference rule in `docs/OS.md:534–536` and weakens the claimed named-message checks.

**Fix:** Supply independently written expected refusal names in the test tables or an independent test mapping. Compare the public name function and the complete messages against those expectations.

### 7. The refusal inventory and transaction checks are overstated

Claim lines 18–63, `tests/command_line_test.cc:185–198,326–332,385–405`, `tests/text_test.cc:359–369,614–640`, `tests/schema_test.cc:62–79,113–148,195–201`.

Several discrepancies affect the stated coverage.

- The 74 text and 34 command-line table entries exclude the additional size refusals listed in the claim. Those separate checks omit whole-message comparisons and, for oversized text and arguments, unchanged-state comparisons. The argument-count case also omits its column check.
- `{"-v", "\xFF"}` violates two conditions. It establishes validation precedence, contradicting the assertion that every case violates one condition.
- Both repeated ordinary-option cases use different forms. Neither repeats an ordinary option in the same form, as claimed.
- The 39 schema table entries omit a 1,025-byte deprecation note. The separately tested 1,025th key checks size but omits the claimed unchanged-help comparison. Invalid UTF-8 in a choice also lacks an isolated refusal case.

**Fix:** Extend the full refusal checks to the size cases, add the missing cases, distinguish precedence cases from isolated defects, and reconcile the counts and descriptions with the resulting tables.

### 8. Several fixed boundary expectations move with the implementation

`tests/schema_test.cc:63,104,118–127,178–201`, `tests/text_test.cc:359–365,586–596,617–625`, `tests/command_line_test.cc:389–404`, claim lines 45–71.

For example, changing `kMaxConfigBytes` to 2 MiB moves the accepted and refused input sizes together. The tests continue to pass without establishing the claimed 1 MiB boundary. Similar dependencies affect the argument count, schema size, string length, text length and choice count.

**Fix:** Pin the promised numerical limits independently, for example with literal `static_assert` checks, then construct the boundary fixtures from those verified constants.

### 9. The three numerical checks exercise different populations

`tests/text_test.cc:404–446`, `tests/command_line_test.cc:465–488`, `tests/render_test.cc:75–93`, claim lines 73–79.

The claim states that each of the 12 special texts and each finite member of the 20,000-pattern sample goes through text parsing, command-line parsing and JSON round-trip.

Only text parsing receives all 12 special texts. The three random loops use seeds `20261231`, `31122026` and `1231`, respectively. The rendering loop also omits the stated `strtod` comparison. A command-line defect specific to the decimal tie `9007199254740993`, for example, need never encounter that input.

**Fix:** Share the special cases and one deterministic sample across all three paths, checking each against its independent expected bits. Alternatively, describe the separate populations and paths accurately in the claim.

### 10. Several successful parsing checks cannot distinguish an ignored assignment

`tests/text_test.cc:350–358,472–490`, `tests/command_line_test.cc:465–474`, claim lines 67–68 and 79–88.

The locale test sets `value` to `0.1` through text before applying `--value=0.1`. A command-line implementation that silently ignores that assignment in these locales passes the bit comparison. The writer check accepts `"value":0.125` because it searches only for the prefix `"value":0.1`.

Similarly, `0e-99999` and integer `-0` are applied to keys already holding positive zero.

**Fix:** Start each assignment from a distinct value or check the changed origin as well. Compare the complete numeric token in the locale rendering.

### 11. The help test accepts refused command lines

`tests/render_test.cc:175–208`, claim lines 110–113.

`HelpNamesEveryKeyOnce` passes `"1"` to every option, discards the returned status and excludes only `kUnknownKey`. The committed implementation refuses `--solver.method 1` with `kNotAChoice` and `--verbose 1` with `kUnexpectedValue` because `rest` is null. Both checks pass despite the claim that every listed option is accepted.

**Fix:** Supply an independently selected valid argument sequence for each listed key. Require success and verify the resulting value or command-line origin.

### 12. The complete-state, origin and round-trip checks omit observable fields

`tests/config_test_support.h:70–83`, `tests/text_test.cc:573–583,609–640`, `tests/render_test.cc:49–73`, claim lines 22–24 and 96–117.

- `State()` renders only the origin fields used for display. Changing a default origin's unused argument or a command-line origin's name survives the comparison despite those fields being observable through `OriginOf()`. The refusal fixtures also begin without existing notices, so clearing prior notices on refusal escapes detection.
- The shadowed deprecated-key test checks only the two source kinds. An incorrect key, note or location in the shadowed notice passes. The file-origin test omits the claimed column.
- The non-default rendering round-trip omits independent checks of `mesh.size`, `solver.max_iterations` and `solver.restart`. A writer that substitutes their defaults consistently can satisfy the repeated-rendering equality.

**Fix:** Snapshot every public origin field and existing notices, exercise refusal from a state containing notices, verify the full shadowed notice and file location, and compare all ten round-tripped values with independent expectations.

## Non-blocking observations

- The committed range `6056fe2..c26b2a323580` contains only the node output and its claim, lifecycle and run records. No existing test was weakened. I found no layer or engine-invariant violation.
- The staging and rank comparison implement the stated precedence, including validation of shadowed values. The pairwise precedence tests support claim paragraph (5).
- Using a fixed temporary directory and recursively removing it in `tests/text_test.cc:599–641` risks interference with a concurrent invocation or an existing directory. A unique fixture directory would avoid that.
- `CLM-CONFIG` remains proposed with empty evidence. I treated the four remote configurations as intended runs, as requested. Fresh passing test and integration evidence covering `foundation` and `foundation/io` remains necessary before gluing. I did not build the project or run tests.

VERDICT: return
