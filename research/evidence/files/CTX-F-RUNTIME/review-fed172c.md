SUBJECT: c6eeb9235bd3f0b15c8b24cb76c2cbf09660815b5904ee0b0cc93120c6deeea1

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

`fed172c` resolves all three findings from review 12. `ParallelFor` documents validation order, `Copy` documents when it waits and when failure can leave the destination modified, and both equations use Doxygen math delimiters. The CUDA test targets also honor `IMCE_WARNINGS_AS_ERRORS`.

I found no blocking defect in A1–A3 or the three proposed claims. The shared tests use independent expected values, and the diff stays within the declared outputs and permitted research records. I assessed the CUDA paths by source inspection. CPU and RTX 3060 execution evidence remains pending.

VERDICT: accept
