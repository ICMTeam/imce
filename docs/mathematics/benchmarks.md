# Multiscale benchmark specifications

These are proposed experiments under ADR 0011. S7 prepares independent
references. Before implementation the lead approves equations, candidate
sets, observation operators, tolerances, refinement bands and resource
caps. Freeze cases before comparing policies. Calibrate M4 caps separately
from the M1 host decision. Each stage uses the same engine and the accounting and held-out comparisons in PLAN section 10.
Record all candidates, failures, retries, peak storage, transfers and
elapsed time from request through assessment. Count a reference lookup
used by an assessment. Separately time the exhaustive comparator campaign.
Keep oracle data out of candidate implementations, features and selection.

## A. Temporal relaxation at M1

On $0\le t\le1$ use $u'=-(u-\cos t)/\varepsilon-\sin t$, $u(0)=2$.
The difference $u-\cos t$ solves homogeneous relaxation, giving the
independent reference $u(t)=\cos t+\exp(-t/\varepsilon)$.
Use $\varepsilon=1,0.1,0.01,0.001$. The decay time and the forcing
time are distinct. Stability limits a coarse explicit step even where
an endpoint target does not resolve the initial layer.

Compare generic forward and backward Euler at several step sizes.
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

Select the method and step using stability, a calibrated error/work rule
and resource limits. Freeze disjoint calibration cases, step ladders and
positive tolerances at M0. Include a request that distinguishes stable
coarse damping from accurate early transients. Require feasible choices
to change across scales and explain them with independently measured
errors, steps, implicit work and cost. An indistinguishable timing
cannot establish a speedup. Retain the provisional 10 s and 256 MiB M1
caps pending calibration on the designated CPU host. Compare with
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
quadrature. Refine within each period and record the reference error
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

Require a verified switch between admissible fine and coarse choices as
the period or requested observable changes. Include a macro-average
request and a local-gradient request at the same period. Freeze targets
on separate calibration inputs so that the cheaper approximation can be
accepted for one and rejected for the other. If evidence cannot resolve
the crossover, keep the gate open. Adaptive or multiscale finite elements
can join after a separate unit.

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
A split integrator or reduced model adds splitting or model error only
when separately assessed. No additional application is required.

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
the translated intensities as well. In S7.1 the lead reviews the proposed
order bands and floating-point allowance before implementation.

A pre-implementation check of this test uses the Fourier mode
$\theta=2\pi/N$. For positive velocity and $r=1/2$, the one-step
amplification factors are $1-r(1-e^{-i\theta})$ and
$1-ir\sin\theta+r^2(\cos\theta-1)$. Negative velocity gives their
conjugates. After $N/4$ steps the discrete moment is
$\mathrm{Re}(G^{N/4})/4$. At 32 cells the implied absolute errors are
about 0.006696 and 0.000616, respectively. At 256 cells both meet the
tolerance in exact arithmetic. This checks that the proposed candidate
set exercises the selector. The gate requires actual timed solves.

Propose a ten-second total cap and 256 MiB peak host memory on the
designated CPU test host. These limits are provisional. Calibrate on that
host using separate inputs and record the approved values before trials.
Use separate calibration inputs and resolutions (48, 96 and 192 cells)
for a rule-based error/work estimate. Select the
lowest predicted time among candidates meeting tolerance and resources.
Run the chosen candidate and assess the exact QoI. In the benchmark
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

S7.4 tabulates the analytic mode (or the equivalent 2 by 2 matrix
exponential) independently of the IMCE steppers. Check the initial data
and the limit $A(t)\to\exp(-4\pi^2t)$. Use the kinetic oracle at every
finite scale. Retain the separate fixed-grid diffusion-limit test.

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
Keep the comparator campaign outside the user request. M4 requires two
different scheme choices across the sweep, each verified feasible, with
the observed accuracy/cost trade-off or admissibility change explaining
the switch. An unresolved crossover or missing reference remains an open
gate item. Keep all outcomes and CPU/CUDA parity evidence.
