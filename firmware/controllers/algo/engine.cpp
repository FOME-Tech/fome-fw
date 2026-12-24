/**
 * @file	engine.cpp
 *
 *
 * This might be a http://en.wikipedia.org/wiki/God_object but that's best way I can
 * express myself in C/C++. I am open for suggestions :)
 *
 * @date May 21, 2014
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

#include "trigger_central.h"
#include "fuel_math.h"
#include "speed_density.h"
#include "init.h"

#include "perf_trace.h"
#include "clutch_state.h"
#include "backup_ram.h"
#include "idle_thread.h"
#include "idle_hardware.h"
#include "gppwm.h"
#include "boost_control.h"
#include "ac_control.h"
#include "vr_pwm.h"
#include "can_vss.h"
#include "frequency_sensor.h"
#if EFI_MC33816
#include "mc33816.h"
#endif // EFI_MC33816

#if EFI_PROD_CODE
#include "trigger_emulator_algo.h"
#include "bench_test.h"
#else
#define isRunningBenchTest() true
#endif /* EFI_PROD_CODE */

#if (BOARD_TLE8888_COUNT > 0)
#include "gpio/tle8888.h"
#endif

#if EFI_ENGINE_SNIFFER
#include "engine_sniffer.h"
extern WaveChart waveChart;
#endif /* EFI_ENGINE_SNIFFER */

void Engine::resetEngineSnifferIfInTestMode() {
#if EFI_ENGINE_SNIFFER
	if (isFunctionalTestMode) {
		// TODO: what is the exact reasoning for the exact engine sniffer pause time I wonder
		waveChart.pauseEngineSnifferUntilNt = getTimeNowNt() + MS2NT(300);
		waveChart.reset();
	}
#endif /* EFI_ENGINE_SNIFFER */
}

void Engine::updateTriggerWaveform() {
#if EFI_ENGINE_CONTROL && EFI_SHAFT_POSITION_INPUT
	// we have a confusing threading model so some synchronization would not hurt
	chibios_rt::CriticalSectionLocker csl;

	engine->triggerCentral.updateWaveform();

	prepareOutputSignals();
#endif /* EFI_ENGINE_CONTROL && EFI_SHAFT_POSITION_INPUT */
}

void Engine::periodicSlowCallback() {
#if EFI_SHAFT_POSITION_INPUT
	// Re-read config in case it's changed
	triggerCentral.primaryTriggerConfiguration.update();
	for (int camIndex = 0; camIndex < CAMS_PER_BANK; camIndex++) {
		triggerCentral.vvtTriggerConfiguration[camIndex].update();
	}

	// If it's been too long since the last trigger event, the engine has stopped.
	if (!triggerCentral.engineMovedRecently(getTimeNowNt())) {
		if (!rpmCalculator.isStopped()) {
			OnTriggerSynchronizationLost();
		}

		// Not part of OnTriggerSynchronizationLost, as that also happens when sync is lost while still turning
		lambdaMonitor.onEngineStopped();
	}
#endif // EFI_SHAFT_POSITION_INPUT

	efiWatchdog();
	updateSlowSensors();
	updateWidebandAliveTimers();
	checkShutdown();

	module<TpsAccelEnrichment>()->onNewValue(Sensor::getOrZero(SensorType::Tps1));

	updateVrPwm();

	// Remember the current ethanol content so we have something sane to use before the flex
	// sensor wakes up on the next start
	updateStoredFlexEthanolPercent();

	enginePins.o2heater.setValue(engineConfiguration->forceO2Heating || engine->rpmCalculator.isRunning());
	enginePins.starterRelayDisable.setValue(Sensor::getOrZero(SensorType::Rpm) < engineConfiguration->cranking.rpm);

	updateGppwm();

	engine->engineModules.apply_all([](auto& m) { m.onSlowCallback(); });

#if (BOARD_TLE8888_COUNT > 0)
	tle8888startup();
#endif

#if EFI_PROD_CODE
	void baroLps25Update();
	baroLps25Update();
#endif // EFI_PROD_CODE

	engineState.updateSplitInjection();
}

/**
 * We are executing these heavy (logarithm) methods from outside the trigger callbacks for performance reasons.
 * See also periodicFastCallback
 */
void Engine::updateSlowSensors() {
	updateSwitchInputs();
	updateFixedBaroFromMap();

#if EFI_SHAFT_POSITION_INPUT
	float rpm = Sensor::getOrZero(SensorType::Rpm);
	triggerCentral.isEngineSnifferEnabled = rpm < engineConfiguration->engineSnifferRpmThreshold;
#endif // EFI_SHAFT_POSITION_INPUT
}

static expected<bool> getClutchUpSwitch() {
	if (isBrainPinValid(engineConfiguration->clutchUpPin)) {
		return engineConfiguration->clutchUpPinInverted ^ efiReadPin(engineConfiguration->clutchUpPin);
	}

	// Lua can stand in for the up switch, but only once a script has actually set it
	if (engine->engineState.lua.clutchUpStateSet) {
		return static_cast<bool>(engine->engineState.lua.clutchUpState);
	}

	return unexpected;
}

static expected<bool> getClutchDownSwitch() {
	if (isBrainPinValid(engineConfiguration->clutchDownPin)) {
		return engineConfiguration->clutchDownPinInverted ^ efiReadPin(engineConfiguration->clutchDownPin);
	}

	return unexpected;
}

static void updateClutchState() {
	auto up = getClutchUpSwitch();
	auto down = getClutchDownSwitch();

	engine->engineState.clutchUpState = up.value_or(false);
	engine->engineState.clutchDownState = down.value_or(false);

	auto state = decideClutchState(Sensor::get(SensorType::ClutchPosition), up, down);
	auto& es = engine->engineState;
	es.clutchState = state;

	// Logged as the set of positions the clutch may be in
	bool unknown = state == ClutchState::Indeterminate;
	es.clutchMayBeEngaged = unknown || state == ClutchState::Engaged || state == ClutchState::EngagedOrMiddle;
	es.clutchMayBeMiddle = unknown || state == ClutchState::Middle || state == ClutchState::EngagedOrMiddle ||
						   state == ClutchState::MiddleOrDisengaged;
	es.clutchMayBeDisengaged = unknown || state == ClutchState::Disengaged || state == ClutchState::MiddleOrDisengaged;
}

static bool getBrakePedalState() {
	if (isBrainPinValid(engineConfiguration->brakePedalPin)) {
		return engineConfiguration->brakePedalPinInverted ^ efiReadPin(engineConfiguration->brakePedalPin);
	}

#if EFI_CAN_SUPPORT
	// Some vehicles broadcast the brake switch on CAN, use that if we have it
	if (auto canBrake = getCanBrakePedalState()) {
		return canBrake.Value;
	}
#endif // EFI_CAN_SUPPORT

	return engine->engineState.lua.brakePedalState;
}

void Engine::updateSwitchInputs() {
	updateClutchState();

	{
		bool currentState;
		if (hasAcToggle()) {
			currentState = getAcToggle();
		} else {
			currentState = engine->engineState.lua.acRequestState;
		}
		AcController& acController = engine->module<AcController>().unmock();
		if (acController.acButtonState != currentState) {
			acController.acButtonState = currentState;
			acController.timeSinceStateChange.reset();
		}
		// With no pressure switch configured, pressure is assumed OK
		acController.acPressureSwitchState = !hasAcPressure() || getAcPressure();
	}

	engine->engineState.brakePedalState = getBrakePedalState();
}

Engine::Engine() {
	reset();
}

int Engine::getGlobalConfigurationVersion() const {
	return globalConfigurationVersion;
}

void Engine::reset() {
	/**
	 * it's important for wrapAngle() that engineCycle field never has zero
	 */
	engineState.engineCycle = getEngineCycle(FOUR_STROKE_CRANK_SENSOR);
	resetLua();
}

void Engine::resetLua() {
	// todo: https://github.com/rusefi/rusefi/issues/4308
	engineState.lua = {};
	engineState.lua.fuelAdd = 0;
	engineState.lua.fuelMult = 1;
	engineState.lua.luaDisableEtb = false;
	engineState.lua.luaIgnCut = false;
	module<BoostController>().unmock().resetLua();
	ignitionState.luaTimingAdd = 0;
	ignitionState.luaTimingMult = 1;
#if EFI_IDLE_CONTROL
	module<IdleController>().unmock().luaAdd = 0;
	module<IdleTargetController>().unmock().luaAddRpm = 0;
#endif // EFI_IDLE_CONTROL
}

#if EFI_SHAFT_POSITION_INPUT
void Engine::OnTriggerStateProperState(efitick_t nowNt) {
	rpmCalculator.setSpinningUp(nowNt);

#if EFI_ENGINE_CONTROL
	module<FirstMotionInjection>()->onTriggerTooth(nowNt);
#endif // EFI_ENGINE_CONTROL
}

void Engine::OnTriggerSynchronizationLost() {
	efiPrintf("engine stopped");

	rpmCalculator.setStopSpinning();

	triggerCentral.triggerState.resetState();
	triggerCentral.instantRpm.resetInstantRpm();
	triggerCentral.resetRotationReference();

	for (size_t i = 0; i < efi::size(triggerCentral.vvtState); i++) {
		for (size_t j = 0; j < efi::size(triggerCentral.vvtState[0]); j++) {
			triggerCentral.vvtState[i][j].resetState();
		}
	}

	// Reset injector & ignition scheduling to avoid wrong mode or dwell during restart
	injectionEvents.invalidate();
	injectionEvents.resetTrackers();
	engine->ignitionEvents.isReady = false;

	// Notify modules that the engine has stopped
	engineModules.apply_all([](auto& m) { m.onEngineStop(); });
}

void Engine::OnTriggerSyncronization(bool wasSynchronized, bool isDecodingError) {
	// TODO: this logic probably shouldn't be part of engine.cpp

	// We only care about trigger shape once we have synchronized trigger. Anything could happen
	// during first revolution and it's fine
	if (wasSynchronized) {
		// 'triggerStateListener is not null' means we are running a real engine and now just preparing trigger shape
		// that's a bit of a hack, a sweet OOP solution would be a real callback or at least 'needDecodingErrorLogic'
		// method?
		if (isDecodingError) {
#if EFI_PROD_CODE
			if (engineConfiguration->verboseTriggerSynchDetails ||
				(triggerCentral.triggerState.someSortOfTriggerError() && !engineConfiguration->silentTriggerError)) {
				efiPrintf(
						"error: synchronizationPoint @ index %lu expected %d/%d got %d/%d",
						triggerCentral.triggerState.currentCycle.current_index,
						triggerCentral.triggerShape.getExpectedEventCount(TriggerWheel::T_PRIMARY),
						triggerCentral.triggerShape.getExpectedEventCount(TriggerWheel::T_SECONDARY),
						triggerCentral.triggerState.currentCycle.eventCount[0],
						triggerCentral.triggerState.currentCycle.eventCount[1]);
			}
#endif /* EFI_PROD_CODE */
		}

		engine->triggerCentral.triggerErrorDetection.add(isDecodingError);
	}
}
#endif

void Engine::injectEngineReferences() {
#if EFI_SHAFT_POSITION_INPUT
	triggerCentral.primaryTriggerConfiguration.update();
	for (int camIndex = 0; camIndex < CAMS_PER_BANK; camIndex++) {
		triggerCentral.vvtTriggerConfiguration[camIndex].update();
	}
#endif // EFI_SHAFT_POSITION_INPUT
}

void Engine::setConfig() {
	efi::clear(config);

	injectEngineReferences();
}

void Engine::efiWatchdog() {
#if EFI_ENGINE_CONTROL && EFI_SHAFT_POSITION_INPUT
	if (isRunningPwmTest) {
		return;
	}

	if (module<PrimeController>()->isPriming()) {
		return;
	}

	if (!getTriggerCentral()->isSpinningJustForWatchdog) {
		if (!isRunningBenchTest() && enginePins.stopPins()) {
			// todo: make this a firmwareError assuming functional tests would run
			warning(ObdCode::CUSTOM_ERR_2ND_WATCHDOG, "Some pins were turned off by 2nd pass watchdog");
		}
		return;
	}

	if (engine->triggerCentral.engineMovedRecently()) {
		// Engine moved recently, no need to safe pins.
		return;
	}

	getTriggerCentral()->isSpinningJustForWatchdog = false;
	ignitionEvents.isReady = false;

	efiPrintf("Engine stopped, safing pins");

	enginePins.stopPins();
#endif // EFI_ENGINE_CONTROL && EFI_SHAFT_POSITION_INPUT
}

void Engine::checkShutdown() {
#if EFI_MAIN_RELAY_CONTROL
	// if we are already in the "ignition_on" mode, then do nothing
	/* this logic is not alive
		if (ignitionOnTimeNt > 0) {
			return;
		}
	todo: move to shutdown_controller.cpp
	*/

	// here we are in the shutdown (the ignition is off) or initial mode (after the firmware fresh start)
	// const efitick_t engineStopWaitTimeoutUs = 500000LL;	// 0.5 sec
	// in shutdown mode, we need a small cooldown time between the ignition off and on
/* this needs work or tests
todo: move to shutdown_controller.cpp
	if (stopEngineRequestTimeNt == 0 || (getTimeNowNt() - stopEngineRequestTimeNt) > US2NT(engineStopWaitTimeoutUs)) {
		// if the ignition key is turned on again,
		// we cancel the shutdown mode, but only if all shutdown procedures are complete
		const float vBattThresholdOn = 8.0f;
		// we fallback into zero instead of VBAT_FALLBACK_VALUE because it's not safe to false-trigger the "ignition on"
event,
		// and we want to turn on the main relay only when 100% sure.
		if ((Sensor::getOrZero(SensorType::BatteryVoltage) > vBattThresholdOn) && !isInShutdownMode()) {
			ignitionOnTimeNt = getTimeNowNt();
			efiPrintf("Ignition voltage detected!");
			if (stopEngineRequestTimeNt != 0) {
				efiPrintf("Cancel the engine shutdown!");
				stopEngineRequestTimeNt = 0;
			}
		}
	}
*/
#endif /* EFI_MAIN_RELAY_CONTROL */
}

bool Engine::isInShutdownMode() const {
	// TODO: this logic is currently broken
#if 0 && EFI_MAIN_RELAY_CONTROL && EFI_PROD_CODE
	// if we are in "ignition_on" mode and not in shutdown mode
	if (stopEngineRequestTimeNt == 0 && ignitionOnTimeNt > 0) {
		const float vBattThresholdOff = 5.0f;
		// start the shutdown process if the ignition voltage dropped low
		if (Sensor::get(SensorType::BatteryVoltage).value_or(VBAT_FALLBACK_VALUE) <= vBattThresholdOff) {
			scheduleStopEngine();
		}
	}

	// we are not in the shutdown mode?
	if (stopEngineRequestTimeNt == 0) {
		return false;
	}

	const efitick_t turnOffWaitTimeoutNt = NT_PER_SECOND;
	// We don't want any transients to step in, so we wait at least 1 second whatever happens.
	// Also it's good to give the stepper motor some time to start moving to the initial position (or parking)
	if ((getTimeNowNt() - stopEngineRequestTimeNt) < turnOffWaitTimeoutNt)
		return true;

	const efitick_t engineSpinningWaitTimeoutNt = 5 * NT_PER_SECOND;
	// The engine is still spinning! Give it some time to stop (but wait no more than 5 secs)
	if (isSpinning && (getTimeNowNt() - stopEngineRequestTimeNt) < engineSpinningWaitTimeoutNt)
		return true;

	// The idle motor valve is still moving! Give it some time to park (but wait no more than 10 secs)
	// Usually it can move to the initial 'cranking' position or zero 'parking' position.
	const efitick_t idleMotorWaitTimeoutNt = 10 * NT_PER_SECOND;
	if (isIdleMotorBusy() && (getTimeNowNt() - stopEngineRequestTimeNt) < idleMotorWaitTimeoutNt)
		return true;
#endif /* EFI_MAIN_RELAY_CONTROL */
	return false;
}

bool Engine::isMainRelayEnabled() const {
#if EFI_MAIN_RELAY_CONTROL
	return enginePins.mainRelay.getLogicValue();
#else
	// if no main relay control, we assume it's always turned on
	return true;
#endif /* EFI_MAIN_RELAY_CONTROL */
}

injection_mode_e getCurrentInjectionMode() {
	auto mode = getEngineRotationState()->isCranking() ? engineConfiguration->crankingInjectionMode
													   : engineConfiguration->injectionMode;

#if EFI_SHAFT_POSITION_INPUT
	if (mode == IM_SEQUENTIAL) {
		bool missingPhaseInfoForSequential = !engine->triggerCentral.triggerState.hasSynchronizedPhase();

		bool willGetSequentialInfoLater = engine->triggerCentral.triggerState.expectDisambiguation();

		// IF
		// - We do not currently have full sync
		// - AND we expect to get it later (ie, once the cam syncs)
		// THEN hold off on sequential, and stay in batch fueling for now.
		// This applies while cranking too: sequential pulses timed off a guessed phase land 360
		// degrees away from where they were intended about half the time, then get skipped or
		// doubled when the phase corrects. Batch fires each 360 degree pair together, so it
		// delivers the same fuel to every cylinder regardless of which way the phase guess went.
		if (missingPhaseInfoForSequential && willGetSequentialInfoLater) {
			return IM_BATCH;
		}
	}
#endif /* EFI_SHAFT_POSITION_INPUT */

	return mode;
}

/**
 * The idea of this method is to execute all heavy calculations in a lower-priority thread,
 * so that trigger event handler/IO scheduler tasks are faster.
 */
void Engine::periodicFastCallback() {
	ScopePerf pc(PE::EnginePeriodicFastCallback);

	// Before anything that consumes frequency sensors, so they see this tick's value
	FrequencySensor::updateAll(getTimeNowNt());

	engineState.periodicFastCallback();

	engineModules.apply_all([](auto& m) { m.onFastCallback(); });

#if EFI_ENGINE_CONTROL
	// Last, once everything an injection depends on (fuel mass, injector model, wall wetting) is up to date
	injectionEvents.updateDurationEstimates();
#endif // EFI_ENGINE_CONTROL
}

EngineRotationState* getEngineRotationState() {
	return &engine->rpmCalculator;
}

EngineState* getEngineState() {
	return &engine->engineState;
}

TunerStudioOutputChannels* getTunerStudioOutputChannels() {
	return &engine->outputChannels;
}

Scheduler* getScheduler() {
	return &engine->scheduler;
}

#if EFI_SHAFT_POSITION_INPUT
TriggerCentral* getTriggerCentral() {
	return &engine->triggerCentral;
}
#endif // EFI_SHAFT_POSITION_INPUT

LimpManager* getLimpManager() {
	return &engine->module<LimpManager>().unmock();
}

#if EFI_ENGINE_CONTROL
FuelSchedule* getFuelSchedule() {
	return &engine->injectionEvents;
}

IgnitionEventList* getIgnitionEvents() {
	return &engine->ignitionEvents;
}
#endif // EFI_ENGINE_CONTROL
