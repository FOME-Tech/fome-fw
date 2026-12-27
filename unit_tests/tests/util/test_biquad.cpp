#include "pch.h"

#include "biquad.h"

// The interesting cases are the slow ones: as cutoff/sampling shrinks the poles crowd up against
// z = 1, and the (1 + b1 + b2) that sets the DC gain is computed by catastrophic cancellation.
// fs/1000 is the slowest we allow, and it has to still pass DC at unity gain.
static float measureDcGain(float samplingFrequency, float cutoffFrequency) {
	Biquad bq;
	bq.configureLowpass(samplingFrequency, cutoffFrequency);

	constexpr float input = 2.5f;

	bq.cookSteadyState(input);

	// Long enough to settle even the slowest filter we allow
	float out = 0;
	for (int i = 0; i < 100000; i++) {
		out = bq.filter(input);
	}

	return out / input;
}

TEST(Biquad, LowpassDcGain) {
	// ADC subscription rates, from the fastest sensor bandwidth down to the slowest we allow
	EXPECT_NEAR(measureDcGain(500, 200), 1.0f, 1e-3);
	EXPECT_NEAR(measureDcGain(500, 10), 1.0f, 1e-3);
	EXPECT_NEAR(measureDcGain(500, 2), 1.0f, 1e-3);
	EXPECT_NEAR(measureDcGain(500, 0.5f), 1.0f, 1e-3);

	// H7 boards run the ADC twice as fast, so every cutoff is half as many samples wide
	EXPECT_NEAR(measureDcGain(1000, 2), 1.0f, 1e-3);
	EXPECT_NEAR(measureDcGain(1000, 1), 1.0f, 1e-3);

	// FrequencySensor filters per-edge, so its sampling frequency is 1
	EXPECT_NEAR(measureDcGain(1, 0.35f), 1.0f, 1e-3);
	EXPECT_NEAR(measureDcGain(1, 0.001f), 1.0f, 1e-3);
}

TEST(Biquad, LowpassSettles) {
	// The slowest filter we allow is the one most likely to walk off on its own
	Biquad bq;
	bq.configureLowpass(1000, 1);

	// A step from 0 should approach the new value monotonically enough to stay well bounded -
	// Q of 0.54 gives a fraction of a percent of overshoot and nothing more
	for (int i = 0; i < 1000000; i++) {
		float out = bq.filter(1);
		EXPECT_GE(out, 0);
		EXPECT_LE(out, 1.01f);
	}

	EXPECT_NEAR(bq.filter(1), 1.0f, 1e-3);
}

// The knock thread filters whole windows at once: it must match filtering one sample at a time
TEST(Biquad, FilterSumOfSquaresMatchesFilter) {
	constexpr float sampleRate = 281250;
	constexpr float voltsPerCount = 3.3f / 4095;

	// Knock-like ADC samples: mid rail, noise and a tone
	std::vector<uint16_t> samples;
	uint32_t seed = 12345;
	for (int i = 0; i < 2048; i++) {
		seed = seed * 1103515245 + 12345;
		float noise = (int)((seed >> 16) % 201) - 100;
		float tone = 300 * sinf(2 * 3.14159265f * 13000 * i / sampleRate);
		samples.push_back(2048 + noise + tone);
	}

	Biquad perSample;
	perSample.configureBandpass(sampleRate, 13000, 3);
	perSample.cookSteadyState(1.65f);
	Biquad block = perSample;

	float expected = 0;
	for (uint16_t sample : samples) {
		float filtered = perSample.filter(voltsPerCount * sample);
		expected += filtered * filtered;
	}

	float actual = block.filterSumOfSquares(samples.data(), samples.size(), voltsPerCount);

	ASSERT_GT(expected, 0);
	EXPECT_NEAR(expected, actual, expected * 1e-5f);

	// And it leaves the filter in the same state
	EXPECT_NEAR(perSample.filter(1.65f), block.filter(1.65f), 1e-6f);
}
