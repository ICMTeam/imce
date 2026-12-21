SUBJECT: 60701eec9d3b764e9847896ed6e79715084775910dc3dea681c9c496cda74356

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Previous findings.** 2 and 5 are fixed. 1, 3 and 4 remain partially resolved. 6 now checks replayed refusal diagnostics and cancellation reasons, but cancellation coverage remains conditional. Both revised claims overstate their checks.

**Blocking findings**

1. `engine/record/src/record.cc:664–682` — Infeasible and cancelled-before-attempt fixtures emit QoI assessments from placeholder evidence. ADR 0005 lines 113–129 explicitly requires none without an attempt. Omit unassessed QoIs and test their absence.

2. `engine/record/src/record.cc:596–606` — In `cancel.ticking.6`, cancellation occurs at `retry_scheduled`, after the first attempt completed. The contract falsely labels that attempt `cancelled`. Preserve completed attempts and report a contract gap when 0.1.0 cannot represent cancellation between attempts. Update the representability assertion accordingly.

3. `engine/record/src/record.cc:733–737`, `tests/replay_test.cc:409–410` — The contract and test multiply nanoseconds by `1e-9`, whereas `RunOde` divides by `1e9`. At 11,000,000 ns these differ by one bit. Use the assessed conversion and independently check the expected seconds.

4. `engine/record/src/record.cc:776–785,1164–1172` — A valid method card substituted for `run_record` passes validation. Require `ContractKind::kRunRecord` and test substitution.

5. `engine/record/src/record.cc:1098–1108,1893–1899` — Parsing through double before schema validation accepts a contract count of `1.00000000000000001` as integral, violating ADR 0005 lines 142–150. Additionally, `elapsed_ns:1.0` passes validation but fails replay at line 1234. Validate exact input text and enforce consistent integer decoding.

6. `engine/record/src/record_schema.h:550–554` — `solve_status.code:"bogus"` passes despite the documented enumeration guarantee. Enumerate valid error names and reject unknown codes during construction.

7. `engine/record/tests/replay_test.cc:397–410,527–531` — The contract comparison omits attempt status, rejected steps, attempt work, five total counters and weighted work. Cancellation assertions run only when already cancelled. Independently compare the claimed fields and assert expected cancellation at each applicable safe point.

8. `engine/record/src/record.cc:1707–1714`, `tests/export_test.cc:430–446` — Truncating `qoi_verdicts` on a completed joint run silently exports an empty `met`. Validate target-aligned array lengths. The missing-wall-time and mistyped-work mutations also introduce unexpected properties, so rejection alone cannot establish the claimed checks. Mutate each field independently.

Scope and layer direction are sound. Review was read-only. No build or tests were run.

VERDICT: return
