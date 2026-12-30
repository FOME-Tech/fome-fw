/**
 * @file soft_spark_limiter.cpp
 *
 * @see soft_spark_limiter.h
 */

#include "pch.h"

#include "soft_spark_limiter.h"
#include "tinymt32.h"

static tinymt32_t makeRandomState() {
	tinymt32_t state{};

	// TinyMT's published parameter set, which gives it its full period
	state.mat1 = 0x8f7011ee;
	state.mat2 = 0xfc78ff1f;
	state.tmat = 0x3793fdff;

	tinymt32_init(&state, 1345135);
	return state;
}

// Shared by every limiter: they're all called from the same place, one after another
static tinymt32_t randomState = makeRandomState();

void SoftSparkLimiter::setTargetSkipRatio(float targetSkipRatio) {
	m_targetSkipRatio = targetSkipRatio;
}

bool SoftSparkLimiter::shouldSkip() {
	float ratio = m_targetSkipRatio;

	// No cut and full cut are exact and take effect on the very next spark, whatever was still owed.
	// Written so that NaN means no cut.
	if (!(ratio > 0)) {
		m_skipsOwed = 0;
		return false;
	}

	if (ratio >= 1) {
		m_skipsOwed = 0;
		return true;
	}

	// Each spark adds its share to what's owed, and each skip pays back one. What's owed always stays
	// between -1 and 1, so the delivered cut tracks the request to within a single spark, instead of
	// clumping like independent random skips would.
	//
	// Which spark pays is random, so the cut doesn't settle on the same cylinders. These probabilities
	// keep the average owed at zero for every spark, which gives every cylinder an equal share. Simply
	// comparing what's owed to a random number doesn't: at 0.25 on a four cylinder, one cylinder would
	// get four times the cut of another.
	float probability;

	if (m_skipsOwed >= 0) {
		// Certain if not skipping would leave us a whole skip behind
		probability = ratio / (1 - m_skipsOwed);
	} else {
		// Zero or less if we'd still be ahead without skipping
		probability = (m_skipsOwed + ratio) / (1 + m_skipsOwed);
	}

	bool skip = tinymt32_generate_float(&randomState) < probability;

	m_skipsOwed += ratio - (skip ? 1 : 0);

	return skip;
}
