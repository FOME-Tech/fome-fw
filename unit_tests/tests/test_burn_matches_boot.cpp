/**
 * The guard rail for the configuration sequence (config_steps.cpp): burning a configuration must leave the ECU as
 * booting with it would.
 *
 * Each engine preset is booted, and also burned over some other configuration. What the firmware set up is then
 * compared, and so is what its outputs do, with the engine stopped and turning. Nothing here knows about any particular
 * feature: one that only reads its settings at startup, or doesn't let go of something on a burn, shows up as a
 * difference, as long as some preset uses it.
 */

#include "pch.h"

#include "adc_provider.h"
#include "adc_subscription.h"
#include "can_hw.h"
#include "config_steps.h"
#include "frequency_sensor.h"
#include "harness/engine_sim.h"
#include "pin_repository.h"

#include <cstring>
#include <map>
#include <sstream>

using ::testing::_;

// ---------------------------------------------------------------------------------------------
// Analog inputs: every channel reads the same voltage
// ---------------------------------------------------------------------------------------------

static float adcVolts = 0;

struct SameVoltageEverywhere : public AdcProvider {
	const char* name() const override {
		return "test";
	}
	bool enable(const char*, size_t) override {
		return true;
	}
	void disable(size_t) override {}
	float get(size_t) const override {
		return adcVolts;
	}
};

static void registerTestAdc() {
	static SameVoltageEverywhere provider;
	static bool registered = false;
	if (!registered) {
		registered = true;
		registerAdcProvider(provider, 0, 64);
	}
}

// ---------------------------------------------------------------------------------------------
// What gets compared
// ---------------------------------------------------------------------------------------------

struct PinActivity {
	int pulses = 0;
	int64_t onUs = 0;

	bool isOn = false;
	int64_t onSinceUs = 0;
};

struct EcuState {
	// What was set up: description -> value
	std::map<std::string, std::string> setup;
	// What the outputs did: "phase, pin" -> activity
	std::map<std::string, PinActivity> activity;
};

template <typename T>
static std::string str(const T& value) {
	std::ostringstream s;
	s.precision(4);
	s << value;
	return s.str();
}

static std::string pinName(brain_pin_e pin) {
	return "pin " + str(brainPin_to_index(pin));
}

static std::string describeOutput(const OutputPin& pin) {
	if (!pin.isInitialized()) {
		return "none";
	}

	for (auto mode : {OM_DEFAULT, OM_INVERTED, OM_OPENDRAIN, OM_OPENDRAIN_INVERTED}) {
		if (pin.isConfiguredAs(pin.m_brainPin, mode)) {
			return pinName(pin.m_brainPin) + " mode " + str((int)mode);
		}
	}

	return pinName(pin.m_brainPin) + " unknown mode";
}

static void recordSetup(EngineTestHelper& eth, std::map<std::string, std::string>& out) {
	// Which object provides each sensor
	for (size_t i = 1; i < (size_t)SensorType::PlaceholderLast; i++) {
		auto type = (SensorType)i;
		auto sensor = Sensor::getSensorOfType(type);
		if (sensor) {
			// A few are part of the engine, which is a new one each time
			auto address = (uintptr_t)sensor;
			auto engineAddress = (uintptr_t)&eth.engine;
			bool inEngine = address >= engineAddress && address < engineAddress + sizeof(eth.engine);
			out[std::string("sensor ") + Sensor::getSensorName(type)] =
					inEngine ? "engine's, at " + str(address - engineAddress) : str((const void*)sensor);
		}
	}

	for (unsigned int i = 0; i < getBrainPinTotalNum(); i++) {
		if (auto owner = getBrainUsedPin(i)) {
			out["pin index " + str(i) + " owner"] = owner;
		}
	}

	const std::pair<const char*, const OutputPin*> outputs[] = {
			{"main relay", &enginePins.mainRelay},
			{"hpfp", &enginePins.hpfpValve},
			{"starter", &enginePins.starterControl},
			{"starter disable", &enginePins.starterRelayDisable},
			{"fan 1", &enginePins.fanRelay},
			{"fan 2", &enginePins.fanRelay2},
			{"A/C", &enginePins.acRelay},
			{"fuel pump", &enginePins.fuelPumpRelay},
			{"harley acr", &enginePins.harleyAcr},
			{"harley acr 2", &enginePins.harleyAcr2},
			{"o2 heater", &enginePins.o2heater},
			{"debug trigger sync", &enginePins.debugTriggerSync},
			{"boost", &enginePins.boostPin},
			{"idle", &enginePins.idleSolenoidPin},
			{"idle 2", &enginePins.secondIdleSolenoidPin},
			{"alternator", &enginePins.alternatorPin},
			{"check engine", &enginePins.checkEnginePin},
			{"tach", &enginePins.tachOut},
			{"speedometer", &enginePins.speedoOut},
	};
	for (const auto& [name, pin] : outputs) {
		out[std::string("output ") + name] = describeOutput(*pin);
	}
	for (size_t i = 0; i < efi::size(enginePins.gppwmPins); i++) {
		out["output gppwm " + str(i)] = describeOutput(enginePins.gppwmPins[i]);
	}
	for (size_t i = 0; i < efi::size(enginePins.vvtPins); i++) {
		out["output vvt " + str(i)] = describeOutput(enginePins.vvtPins[i]);
	}
	for (size_t i = 0; i < MAX_CYLINDER_COUNT; i++) {
		out["output injector " + str(i)] = describeOutput(enginePins.injectors[i]);
		out["output injector stage 2 " + str(i)] = describeOutput(enginePins.injectorsStage2[i]);
		out["output coil " + str(i)] = describeOutput(enginePins.coils[i]);
		out["output trailing coil " + str(i)] = describeOutput(enginePins.trailingCoils[i]);
	}

	// Cylinders
	size_t cylinderCount = engine->engineState.cylinderCount;
	out["cylinder count"] = str(cylinderCount);
	for (size_t i = 0; i < cylinderCount; i++) {
		out["cylinder " + str(i) + " angle"] = str(engine->cylinders[i].getAngleOffset());
	}

	// Trigger
	const auto& shape = engine->triggerCentral.triggerShape;
	out["trigger error"] = str(shape.shapeDefinitionError);
	out["trigger events"] = str(shape.getSize());
	out["trigger tdc"] = str(shape.tdcPosition);
	out["trigger gaps"] = str(shape.gapTrackingLength);
	for (int i = 0; i < shape.gapTrackingLength; i++) {
		out["trigger gap " + str(i)] =
				str(shape.syncronizationRatioFrom[i]) + " to " + str(shape.syncronizationRatioTo[i]);
	}
	for (size_t i = 0; i < shape.getSize(); i++) {
		out["trigger event " + str(i)] = str(shape.getAngle(i));
	}

	// CAN
	for (auto [name, driver] : {std::pair{"CAN1", &CAND1}, {"CAN2", &CAND2}}) {
		out[std::string(name) + " state"] = str(driver->state);
		out[std::string(name) + " config"] = str((const void*)driver->config);
	}

	// What the analog sensors make of a few voltages. Read the sensor itself: some are mocked for everyone else.
	for (float volts : {0.7f, 1.6f, 2.3f}) {
		adcVolts = volts;
		for (int i = 0; i < 200; i++) {
			eth.moveTimeForwardUs(1000);
			AdcSubscription::UpdateSubscribers(getTimeNowNt());
			FrequencySensor::updateAll(getTimeNowNt());
		}
		for (size_t i = 1; i < (size_t)SensorType::PlaceholderLast; i++) {
			auto type = (SensorType)i;
			if (auto sensor = Sensor::getSensorOfType(type)) {
				auto result = sensor->get();
				out[std::string("reading ") + Sensor::getSensorName(type) + " at " + str(volts) + "V"] =
						result ? str(result.Value) : "invalid";
			}
		}
	}
	adcVolts = 0;
}

static void recordActivity(EngineTestHelper& eth, std::map<std::string, PinActivity>& out) {
	// Enough air for the injectors to have something to do
	EXPECT_CALL(*eth.mockAirmass, getAirmass(_, _)).WillRepeatedly(Return(AirmassResult{0.3f, 50.0f}));

	// Ignition on, and hot enough for the fans
	Sensor::setMockValue(SensorType::BatteryVoltage, 14);
	Sensor::setMockValue(SensorType::Clt, 115);
	eth.engine.engineModules.apply_all([](auto& m) { m.onIgnitionStateChanged(true); });

	std::string phase = "stopped, ";

	unitTestOutputPinObserver = [&](OutputPin& pin, bool state) {
		if (!pin.isInitialized()) {
			return;
		}

		auto& a = out[phase + pinName(pin.m_brainPin)];
		if (state && !a.isOn) {
			a.pulses++;
			a.onSinceUs = getTimeNowUs();
		} else if (!state && a.isOn) {
			a.onUs += getTimeNowUs() - a.onSinceUs;
		}
		a.isOn = state;
	};

	auto endPhase = [&](const char* next) {
		for (auto& [name, a] : out) {
			if (a.isOn) {
				a.onUs += getTimeNowUs() - a.onSinceUs;
				a.isOn = false;
			}
		}
		phase = next;
	};

	if (engine->triggerCentral.triggerShape.shapeDefinitionError) {
		unitTestOutputPinObserver = nullptr;
		return;
	}

	{
		EngineSim sim(eth);
		sim.runSeconds(1);
		endPhase("turning, ");
		sim.setRpm(1000);
		sim.runSeconds(1);
		endPhase("");
		unitTestOutputPinObserver = nullptr;
	}
}

static EcuState recordState(EngineTestHelper& eth) {
	EcuState state;
	recordSetup(eth, state.setup);
	recordActivity(eth, state.activity);
	return state;
}

// ---------------------------------------------------------------------------------------------
// Boot and burn
// ---------------------------------------------------------------------------------------------

struct TestTune {
	std::string name;
	engine_type_e preset;
	configuration_callback_t callback = emptyCallbackWithConfiguration;
};

// For gtest's failure messages
static void PrintTo(const TestTune& tune, std::ostream* os) {
	*os << tune.name;
}

static const TestTune defaults = {"defaults", engine_type_e::MINIMAL_PINS};

// Features the presets don't use, or all use the same way
static void featuresWired(engine_configuration_s* cfg) {
	cfg->canRxPin = Gpio::D0;
	cfg->canTxPin = Gpio::D1;
	cfg->canBaudRate = B500KBPS;

	cfg->tachOutputPin = Gpio::C1;
	cfg->speedometerOutputPin = Gpio::C2;
	cfg->boostControlPin = Gpio::C3;
	cfg->isBoostControlEnabled = true;
	cfg->boostPwmFrequency = 50;
	cfg->boostControlSafeDutyCycle = 50;
	cfg->gppwm[0].pin = Gpio::C4;
	cfg->gppwm[0].pwmFrequency = 100;
	setTable(cfg->gppwm[0].table, 50);
	cfg->gppwm[1].pin = Gpio::C5;
	cfg->gppwm[1].pwmFrequency = 0;
	setTable(cfg->gppwm[1].table, 100);
	cfg->gppwm[1].onAboveDuty = 60;
	cfg->gppwm[1].offBelowDuty = 40;
	cfg->fanPin = Gpio::C6;
	cfg->fan1UsePwmMode = true;
	cfg->fanPwmFrequency = 60;
	setTable(config->fan1DutyAcOff, 50);
	cfg->disableFan1WhenStopped = false;
	cfg->vvtPins[0] = Gpio::C9;

	cfg->widebandMode = WidebandMode::Analog;
	cfg->afr.hwChannel = EFI_ADC_1;
	cfg->afr.hwChannel2 = EFI_ADC_2;
	cfg->mafAdcChannel = EFI_ADC_3;
	cfg->fuelLevelSensor = EFI_ADC_4;
	setLinearCurve(config->fuelLevelBins, 0, 5, 0.1f);
	setLinearCurve(config->fuelLevelValues, 0, 100, 1);
	cfg->oilPressure.hwChannel = EFI_ADC_5;
	cfg->map.sensor.hwChannel = EFI_ADC_6;

	cfg->vehicleSpeedSensorInputPin = Gpio::D3;
	cfg->auxSpeedSensorInputPin[0] = Gpio::D4;
	cfg->flexSensorPin = Gpio::D5;
	cfg->luaDigitalInputPins[0] = Gpio::D6;
	cfg->brakePedalPin = Gpio::D7;
	cfg->clutchDownPin = Gpio::D8;
	cfg->acSwitch = Gpio::D9;
}

// The same features moved, retimed, switched off, or done the other way
static void featuresOverCan(engine_configuration_s* cfg) {
	cfg->canRxPin = Gpio::B12;
	cfg->canTxPin = Gpio::B13;
	cfg->can2RxPin = Gpio::D0;
	cfg->can2TxPin = Gpio::D1;
	cfg->canBaudRate = B1MBPS;

	cfg->tachOutputPin = Gpio::C2;
	cfg->boostControlPin = Gpio::C3;
	cfg->isBoostControlEnabled = false;
	cfg->gppwm[0].pin = Gpio::C5;
	cfg->gppwm[0].pwmFrequency = 40;
	setTable(cfg->gppwm[0].table, 25);
	cfg->fanPin = Gpio::C6;
	cfg->fan1UsePwmMode = false;
	// Not used in on/off mode, so it shows if the PWM is still running
	setTable(config->fan1DutyAcOff, 25);
	cfg->disableFan1WhenStopped = false;
	cfg->vvtPins[0] = Gpio::C4;

	cfg->widebandMode = WidebandMode::FOMEInternal;
	cfg->afr.hwChannel = EFI_ADC_1;
	cfg->oilPressure.hwChannel = EFI_ADC_3;

	cfg->enableCanVss = true;
	cfg->canVssNbcType = BMW_e90;
	cfg->auxSpeedSensorInputPin[0] = Gpio::D3;
	cfg->auxSpeedSensorInputPin[1] = Gpio::D4;
	cfg->brakePedalPin = Gpio::D8;
	cfg->clutchDownPin = Gpio::D7;
}

static const TestTune wired = {"wired", engine_type_e::MINIMAL_PINS, featuresWired};
static const TestTune overCan = {"over CAN", engine_type_e::MINIMAL_PINS, featuresOverCan};

// nullptr if it can't boot in unit tests at all
static std::unique_ptr<EngineTestHelper> boot(const TestTune& setup) {
	registerTestAdc();

	// Some tests mock sensors without an EngineTestHelper to clear them afterwards
	Sensor::resetAllMocks();

	static configuration_callback_t callback;
	callback = setup.callback;

	// Sensors are static, and keep their last reading: boot later than any earlier test could have left one, so that it
	// has timed out. (The test clock's setter takes an int, so there's room for 2147 seconds.)
	static int bootTimeUs = 1'000'000'000;
	bootTimeUs = std::max<int>(bootTimeUs, getTimeNowUs() + 1'000'000);

	try {
		return std::make_unique<EngineTestHelper>(setup.preset, [](engine_configuration_s* cfg) {
			// The test helper has just set the clock to 0
			setTimeNowUs(bootTimeUs);
			callback(cfg);
		});
	} catch (const std::logic_error& e) {
		printf("%s can't boot: %s\n", setup.name.c_str(), e.what());
	}

	// Its startup stopped half way, so nothing tore it down. Start and tear down something that works instead.
	Sensor::resetRegistry();
	EngineTestHelper cleanup(defaults.preset);
	return nullptr;
}

static void compare(const EcuState& booted, const EcuState& burned) {
	int shown = 0;
	auto differs = [&](const std::string& what, const std::string& a, const std::string& b) {
		if (shown++ < 15) {
			ADD_FAILURE() << what << ": booted " << a << ", burned " << b;
		}
	};

	auto get = [](const auto& map, const std::string& key) {
		auto it = map.find(key);
		return it == map.end() ? std::string("(absent)") : it->second;
	};
	for (const auto& [key, value] : booted.setup) {
		if (get(burned.setup, key) != value) {
			differs(key, value, get(burned.setup, key));
		}
	}
	for (const auto& [key, value] : burned.setup) {
		if (!booted.setup.count(key)) {
			differs(key, "(absent)", value);
		}
	}

	auto describe = [](const PinActivity& a) { return str(a.pulses) + " pulses, on " + str(a.onUs * 1e-3f) + "ms"; };
	auto check = [&](const std::string& key, const PinActivity& a, const PinActivity& b) {
		// A PWM that was already running is at some other point in its period: up to one pulse either way
		float pulseUs = std::max(a.pulses ? (float)a.onUs / a.pulses : 0, b.pulses ? (float)b.onUs / b.pulses : 0);
		if (std::abs(a.pulses - b.pulses) > 1 || std::abs(a.onUs - b.onUs) > pulseUs + 1000) {
			differs(key, describe(a), describe(b));
		}
	};
	for (const auto& [key, a] : booted.activity) {
		auto it = burned.activity.find(key);
		check(key, a, it == burned.activity.end() ? PinActivity{} : it->second);
	}
	for (const auto& [key, b] : burned.activity) {
		if (!booted.activity.count(key)) {
			check(key, {}, b);
		}
	}

	if (shown > 15) {
		ADD_FAILURE() << "...and " << (shown - 15) << " more differences";
	}
}

static void burnMatchesBoot(const TestTune& from, const TestTune& to) {
	auto image = std::make_unique<persistent_config_s>();
	EcuState booted;
	{
		auto eth = boot(to);
		if (!eth) {
			GTEST_SKIP() << to.name << " can't boot in unit tests";
		}
		memcpy(image.get(), &eth->persistentConfig, sizeof(*image));
		booted = recordState(*eth);
	}

	auto eth = boot(from);
	if (!eth) {
		GTEST_SKIP() << from.name << " can't boot in unit tests";
	}
	memcpy(&eth->persistentConfig, image.get(), sizeof(*image));
	incrementGlobalConfigurationVersion();
	// As at the end of the test helper's startup
	eth->engine.periodicSlowCallback();
	auto burned = recordState(*eth);

	compare(booted, burned);
}

static std::vector<TestTune> allPresets() {
	std::vector<TestTune> result;
	for (int i = 0; i < 100; i++) {
		auto preset = (engine_type_e)i;
		std::string name = getEngine_type_e(preset);
		if (name.find("UNUSED") != std::string::npos || name == "unknown") {
			continue;
		}

		result.push_back({name, preset});
	}
	return result;
}

// The harness: booting the same thing twice has to look the same, or no difference below means anything
TEST(BurnMatchesBoot, RebootIsRepeatable) {
	for (const auto& setup : {defaults, wired, overCan, TestTune{"NB2", engine_type_e::HELLEN_NB2}}) {
		SCOPED_TRACE(setup.name);
		EcuState states[2];
		for (auto& state : states) {
			auto eth = boot(setup);
			ASSERT_TRUE(eth);
			state = recordState(*eth);
		}
		compare(states[0], states[1]);
	}
}

// ...nor if there's nothing to see. Each of these outputs has to be at work in both, not just in the first.
TEST(BurnMatchesBoot, OutputsAreObserved) {
	for (int i = 0; i < 2; i++) {
		auto eth = boot(wired);
		ASSERT_TRUE(eth);
		auto state = recordState(*eth);

		auto pulses = [&](const char* phase, brain_pin_e pin) { return state.activity[phase + pinName(pin)].pulses; };
		// Boost at 50 Hz, GPPWM at 100 Hz, fan at 60 Hz, for one second. The fan starts on its first update, 50 ms in.
		EXPECT_NEAR(50, pulses("stopped, ", Gpio::C3), 5);
		EXPECT_NEAR(100, pulses("stopped, ", Gpio::C4), 5);
		EXPECT_NEAR(60, pulses("stopped, ", Gpio::C6), 5);
		// Tachometer: once per spark
		EXPECT_GT(pulses("turning, ", Gpio::C1), 10);
	}
}

TEST(BurnMatchesBoot, Features) {
	const std::pair<const TestTune&, const TestTune&> burns[] = {
			{defaults, wired},
			{wired, defaults},
			{defaults, overCan},
			{overCan, defaults},
			{wired, overCan},
			{overCan, wired}};
	for (const auto& [from, to] : burns) {
		SCOPED_TRACE(from.name + " -> " + to.name);
		burnMatchesBoot(from, to);
	}
}

class BurnMatchesBootPreset : public ::testing::TestWithParam<TestTune> {};

INSTANTIATE_TEST_SUITE_P(Presets, BurnMatchesBootPreset, ::testing::ValuesIn(allPresets()), [](const auto& paramInfo) {
	return paramInfo.param.name;
});

// An ECU that lost its tune and booted on defaults, then gets it back from the PC
TEST_P(BurnMatchesBootPreset, OverDefaults) {
	burnMatchesBoot(defaults, GetParam());
}

// The other way around, for what isn't let go of
TEST_P(BurnMatchesBootPreset, BackToDefaults) {
	burnMatchesBoot(GetParam(), defaults);
}
