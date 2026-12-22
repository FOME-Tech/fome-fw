#include "pch.h"

#include "adc_subscription.h"
#include "linear_func.h"
#include "fallback_sensor.h"
#include "rate_sensor.h"
#include "functional_sensor.h"

static LinearFunc baroConverter;
static FunctionalSensor baroSensor(SensorType::BarometricPressure, MS2NT(50));

// This converter is shared between both fast and slow: the only difference is
// how the *voltage* is determined, not how its converted to a pressure.
static LinearFunc mapConverter;
static FunctionalSensor slowMapSensor(SensorType::MapSlow, MS2NT(50));
static FunctionalSensor slowMapSensor2(SensorType::MapSlow2, MS2NT(50));
static FunctionalSensor compressorDischargePress(SensorType::CompressorDischargePressure, MS2NT(50));
static FunctionalSensor throttleInletPress(SensorType::ThrottleInletPressure, MS2NT(50));

// lowest reasonable idle is maybe 600 rpm
// one sample per cycle (1 cylinder, or "sample one cyl" mode) gives a period of 100ms
// add some margin -> 200ms timeout for fast MAP sampling
//
// Fast MAP tracks its rate of change, for the boost D term. It updates once per cylinder event, and
// cylinders read slightly differently: 50 ms spans a whole engine cycle above 2400 rpm, so those
// differences mostly cancel out where boost control runs.
static constexpr efidur_t mapRateInterval = MS2NT(50);
static RateSensor<MapAverager> fastMapSensor(mapRateInterval, SensorType::MapFast, MS2NT(200));
static RateSensor<MapAverager> fastMapSensor2(mapRateInterval, SensorType::MapFast2, MS2NT(200));

MapAverager& getMapAvg(size_t idx) {
	return idx == 0 ? fastMapSensor : fastMapSensor2;
}

// Combine MAP sensors: prefer fast sensor, but use slow if fast is unavailable.
static FallbackSensor mapCombiner(SensorType::Map, SensorType::MapFast, SensorType::MapSlow);
static FallbackSensor mapCombiner2(SensorType::Map2, SensorType::MapFast2, SensorType::MapSlow2);

// helper struct for the local getMapCfg function
struct MapCfg {
	float v1;
	float map1;
	float v2;
	float map2;
};

static MapCfg getMapCfg(const air_pressure_sensor_config_s& sensorConfig) {
	switch (sensorConfig.type) {
		case MT_DENSO183:
			return {0, -6.64, 5, 182.78};
		case MT_MPX4100:
			return {0.306, 20, 4.897, 105};
		case MT_MPX4250:
		case MT_MPX4250A:
			return {0.204, 20, 4.896, 250};
		case MT_HONDA3BAR:
			return {0.5, 91.422, 3.0, 0};
		case MT_DODGE_NEON_2003:
			return {0.4, 15.34, 4.5, 100};
		case MT_SUBY_DENSO:
			return {0, 0, 5, 200};
		case MT_GM_3_BAR:
			return {0.631, 40, 4.914, 304};
		case MT_GM_2_BAR:
			return {0, 8.8, 5, 208};
		case MT_GM_1_BAR:
			return {0, 10, 5, 105};
		case MT_TOYOTA_89420_02010:
			return {3.7 - 2, 33.32, 3.7, 100};
		case MT_MAZDA_1_BAR:
			return {0, 2.5, 5, 117};
		case MT_BOSCH_2_5:
			// kpa=54.11764705882353v−1.6470588235294201
			return {0.4, 20, 4.65, 250};
		case MT_MPXH6400:
			return {0.2, 20, 4.8, 400};
		default:
			firmwareError(ObdCode::CUSTOM_ERR_MAP_TYPE, "Unknown MAP type: decoder %d", sensorConfig.type);
			// falls through to custom
			return {};
		case MT_CUSTOM:
			return {engineConfiguration->mapLowValueVoltage,
					sensorConfig.lowValue,
					engineConfiguration->mapHighValueVoltage,
					sensorConfig.highValue};
	}
}

void configureMapFunction(LinearFunc& converter, const air_pressure_sensor_config_s& sensorConfig) {
	auto cfg = getMapCfg(sensorConfig);

	converter.configure(
			cfg.v1,
			cfg.map1,
			cfg.v2,
			cfg.map2,
			engineConfiguration->mapErrorDetectionTooLow,
			engineConfiguration->mapErrorDetectionTooHigh);
}

void initMap() {
	// Set up the conversion function
	configureMapFunction(mapConverter, engineConfiguration->map.sensor);

	slowMapSensor.setFunction(mapConverter);
	slowMapSensor2.setFunction(mapConverter);
	fastMapSensor.setFunction(mapConverter);
	fastMapSensor2.setFunction(mapConverter);
	compressorDischargePress.setFunction(mapConverter);
	throttleInletPress.setFunction(mapConverter);

	auto mapChannel = engineConfiguration->map.sensor.hwChannel;
	if (isAdcChannelValid(mapChannel)) {
		slowMapSensor.Register();
		fastMapSensor.Register();
		mapCombiner.Register();

		// Configure slow MAP as a normal analog sensor
		AdcSubscription::SubscribeSensor(slowMapSensor, mapChannel, 100);

		auto map2Channel = engineConfiguration->map2HwChannel;
		if (isAdcChannelValid(map2Channel)) {
			slowMapSensor2.Register();
			fastMapSensor2.Register();
			mapCombiner2.Register();

			AdcSubscription::SubscribeSensor(slowMapSensor2, map2Channel, 100);
		}
	}

	auto tipChannel = engineConfiguration->throttleInletPressureChannel;
	if (isAdcChannelValid(tipChannel)) {
		throttleInletPress.Register();
		AdcSubscription::SubscribeSensor(throttleInletPress, tipChannel, 100);
	}

	auto cdpChannel = engineConfiguration->compressorDischargePressureChannel;
	if (isAdcChannelValid(cdpChannel)) {
		compressorDischargePress.Register();
		AdcSubscription::SubscribeSensor(compressorDischargePress, cdpChannel, 100);
	}

	auto baroChannel = engineConfiguration->baroSensor.hwChannel;
	if (isAdcChannelValid(baroChannel)) {
		configureMapFunction(baroConverter, engineConfiguration->baroSensor);

		baroSensor.setFunction(baroConverter);
		baroSensor.Register();

		AdcSubscription::SubscribeSensor(baroSensor, baroChannel, 10);
	}
}

void deinitMap() {
	auto mapChannel = engineConfiguration->map.sensor.hwChannel;
	bool hasMap = isAdcChannelValid(mapChannel);
	// MAP2 only exists alongside MAP1, see initMap()
	auto map2Channel = hasMap ? engineConfiguration->map2HwChannel : EFI_ADC_NONE;

	AdcSubscription::UnsubscribeSensor(slowMapSensor, mapChannel);
	AdcSubscription::UnsubscribeSensor(slowMapSensor2, map2Channel);

	// The fast sensors and combiners aren't ADC subscriptions: without an input they go too, as if
	// started without one
	if (!hasMap) {
		fastMapSensor.unregister();
		mapCombiner.unregister();
	}

	if (!isAdcChannelValid(map2Channel)) {
		fastMapSensor2.unregister();
		mapCombiner2.unregister();
	}

	AdcSubscription::UnsubscribeSensor(baroSensor, engineConfiguration->baroSensor.hwChannel);
	AdcSubscription::UnsubscribeSensor(throttleInletPress, engineConfiguration->throttleInletPressureChannel);
	AdcSubscription::UnsubscribeSensor(
			compressorDischargePress, engineConfiguration->compressorDischargePressureChannel);
}
