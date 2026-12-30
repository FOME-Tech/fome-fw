<!---

How to use this file:
- When making a change to the firmware that users should know about, add it to the
	appropriate section (breaking/added/fixed) in the next release.
- If it's something interesting or breaking, make a post about it on the forum! We want users
	to find out about changes before they have to get help because their car won't start.

Release template (copy/paste this for new release):

## Month 202x Release - "Release Name"
or
## Unreleased

### Breaking Changes
 - 

### Added
 -

### Fixed
 - 

### Removed
 - 

 -->

# Changelog

## Unreleased

### Breaking Changes
 - Improved filtering of vehicle speed, aux speed and turbo speed sensors: smoother readings that respond equally fast at any speed, and a stopped sensor reads 0 instead of an error. The old filter settings are replaced by an averaging window in milliseconds, so check them if you had changed them from the defaults.

### Added
 - Trigger scope on Atlas: see the raw trigger signal in TunerStudio's Trigger Oscilloscope logger.
 - The trigger scope now works with software knock enabled. Knock sensing is suspended while the scope is running.
 - Knock spectrogram: a new "Knock Spectrogram" tab in the FOME console shows the frequency content of the knock sensor signal after each spark. Capture a run with knock and one without, and it shows which knock filter frequency tells them apart best. STM32F7 and H7 ECUs only, with software knock enabled.
 - Wall wetting "Amount" and "Duration" settings, each for a cold and a warm engine. They scale the "Advanced (tables)" curves, so you can tune tip-ins without editing the curves point by point.
 - New tunes now use the "Advanced (tables)" wall wetting model instead of "Basic (constants)", so the correction follows coolant temperature. Existing tunes keep their setting.
 - The default "Advanced (tables)" wall wetting evaporation times for new tunes are half what they were. The old ones were too long, which could remove too much fuel after lifting off the throttle. Existing tunes keep their curves.

### Fixed
 - A bad calculation in a Lua script, such as dividing by zero, can no longer upset engine control. Previously one such value could stop throttle control or injection, or cause a critical error. Now functions like `setTimingAdd` report a Lua error and keep the previous value, and Lua sensors and gauges read as invalid.
 - The Lua function `startPwm` now limits its duty to between 0 and 1, like `setPwmDuty`. Previously a duty outside that range, such as 50 instead of 0.5, caused a critical error.
 - Negative decimal numbers in console commands are now read correctly. Previously -1.5 was read as -0.5. A mistyped decimal number is now rejected, instead of being saved as 0 or an invalid number.
 - Charge temperature rate limits below 2.5 deg/s now work as set. Previously, limits below 1.25 deg/s stopped the charge temperature estimate from moving at all.
 - Closed loop boost corrections larger than about 63% no longer wrap around to the opposite direction. This could only happen with "Min adjustment" or "Max adjustment" set beyond that, and could add wastegate duty during a large overboost.
 - DFCO no longer cuts fuel while after-start enrichment is still active #820
 - Burning a tune with the engine stopped no longer occasionally causes a "Watchdog: no events for 2 seconds" critical error, which stopped all outputs until the ECU was restarted. Mostly affected STM32F7 ECUs.
 - F4 ECUs updated with the console no longer rewrite their option bytes on every power-up, which could lock the ECU into read protection
 - Ignition coils are no longer sometimes left charging for a whole engine cycle or more when the engine speeds up suddenly between trigger teeth. This mostly affected cranking, and trigger wheels with few teeth.
 - Numbers in console, warning and error messages are now rounded correctly. Previously the extra digits were cut off, so 2.3 could show as 2.2, and some whole numbers such as RPM showed nine decimals.
 - Unplugging USB while the PC is writing to the ECU's SD card no longer fills the unfinished part of the write with repeated data, which could corrupt files on the card if the ECU stayed powered.
 - Turning off injection now also stops the priming pulse. Previously every injector still fired once when the ignition was switched on.
 - The "Hellen NB1 36 wheel" preset button now loads an NB1 preset. Previously it loaded the NB2 one, with the wrong gearbox ratios, compression ratio and VVT settings.
 - Fix "Check Engine" and "A/C Relay" bench test buttons.
 - The "Starter Relay" bench test no longer runs while the engine is running.
 - Pressing a second bench test button during a test now runs it afterwards, instead of changing the output and timing of the test in progress.

### Removed
 - "Use MAP estimate during transient" setting. The MAP estimate table is still used if the MAP sensor fails.

## December 2026 Release

### Breaking Changes
 - Removed the explicit threshold for the closed loop fuel idle region. Instead, the idle region is used whenever the idle controller decides the engine is idling, as this better matches behaviors like idle-up when cold, return to idle, etc.
 - MAF trim is split out as its own table, rather than sharing the VE table. Most setups should have this table set to all 100, but if yours isn't, just copy values over from the VE table.
 - VE blends now apply only to the fuel strategy chosen by their new "Apply to table" setting, which defaults to "Speed density (MAP)". If you use VE blends with Alpha-N or MAF, set "Apply to table" on each blend to match your fuel strategy, or the blend has no effect. MAF blends now adjust the MAF trim table.
 - "Extra idle air if throttle pressed" is replaced by "Dashpot air". The extra air is now also held while coasting (unless the coasting table is used), and is ramped out on return to idle instead of being removed at once. If you used it, re-enter the value under the new name. The hidden "air by RPM taper" settings are removed.

### Added
 - "Reboot required" indicator in TunerStudio, shown when a burned setting only takes effect after the ECU restarts. For now that's the CAN bus settings (enables, pins, baud rates).
 - SD card logs are now organized into `YYYY/MM/DD` folders when the real-time clock is set. If the clock is not set, logs are still written to the root of the card with a sequential name.
 - Fahrenheit temperature support: pick "Fahrenheit" under Settings > Temperature Units in TunerStudio and all temperature gauges, datalogs, sensor adjustments, and thermistor calibration points display in °F. The stored tune is unchanged (always Celsius internally), so switching units never resets your configuration and works on every supported board.
 - Clutch position sensor: an analog clutch pedal sensor reading 0% (released) to 100% (on the floor), with configurable voltages, gauges and datalog channels. Everything that uses the clutch up and/or down switches now supports the analog sensor as virtual up/down switches too.
 - Gear detection uses the clutch position sensor or clutch up/down switches, if fitted, to hold the current gear through a shift instead of flickering through other gears while the clutch slips. Set the "clutch applied below" and "clutch released above" pedal positions on the clutch sensor page. If the clutch reading doesn't match what the car is doing, gear detection falls back to its previous behavior.
 - Warning when the measured gearbox ratio doesn't match any configured gear during steady driving, which usually means the tire size, final drive, vehicle speed scaling or gear ratios are wrong. Previously this made the detected gear flicker between neighboring gears. The "Gear: Ratio doesn't match any gear" datalog channel shows when it's active.
 - Add mode for "true" wasted spark on odd fire engines (Viper V10) where companion cylinders are not exactly 360 degrees apart. Requires cam sync.
 - New `CPU usage` output channel showing approximate firmware CPU load
 - SD card logs now contain every output channel (full parity with the TunerStudio log), rather than only a curated subset - previously-missing data like idle, throttle, wideband and wall-fuel state is now logged
 - IMU data (lateral/longitudinal acceleration and yaw rate) from the BMW E90 MK60e1/MK60e5 DSC/ABS module. Longitudinal acceleration comes from the module's accelerometer, using the high resolution frame sent by the M3 when it's present, and the low resolution frame sent by all cars otherwise.
 - New VVT mode "Honda K24Z Exhaust" for the three-tooth unevenly spaced exhaust cam wheel used on the K24Z, which differs from the 4+1 wheel of earlier K series engines. This pattern is used by K series engines that use a 60-2 crank pattern.
 - CAN wideband controllers now report "time since last CAN frame received" and a TunerStudio alive indicator for all 4 wideband channels (previously only 2 had live data at all), so a dead/disconnected controller can be spotted even when its lambda reading is invalid
 - New firing order 1-6-2-5-3-4 (Maserati V6) #789
 - Brake pedal switch state is now decoded from CAN when CAN VSS is set to BMW E8x/E9x MK60e5, so no physical brake switch input is required on those cars
 - Brake pedal switch input can now be inverted, for vehicles where the brake switch pulls the input low when the pedal is pressed
 - New CAN VSS type "AUMOVIO MK 100 UHP" for the Continental/AUMOVIO MK 100 UHP ABS module, decoding vehicle speed, all four wheel speeds, brake pedal state, and IMU data (lateral/longitudinal/vertical acceleration and yaw rate)
 - New VVT mode "Honda J 6-2" for the Honda J-series V6 intake cam, which has six evenly spaced tooth slots with two of them missing, giving one distinct wide gap per cam revolution.
 - More axis options for GPPWM, boost, blend, torque limiter, fan and other configurable-axis tables: clutch position, fuel temperature, fuel level, ECU temperature, aux speed 1/2, lateral/longitudinal acceleration, boost target, boost error (target minus MAP, positive when under target), fuel pressure (low side) and turbo speed (in thousands of RPM). Boost target and error read as invalid unless closed loop boost control is enabled. #801
 - The boost target gauge now keeps following the target table while boost control is held off below its minimum RPM/TPS/MAP, instead of freezing at the last value
 - Cooling fans can be turned off above a set vehicle speed ("Disable above speed") #827
 - Flex fuel ethanol content is now correct immediately at startup, instead of ramping up from 0% over the first second while the sensor's filter settles. The last valid reading is stored in backup RAM, and used to prime the filter at startup as well as any time the sensor is failed - the fuel in the tank can't change while the ECU isn't watching. If no value was stored and the sensor is dead, the fallback is configurable: "Failed flex sensor ethanol content", defaulting to 50%.
 - Added gauges for EGT channels 3-8 in TunerStudio
 - ECUs with WiFi (Atlas) can download logs over WiFi connection in addition to USB #842
 - ECUs with WiFi (Atlas) can download the TunerStudio ini matching the installed firmware over WiFi, from the same page as the logs. The page is available even with no SD card inserted.
 - Wi-Fi station mode: the ECU can join up to three existing Wi-Fi networks instead of creating its own access point, falling back to AP mode if none of them can be reached. This lets the ECU sit on your home/shop network, so you can connect to it from anywhere on that network rather than having to join its AP.
 - Wi-Fi DHCP hostname setting (default `fome-efi`), so the ECU is reachable by name instead of by IP address on networks where the router maps hostnames to addresses
 - Boost cut can now use a 4x4 table with selectable X and Y axes instead of a single fixed pressure, for example to allow more boost with higher ethanol content. Select "Table" for "Boost cut mode" in the boost cut settings. #847
 - Rev limiter table with selectable X and Y inputs, including oil temperature, ethanol content, and gear. When used with the CLT-based limiter, the lower RPM limit applies.
 - "Start fuel on first motion" cranking option: injects the first cranking fuel as soon as the engine starts to turn, instead of waiting for trigger sync, for quicker starts
 - "MAF maximum load" curve: the most cylinder filling the MAF is allowed to read, against RPM, as % of an ideal cylinder at baro pressure and IAT. MAF/RPM can read far more air than the engine can hold on a sharp tip-in or when a start dies, which over-fuels or floods it. The default never limits. The "Air: MAF airmass limited" datalog channel shows when it's active.
 - New "Ign: Overdwell sparks" datalog channel, counting sparks fired by the overdwell backup instead of at their timing angle (when timing advances by more than the dwell angle in one step, or a trigger tooth comes late)
 - "Ramp on return to idle" (previously "Ramp target on return to idle") now also ramps out the extra idle air commanded just before idling - dashpot air or the coasting table - instead of the idle position stepping down the moment the engine starts idling. Its length is adjustable with "Return to idle duration" (previously fixed at 3 seconds).

### Changed
 - Cylinder count is now derived automatically from the firing order instead of being a separate setting, so the two can no longer disagree.
 - Instant RPM is now used automatically on triggers with 24 or more teeth per engine cycle (a 12 tooth crank wheel or better), instead of only when "Always use instant RPM" was enabled. RPM, and everything derived from it, now responds within a fraction of an engine cycle instead of once per cycle. The setting remains, and now forces instant RPM on triggers with fewer teeth than that.

### Fixed
 - Many more settings now take effect as soon as they're burned, including while the engine is running, instead of only after a power cycle. This covers most outputs (tachometer, speedometer, alternator, boost, VVT, idle valve, fans, GPPWM, electronic throttle and other DC motors), sensors and CAN inputs (CAN VSS, CAN IMU, MAP averaging, knock), and the firing order and per-cylinder timing offsets. Previously writing a tune from TunerStudio could leave some of these not working, or still running on their old settings, until the ECU was rebooted.
 - Changing or removing the pin for an output or sensor now releases the old pin straight away, instead of it carrying on being driven or read (and staying claimed, so it couldn't be used for anything else) until a power cycle. Burning also no longer briefly drops sensors and outputs whose settings didn't change.
 - Settings that only apply at startup (SPI buses and pins, smart GPIO chips and other onboard hardware, some H-bridge and stepper pins) now ask for a power cycle in TunerStudio.
 - On STM32H7-based boards like Atlas, burning a tune could freeze the ECU for up to a second, missing ignition and injection with the engine running, or fail with a flash error. Fixed in #884
 - "Use fixed baro corr from MAP" now actually uses the MAP reading taken at power-up. Previously it always used 101.3 kPa, which is wrong at altitude. If the engine is already turning when the ECU starts, MAP is not used as baro.
 - "Ramp on return to idle" now starts the ramp from the RPM the engine is at when it returns to idle, instead of always from the idle entry threshold. Lifting off the throttle near idle speed no longer briefly raises the idle target several hundred RPM, which made the idle bounce.
 - Fix "re-adding element into event_queue" warnings (9011) after a spark is fired by the overdwell backup, for example when idle timing control steps timing up on entering idle. The queued spark event could also fire a second time.
 - The MAF filter was 4x faster than set on STM32H7 ECUs (Atlas) and 2x faster on all others. MAF setups that use the filter should divide "MAF filter parameter" by 4 (Atlas) or 2 (other ECUs) to keep the same behavior.
 - STM32F7 dual-bank ECUs no longer stall (potentially stopping the engine) when burning configuration with the engine running - configuration is now committed to flash when the engine is stopped #776
 - SD card log field names now include their category prefix (e.g. `Boost: Target` instead of just `Target`), matching the names shown in TunerStudio
 - Injector and ignition circuit fault codes now name the correct cylinder on boards with smart driver chips. Cylinder 1 previously reported P0202/P0352 instead of P0201/P0351, cylinders 10-12 reported nonsense codes, and cylinder 12 reported no code at all
 - The "wideband controller firmware too old" fault now reports its own code (P2902) instead of P2133, which is also used for "accelerator pedal secondary too high" - the two faults could not be told apart
 - Sensor, trigger, cam, knock and injector/ignition circuit fault codes now require the fault to persist for about a second before they light the check engine light, so a single bad reading no longer latches a code #780
 - Sensor fault codes set to "Ignore" no longer show up as a warning. Previously "Ignore" only stopped the code from being stored, so the warning still appeared in TunerStudio and datalogs
 - Fix fuel level input
 - Improve STM32H7/Atlas SD card reliability
 - General SD card logging performance and reliabilty improvements
 - Fix conflict between aux temp 2 and oil temperature sensor configuration
 - DC wastegate control now disables the motor bridge when position feedback or the requested output is invalid, instead of trying to drive the motor with an invalid value.
 - MAP cylinder balancing no longer throws the MAP reading off. Above 255 kPa (~22 psi of boost), reported MAP could jump anywhere between 60 and 440 kPa while actual manifold pressure was steady, throwing fuel and ignition off badly at high load. On a fast tip-in above "MAP cylinder balance min RPM", MAP could read 15-20 kPa high (above atmospheric on a naturally aspirated engine) for a few cycles, because the rising pressure was mistaken for a difference between cylinders.
 - Fix updating wideband O2 sensor modules with older firmware
 - DFCO "After cut timing ramp-in time" is now actually respected, rather than ignored and using 0.5s. #819
 - Fix an issue where STM32H7-based ECUs can freeze while applying an engine preset #834
 - Improve WiFi reconnection reliability after your laptop goes to sleep/drops off the network while connected #713
 - Fix vehicle speed indication while using a BMW E90/Mk60e5 ABS controller as the speed source
 - Every cylinder now gets the right amount of fuel when switching from batch or simultaneous injection to sequential, for example at the end of cranking or when the cam syncs. Previously some cylinders got 25-75% extra fuel for one cycle during the switch.
 - Sequential cranking injection now waits for cam sync, cranking in batch until then. Previously the first cranking pulses were timed off a guessed engine phase, which is wrong by 360 degrees about half the time, so cylinders could get skipped or doubled pulses and start unevenly. Same behavior running mode already had.
 - Fuel correction multipliers (CLT, IAT, barometric, post-cranking, cranking CLT/TPS/duration, and Lua fuel mult) are now logged with three decimal places. Previously they were rounded to whole numbers, so a 1.06 CLT correction showed up in the log as 1
 - After a trigger error on an engine running sequential ignition or injection, the ECU now immediately falls back to wasted spark and batch fuel until the cam sync is regained. Previously each cylinder could fire once more in sequential mode on a guessed engine phase, sparking on the exhaust stroke instead of compression and skipping that cylinder's injection.
 - "Miata NB" crank trigger below 1000 RPM: an impossible gap between crank teeth is now counted as a trigger error and waits for the cam before firing again. Previously the ECU kept firing on a stale engine phase, so several sparks could land on the wrong cylinders after a single noise pulse.
 - After a crank trigger error, the cam decoder no longer loses its own sync, so full sync comes back sooner. On engines that need the cam before they may fire at all (such as the Miata NB), it also no longer comes back on the wrong engine phase, which put sparks on the wrong cylinders for a cycle.
 - "Miata NB" crank trigger: a single noise pulse at idle could shift all ignition timing by 110 degrees with no trigger error, usually stalling the engine. Once the engine has been running for a few seconds, such a pulse is now caught as a trigger error and the ECU resyncs.
 - Starting the engine no longer reports trigger errors that aren't errors. On many trigger and cam patterns the first sync point found while cranking can be the wrong one, and the next one corrects it; that used to show up as a trigger warning in TunerStudio and on the trigger error count after a perfectly normal start. Errors are now reported once the trigger has been in sync for a full cycle, as before.
 - When the cam sync corrects engine phase while the engine is running, the VVT position from that cam tooth is now right. Previously it read 360 degrees out until the cam came round again, which the VVT closed loop reacted to.
 - The "VVT sync position too close to trigger sync" warning now catches every cam position that's within a few degrees of a crank sync point, on either side, every time. Previously it only checked one of the crank sync points and only just after it, so whether it warned depended on which crank revolution the engine happened to sync on first. It also no longer warns on setups where the cam isn't used for engine phase.
 - An injector can no longer be left stuck open if the ECU runs short of internal timer slots (only possible with extremely high injector duty). That injection is now skipped and a warning raised. Also, an injector that the stopped-engine safety had to turn off now works normally on the next start, instead of staying dead until a reboot.
 - The first injection after a fuel cut (such as decel fuel cut) is now timed correctly. Previously, with injection timed by end or centre of injection, it could end a whole pulse late.
 - Multispark now fires all of its extra sparks, each with the configured multispark dwell. Previously the first extra spark was held back until it had charged for most of the main spark's dwell, and the rest were dropped, so at most one extra spark fired.
 - "Minimum oil pressure after start" no longer cuts fuel 5 seconds after every start when the oil pressure sensor has failed (for example a broken wire). It now only cuts when a working sensor shows no oil pressure. The failed sensor is still reported by its own fault code.
 - A jammed electronic throttle now stays visible until the ECU restarts

## May 2026 Release

### Breaking Changes
 - Upgrade console to use Java 21. This may require an update of your Java runtime.

### Added
 - Dead knock sensor detection #578
 - Allow sending CAN broadcast on both busses #712
 - PWM fan control with configurable duty cycle #233
 - AC state available as a GPPWM axis (e.g. for AC-dependent fan control) #233
 - Lua `getChannel` function for safely reading ECU values #721
 - Improved Atlas board support, including Polygonus engine presets #700
 - Clearer ignition/injection pin naming in TunerStudio #596
 - 1996-2006 Dodge Viper V10 crank trigger pattern

### Fixed
 - Prevent false ETB jam detection when the throttle is not being commanded (for example with "Disable ETB if engine is stopped" enabled), which could latch the throttle off permanently
 - TPS/PPS raw voltage now readable even when calibration is invalid, allowing users to calibrate sensors #710
 - Fix OpenBLT updating 1MB STM32F7-based ECUs
 - Improve RPM rate of change signal to idle control so the D-term is actually usable
 - Fix automatic knock frequency calculation when cylinder bore is not configured
 - Correct ADC conversion precision #707
 - Delay sensor error checking briefly after boot to avoid false errors
 - Fix boost control blend table axis names in TunerStudio
 - Default initialize output channels to avoid invalid values at startup
 - Clean up CAN verbose DBC file, removing invalid/orphan entries #677
 - Idle VE table when using an electronic throttle correctly uses accel pedal to match main idle logic

## November 2025 Release

### Breaking Changes
 - Closed loop boost control tables now have their own axes, rather than sharing with open loop. If using closed loop boost control, you will have to reconfigure the X/Y axes on the closed loop table.

### Added
 - Allow fractional tachometer pulse ratio for fine tachometer calibration
 - Add an option to ramp the idle target down as engine speed returns to idle. Makes the running -> idle transition much smoother while in closed loop mode #570
 - Lua functions `storePersistentValue`/`getPersistentValue` to persist values in backup memory between reboots #592
 - Fully disable VVT when the target is 0. This prevents trying to control VVT when near the stop, which can damage the locking pin on some engines.
 - Automatic cylinder balancing of MAP sensor readings for smoother running at high load #610
 - Table-based injector small pulse compensation #609
 - MAF filtering for better transient response
 - Minimum injector pulse width setting
 - Allow selection of DTC severity #625
 - AC pressure switch & startup delay (#623, #660, #661, #662)
 - Y axis override for VVT target
 - Feature to skip initial trigger pulses for noisy triggers #634
 - VVT open loop "hold" table #638
 - Fire DTCs for detectable cam/crank errors
 - Selectable X/Y axis channels for boost control #861
 - Implement a trailing spark table (for rotary and dual-plug engines) #695

### Fixed
 - CAN reception on STM32H7-based ECUs
 - Speed up bootloader launch by 250ms
 - Move ETB sensor redundancy from Experimental/Broken/Parking Lot to sensor dialogs #165
 - K20/K24 intake VVT angle reads correctly
 - Easier to decipher check engine light blink codes #653
 - TunerStudio: Provide sensible EGT sensor "high" alerting threshold defaults
 - Improve knock detection dialog UX
 - Increase memory available to Lua on STM32F4 and STM32F7-based ECUs

### Removed
 - Removed A/C-based alternator open-loop duty adder (#660)

## February 2025 Release

### Breaking Changes
 - Large data logging improvements and changes - in TunerStudio, you may need to re-create your dash layouts from default and then re-add any broken gauges and indicators.

### Added
 - Read (some) OBD2 error codes using a normal scan tool! Currently limited to some common sensor errors. (#529 thank you @dynfer for implementation, @paleppp for testing, and others!)
 - Support Miata NA CAS "CMP" signal as a cam input (if you've installed a 36-1 crank trigger on an NA, for example) #495
 - Support 4 independent wideband O2 channels, and 4 fuel trim banks
 - Flash error codes for some sensors using the check engine light #526
 - Implement knock sensing support for STM32H7 chips
 - Show knock sensing window on FOME console engine sniffer

### Fixed
 - Idle VE table's indicator dot properly tracks when using an idle VE Y-axis override
 - Minor performance improvements to injection/ignition scheduling
 - Per-cylinder knock sensing while in wasted spark mode (fixed by #553)
 - Improved transitions between fuel/spark modes, improves cranking and startup (#551, #553. #554)
 - Disable radiator fans while ignition switch is off

## September 2024 Release

### Added
 - Staged injection: a second set of fuel injectors that inject part of the fuel load when you run out of primary injector
 - VE/Ign/Boost blend tables can select a Y axis override for even more flexibility
 - Added Lua function `getAuxDigital` for parity with rusEFI #351
 - Optional table to change after start idle taper time #369 (thank you, @Krakert!)
 - Increased precision available for Lua tables
 - Add EGT values to CAN broadcast format #398
 - Add options to enable/disable optional CAN frames (cams, EGT so far)
 - Add 1-5-4-8-3-7-2-6 and 1-6-5-10-2-7-3-8-4-9 firing orders
 - Console command `set_sensor_mock` now accepts a sensor by name, instead of index. Example: `set_sensor_mock CLT 85.5`
 - TunerStudio UI improvements (#436, etc)
 - Dropdown selector for popular gearbox ratios (#358, thank you @alrijleh and @nmschulte!)
 - Add two more aux linear sensors #476
 - Support wasted spark on odd cylinder count and odd-fire engines. Improves startup and allows running without a cam sensor!
 - Add an option for the DFCO MAP threshold to use a table dependent upon RPM #485 (thank you @alrijleh!)
 - Option to disable DFCO on gear shift #487
 - Ability to use an 8x8 table for after-start fuel multiplier that depends on CLT and engine run time
 - Start-up tachometer sweep!

### Fixed
 - Improve performance with Lua CAN reception of a high volume of frames
 - Displayed units in TunerStudio change when switching between volume vs. mass injector flow modes #42
 - Make Toyota "3 Tooth Cam" decoder more robust #382
 - Flex sensor-derived fuel temperature indication works properly
 - Fix a scenario where noisy trigger can cause overdwell [rusefi/rusefi#6349](https://github.com/rusefi/rusefi/issues/6349)
 - Fix decel fuel cutoff (DFCO) on engines without a MAP sensor #457
 - Automatic calculation of knock sense frequency based on cylinder bore #379
 - Removed MAP sampling option that can result in inaccurate MAP sensor readings
 - Improve TunerStudio performance on STM32F4-based ECUs #474
 - Inhibit VVT control if the cam position sensor dies
 - Fix "Alpha-N IAT density correction" option

## December 2023 Release

### Breaking Changes
 - Simplified VVT single tooth cam modes. "Single tooth second half" and "single tooth first half" have been replaced by simply "single tooth". This may require re-setting your trigger and VVT timing offsets if you used "single tooth first half" prior to this change. #178

### Added
 - Log per-cylinder true ignition timing (includes trim, knock retard, etc) #76
 - Add mode for CLT/IAT sensors that are installed "high side" instead of typical "low side" #116
 - Automatic supply voltage compensation for VVT solenoids, giving more stable control as battery voltage changes #209
 - Configurable ignition timing limits, adding safety particularly for engines running wasted spark with a large cam #211
 - Improved injection, ignition bench test UI and functionality: More gauges, fuel pump on/off buttons for injector testing, and configurable duration/count #219
 - Preset for Mazdaspeed Miata (NB) IAT sensor
 - Option to compensate Alpha-N fueling with intake air temperature
 - Gasoline-scale AFR gauge: instead of showing true AFR, show "gasoline scale" where 14.7 means stoichiometric
 - Decode fuel temperature from flex fuel sensors #254
 - Allow brief operation over 100% injector duty cycle and add configurable duty cycle limits #215
 - Buttons to bump VVT targets for testing/PID tuning
 - Improved serial port selection for FOME console and firmware update
 - Better default configuration values for some advanced features
 - Support BMW E8x/E9x CAN speed sensor input (works for standalone MK60e5 too)

### Fixed
 - Improved bench test resolution (more usable for testing injectors, dwell, etc)
 - Maximum knock retard table displays correct Y axis values in TunerStudio
 - Make errors about fuel pressure sensors less aggressive #111 #117
 - Always operate in "two wire" mode for batch fuel, fixing batch firing order #23
 - Fix "Toyota 3 Tooth Cam" VVT mode (1JZ, 2JZ, 1G, etc) actually works now #237
 - Fix autotune while TS project is in AFR mode - corrections now made properly for target AFR table values
 - Changing idle stepper settings causes kernel panic #265
 - Data log channel "Fuel: Injection timing SOI" indicates correct values

## May 2023 Release

### Added
 - Detected gear and wastegate position to CAN format
 - Y axis override for Idle VE table. Helps with idle quality on ITB setups. #94
 - Blend tables for boost open and closed loop control #73
 - Log channels to make MegaLogViewer VE Analyze work #82
 - Enable knock sensing on F407 Discovery build, hardcoded to PA3 #105
 - Support gauge and differential fuel pressure sensors (in addition to absolute) #32
 - Snapshot builds have a date code in the folder name #91

### Fixed
 - Sensor checker wasn't checking sensors
 - Removed vestigial warning about unset ignition pins #79
 - Gear detection sometimes didn't work #86
 - Restore built-in INI storage on STM32F7-based ECUs
 - Improve log field names, easier to find the channel you're looking for #98

### For older changelog entries prior to fork from rusEFI
see [CHANGELOG.rusefi.md](CHANGELOG.rusefi.md)
