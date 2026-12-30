/**
 * @file manifold_model.h
 *
 * Intake manifold filling: air comes in past the throttle, and the cylinders draw it out.
 */

#pragma once

struct ManifoldConditions {
	// Pressure before the throttle, kPa
	float inletPressure;
	// How fast the throttle would raise MAP if its flow was choked, kPa/s
	float fillRate;
	// Fraction of the air in the manifold that the cylinders draw per second
	float drawRate;
};

// Move the manifold forward in time, returns the new MAP. Stable for any time step.
float stepManifold(float map, const ManifoldConditions& conditions, float dt);
