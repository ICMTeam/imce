SUBJECT: 03a68ffa2b8b0fcea993b649b47e9d6f80dfd5e6d02b8d7ce6c544666eb37836

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

Read-only review of A1–A3 at `8e50f3c`. Third-review findings 1, 4 and 5 are resolved. `ParallelReduce` allocates both buffers before launch, the CUDA-only registrations and labels match A1, and the `<concepts>` include and `.cu` entry files are in place. The diff stays within the declared outputs and permitted research records. CPU and RTX 3060 execution results remain unverified in this review.

1. **A1’s timing check ends before the observation it claims to bound.** The 0.5 s check establishes that allocation and release returned during the 1 s work window. A host pause immediately after that check still lets a no-op `Fence` pass the final event query. The fault test likewise timestamps the step *before* entering `Fence`. Keep the exact `cudaSuccess` and illegal-address checks. Narrow A1 to the observations actually timed, or demonstrate the no-op claim with a negative control whose deadline includes its final query. [parallel_test.cc:352](<repo>/foundation/runtime/tests/parallel_test.cc:352) · [parallel_test.cc:385](<repo>/foundation/runtime/tests/parallel_test.cc:385)

2. **The public error contracts still contradict observable behavior.** `Launched::code()` says it explains why work was refused, although a kernel can start and fault before the post-launch check. The interface also promises a sticky error report from every later device operation reaching CUDA, although buffer destruction discards `cudaFreeAsync`’s result. Describe `code()` as the observed status and scope the reporting guarantee to status-returning operations that observe the fault. [parallel.h:66](<repo>/foundation/runtime/include/imce/foundation/runtime/parallel.h:66) · [runtime.json:28](<repo>/research/interfaces/runtime.json:28) · [runtime.cc:168](<repo>/foundation/runtime/src/runtime.cc:168) · [CUDA error handling](https://docs.nvidia.com/cuda/archive/13.3.0/cuda-runtime-api/group__CUDART__ERROR.html)

3. **A3’s unknown-primitive mutant can pass for the wrong reason.** Remove the generated `using imce::Launch` probe and the later list-mismatch diagnostic still contains `Launch`, satisfying the mutant. Require both the compiler-probe failure marker and the offending name. [CMakeLists.txt:146](<repo>/foundation/runtime/CMakeLists.txt:146) · [check_interface.cmake:102](<repo>/foundation/runtime/cmake/check_interface.cmake:102)

4. **The interface checker violates Coding Standard §3.12.** Its project-defined `_read_names` function lacks the required `imce_` prefix. Rename the function and its call sites. [check_interface.cmake:25](<repo>/foundation/runtime/cmake/check_interface.cmake:25)

One non-blocking range defect lies outside A1’s listed cases. Near `INT64_MAX`, both block-count rounding and the final grid-stride increment can overflow signed `index_t`. For positive `n`, use `1 + (n - 1) / kBlock` and stop before an increment reaches or exceeds `n`. [parallel.h:219](<repo>/foundation/runtime/include/imce/foundation/runtime/parallel.h:219) · [parallel.h:129](<repo>/foundation/runtime/include/imce/foundation/runtime/parallel.h:129)

VERDICT: return
