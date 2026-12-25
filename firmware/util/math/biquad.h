/*
 * @file biquad.h
 *
 * @date Sep 10, 2016
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#pragma once

class Biquad {
public:
	Biquad();

	float filter(float input);

	/**
	 * Filters a block of samples, each multiplied by scale first, and returns the sum of the squares of the output.
	 * The same as calling filter() for each, but quicker for a long block: the state stays in registers instead of
	 * being stored and reloaded for every sample.
	 */
	template <typename TSample>
	float filterSumOfSquares(const TSample* samples, size_t count, float scale) {
		const float la0 = a0, la1 = a1, la2 = a2, lb1 = b1, lb2 = b2;
		float lz1 = z1, lz2 = z2;
		float sumSquares = 0;

		for (size_t i = 0; i < count; i++) {
			float input = scale * samples[i];

			// Exactly as filter()
			float result = input * la0 + lz1;
			lz1 = input * la1 + lz2 - lb1 * result;
			lz2 = input * la2 - lb2 * result;

			sumSquares += result * result;
		}

		z1 = lz1;
		z2 = lz2;
		return sumSquares;
	}
	void reset();
	void cookSteadyState(float steadyStateInput);

	void configureBandpass(float samplingFrequency, float centerFrequency, float Q);

	// Default Q = 0.54, which is the maximum quality factor without time domain overshoot
	// note that it is less than the maximally flat (frequency domain) Q=0.707, which gives some overshoot
	void configureLowpass(float samplingFrequency, float cutoffFrequency, float Q = 0.54f);
	void configureHighpass(float samplingFrequency, float cutoffFrequency, float Q = 0.54f);

private:
	float a0, a1, a2, b1, b2;
	float z1, z2;
};
