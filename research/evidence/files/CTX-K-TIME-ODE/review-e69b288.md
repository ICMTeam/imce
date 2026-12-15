SUBJECT: a75ba07a11fd909b7d63b618e61190ba1889a20047f171a1c3ef94b3a8875f71

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking finding**

`kernels/time/include/imce/kernels/time/integrate.h:159–180`, `step.h:514` — The new endpoint rule exposes premature underflow in Heun’s update. Let `d = denorm_min()`, `t0 = -2^-1021`, `t1 = 2d`, initial step `2^-1021`, `u0 = -1`, constant `f = 2^1021`, tolerance `2^-54`, and infinite relaxation time. The first attempt now ends at `d` because its computed step rounds to the proposal. The remaining step is `d`. Halving it produces zero, while Euler advances by `2^-53`. The spurious indicator causes rejection and `kNumerical`. At `dcb1884` the first endpoint was zero and integration succeeded. Compute the Heun increment using a range-safe average of the slopes, such as `step * std::midpoint(k1, k2)`, and add a constant-RHS regression requiring successful completion without rejection.

**Non-blocking**

All three Review 4 findings are fixed. A1–A4 coverage, reference hashes, scope and layer dependencies are otherwise consistent. The compiler/configuration matrix remains unverified. No builds, configuration or tests were run.

VERDICT: return
