# Wall fuel (X-tau) parameter identification

Working notes for measuring the wall-wetting parameters (tau, beta) on a running engine instead of
guessing them. Branch: `wall-fuel-tuner`. Code: `firmware/controllers/algo/wall_fuel_tuner.{h,cpp}`,
tests: `unit_tests/tests/ignition_injection/test_wall_fuel_tuner.cpp`.

Status (2026-12-04): the single-point procedure (staircase -> spark cuts -> tones, results in RAM) is
built and recovers tau/beta within ~6 % in simulation, for a shared sensor, a realistic sensor (two lags,
rich/lean slopes, injector offset) and MR2-style runner sensors. Not yet run on an engine.
Temperature/MAP coverage comes later.

## 1. The model being identified

FOME's correction (`WallFuel::adjust`) inverts a per-cylinder, per-cycle film model:

- each cycle a fraction **beta** of the injected fuel lands on the wall,
- a fraction **(1 - alpha)** of the film leaves it, with alpha = exp(-Tc / tau), Tc = 120 / rpm,
- delivered = (1 - beta) * injected + (1 - alpha) * film.

As a transfer function, injected fuel to delivered fuel, with z = e^{jwTc}:

    F(jw) = (1 - beta) + beta (1 - alpha) z^-1 / (1 - alpha z^-1)

which tends to (1 + (1 - beta) jw tau) / (1 + jw tau) as the cycle gets short. The continuous form is
*not* good enough at idle, where a cycle (150 ms at 800 rpm) is comparable to tau: fitting it biased
beta from 0.30 to 0.45 in simulation. The fit uses the per-cycle form at the measured rpm, so it returns
exactly the values the correction needs.

What the wideband sees adds the exhaust path: H(jw) = gain * S(jw) * F(jw), where S is transport delay,
exhaust mixing and sensor response.

## 2. Procedure (single point)

Hold a steady operating point (warm idle, or a held cruise), closed-loop fuel and wall wetting off,
purge off. Air must be constant, or measured: freeze idle air/timing, or reference everything to
commanded fuel / measured airmass (MAF). Then:

1. **Gain - fuel staircase.** Fuel multiplier through 100, 110, 90, 105, 95, 100 % (non-monotonic so
   slow drift cancels, return to 100 measures what's left). Hold each step for 5 tau + delay, average
   lambda over the rest. Plot 1/lambda against the multiplier: the slope at the operating point is the
   DC gain, curvature shows rich/lean asymmetry and whether the dynamic amplitude is in the linear range.
2. **Sensor response - single spark cuts.** Cut one spark every ~2 s, rotating cylinders, ~30 events.
   Ensemble-average lambda over the period, subtract the baseline, normalise by area. The result is the
   exhaust + sensor impulse response, measured directly (not modelled), at this operating point.
3. **Film - tones.** Square wave (odd harmonics) or multisine fuel perturbation, +/-6 %. Correlate
   lambda and the perturbation against each tone to get H(jw). Divide out gain * S and fit tau and beta
   only.

All three at the same rpm/load, back to back. Results held in RAM; nothing goes in the tune.

### More than one lambda sensor

Each sensor only sees the cylinders that feed it: a single-runner sensor (the MR2 has two, thought to be on
cylinders 3 and 4) sees one cylinder, a V8 bank sensor sees four. So everything is per sensor:

- **Step 2 is a map first.** Phase A: cut each cylinder a few times and record the response area and delay
  at every sensor - which cylinders feed which sensor, including partial responses through the collector or
  reversion. This also checks `cylinderBankSelect` (the MR2 tune has 1, 2 -> bank 1 and 3, 4 -> bank 2; if
  the sensors are on runners 3 and 4, bank 1's closed loop is trimming from another cylinder's exhaust).
  Phase B: cut only cylinders that feed a sensor, more times, and accumulate per sensor. Rotating through
  every cylinder would still give the right per-sensor shape (non-feeding cylinders add zeros), just with
  more noise for the time spent.
- **Steps 1 and 3 give a result per sensor.** A single-cylinder sensor gives that cylinder's tau/beta with no
  mixing (the per-cycle model is exact for it); two sensors give two independent results - agreement is a
  check, a difference is real port-to-port or injector variation. The gain per sensor includes its own
  cylinders' injector offsets.
- **Aliasing.** A sensor sampling one cylinder sees one exhaust pulse per cycle, so the highest usable tone
  is rpm / 240 (3.75 Hz at 900 rpm). Tones above it fold down onto lower ones (the multisine's 5.5 Hz lands
  at 2.0 Hz, next to its 2.1 Hz tone). Cap the tones from the slowest-sampled sensor in the phase A map; the
  conservative default is the per-cylinder rate (a crossplane V8 bank's 4 events per cycle aren't evenly
  spaced).

### What's built

Console `wwtune <amplitude> <halfPeriodMs> <periods>` (band-limited square wave) or `wwtunems <amplitude>
<periods>` (multisine) runs the whole sequence (~2.5 min at defaults). Results are in
`WallFuelTuner::getResult()` and on the console:

- As it runs, timestamped from the start:
  - each phase start;
  - lambda per sensor at each staircase step;
  - every spark cut with its response area per sensor, or why it was missed (spark never skipped, or no
    injection to time it from);
  - the cylinder map, one line per sensor, with a `cylinderBankSelect` check;
  - the chosen tones and their cap;
  - mean lambda for each tone period.

  Progress lines carry the rpm range since the previous line.
- At the end, per sensor:
  - tau and beta with one-sigma error bars, their correlation, fit RMS, and a warning when tau is poorly
    determined;
  - gain (overall, rich, lean, drift);
  - path delay;
  - each tone's measured response, the path, the film they imply and the fitted film;
  - the averaged cut response in 16 ms bins.

  It's printed 8 lines per slow callback, and the fits run one sensor per slow callback. Both run in the
  main loop, and the console's 24 line buffers can't drain until it yields, so a long burst loses lines on
  the ECU (the unit tests print everything regardless). For the same reason the free sensor fit (27 ms on
  a PC, likely ~1 s on an F4) is no longer run on the ECU; `fitWallModel` stays as a tested pure function.
- `chprintf` prints `%.0f` with 9 decimals (precision 0 means "default") and truncates rather than
  rounds, so the tuner formats integers with `%d`.

- Hooks: `InjectionEvent::onTriggerTooth` reports when each cylinder's fuel is latched; `spark_logic.cpp`
  asks the tuner whether to skip a spark. Each cut's response is timed from that cylinder's injection, so it
  carries the injection-to-exhaust delay the fuel path has; no angle maths.
- Map: cylinders at >= 5 % of the largest cut response at a sensor are part of its path (reversion through
  the collector is real and shifts the timing: leaving out a 10 % neighbour cost ~6 ms of apparent lag and
  11 % of tau); >= 50 % "mainly feeds" it, used for the bank check and the tone cap.
- Tones: odd harmonics only, capped at 0.9 x the sampling rate of the slowest sensor (one exhaust pulse
  per cycle per main cylinder: rpm/240 Hz Nyquist for a runner sensor). Both matter, found in the harness:
  - lambda ~ 1/fuel, so the perturbation's square makes products at sums and differences of tone pairs.
    The prototype's Fibonacci tones (1, 2, 3, 5, 8, ...) put every one of those on another tone: 1-3 %
    errors at the low tones. Sums/differences of odd harmonics are even, so they miss every tone.
  - A plain square wave has harmonics above a runner sensor's Nyquist that fold back beside the tones,
    giving opposite beta errors on the two sensors (0.34 / 0.27). The square wave is now its Fourier series
    cut off at the cap.
- Fit: with gain and path measured, the residual is H - P - beta P (W - 1). The fit runs a 10-point grid
  in ln tau (beta solved in closed form at each node) to find the basin, then Levenberg-Marquardt on
  (ln tau, beta) with analytic derivatives. W and dW/dalpha are rational in alpha = e^(-Tc/tau), so
  after one e^(-jw Tc) per tone there's no transcendental in the loop. It converges quadratically:
  13-16 passes over the tones, against 50-62 for the earlier grid + pattern search, and reaches 0.01 %
  of the true minimum where the pattern search sometimes stalled at 0.03-50 %.
- Error bars: covariance = residual variance x (J'J)^-1, with the tone weights (excitation power) as
  relative inverse variances. A Monte Carlo test checks them against the scatter over 400 noisy fits
  (within 25 %). They measure noise only: in the end-to-end harness the tau error (0.002-0.017) is
  mostly systematic and often several sigma (0.003-0.007), so a small sigma means "repeatable", not
  "right". With no film, J'J is singular and tau's sigma is reported as NaN with a warning.

End-to-end harness (`WallFuelTunerE2e.*`): real tuner module, real `getRunningFuel`, real
`WallFuel::adjust`/`WallFuelController`, and a simulated 4-cylinder engine with per-cylinder injection,
spark and exhaust events, the true per-cycle film, sensors seeing configurable cylinder mixes with
per-cylinder transport delays, two-lag sensors, rich/lean slopes, an injector offset and a misfire that
reads lean by an amount the tuner doesn't know. Pass: tau within 10 %, beta within 0.04, and the fitted
values in the real correction remove >= 85 % of the fuel error of a 15 % fuel step.

| Scenario (true tau 0.25, beta 0.30, 900 rpm) | fit tau, beta | free-sensor fit (before removal) | residual film error |
|---|---|---|---|
| shared sensor, single lag, square | 0.236, 0.310 | 0.329, 0.107 | 5 % |
| shared sensor, multisine | 0.244, 0.294 | 0.986, 0.040 | 4 % |
| realistic: two lags, slopes 0.95/1.03, +2 % injector offset, uneven transport | 0.248, 0.314 (gain 0.958) | 1.309, 0.079 | 4 % |
| runner sensors on cyl 2 and 4, 10 % reversion, square | 0.243, 0.309 / 0.242, 0.304 | 0.299, 0.166 | 3 % / 3 % |
| runner sensors, multisine | 0.233, 0.302 / 0.235, 0.307 | 0.334, 0.136 | 5 % / 5 % |

### Not built yet

- Freezing idle air/timing, or referencing fuel to measured airmass: the harness holds air constant.
- Cold films: the staircase settles for half a step (1.5 s with the square wave defaults), too short for a cold
  tau; the defaults are for the hot point.
- Console commands are registered in `commonInitEngineController()` behind `!EFI_UNIT_TEST`, which the
  repo rules don't allow.
- Batch/simultaneous injection: the injection hook reports the event's own cylinder only.
- A misfire spike much smaller than the harness's (+50-80 % lambda) makes the map noisier; the 5 %
  contribution threshold may need raising on a real engine with cycle-to-cycle variation.

### Car runs

**Run 1, 2026-12-04, MR2 (Atlas), `wwtune 0 0 0`.** Log: `tuning/wwlog.txt`.
- **Result:** the ECU halted at the end of collection, which stopped the engine. The cause was a stack overflow:
  the fit runs on the main loop (1 KiB stack, guard pages on), and `fitSensor` with `fitWallFilm` inlined took
  about 1.5 KiB. The fit's arrays are now static, and the frame is about 340 B. Unit tests can't see this: check
  `threadsinfo` (MainLoop free stack) on the ECU after a run.
- **Conditions:** not hot. rpm 1440 -> 1120 over the run as the idle target came down with CLT, and lambda drifted
  from 0.89 to 0.96 as warm-up enrichment decayed. The tune still had closed-loop idle and the idle timing PID on.
- **Gain:** rich 0.98 / 0.89, lean 0.83 / 0.61 (lambda 1 / 2). The steps were probably too short for a warm-up
  film, and air may have moved on the lean step (rpm dipped to 1283).
- **Spark cuts:** weak. Mean cut area +/- SE, in lambda*ms (19 cuts; 3 on cyl 1), with per-cut sd 5-9:

  | | cyl 1 | cyl 2 | cyl 3 | cyl 4 |
  |---|---|---|---|---|
  | lambda 1 | -2.7 +/- 1.2 | **+2.8 +/- 1.5** | -3.8 +/- 1.2 | -4.7 +/- 2.0 |
  | lambda 2 | -2.6 +/- 4.8 | -1.7 +/- 1.7 | **+8.5 +/- 1.5** | -0.3 +/- 2.0 |

  - 3 map cuts per cylinder can't map at this noise: cyl 4 was marked as feeding lambda 2 (79 %) from one cut.
  - Lambda 1 on cyl 2 is about 2 sigma.
  - The negative areas on other cylinders are unexplained.
  - Suspects: a rich baseline (lambda 0.89), and E85. The probe relies on the LSU reading an unburned slug lean,
    which needs the HC in it to diffuse more slowly than the O2.

### Offline check from a datalog (2026-12-04)

`.claude/skills/log-analysis/scripts/ww_fit.py` is an offline estimate from ordinary transients, adapted from SAE
2003-01-1054 (di Gaeta et al.). It fits the same per-cycle film as FOME, plus delay, sensor lag and a static
gain against MAP. The air comes from MAP (speed-density, calibrated against the raw MAF), never from the ECU
airmass: a filtered MAF airmass lags the way a film does.
- **Checks:**
  - It recovers a known film planted in a real log's fuel and air (beta 0.3-0.8, tau 0.2-0.8 s) to within
    0.03 in beta, but only when the air timing (`--intake-lag`) is right.
  - Half a cycle wrong fits as a spurious fast film: beta 0.5-0.9 with tau 0.04-0.07 s.
  - Fitting the timing as well pulls beta low.
  - From the firmware timing it's about 0.4 cycle: closed-valve injection at 280-310 deg after firing TDC,
    then the logged MAP window average.
- **`tuning/maf_filt_log.mlg`:**
  - Conditions: neutral blips, hot (CLT 92-99), 1000-3100 rpm, 18-50 kPa, WW off, `mafFilterParameter` 500
    then 650 from about 38 s.
  - It finds the switch on its own: the ECU airmass matches 500, then 650. The best value against the MAP air
    is about 600 in both halves.
  - With no film, the model already reproduces most of each spike: lean on the rise, rich after. The fuel
    follows the MAF estimate, and the air follows MAP.
  - A slow film is rejected. With the film held at beta 0.8 / tau 0.3 (the idle tuner's diagnostic result),
    the rms is 2.1-2.2x the best fit; at beta 0.5 / tau 0.3 it is 1.65-1.7x.
  - What's left fits as tau 0.04 s, under one engine cycle. That is timing, not a compensable film.
  - So the cylinder-specific tail behind the tuner's beta 0.8 is probably not film.
  - Caveats: these are neutral blips, so rpm swings with load, and the speed-density fit is 12% rms against
    MAF. The static gain is -9% per 10 kPa, leaner at low MAP, and lean at under 23 kPa on lift-off is
    probably misfire or injector small-pulse error. The 500 half's fits are unstable (sensor lag 400 ms), and
    its rich dips after each blip are deeper than any variant predicts.
  - Better input: in-gear tip-ins at nearly constant rpm, 30 -> 70+ kPa, held 2 s, then lift.

- **`tuning/2026-12-03_20.40.37.mlg`** (18 min road drive, CLT 82-89, `mafFilterParameter` 150, closed loop
  on):
  - What was fitted: 634 s, after leaving out overrun below 22 kPa (lambda pegged at 2.0: misfire or small
    pulses, not film) and cam above 3 deg (MAP knots 20-70 kPa only).
  - Air calibration: 6% rms against MAF. The tool finds the ECU filter at 150 (0.7% rms).
  - The best filter against the MAP air is about 600 again (8.6% rms; 150 gives 19%).
  - Slow film rejected again, on both sensors: beta 0.8 / tau 0.3 gives 2.1x the best rms, 0.5 / 0.3 gives
    1.5x.
  - As good as the best fit: beta 0.3 / tau 0.1 s, or no film at all (1.03x). Fitting the air timing too
    gives 0.6-0.9 cycle, with beta 0.12-0.17 and tau 0.06-0.13 s.
  - The in-gear tip-ins at about 2400 rpm (691 s, 732 s: 27 -> 58 kPa) only reach lambda 0.89-1.06, and the
    no-film model tracks them.
  - Static gain: lean at the 20 kPa knot (1.37-1.43), and about 5% rich at 55-70 kPa against 40 kPa.
- **What the two logs bound (hot, E85):** the film is not zero, it is small and fast.
  - Consistent with the logs: beta 0.2-0.5 at tau ~0.1 s, or beta 0.2-0.3 up to tau ~0.2 s. On the 27 -> 58 kPa
    tip-ins, beta 0.3 / tau 0.1 adds only 3-5% lean, which can't be told apart from timing or sensor lag.
  - Ruled out: tau >= 0.3 s with beta >= 0.5, which would add 11-20% lean on every tip-in.
  - Plausible causes: hot walls, ethanol boiling at 78 C (gasoline's heavy ends make most of a hot film), and
    closed-valve injection onto the back of the intake valve. Expect a much larger film cold.

### Cool blips, 19-27 C (2026-12-07 log, WW tables on)

`ww_fit.py` now reads `Fuel: Wall correction` when it's in the log, so the fitted plant gets what the
injectors actually delivered whatever wall model was on. Details in `mr2_startup_tuning.md` Log 8.
- Best constant fit: beta 0.5-0.7 / tau 0.3 s (MAP air), beta 0.3 / tau 0.4-0.5 s (ECU air). Both say
  tau ~0.3-0.5 s at 20 C, not the 0.9 s in the tables; tau 0.1 and 1.0 are both clearly worse.
- gen3's MAP multipliers don't improve the fit here. With beta0/tau0 refitted, a MAP dependence of
  gen3's shape scaled by k (0 flat, 1 gen3): beta k=1 fits 1.10x worse, k=1.5 1.18-1.22x; tau k=1 is
  1.08x worse (L1) or 1.00x (L2). At ~20 C the data prefers no strong MAP effect on beta, and can't tell
  for tau. Blip MAP 27-70 kPa near transients, corr(MAP, rpm) -0.37.
- The 8 C catches can't answer it: one 85 -> 30 -> 45 kPa sweep per start, with rpm, time since start,
  post-crank decay, the pump-down airmass under-read and the unknown cranking film all moving at once.
- Too long a tau overstates the film (mg), and the model then over-removes fuel on every tip-out: at
  24 C it injected 27-42% of desired for 1.6 s after a blip and stalled the engine.
- In the first ~3 s after a cold (8 C) catch, a fixed beta/tau plant doesn't reproduce the lambda at
  all, and the wall model fights the post-crank table there. See Log 8.

## 3. Outputs and their sensitivities

| Output | Meaning | Used by |
|---|---|---|
| tau | film evaporation time constant | the correction (`wwaeTau`, `wwTauCltValues`) |
| beta | fraction of injected fuel deposited | the correction (`wwaeBeta`, `wwBetaCltValues`) |
| gain | relative lambda change per relative fuel change, ideally 1 | step 3 normalisation; diagnostic |
| sensor response | exhaust transport + mixing + wideband | step 3 deconvolution; byproduct |

**What an error costs.** Residual film error after a 15 % fuel step, relative to no correction:

| | tau -20 % | tau +20 % | beta +/-0.05 | beta -0.1 |
|---|---|---|---|---|
| warm idle | 14 % | 15 % | 17 % | 33 % |
| cold idle | 19 % | 19 % | 9 % | 18 % |
| warm cruise | 17 % | 17 % | 20 % | 40 % |

A 20 % tau error costs about the same as a 0.05 beta error. Warm, beta matters more (it's small and the
correction divides by 1 - beta); cold, tau does.

**Noise is not the limit.** Fisher-information 1-sigma with 30 s of averaging and +/-0.004 lambda noise:
tau +/-0.002 s, beta +/-0.006 (warm idle). Even +/-0.02 lambda gives +/-0.01 s and +/-0.03.

**Correlation is.** With the sensor modelled as delay + one lag:

| correlation | warm idle, square | warm idle, multisine | warm cruise | very cold |
|---|---|---|---|---|
| beta / sensorTau | -0.98 | -0.96 | -0.98 | -0.77 |
| tau / beta | -0.84 | -0.56 | -0.93 | -0.75 |
| sensorTau / deadTime | -0.88 | -0.84 | -0.85 | -0.85 |

Strongly correlated parameters absorb model error, and fitRMS stays small while they do. Simulated
model errors at warm idle (true tau 0.25, beta 0.30):

| model error | fitted tau, beta |
|---|---|
| wideband is two lags (0.05 + 0.04 s), not one | square 0.264, 0.24; multisine 0.324, 0.17 |
| wideband reads 1 % high (gain 1.01) | 0.226, 0.34 |

Hence steps 1 and 2: knowing the gain and the measured sensor response leaves only tau and beta to fit,
cuts beta's noise error ~7x, and removes the bias from a wrong sensor model.

### Why each is easy or hard

- **tau - easy.** It sets the slow tail, ~0.1-1 Hz, below the wideband's ~2 Hz corner. Harder when tau
  approaches the sensor lag (warm cruise), when the test is shorter than 4-5 tau, or when air or coolant
  temperature drifts during the test.
- **beta - hard.** It's the instant deficit, visible only as the drop in high-frequency gain, exactly
  where the sensor's own lag also drops it. Large beta (cold) is easier. Square waves are more robust than
  multisines here because their power is at low frequency (1/k^2), where sensor shape matters least.
- **delay - easy but meaningless** on its own; trades against the sensor lag.
- **sensor lag - unreliable** as a number: it's a first-order stand-in for something that isn't.

### What sets the DC gain

Gain = -(d lambda / lambda) / (d fuel / fuel). Ideally exactly 1, including the 1/fuel nonlinearity for
a square wave. Scale errors (injector flow, a wideband reading proportionally lean) cancel. Offsets
don't:

| source | gain |
|---|---|
| injector dead-time / small-pulse error delta | m / (m + flow * delta), e.g. 0.02 ms on a 2 ms idle pulse = 1 % |
| fuel not from the injectors (purge, crankcase) | m_inj / (m_inj + m_other) |
| wideband offset, or different rich/lean slopes | sensor slope around lambda 1 (rich side depends on fuel H/C) |
| air moving with fuel (idle loop reacting to torque) | biases mostly the lowest tones |

A gain away from 1 is itself diagnostic: staircases at two pulse widths separate an injector offset (larger
relative effect at small pulses) from a wideband error (independent of pulse width).

### Spark cut as the sensor probe

A cut spark leaves the fuel film untouched (injection and evaporation carry on), so the lambda pulse it
makes goes only through transport, mixing and sensor. Caveats:

- Spike size is uncalibrated: the slug is unburned stoichiometric mixture; an LSU reacts O2 and HC on its
  electrode but HC diffuse more slowly, so it reads lean by a fuel-dependent amount. Use shape only
  (normalise by area).
- It's a large-signal event; check it stays in the controller's linear range.
- Afterburn in a hot manifold at retarded idle timing can shrink and distort it.
- One-event torque loss: small rpm dip, small air change.
- Each cylinder has its own path to the sensor, and may not reach a given sensor at all: see "More than one
  lambda sensor" above.
- Transport delay scales with exhaust flow: measure at the test operating point.
- The fuel path has an extra ~1 cycle (injection to that cylinder's exhaust) the spark path doesn't;
  computed from injection timing and rpm.

Hook point for the cut: `spark_logic.cpp`, next to the existing `softSparkLimiter.shouldSkip()` checks.

## 4. How tau and beta vary across the operating range

### tau

Evaporation flux is roughly h_m * Y_s: h_m the gas-side mass transfer coefficient (~ port airflow^0.8),
Y_s the fuel vapour fraction at the film surface ~ p_vap(T_wall) / MAP. While vapour pressure limits:

    tau ~ MAP / (h_m * p_vap(T_wall))

- **Temperature.** p_vap follows Clausius-Clapeyron. Ethanol: 5.8 kPa at 20 C, 10.4 at 30, 17.8 at 40,
  29 at 50; 1.65-1.8x per 10 C. Gasoline is a blend and the film becomes rich in heavy ends: slow tail
  when cold.
- **Hot floor.** Once p_vap exceeds manifold pressure the film boils; evaporation is then limited by heat
  from the wall and the hot back of the intake valve. Ethanol boils at ~54 C at 35 kPa, 78 C at 100 kPa.
  A 90 C / 35 kPa point on E74 is well inside the boiling regime: it measures the floor.
- **Form:** tau(T) ~ tau_floor + A * MAP * exp(dH / (R T)). The hot point gives tau_floor; A (film
  area, mass transfer) is unknown and needs a cold measurement. Pure vapour-pressure extrapolation from
  90 C to 20 C gives ~28x (0.25 -> 7 s), too long, because the hot point isn't vapour-pressure limited.
- **MAP.** Cold: tau ~ MAP. Hot: weak, until MAP passes the fuel's boiling pressure at the wall
  temperature, then tau jumps. FOME's separate CLT and MAP curves multiply, which can't represent a MAP
  effect that changes with temperature.
- **rpm** (through h_m): tau shortens roughly with airflow^0.8. Not in the tables; tau in seconds only
  converts between rpm and cycles.
- **Wall vs coolant temperature.** The tables use CLT; the intake valve is far hotter once warm and is
  heated by load.
- **Fuel.** Ethanol content changes both vapour pressure and evaporative cooling; E85 is much slower cold
  than gasoline. No flex axis in the tables.
- **Range.** `wwTauCltValues` tops out at 2.5 s; a cold E74 tau may exceed it.

### beta

No first-principles law, only directions:

- **Falls with temperature**: hot walls and valve flash impinging fuel off within the cycle (counted as
  not deposited). Levels off warm.
- **Rises with MAP**: at low MAP the spray flash-boils into fine droplets that follow the air; at high MAP
  more stays liquid.
- **Injection timing**: closed-valve injection onto the hot valve vs open-valve into the airflow.
  A table measured at one injection timing doesn't carry over.

Rough literature orders for port injection: warm beta 0.1-0.3, tau 0.1-0.3 s; cold (~20 C) beta 0.5-0.8,
tau 1-3 s.

### What one hot point gives

The warm ends of both CLT curves (tau_floor, beta_min) - the region the car is driven in. The cold end is
still a guess; the most useful second point is cold (~20-30 C, right after a cold start, same idle
airflow). Hot + cold + the physical form fills the CLT curve better than straight-line interpolation. A
second hot point at higher MAP mostly tells you whether the film has left the boiling regime.

### Intake valve temperature model (2026-12-05, first cut, uncalibrated)

The spray is aimed at the valves, so CLT is a poor axis: what matters is the temperature of the valve
under the spray. GM gen4 indexes its film tables by a modelled valve temperature. Lumped model of one
2AR intake valve head, replayed over logs with `scratchpad/ww/valve_temp.py` (not kept in the repo):

`C dT/dt = hg (T_gas - T) - G_seat (T - T_seat) - G_port (T - IAT) - G_stem (T - CLT) - Q_fuel`

| Term | Value | Basis |
|---|---|---|
| C | 13.5 J/K | ~28 g (36.5 mm head + lower stem), cp 0.48 J/gK |
| hg | 0.075 x m_cyl^0.8 W/K, T_gas 1000 C | m_cyl = cylinder air in g/s; ~120 W per valve at cold idle, ~800 W at WOT |
| G_seat | 2.0 W/K | 2 mm x pi x 34.5 mm seat, ~15 kW/m2K contact, closed ~65% of the cycle |
| T_seat | CLT + 0.04 K/W x Q_gas | seat insert runs a little above coolant |
| G_port | 0.17 x m_cyl^0.8 W/K, to IAT | charge flow over the tulip |
| G_stem | 0.1 W/K | stem to guide, small |
| Q_fuel | 80% of the spray hits the valve; sensible heat (2.4 J/gK) up to the boiling point, then evaporation (720 J/g for E74) limited by both the fuel arriving and 15 W/K x superheat | boiling point = ethanol at MAP - 3 K (~54 C at 40 kPa, 75 C at 100 kPa) |

Results:
- **Time constant C/G is ~5-7 s.** The valve follows load within ~15-20 s; it is not the slow part.
- **Hot road log (CLT 82-89 C):** valve ~95-110 C. There is more heat than the impinging fuel needs to
  evaporate (evaporating fraction 1.0), consistent with the small fast film the logs show hot.
- **Cold idle (CLT 8-12 C, ~28 kg/h, ~20 mg/cyl):** the valve rises to E74's boiling point at manifold
  pressure in ~15-20 s and then sticks there. Evaporation soaks up all the surplus heat, and only ~35% of
  the fuel landing on it evaporates. The valve stays heat-limited until the head warms, so the cold-film
  regime lasts the whole cold warm-up at light load, not just the first minute.
- **E74 matters here:** ~1.5x the fuel mass and ~2x the heat per gram vs gasoline, so evaporative cooling
  of the valve is ~3x gasoline's. Without fuel cooling the cold-idle valve would sit ~10 K higher, hot
  cruise 10-40 K higher.
- **Uncertainty is about 2x in the gas-side heat,** and that spans the regime boundary: x0.5 gives a
  cold-idle valve of ~35 C (below the boiling point, nothing evaporates), x2 gives ~85 C (well above it).
  Doubling the seat conductance takes ~12 K off. Hot, the base case is probably at the low end of
  published intake-valve temperatures.

**Not identifiable from what the car can measure.** Lambda gives beta/tau, poorly (hot, beta is only
bounded to 0.2-0.5); beta/tau depend on valve temperature through a second unknown function; and the
valve model's parameters trade against each other (gas-side heat vs seat conductance vs T_gas). A
"collapse onto one curve" fit would be fitting noise. Real calibration needs an instrumented valve
(telemetry or linkage thermocouple) or one-shot peak indicators (templugs, thermal paint) on a teardown.

Use it as a prior for structure only, not as a firmware model:
- The valve lag (~5 s) is short, so static axes are enough; no time-since-start or valve-temperature state.
- The axes that matter are CLT (seat sink), airflow (heat in) and MAP (boiling point). That is GM gen3's
  CLT x MAP tables plus airflow scalers, which FOME mostly already has.
- Cold, at light load, the film should depend strongly on airflow, because evaporation is heat-limited
  there. Cold tables fitted at idle airflow will overstate the film at higher airflow.

## 5. Later: multi-point and persistence

Steps 1 and 2 depend on the operating point (pulse width, exhaust flow) and hardware, hardly on coolant
temperature; step 3 depends on both. Options discussed:

- **RAM only** (preferred to start): rerun steps 1-2 each power cycle. For cold points, run step 3
  repeatedly during warm-up storing the measured response (~200 bytes/run), then steps 1-2 once warm at the
  same rpm/load, then fit all stored runs. Key-off loses everything.
- **In the tune**: fuel offset and residual gain, the sensor shape (normalised impulse response, ~32 x
  10 ms), a transport delay vs airflow curve, fingerprints of injector and lambda config. Only worth it if
  steps 1-2 prove stable across sessions.

Store physical quantities, not raw measurements: the fuel offset (gives the gain at any pulse width), the
sensor shape plus delay ~ k / airflow (gives the response at any flow).

What invalidates what:

| result | invalidated by |
|---|---|
| gain | injector settings, injectors, fuel pressure; large ethanol change; new wideband or wideband firmware; purge state |
| sensor response | sensor replaced or moved, exhaust changes, wideband filtering; rpm/load changes only the delay |
| tau, beta | coolant temperature, MAP, rpm, injection timing, fuel blend, intake temperature |

## 6. FOME findings along the way

- **Fixed: `WallFuelController` used `expf_taylor` for alpha.** It's a 4-term series around -1: it
  overstates (1 - alpha) for slow films (+4 % at very cold idle, +17 % at 6000 rpm / tau 1 s) and returns
  a constant 0.818 below -2 (tau < 75 ms at 800 rpm, where the true alpha is ~0.13). Now `expf`.
  `expf_taylor` itself lives in libfirmware; the 0.818 should be fixed upstream.
- **Open: the correction's film model doesn't track while disabled.** When it switches on (after cranking,
  after the tuner) its film starts empty while the real one is full, so it overfuels by up to
  beta / (1 - beta) for a few tau. Possibly relevant to post-crank fuelling.
- **Unit tests: `Timer` saturates at 2^32 ticks** - 43 s in unit tests (100 ticks/us), ~18 min on
  hardware. Long tests accumulate elapsed time per callback instead.

**Run 2, 2026-12-04, MR2 (Atlas), `wwtune 0 0 0`.** Log: `tuning/wwlog2.txt`.
- **Conditions:** hot. CLT 89, idle ~940 rpm, lambda ~1.01, MAP 38.
- **Completed,** no crash. The results are unusable: tau 2.8 / 4.0 s (at the bound), beta 0.77 / 0.81.
- **Map:** correct, confirmed by the owner: lambda 1 = cyl 2, lambda 2 = cyl 3. Same as run 1.
- **Lean spike from a cut:** clean, and the same on both sensors.
  - Onset 128 ms after injection, which is one cycle at 940 rpm.
  - Peak +0.066 lambda at ~300 ms; the lobe ends at 560 ms.
  - Centroid of the lobe ~320 ms.
- **Rich tail:** after each spike there is a rich tail, -0.016 / -0.025 lambda and still flat at 1 s.
  - It roughly halves the net area, so the printed centroid (-36 / -457 ms) and the path gain (>1 at
    0.33 Hz) are nonsense.
  - A cut on the other sensor's cylinder makes a sensor read rich: cyl 3 at lambda 1 is -6.2 +/- 1.4
    lambda*ms. So the effect is engine-wide.
- **Cause, most likely:** the fuel perturbation moves rpm (706-1107 overall, about +/-150 during the tones).
  - With MAF fueling, the per-cycle air estimate is MAF/rpm, filtered with tau = mafFilterParameter/rpm.
  - 150/940 gives 0.16 s, against the manifold's ~0.64 s (Log 5 tip-out fits in `mr2_startup_tuning.md`,
    570-640).
  - So when rpm falls, fuel rises before the air does.
  - The fuel perturbation drives the rpm swing, so this error correlates with the excitation.
- **Effect on the results:**
  - Lean gain 0.61 / 0.52, against rich 1.06 / 1.07.
  - Measured H at 0.33 Hz only 0.32 / 0.35.
  - Film H/P phases of -60 to -122 deg. A film can't lag more than 90 deg.
- **The tuner's own flags:** it warned (rpm moved 401, tau poorly determined) but still printed numbers.
  badLambda=70456 is lambda 3 and 4: registered on Atlas but never valid (2 x 141 s x 250 Hz).
- **Fixes after run 2:**
  - **Path from the lean spike only:** the bins around the peak, up to where the response first falls back to the
    baseline. The rest is reported as the tail ratio.
  - **Inputs:** only lambda inputs reading at start are used.
  - **Usable or not:** tau and beta are printed as usable only with no problem flags:
    - rpm range > 250;
    - tau at its limit;
    - tau undetermined;
    - fit RMS > 0.05 (the sim gives 0.003-0.010; the car gave 0.10-0.16);
    - tail beyond -5 % of the spike.
- **The rich tail in the sim:** the spike-only path alone doesn't save a run with a tail. The tail starts under
  the spike.

  | Tail, % of spike | -2 | -5 | -11 | -18 | -33 |
  |---|---|---|---|---|---|
  | beta (true 0.30, 0.31 with no tail) | 0.334 | 0.351 | 0.374 | 0.391 | 0.420 |

  The old whole-window path gave beta 0.64 at -33 %, with no warning.
- **Next step, if the tune changes don't remove the tail:** subtract it. Measure it from cuts on cylinders a
  sensor doesn't see: for runner sensors, the other sensor's shape cuts. A shared sensor has no such cylinder.

**Run 3, 2026-12-04, MR2 (Atlas), `wwtune 0 0 0`.** Log: `tuning/wwlog3.txt`.
- **Tune for this run:** idle air open loop, idle timing PID on, `mafFilterParameter` 600, lambda ~0.90.
- **Conditions:** CLT 72.
- **RPM held:** 930-1050, and about +/-40 during the tones. Gains 1.05/1.04 (lambda 1) and 1.07/0.98 (lambda 2).
  The tail after a cut is about 6x smaller than in run 2.
- **Refused** as rich after cuts, and lambda 2 also for its fit RMS of 0.056.
- **Cause:** the 3-cut map was wrong. It added cyl 1 and 3 to lambda 1, and cyl 1 and 2 to lambda 2. That diluted
  each spike about 3x, so the tail ratios were inflated (-53 %, -10 %).
- **Diagnostic fit:** tau 0.31 / 0.37, beta 0.86 / 0.78.
- **Offline refit from the tone tables:**
  - tau is robust at 0.24-0.40.
  - beta moves about 0.08 per 30 ms of path error. It stays 0.6-0.95 in every variant, and is probably biased high.
- **Fixes after run 3:**
  - `wwtune` and `wwtunems` set a fixed MR2 map (lambda 1 = cyl 2, lambda 2 = cyl 3). This is TEMPORARY, in
    `engine_controller.cpp`. A fixed map skips the mapping cuts.
  - Each sensor's response to shape cuts on cylinders it doesn't see is subtracted as the tail, given at least 4
    such cuts.
  - In the sim, the MR2 with a rich tail gives tau 0.241, beta 0.316 / 0.309, usable. Without subtraction: beta
    0.343, tail -13 %, refused.
