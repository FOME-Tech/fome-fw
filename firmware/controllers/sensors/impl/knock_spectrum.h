/**
 * @file knock_spectrum.h
 *
 * Frequency spectrum of the knock sensor signal, for the FOME console's knock spectrogram. Only for looking at: knock
 * detection doesn't use it.
 */

#pragma once

#if EFI_KNOCK_SPECTRUM

struct KnockSpectrumHeader {
	// Frequency of each bin is its index times this
	float binWidthHz;

	// Center frequency of the filter that knock detection uses
	float filterHz;

	uint16_t rpm;

	// Number of ADC samples the spectrum was made from
	uint16_t sampleCount;

	uint8_t cylinder;
	uint8_t channel;

	// Whether knock detection thought this one was knock
	uint8_t isKnock;

	uint8_t binCount;

	// How long the ECU took to calculate this spectrum, for debugging. Wall time, so it includes anything that
	// interrupted the knock thread.
	uint32_t computeTimeUs;

	// Sample rate measured from how long the ADC took, for checking the one binWidthHz comes from
	float measuredSampleRateHz;
};

// Sent to the console as is: keep in sync with KnockSpectrum.java
struct KnockSpectrumPacket {
	static constexpr size_t BinCount = 128;

	KnockSpectrumHeader header;

	// Level in 0.5dB steps, where 0 is -100 dBv
	uint8_t bins[BinCount];
};

static_assert(sizeof(KnockSpectrumPacket) == 152);

/**
 * Holds the latest spectrum. One is only calculated after somebody asks for it, so this costs nothing unless the
 * console is looking, and then no more than one per request.
 */
class KnockSpectrum {
public:
	static constexpr size_t FftSize = 1024;

	static constexpr uint8_t AnyCylinder = 0xFF;

	/**
	 * Called by the communication thread: get the latest spectrum, and ask for the next.
	 *
	 * @param cylinder cylinder the next spectrum should be from, or AnyCylinder
	 * @return false if there has been no new spectrum since the last call
	 */
	bool read(uint8_t cylinder, KnockSpectrumPacket& packet);

	// The rest is called by the knock thread

	// Does anybody want a spectrum of this cylinder?
	bool isWanted(uint8_t cylinder) const;

	/**
	 * Only call this if isWanted().
	 *
	 * @param header describes the knock event. The fields about the spectrum itself are filled in here.
	 */
	void
	process(const uint16_t* samples,
			size_t sampleCount,
			float voltsPerCount,
			float sampleRate,
			const KnockSpectrumHeader& header);

private:
	void initTwiddles();
	void addSegmentPower(const uint16_t* samples, size_t count, float mean);

	enum class State : uint8_t {
		Idle,	// Nobody is looking
		Wanted, // Waiting for the next suitable knock window
		Ready,	// Finished, waiting to be read
	};

	volatile State m_state = State::Idle;
	volatile uint8_t m_wantedCylinder = AnyCylinder;

	// Belongs to the knock thread while Wanted, and to the communication thread while Ready
	KnockSpectrumPacket m_packet{};

	// Sine tables for the FFT, the same as CMSIS-DSP's twiddleCoef_512 and twiddleCoef_rfft_1024. Calculated the first
	// time they're needed, since 8KB of flash is harder to find than 8KB of RAM.
	bool m_hasTwiddles = false;
	float m_complexTwiddles[FftSize];
	float m_realTwiddles[FftSize];

	float m_fftInput[FftSize];
	float m_fftOutput[FftSize];
	float m_power[KnockSpectrumPacket::BinCount];
};

KnockSpectrum& getKnockSpectrum();

#endif // EFI_KNOCK_SPECTRUM
