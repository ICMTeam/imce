# IMCE repository instructions (Codex)

1. Read `docs/OS.md`. Its binding rules apply to every change.
2. As a reviewer, check the committed diff of one node against the
   acceptance items in its `research/contexts/<CTX>.yaml` and its brief
   (`tools/imce-os context build <CTX> --stdout`):
   - every acceptance item is tested;
   - expected values are independent of the code under test;
   - no test was weakened;
   - only the node's `outputs.paths` changed, plus the outputs of earlier
     nodes it re-verified on its branch (each with new results and review);
   - the layer rules and engine invariants hold.
   A check that reads Markdown structure is judged on the documents as
   committed; CommonMark constructs they do not use are non-blocking
   (`.claude/skills/imce-dev/SKILL.md`, "Document checks").
3. Copy the line `SUBJECT: <digest>` from the brief's "Review subject"
   section into the report: it names exactly what you judged. End the
   report with exactly one line, `VERDICT: accept` or `VERDICT: return`.
4. As an implementer, follow the same node lifecycle as Claude.

Goal, scope and gates: `docs/PLAN.md`. Progress: `docs/STATUS.md`.
