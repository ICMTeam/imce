SUBJECT: 7fb0734238ee5501c225aa1e48d2188be55af7c80a9442a0fbc2a8553487b3d2

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `kernels/time/include/imce/kernels/time/integrate.h:134–139,293` — Finding 2 remains open. With `t₀=-1`, `t₁=0`, `u₀=0`, `u'=t+1`, initial step and `min_factor` both 1, and tolerance `nextafter(0.5,0)`, every retry ends earlier but its computed step still rounds to 1. The indicator remains 0.5 until exhaustion. Cap retries by `nextafter(rejected_step,0)` as well as the endpoint ceiling, enforce strict computed-step reduction, and add this regression.

2. `kernels/time/tests/control_test.cc:297–300` — The previous exact stability-limit assertion was loosened to a `1e-15` window, contrary to OS rule 3. Preserve exact maximality under the new rounding rule by checking that advancing each interior endpoint by one double would exceed the stable limit or reach the ceiling.

3. `kernels/time/tests/control_test.cc:401–419`, `research/claims/CLM-TIME-CONTROL.yaml:23–25` — The claimed unsatisfiable jump problem admits acceptable steps. At `dt=2^-54`, adding `dt/2` to 1 rounds back to 1, giving indicator zero. Restrict the claim to the 50 attempted steps or move the jump to `[2,3]`, where even the smallest representable advance exceeds the tolerance.

**Non-blocking**

Findings 1, 3, 4 and 5 are fixed. A1’s references, A4’s hashes, scope and layer dependencies are consistent. The compiler/configuration matrix remains unverified. No builds or tests were run.

VERDICT: return
