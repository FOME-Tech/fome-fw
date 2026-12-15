/**
 * @file knock_spectrum.cpp
 */

#include "pch.h"

#include "knock_spectrum.h"

#if EFI_KNOCK_SPECTRUM

#include "dsp/transform_functions.h"
#include "arm_common_tables.h"

static KnockSpectrum instance;

KnockSpectrum& getKnockSpectrum() {
	return instance;
}

bool KnockSpectrum::read(uint8_t cylinder, KnockSpectrumPacket& packet) {
	chibios_rt::CriticalSectionLocker csl;

	bool isReady = m_state == State::Ready;

	if (isReady) {
		packet = m_packet;
	}

	m_wantedCylinder = cylinder;
	m_state = State::Wanted;

	return isReady;
}

bool KnockSpectrum::isWanted(uint8_t cylinder) const {
	return m_state == State::Wanted && (m_wantedCylinder == AnyCylinder || m_wantedCylinder == cylinder);
}

void KnockSpectrum::initTwiddles() {
	if (m_hasTwiddles) {
		return;
	}

	for (size_t i = 0; i < FftSize / 2; i++) {
		float angle = 2 * CONST_PI * i / FftSize;

		m_realTwiddles[2 * i] = sinf(angle);
		m_realTwiddles[2 * i + 1] = cosf(angle);

		m_complexTwiddles[2 * i] = cosf(2 * angle);
		m_complexTwiddles[2 * i + 1] = sinf(2 * angle);
	}

	m_hasTwiddles = true;
}

// Add the power spectrum of up to FftSize samples to m_power
void KnockSpectrum::addSegmentPower(const uint16_t* samples, size_t count, float mean) {
	// Hann window: 0.5 - 0.5 * cos(2 * pi * i / count), where the cosine comes from rotating a unit vector by a fixed
	// step each sample, instead of calling cosf() for each.
	float step = 2 * CONST_PI / count;
	float stepCos = cosf(step);
	float stepSin = sinf(step);
	float c = 1;
	float s = 0;

	for (size_t i = 0; i < count; i++) {
		m_fftInput[i] = (samples[i] - mean) * (0.5f - 0.5f * c);

		float nextC = c * stepCos - s * stepSin;
		s = s * stepCos + c * stepSin;
		c = nextC;
	}

	// A short window is padded with zeroes, which interpolates between the frequencies it can really tell apart
	for (size_t i = count; i < FftSize; i++) {
		m_fftInput[i] = 0;
	}

	// A real FFT of 1024 points is done as a complex one of 512
	static_assert(FftSize == 1024);
	const arm_rfft_fast_instance_f32 fft = {
			{FftSize / 2, m_complexTwiddles, armBitRevIndexTable512, ARMBITREVINDEXTABLE_512_TABLE_LENGTH},
			FftSize,
			m_realTwiddles};

	// This destroys m_fftInput
	arm_rfft_fast_f32(&fft, m_fftInput, m_fftOutput, 0);

	// The first pair is the (real) DC and Nyquist bins, not one complex bin
	m_power[0] += m_fftOutput[0] * m_fftOutput[0];

	for (size_t i = 1; i < KnockSpectrumPacket::BinCount; i++) {
		float re = m_fftOutput[2 * i];
		float im = m_fftOutput[2 * i + 1];
		m_power[i] += re * re + im * im;
	}
}

void KnockSpectrum::process(
		const uint16_t* samples,
		size_t sampleCount,
		float voltsPerCount,
		float sampleRate,
		const KnockSpectrumHeader& header) {
	if (sampleCount == 0) {
		return;
	}

	initTwiddles();

	// Only the work done for each spectrum: the sine tables above are calculated once
	Timer computeTimer;
	computeTimer.reset();

	// Take out the DC bias, so it doesn't leak in to the low bins
	uint32_t sum = 0;
	for (size_t i = 0; i < sampleCount; i++) {
		sum += samples[i];
	}
	float mean = static_cast<float>(sum) / sampleCount;

	for (auto& power : m_power) {
		power = 0;
	}

	// A window too long for one FFT is split in to segments that overlap by at least half, and averaged
	size_t segmentLength = std::min(sampleCount, FftSize);
	size_t excess = sampleCount - segmentLength;
	size_t segmentCount = 1 + (excess + FftSize / 2 - 1) / (FftSize / 2);

	for (size_t i = 0; i < segmentCount; i++) {
		size_t start = segmentCount > 1 ? excess * i / (segmentCount - 1) : 0;
		addSegmentPower(samples + start, segmentLength, mean);
	}

	// Scale so that a sine wave reads its RMS voltage, like the knock level does: an amplitude of A makes a peak of
	// A/2 times the sum of the Hann window, which is half its length.
	float windowSum = 0.5f * segmentLength;
	float scale = 2 * voltsPerCount * voltsPerCount / (windowSum * windowSum * segmentCount);

	// Written in place, as the knock thread's stack is small
	m_packet.header = header;
	m_packet.header.binWidthHz = sampleRate / FftSize;
	m_packet.header.sampleCount = sampleCount;
	m_packet.header.binCount = KnockSpectrumPacket::BinCount;

	for (size_t i = 0; i < KnockSpectrumPacket::BinCount; i++) {
		// The floor only avoids log(0), it's well below the bottom of the range
		float db = 10 * log10f(m_power[i] * scale + 1e-12f);

		m_packet.bins[i] = std::clamp<float>(roundf((db + 100) * 2), 0, 255);
	}

	m_packet.header.computeTimeUs = computeTimer.getElapsedUs();

	chibios_rt::CriticalSectionLocker csl;
	m_state = State::Ready;
}

#endif // EFI_KNOCK_SPECTRUM
