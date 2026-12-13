SUBJECT: 59c123a263d0cfeb1cc2f4842acc20e7922a8c865b8cf1b00e966f119228236f

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

I reviewed A1–A3 and all three claims at `1292bfa` by static inspection. The ninth review’s requested corrections are present, and the diff stays within the node’s outputs and permitted research records. CPU and RTX 3060 execution results remain unverified in this review.

1. **`ParallelReduce` rejects a valid reduction callable under nvcc.** A device-callable functor whose non-const `operator()(index_t)` returns the index can sum `0..99999` on the CPU. The CUDA reduction captures `f` by value in a non-mutable lambda, so `f(i)` requires a const overload and compilation fails. Make the wrapper `mutable` and exercise that functor in the shared exact-sum test. [parallel.h:297](<repo>/foundation/runtime/include/imce/foundation/runtime/parallel.h:297) · [C++ lambda call operators](https://en.cppreference.com/w/cpp/language/lambda.html)

2. **An empty device buffer skips the documented allocation-stream wait.** If another thread has a zero-fill pending, `CreateBuffer<double>(kDevice, 0)` can return immediately after checking device availability. The public contract says it waits for the shared stream. Qualify the wait in the header and interface as applying to nonempty allocations. [buffer.h:235](<repo>/foundation/runtime/include/imce/foundation/runtime/buffer.h:235) · [runtime.cc:197](<repo>/foundation/runtime/src/runtime.cc:197) · [runtime.json:27](<repo>/research/interfaces/runtime.json:27)

3. **`DeviceAvailable()` still promises the wrong error on subsequent calls.** If its CUDA query observes a recoverable error, the mapper clears the last-error slot and the boolean query returns `false`. A later call can succeed. If a status-returning call observes `cudaErrorMemoryAllocation`, it reports `kAllocation`. Replace the blanket `kProvider` promise with those observable outcomes. [device.h:27](<repo>/foundation/runtime/include/imce/foundation/runtime/device.h:27) · [runtime.cc:44](<repo>/foundation/runtime/src/runtime.cc:44) · [CUDA device-query semantics](https://docs.nvidia.com/cuda/archive/13.3.0/cuda-runtime-api/group__CUDART__DEVICE.html)

VERDICT: return
