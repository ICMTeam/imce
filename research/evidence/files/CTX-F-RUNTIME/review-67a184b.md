SUBJECT: 97f319c468fd3ff47131d9e39822ba757d701e40c3189aa9b8413b9dde06c0a5

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

Read-only review of `CLM-RUNTIME-PARALLEL`, `CLM-RUNTIME-COPIES` and `CLM-RUNTIME-INTERFACE` at `67a184b`. The sixth review’s four requested corrections are present, including completion of device zeroing before `CreateBuffer` returns. The diff stays within the declared outputs and permitted research records. CPU and RTX 3060 execution results remain unverified in this review.

1. **`CreateBuffer` can still wait for an earlier kernel.** Destroy a large buffer behind a running kernel, then request a replacement while GPU memory is tight. CUDA’s default pool may make the allocation stream wait for the pending default-stream free. `cudaStreamSynchronize` then waits for the kernel, contrary to the public completion contract. The 1,000-element test never requires that reuse. Allocate from a module-owned pool with `cudaMemPoolReuseAllowInternalDependencies` disabled, so this case can return `kAllocation`. [runtime.cc:166](<repo>/foundation/runtime/src/runtime.cc:166) · [runtime.json:27](<repo>/research/interfaces/runtime.json:27) · [CUDA 13.3 allocator semantics](https://docs.nvidia.com/cuda/archive/13.3.0/cuda-programming-guide/04-special-topics/stream-ordered-memory-allocation.html#cudamempoolreuseallowinternaldependencies)

2. **A recoverable stream-creation failure permanently disables device allocation.** If the first stream creation runs out of resources, the function-local `static const` caches the error. Even after memory becomes available, every nonempty device `CreateBuffer` returns that original error, contradicting the once-only error contract. Cache only a successfully created stream and allow thread-safe retry after failure. [runtime.cc:62](<repo>/foundation/runtime/src/runtime.cc:62) · [runtime.json:28](<repo>/research/interfaces/runtime.json:28) · [CUDA 13.3 stream-creation errors](https://docs.nvidia.com/cuda/archive/13.3.0/cuda-driver-api/group__CUDA__STREAM.html)

VERDICT: return
