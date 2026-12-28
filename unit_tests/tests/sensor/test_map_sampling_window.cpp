#include "pch.h"

// The default sampling window should watch each cylinder breathe in, so that its reading belongs to that cylinder
TEST(MapSamplingWindow, DefaultIsInsideOwnIntakeStroke) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);

	for (auto firingOrder : {FO_1, FO_1_3_2, FO_1_3_4_2, FO_1_2_4_5_3}) {
		engineConfiguration->firingOrder = firingOrder;
		prepareOutputSignals();

		for (float rpm : {500, 800, 3000, 7000, 9000}) {
			Sensor::setMockValue(SensorType::Rpm, rpm);
			engine->module<MapAveragingModule>()->onFastCallback();

			for (size_t i = 0; i < engine->engineState.cylinderCount; i++) {
				// Relative to this cylinder's firing TDC. Intake runs from 360 to 540 degrees.
				float start = engine->engineState.mapAveragingStart[i] - engine->cylinders[i].getAngleOffset();
				wrapAngle(start, "test", ObdCode::CUSTOM_ERR_6562);
				float end = start + engine->engineState.mapAveragingDuration;

				EXPECT_GE(start, 360) << "firing order " << firingOrder << " cylinder " << i << " rpm " << rpm;
				EXPECT_LE(end, 540) << "firing order " << firingOrder << " cylinder " << i << " rpm " << rpm;
			}
		}
	}
}
