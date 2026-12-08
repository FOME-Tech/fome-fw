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
  - tau, beta, fit RMS;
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
- Fit: with gain and path measured, only tau is searched; beta is solved in closed form.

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
