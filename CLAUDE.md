# IMCE repository instructions

1. Read `docs/OS.md`. Its binding rules apply to every change.
2. Run `tools/imce-os next` to find the work. Then run
   `tools/imce-os context build <CTX>` and read the brief it writes to
   `.ai/generated/`.
3. Work only on that node, inside its `outputs.paths`. A node is finished
   only when `tools/imce-os glue <CTX>` accepts it.
4. For autonomous work run `/imce-dev`. It performs one iteration of the
   loop in `docs/OS.md` section 3.

Goal, scope and gates: `docs/PLAN.md`. Progress: `docs/STATUS.md`.
