SUBJECT: 4f58e7e495a102b767cae80a4eb83f37b44a39a622eb4506de52b18ffbe52f0a

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

The exact REVIEW-7 examples are fixed at `c8ab629`. The new regressions require the diagnostic to name the whole multiline command or the exact `| extra.o` node. The four existing release consumer graphs also pass the revised name and command checks. `CLM-ARCH-CONSUMERS` still makes broader guarantees than the judge enforces.

**Blocking findings**

1. **Validation and dynamic-dependency commands escape inspection.** I added `|@ check-review` to the foundation consumer, with `check-review` built by `: "/repo/kernels"`. The judge passed. I reproduced the same pass when a Ninja `dyndep` file added `check-review` as an implicit input. In both cases `query` showed the dependency, but `inputs` and `commands` omitted its command, so the two command readings agreed. Follow validations and loaded dynamic dependencies recursively, inspect each contributing edge’s whole command, and add a refusal test for each route. [judge_consumer.py:282](<repo>/tests/architecture/judge_consumer.py:282)

2. **Ninja interprets some output names as options.** An unrelated phony output named `-E` with sole input `| extra.o` made the foundation judge pass. `inputs -E -0` consumed the output name as another option, and the query parser collected only validations. An unrelated, harmless `-h` output instead made the correct consumer fail. Terminate option parsing with `--` before passing node names to `inputs` and `commands -s`. Test both the hidden marker and the harmless output. [judge_consumer.py:270](<repo>/tests/architecture/judge_consumer.py:270) · [judge_consumer.py:287](<repo>/tests/architecture/judge_consumer.py:287)

3. **A trailing `^` can redirect inspection to a different edge.** With outputs `foo`, `x` depending on `foo`, and literal `foo^` validating `| extra.o`, Ninja queried `x` for the argument `foo^`. The foundation judge passed. I also reproduced a multiline command escaping the allowlist this way: when its two lines occurred separately on other edges, the set comparison passed despite inspecting the wrong command. Use a graph representation that preserves literal edge identity, and test a caret-suffixed output with repeated command lines. `--` alone does not resolve Ninja’s caret syntax. [judge_consumer.py:273](<repo>/tests/architecture/judge_consumer.py:273) · [judge_consumer.py:291](<repo>/tests/architecture/judge_consumer.py:291)

4. **The graph-wide name check omits recorded compiler dependencies.** In the existing foundation tree, `ninja -t deps` lists `foundation/include/imce/foundation/layer.h` as an input of `layer.cc.o`, but `graph_names()` omits it. A `|`-prefixed name occurring only in a live dependency record therefore never reaches `refuse_marker_names()`. Include live discovered dependency names in the scan and test a marker present only through that route. [judge_consumer.py:264](<repo>/tests/architecture/judge_consumer.py:264)

5. **An empty command falsely fails the consistency check.** For an order-only edge with `command = $unused` and `unused` unset, Ninja printed one empty command in both readings. The judge removed the empty string only from the aggregate side and rejected the consumer. Remove only Ninja’s final output terminator and distinguish zero commands from one empty command. Add this as a passing control. [judge_consumer.py:290](<repo>/tests/architecture/judge_consumer.py:290)

**Acceptance and verification.** A1’s eleven upward-include fixtures have independent expected diagnostics and a passing control. A2 has all four single-public-target consumers and independent layer indices, but its claim remains unsupported as stated. Amended A3 has suite registration, the milestone triggers, the draft guard, and unfiltered CTest in all four matrix jobs. Its claimed passing manual run still needs current evidence. The diff stays within the node’s output and permitted records. I found no weakened acceptance test or layer or engine-invariant regression.

The standalone run passed 25 cases before five fixture setups encountered the read-only temporary directory. The writable rerun request was rejected. All 30 cases passed when I fed the same manifests to Ninja 1.13.2 on standard input. I ran no build or CTest. The GCC-15 and manually dispatched CI results for this commit are unrecorded in the reviewed subject.

VERDICT: return
