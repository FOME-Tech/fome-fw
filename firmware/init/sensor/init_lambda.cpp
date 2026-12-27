#include "pch.h"

#include "init.h"
#include "adc_subscription.h"
#include "linear_func.h"
#include "live_data.h"

static LinearFunc func;

static FunctionalSensor lambdaSensor(SensorType::Lambda1, MS2NT(50));
static FunctionalSensor lambdaSensor2(SensorType::Lambda2, MS2NT(50));

#include "AemXSeriesLambda.h"

#if EFI_CAN_SUPPORT || EFI_UNIT_TEST
static AemXSeriesWideband canWidebands[] = {
		{0, SensorType::Lambda1},
		{1, SensorType::Lambda2},
		{2, SensorType::Lambda3},
		{3, SensorType::Lambda4},
};
#endif

template <>
const wideband_state_s* getLiveData(size_t idx) {
#if EFI_CAN_SUPPORT || EFI_UNIT_TEST
	if (idx < efi::size(canWidebands)) {
		return &canWidebands[idx];
	}
#endif

	return nullptr;
}

void updateWidebandAliveTimers() {
#if EFI_CAN_SUPPORT || EFI_UNIT_TEST
	for (size_t i = 0; i < efi::size(canWidebands); i++) {
		canWidebands[i].updateTimeSinceLastFrame();
	}
#endif
}

static bool useCanWidebands() {
#if EFI_CAN_SUPPORT || EFI_UNIT_TEST
	return engineConfiguration->widebandMode != WidebandMode::Analog;
#else
	return false;
#endif
}

static void initLambdaSensor(FunctionalSensor& sensor, adc_channel_e channel) {
	if (!isAdcChannelValid(channel)) {
		return;
	}

	AdcSubscription::SubscribeSensor(sensor, channel, 10);
	sensor.Register();
}

void initLambda() {

#if EFI_CAN_SUPPORT || EFI_UNIT_TEST
	if (useCanWidebands()) {
		if (!engineConfiguration->canWriteEnabled || !engineConfiguration->canReadEnabled) {
			firmwareError("CAN read and write are required to use CAN wideband.");
			return;
		}

		for (size_t i = 0; i < efi::size(canWidebands); i++) {
			registerCanSensor(canWidebands[i]);
		}

		return;
	}
#endif

	auto& cfg = engineConfiguration->afr;
	float minLambda = (cfg.value1 + engineConfiguration->egoValueShift) / 14.7f;
	float maxLambda = (cfg.value2 + engineConfiguration->egoValueShift) / 14.7f;

	func.configure(cfg.v1, minLambda, cfg.v2, maxLambda, 0, 5);

	lambdaSensor.setFunction(func);
	lambdaSensor2.setFunction(func);

	initLambdaSensor(lambdaSensor, engineConfiguration->afr.hwChannel);
	initLambdaSensor(lambdaSensor2, engineConfiguration->afr.hwChannel2);
}

void deinitLambda() {
	// The analog and CAN widebands register as the same sensors, so whichever isn't used any more has to let go of them
	bool useCan = useCanWidebands();

	AdcSubscription::UnsubscribeSensor(lambdaSensor, useCan ? EFI_ADC_NONE : engineConfiguration->afr.hwChannel);
	AdcSubscription::UnsubscribeSensor(lambdaSensor2, useCan ? EFI_ADC_NONE : engineConfiguration->afr.hwChannel2);

#if EFI_CAN_SUPPORT || EFI_UNIT_TEST
	if (!useCan) {
		// They stay CAN listeners, but ignore every frame while the type is analog
		for (auto& wideband : canWidebands) {
			wideband.unregister();
		}
	}
#endif
}
