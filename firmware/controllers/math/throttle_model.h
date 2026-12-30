#pragma once

#include "throttle_model_generated.h"

struct ThrottleModelBase : public throttle_model_s, public EngineModule {
public:
	using interface_t = ThrottleModelBase;

	void onSlowCallback() override;

	float estimateThrottleFlow(float tip, float tps, float map, float iat);
	expected<float> estimateThrottleFlow(float map, float tps);

	float partThrottleFlow(float tps, float flowCorrection) const;
	float partThrottleFlow(float tps, float pressureRatio, float p_up, float iat) const;

	// How much would flow through the throttle if it was choked (a low enough MAP), in g/s?
	float chokedFlow(float tps, float p_up, float iat) const;

	float throttlePositionForFlow(float flow, float pressureRatio, float p_up, float iat) const;

	// Throttle angle above which the engine, not the throttle, limits flow: opening past it
	// recovers essentially no airflow. Returns 0 when the engine flow ceiling isn't known yet.
	float crossoverAngle(float tip, float iat) const;

protected:
	// Given some TPS, what is the normalized choked flow in g/s?
	virtual float effectiveArea(float tps) const = 0;

	// The inverse of effectiveArea(), for a model that can work it out directly. Otherwise it's solved for.
	virtual expected<float> positionForArea(float /*area*/) const {
		return unexpected;
	}

	// Given some MAP, what is the most the engine can pull through a wide open throttle, in g/s?
	virtual float maxEngineFlow(float map) const = 0;
};

class ThrottleModel : public ThrottleModelBase {
	float effectiveArea(float tps) const override;
	expected<float> positionForArea(float area) const override;
	float maxEngineFlow(float map) const override;
};
