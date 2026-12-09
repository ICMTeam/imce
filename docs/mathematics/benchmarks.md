# Multiscale benchmark specifications

These are the release-baseline experiments of ADR 0011. The nodes
CTX-REF-A to CTX-REF-D prepare independent references. Before
implementation each node specifies, and an independent reviewer checks
([OS.md](../OS.md)), the equations, candidate sets, observation operators,
tolerances, refinement bands and resource caps. Freeze cases before
comparing policies. Calibrate M4 caps separately from the M1 host
decision. Each stage uses the same engine, the evidence and cost rules of
[error-and-cost.md](error-and-cost.md) and the held-out comparisons of
CTX-H1-HELDOUT. Unit labels below (S7.1, S7.4, I1, K5, K7) come from the
earlier plan: their work now lies in the CTX-REF-*, CTX-K-*, CTX-E-* and
CTX-GATE-* nodes. Record all candidates, failures, retries, peak storage,
transfers and elapsed time from request through assessment.

The engine assesses a request with a posteriori evidence only (rule R9).
Exact solutions and references are read by the benchmark driver to
measure true errors, effectivity indices and false successes; they never
enter candidates, features, selection or the request's assessment.
Time the exhaustive comparator campaign separately. No gate requires a
method switch.

## A. Temporal relaxation at M1

On $0\le t\le1$ use $u'=-(u-\cos t)/\varepsilon-\sin t$, $u(0)=2$.
The difference $u-\cos t$ solves homogeneous relaxation, giving the
independent reference $u(t)=\cos t+\exp(-t/\varepsilon)$.
Use $\varepsilon=1,0.1,0.01,0.001$. The decay time and the forcing
time are distinct. Stability limits a coarse explicit step even where
an endpoint target does not resolve the initial layer.

Compare generic forward Euler, backward Euler and Heun–Euler 2(1) at
several step sizes. Port coefficient tables and order tests from MdeCpp
where they exist; state ownership, the residual/Jacobian interface and
the estimators are designed for IMCE.
For a perturbation the factors are $1-r$ and $1/(1+r)$ for
$r=\Delta t/\varepsilon$. Supply the implicit stage with a residual
and derivative and charge its solves. Test expected first-order
convergence for fixed scale under refinement and explicit rejection
outside its stability range. Include both layer-resolving and coarse
steps. Use declared interpolation between accepted time levels on a
fixed observation set common to every candidate for that request.
Include $t=k/100$ for $0\le k\le100$ and
$t=\varepsilon j/8$ for $0\le j\le64$ within the interval.
Assess absolute endpoint error and maximum absolute error on these
samples separately. This sampled maximum makes no continuum guarantee.
Include endpoint-only and joint-target requests.

The sampled-maximum observation is the ordered vector
$O(u)=(u(t_1),\dots,u(t_m))$ on that set, and its absolute metric
between two solutions is $\max_i|u_h(t_i)-u_{h/2}(t_i)|$. It is never
$|\max_i u_h(t_i)-\max_i u_{h/2}(t_i)|$, the difference of the two
peaks. Counterexample, computed independently: backward Euler,
$\varepsilon=0.001$, $N=10$ and $N=20$, linear interpolation. Both
curves peak at the initial value 2, so the difference of peaks is 0.
The pointwise difference is 0.484094, and the true sampled maximum
error of the $N=20$ solution is 0.903174. The estimator tests of M1
include this case and reject an estimate of zero for it.

Assess each request with global step doubling (or a multi-resolution
comparison) applied to the QoI's observation operator. With a stable
leading error term of order $p$,
$\lVert O_h-O_{h/2}\rVert/(2^p-1)$ estimates the error of the finer
solution, which is the one delivered and assessed. Delivering the coarse
solution would need the factor $2^p/(2^p-1)$ and is not done at M1. The
estimate rests on an asymptotic expansion and is reported with its
effectivity, not as a bound. The Heun–Euler
embedded difference controls local steps only and is never reported as
the global error (E5). Report effectivity per regime, including the
non-stiff, stiff and Δt/ε ≈ 1 cases, and count false successes and
false failures (E3, E4).

Select the method and step using stability, a calibrated error/work rule
and resource limits. Rank on the deterministic work model and measure
wall time alongside. Freeze disjoint calibration cases, step ladders and
positive tolerances at M0. Include a request that distinguishes stable
coarse damping from accurate early transients. Compare the selected
choice with the lowest-work feasible option measured within the searched
set; the choice may stay the same across scales. An indistinguishable
timing cannot establish a speedup. Retain the provisional 10 s and
256 MiB M1 caps pending calibration on the designated CPU host; test the
budget stop with a controlled clock. Compare with
every feasible tested option, replay and exercise an infeasible memory
cap, missing assessment and a binding clock with selection and trial
charges. Allow at most one retry within the remaining budget.
Run production timing on a real clock and report dispersion.

## B. Spatial heterogeneity at M2

On $[0,1]$ solve $-(a_\varepsilon u_\varepsilon')'=1$ with zero values
at both ends and $a_\varepsilon(x)=2+\sin(2\pi x/\varepsilon)$.
Start with periods $1/4,1/16,1/64$. Integrating once gives the positive
gradient flux convention $q=a_\varepsilon u_\varepsilon'=C-x$, where

$$
 C=\frac{\int_0^1 y/a_\varepsilon(y)\,dy}{\int_0^1 1/a_\varepsilon(y)\,dy},
 \qquad u_\varepsilon(x)=\int_0^x(C-y)/a_\varepsilon(y)\,dy .
$$

The harmonic mean of one period is $\sqrt3$ because the mean inverse
coefficient is $1/\sqrt{2^2-1^2}$. The effective solution is
$u_0=x(1-x)/(2\sqrt3)$ and $q_0=\sqrt3\,u'_0=1/2-x$.
Evaluate the finite-scale integrals by independent, period-split
quadrature. For these three integer-period cases the flux constant is
$C=1/2+\varepsilon/12$ (checked numerically to 1e-16 in the S0.2 review);
use it as a cross-check. The other reference quantities are not treated
as closed forms. Refine within each period and record the reference error
allowance relative to the smallest target. Check both boundaries and
$q'=-1$. Use finite-scale data for acceptance at every nonzero period.

Compare conservative fine-coefficient discretisation on refined meshes
with the same solver on a coarse effective medium. Charge coefficient
processing, assembly and algebraic solution. Independently evaluate
global solution error, mean solution, local gradients and flux on common
locations resolving several phases per period. Define gradient recovery,
flux convention, observation points, quadrature and norms before trials.
For the coarse strategy assess its actual outputs $u'_0$ and $q_0$
(or their discrete counterparts). A corrected gradient requires its own
declared reconstruction and cost. Compare fine-grid results with
$u_\varepsilon$, coarse-grid results with $u_0$ for discretisation,
and $u_0$ with $u_\varepsilon$ for model error, all in the requested QoI.
Measure total error directly against the finite-scale reference.
Observation points cover several phases per period: at period boundaries
$u_\varepsilon$ and $u_0$ agree exactly, so checks only there say
nothing. Independent calculations give model errors of order
$\varepsilon^2$ for the mean (about 0.66 % relative at ε = 1/4),
$\varepsilon$ pointwise and $O(1)$ for the gradient.

The main acceptance is QoI-driven selection: include a macro-average
request and a local-gradient request at the same period, with targets
frozen on separate calibration inputs. The coarse model needs computable,
QoI-related model-error evidence to be marked as meeting a target
(error-and-cost.md, M2). No switch with ε is required. A cell
harmonic-average scheme coincides with homogenisation on aligned integer
periods; it is an extension for non-aligned or non-periodic media. 1D
conclusions do not carry over to 2D. Adaptive or multiscale finite
elements can join after a separate unit.

## C. A coupled evolution problem at M3

Use one 1D reaction–diffusion equation on $[0,1]^2$ in space and time,
$u_t-(a_\varepsilon u_x)_x=-u/\delta+f$. Take the coefficient from B,
$1/\varepsilon$ an integer, $g=\sin(\pi x)+\varepsilon\sin(2\pi x/\varepsilon)$
and $b=1+\exp(-t/\delta)$. Prescribe $u(t=0,x)=2g(x)$, zero endpoint
values and the manufactured source

$$
 f=b'g-b(a_\varepsilon'g'+a_\varepsilon g'')+bg/\delta .
$$

Substitution gives the reference $u=bg$. Evaluate it independently
at fixed spatial and initial-layer observation points. Specify both
solution and gradient observations. Vary $\varepsilon$ at fixed $\delta$
and vice versa on the Cartesian product of $\{1/4,1/16\}$ and
$\{0.1,0.01\}$. Compare the diagonal pairs as a coupled path.
Refine $\Delta t$ at spatially resolved $h$ and vice versa, then compare
joint $(h,\Delta t)$ choices with a finite admissible grid of pairs.
Record algebraic residuals and control their effect on the target.
Require observed orders and a feasible joint choice within the full budget.
A split integrator adds splitting error only when separately assessed.
The manufactured source carries $O(1/\varepsilon)$ fine-scale terms, so
no reduced-model candidate is required; selection is over $(h,\Delta t)$
and the algorithm choice, reusing A and B. No additional application is
required.

## D1. Periodic free transport at M4

Use the grey two-direction free-streaming problem on the periodic unit
interval, velocities −1 and +1 with weights 1/2 each, speed one, zero
absorption, scattering and source. Both initial intensities are
$1+\tfrac12\cos(2\pi x)$. Translation gives the exact density and its
cosine moment at time $t$,

$$
\rho=1+\tfrac12\cos(2\pi x)\cos(2\pi t),\qquad
J=\int_0^1\rho\cos(2\pi x)\,dx=\tfrac14\cos(2\pi t).
$$

At $t=1/8$ compare the computed moment with $\sqrt{2}/8$. Use the
absolute scalar error with target 0.001, periodic grids of 32, 64, 128 and
256 cells and CFL 1/2. These choices give integral step counts and avoid
the exact-shift CFL of one. Use point samples at cell centres, composite
midpoint quadrature for $J$ and double precision. Check spatial error against
the translated intensities as well. In S7.1 Codex reviews the proposed
order bands and floating-point allowance before implementation.

A pre-implementation check of this test uses the Fourier mode
$\theta=2\pi/N$. For positive velocity and $r=1/2$, the one-step
amplification factors are $1-r(1-e^{-i\theta})$ and
$1-ir\sin\theta+r^2(\cos\theta-1)$. Negative velocity gives their
conjugates. After $N/4$ steps the discrete moment is
$\mathrm{Re}(G^{N/4})/4$. At 32 cells the implied absolute errors are
0.006696 and 0.0006155 to four significant digits (0.00669615442 and
0.000615510708), respectively. At 256 cells both meet the
tolerance in exact arithmetic. This checks that the proposed candidate
set exercises the selector. The gate requires actual timed solves.

Propose a ten-second total cap and 256 MiB peak host memory on the
designated CPU test host. These limits are provisional. Calibrate on that
host using separate inputs and record the approved values before trials.
Use separate calibration inputs and resolutions (48, 96 and 192 cells)
for a rule-based error/work estimate. Select the lowest predicted cost
among candidates meeting tolerance and resources, ranking on measured or
calibrated time only where candidates differ by more than the timing
dispersion (error-and-cost.md section 5).
Run the chosen candidate; the engine assesses the selected solution's
QoI from a posteriori evidence, and the benchmark driver computes its
true error against $\sqrt2/8$ separately (R9). In the benchmark
also run every candidate independently to identify the cheapest tested
feasible choice. Keep those comparator timings separate from the cost of
one user request. A record includes selection, trial, execution and
assessment time. Allow at most one retry within the remaining budget.
Run a restrictive memory case that rejects both strategies before
dispatch, a case with no admissible error assessment and a replay.
Add a binding time-limit fixture with a controlled monotonic clock that
charges selection and a trial before dispatch. Measure production cost
with a real clock. Report median and dispersion over repeated independent
requests, timer resolution and any indistinguishable timings. Keep the
whole calibration problem group out of the independent learning test set.

## D2. Scattering across kinetic regimes at M4

Catalogue a periodic, grey two-direction transport case on the unit
interval. For velocities $v=\pm1$ with weights $1/2$, use
$\partial_t f_v+(v/\varepsilon)\partial_x f_v
=(\rho-f_v)/\varepsilon^2$, with $\rho=(f_++f_-)/2$.
Start both directions at $1+\tfrac12\cos(2\pi x)$. At $t=1/32$ compare
the density cosine moment with $A(t)/4$. The independent kinetic oracle
is the closed-form solution of

$$
 A''+A'/\varepsilon^2+(2\pi/\varepsilon)^2 A=0,\qquad A(0)=1,\ A'(0)=0.
$$

S7.4 tabulates the analytic mode and the equivalent 2 by 2 matrix
exponential independently of the IMCE steppers and cross-checks them.
Critical damping occurs at $\varepsilon=1/(4\pi)\approx0.0796$: the
mode oscillates for ε = 1 and 0.1 and is overdamped for 0.01. In the
S0.2 checks at $t=1/32$ and relative distances $10^{-3}$ to $10^{-9}$
on both sides of the critical value, against a 60-digit matrix
exponential, the accuracy of double precision depended on how the
closed form is written. The direct two-root combination
$(\lambda_2e^{\lambda_1t}-\lambda_1e^{\lambda_2t})/(\lambda_2-\lambda_1)$
gave a largest relative error of $3.4\times10^{-14}$ in one
implementation and $1.4\times10^{-12}$ in the independent review. The
factored form
$A=e^{\mu t}\bigl(\cosh st-\mu t\,\tfrac{\sinh st}{st}\bigr)$,
with $\mu=-1/(2\varepsilon^2)$ and
$s^2=(1-4\pi\varepsilon)(1+4\pi\varepsilon)/(4\varepsilon^4)$
(cosine and sine for $s^2<0$), gave $5.6\times10^{-16}$ in both. It
fails towards the diffusion limit: at ε = 0.004 and $t=1/32$,
$st=975.328$ and binary64 `cosh` overflows, although $A$ is finite.

**Evaluator.** S7.4 evaluates $A$ in binary64 in three regimes, with
$\omega=2\pi/\varepsilon$, $\mu$ and $s^2$ as above (the factored $s^2$
avoids cancellation near critical damping):

| Regime | Formula | Why it is stable |
|---|---|---|
| $s^2<0$, $\sigma=\sqrt{-s^2}$ | $A=e^{\mu t}\bigl(\cos\sigma t-\mu t\,\operatorname{sinc}(\sigma t)\bigr)$ | Bounded terms |
| $s^2\ge0$, $st\le1$ | $A=e^{\mu t}\bigl(\cosh st-\mu t\,\operatorname{sinhc}(st)\bigr)$ | $-\mu t>0$: a sum of positive terms; no overflow for $st\le1$ |
| $s^2\ge0$, $st>1$ | $\lambda_2=\mu-s$, $\lambda_1=\omega^2/\lambda_2$, $A=\bigl(-\lambda_2e^{\lambda_1t}+\lambda_1e^{\lambda_2t}\bigr)/(2s)$ | Both exponents are $\le0$; $\lambda_1=\mu+s$ comes from $\lambda_1\lambda_2=\omega^2$ without cancellation; the second term is at most $e^{-2}$ of the first |

Here $\operatorname{sinc}x=\sin x/x$ and $\operatorname{sinhc}x=\sinh x/x$,
each by its Taylor series $1\mp x^2/6+x^4/120\mp\dots$ for $|x|<10^{-3}$.
At $s=0$ the second row gives the critical solution $e^{\mu t}(1-\mu t)$.
Checked in S0.2 against an 80-digit scaling-and-squaring matrix
exponential (Python `decimal`) at $t=1/32$, for each binary64 ε:

| ε | Regime | $st$ (or $\sigma t$) | $A(1/32)/4$ | Largest relative error of $A$ |
|---|---|---:|---:|---:|
| 1, 0.1 | oscillatory | 0.196, 1.189 | 0.2452459380, 0.08342433618 | $3.0\times10^{-16}$ |
| 0.01 | overdamped, scaled | 155.011 | 0.07273613736 | $1.9\times10^{-16}$ |
| 0.004 | overdamped, scaled | 975.328 | 0.07279248799 | $1.1\times10^{-16}$ |
| 0.001 | overdamped, scaled | 15623.8 | 0.07280256162 | $1.2\times10^{-16}$ |
| $(1\pm10^{-k})/(4\pi)$, k = 3…9 | both sides of critical | $1.1\times10^{-1}$ to $1.1\times10^{-4}$ | 0.07349036 to 0.07353619 | $5.3\times10^{-16}$ |
| 241 values, $10^{-3}\le\varepsilon\le1$, and 101 around $st=1$ | all | — | — | $8.8\times10^{-16}$ |

At $st=1$ ($\varepsilon\approx0.074413$) the two overdamped rows differ by at most $1.2\times10^{-15}$ relative.

The limit value is $e^{-4\pi^2/32}/4=0.07280323330$. A plain Taylor
scaling-and-squaring matrix exponential in double precision stayed
within $10^{-12}$ in the near-critical checks. Set the S7.4 cross-check
tolerance from a high-precision reference rather than from either
double-precision form. Exactly at $\varepsilon=1/(4\pi)$ the two-root
form is 0/0; the evaluator above is finite there, but do not use that
value as a test point. Check the initial data and the limit
$A(t)\to\exp(-4\pi^2t)$. Use the kinetic oracle at every finite scale.
Retain the separate fixed-grid diffusion-limit test.

S7.1 sets the reference scales below for the S7.4 export. At M3 specify
the K5/K7 units and freeze the sweep (include
$\varepsilon=1,0.1,0.01$), resolutions, steps, common absolute tolerance,
device and resource caps, repeat count and cost comparison rule. Include
three distinct compositions: explicit transport and scattering, explicit
transport with implicit collision (IMEX), and a verified diffusion-AP
micro–macro discretisation. AP is a property of the last composition;
it may itself use IMEX. Cards state each scheme's actual stability and
scale restrictions.

K7 runs the I1 selector from a benchmark target outside L2. If the
frozen sweep adds scales, K7 regenerates and hashes those references
with the independent S7.4 evaluator before any solver comparison.
Evaluate all admissible
candidates independently under identical conditions. Report rejections,
reference errors, whole-request wall time, peak host/device memory and
cost relative to the cheapest tested feasible strategy. Charge selection,
trials, transfers, retries and assessment to the policy that used them.
Keep the comparator campaign outside the user request. M4 requires an
assessed, verified feasible choice at every scale of the sweep, explained
by the observed accuracy/cost trade-off or admissibility. A change of
scheme across the sweep is expected but not required. An unresolved crossover or missing reference remains an open
gate item. Keep all outcomes and CPU/CUDA parity evidence.
