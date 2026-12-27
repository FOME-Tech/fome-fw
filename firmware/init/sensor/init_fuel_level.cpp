#include "pch.h"

#include "init.h"
#include "adc_subscription.h"
#include "functional_sensor.h"

static FunctionalSensor fuelSensor(SensorType::FuelLevel, /* timeoutPeriod = */ MS2NT(500));

struct FuelLevelTable : public SensorConverter {
	SensorResult convert(float input) const override {
		return interpolate2d(input, config->fuelLevelBins, config->fuelLevelValues);
	}
};

static FuelLevelTable fuelCurve;

void initFuelLevel() {
	adc_channel_e channel = engineConfiguration->fuelLevelSensor;

	if (!isAdcChannelValid(channel)) {
		return;
	}

	fuelSensor.setFunction(fuelCurve);

	// This would ideally be far slower to reject fuel tank slosh, but a biquad this far below the
	// ADC update rate is numerically degenerate in float32 - see Biquad::configureLowpass.
	AdcSubscription::SubscribeSensor(fuelSensor, channel, /*lowpassCutoff =*/2);
	fuelSensor.Register();
}

void deinitFuelLevel() {
	AdcSubscription::UnsubscribeSensor(fuelSensor, engineConfiguration->fuelLevelSensor);
}
