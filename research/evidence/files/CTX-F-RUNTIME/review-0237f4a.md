SUBJECT: 2f2656b4f9559d95d831f1f9b1770b617152a85304a3b873cc71f319c0917ce7

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

I reviewed A1–A3 and all three claims at `0237f4a` by static inspection. The tenth review’s three fixes are present. The shared reduction test exercises the non-const functor, the allocation contract scopes the stream wait to nonempty buffers, and `DeviceAvailable()` distinguishes recoverable errors from sticky faults. The diff stays within the node’s outputs and permitted research records. CPU and RTX 3060 execution evidence remains pending.

1. **`DeviceAvailable()` promises `kUnavailable` for an unusable driver more broadly than the runtime implements.** When a deployment loads the CUDA driver stub, the query can return `cudaErrorStubLibrary`. `DeviceAvailable()` returns false, but `CurrentDevice()` maps that error to `kProvider`. Document the exact `kUnavailable` cases and describe a true result as a successful query with a positive device count. [device.h:25](<repo>/foundation/runtime/include/imce/foundation/runtime/device.h:25) · [runtime.cc:122](<repo>/foundation/runtime/src/runtime.cc:122) · [CUDA 13.3 error definitions](https://docs.nvidia.com/cuda/archive/13.3.0/cuda-runtime-api/group__CUDART__TYPES.html)

2. **The `Fence` contract promises a host-wide wait.** If one CPU thread is executing a host `ParallelFor`, a second thread can call `Fence(kHost)` and receive OK while the first thread is still writing its output. Scope the all-work wait to the device and state that callers must synchronize with a host loop running on another thread before consuming its output. [device.h:116](<repo>/foundation/runtime/include/imce/foundation/runtime/device.h:116) · [runtime.cc:164](<repo>/foundation/runtime/src/runtime.cc:164)

VERDICT: return
