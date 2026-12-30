/**
 * @file manifold_model.cpp
 */

#include "pch.h"

#include "manifold_model.h"

// Below this ratio of MAP to inlet pressure, the throttle is choked: a lower MAP doesn't pull any more air in
static constexpr float criticalPressureRatio = 0.528f;

/**
 * This is a backward Euler step: find the MAP at the end of the step whose flows explain the change in MAP over it.
 *
 *     newMap = map + dt * (fillRate * c(newMap) - drawRate * newMap)
 *
 * A forward step isn't usable here. Near wide open, throttle flow changes so quickly with MAP that it would bounce
 * between too much flow and none. It also settles on the same MAP whatever the step size, so looking ahead with a
 * steady throttle predicts no change at all.
 *
 * c is the throttle's flow as a fraction of its choked flow. Above the critical ratio, a quarter ellipse is within 2%
 * of the real curve:
 *
 *     c^2 + u^2 = 1,    u = (newMap / inletPressure - critical) / (1 - critical)
 *
 * and it makes the step above a quadratic in c, so there's nothing to iterate.
 */
float stepManifold(float map, const ManifoldConditions& conditions, float dt) {
	float draw = 1 + dt * conditions.drawRate;
	float fill = dt * conditions.fillRate;

	// The step gives newMap = (map + fill * c) / draw, so u = a + b * c
	float scale = 1 / (draw * conditions.inletPressure * (1 - criticalPressureRatio));
	float a = map * scale - criticalPressureRatio / (1 - criticalPressureRatio);
	float b = fill * scale;

	float c;
	if (a + b <= 0) {
		// Still choked at the end of the step
		c = 1;
	} else if (a >= 1) {
		// Already above inlet pressure (which must have just dropped), so nothing flows in
		c = 0;
	} else {
		c = (sqrtf(1 + b * b - a * a) - a * b) / (1 + b * b);
	}

	return std::min((map + fill * c) / draw, conditions.inletPressure);
}
