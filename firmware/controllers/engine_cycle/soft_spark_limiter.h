/**
 * @file soft_spark_limiter.h
 *
 * Cuts a requested fraction of sparks, to reduce torque without cutting every cylinder at once.
 */

#pragma once

class SoftSparkLimiter {
public:
	// Fraction of sparks to skip: 0 fires every spark, 1 skips every spark
	void setTargetSkipRatio(float targetSkipRatio);

	// Call exactly once for each spark that's about to be scheduled
	bool shouldSkip();

private:
	float m_targetSkipRatio = 0;

	// How many skips we're behind the target (or ahead, if negative)
	float m_skipsOwed = 0;
};
