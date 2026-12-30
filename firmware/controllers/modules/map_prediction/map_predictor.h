/**
 * @file map_predictor.h
 *
 * Fuel for a cylinder is chosen well before its intake valve closes. If the throttle has just moved, MAP is still on
 * its way to where it will be by then. This predicts where that is, from throttle position.
 *
 * A model of the manifold runs all the time from TPS and RPM. Only the change it expects between the MAP reading and
 * the intake valve closing is used, added to the measured MAP. So with a steady throttle it adds nothing, and constant
 * errors in the model mostly cancel.
 *
 * For now the result is only logged, fueling doesn't use it.
 */

#pragma once

#include "engine_module.h"
#include "map_prediction_generated.h"

class AirmassVeModelBase;

class MapPredictor : public EngineModule, public map_prediction_s {
public:
	// Call for each fuel calculation, and only for those: the model steps forward in time
	//
	// Not inlined, so that its locals aren't on the main loop's small stack while the rest of the fuel calculation
	// runs.
	__attribute__((noinline)) void update(float rpm, const AirmassVeModelBase& veModel);

	// From now until the intake valve closes on the cylinder about to be injected, in crank degrees
	static angle_t getLookAheadAngle(float rpm);

private:
	void reset();

	struct HistoryEntry {
		// Times are the low bits of an efitick_t, only good for comparing with nearby times
		uint32_t time;
		float modelMap;

		// When the prediction made at this time is for
		uint32_t targetTime;
		float predictedMap;
	};

	// 0 is the newest
	const HistoryEntry& getHistory(size_t age) const;
	HistoryEntry& pushHistory(uint32_t time, float map);

	// The value at some time, interpolated. Unexpected if that's before the oldest entry.
	expected<float>
	interpolateHistory(uint32_t HistoryEntry::* timeField, float HistoryEntry::* valueField, uint32_t time) const;

	void checkPrediction(float measuredMap, uint32_t measuredTime);

	// Has to reach back to when a prediction was made for the MAP being measured now: the look-ahead, plus the age of
	// the reading. At 4 ms each, this is 192 ms, which is enough down to 500 RPM on a four cylinder.
	static constexpr size_t historyLength = 48;
	HistoryEntry m_history[historyLength];
	size_t m_historyCount = 0;
	size_t m_newest = 0;

	float m_modelMap = 0;
	efitick_t m_lastUpdate = 0;

	// The last MAP reading that a prediction was checked against
	uint32_t m_lastCheckedTime = 0;
};
