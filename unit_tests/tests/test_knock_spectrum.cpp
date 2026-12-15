#include "pch.h"

#include "knock_spectrum.h"

#include <cmath>
#include <vector>

static constexpr float sampleRate = 250000;
static constexpr float voltsPerCount = 3.3f / 65535;
static constexpr float binWidth = sampleRate / KnockSpectrum::FftSize;

// Sine wave centered on half of the ADC's range, where the knock sensor input is biased
static std::vector<uint16_t> makeSine(size_t count, float hz, float voltsRms) {
	std::vector<uint16_t> result(count);

	for (size_t i = 0; i < count; i++) {
		double volts = 1.65 + sqrt(2) * voltsRms * sin(2 * M_PI * hz * i / sampleRate);
		result[i] = static_cast<uint16_t>(lround(volts / voltsPerCount));
	}

	return result;
}

static float binToDb(uint8_t bin) {
	return bin / 2.0f - 100;
}

static size_t findPeak(const KnockSpectrumPacket& packet) {
	return std::max_element(std::begin(packet.bins), std::end(packet.bins)) - std::begin(packet.bins);
}

static KnockSpectrumPacket getSpectrum(const std::vector<uint16_t>& samples) {
	// Big, so not on the stack
	static KnockSpectrum dut;

	KnockSpectrumPacket packet{};
	dut.read(KnockSpectrum::AnyCylinder, packet);
	dut.process(samples.data(), samples.size(), voltsPerCount, sampleRate, {});
	EXPECT_TRUE(dut.read(KnockSpectrum::AnyCylinder, packet));
	return packet;
}

TEST(KnockSpectrum, FrequencyAndLevel) {
	// Shorter than, the same as, and longer than the FFT (2 and 3 segments)
	for (size_t count : {312, 1024, 1500, 2048}) {
		// On and between bins
		for (float hz : {20 * binWidth, 6700.0f, 13300.0f, 25000.0f}) {
			SCOPED_TRACE(testing::Message() << count << " samples, " << hz << " Hz");

			// 0.1 volt = -20 dBv
			auto packet = getSpectrum(makeSine(count, hz, 0.1f));

			EXPECT_FLOAT_EQ(packet.header.binWidthHz, binWidth);
			EXPECT_EQ(packet.header.sampleCount, count);
			EXPECT_EQ(packet.header.binCount, 128);

			size_t peak = findPeak(packet);
			EXPECT_NEAR(peak * packet.header.binWidthHz, hz, binWidth);

			// A frequency half way between two bins reads up to 1.4 dB low with a Hann window
			EXPECT_GT(binToDb(packet.bins[peak]), -22);
			EXPECT_LT(binToDb(packet.bins[peak]), -19.4f);

			// Nothing far away from the peak
			EXPECT_LT(binToDb(packet.bins[peak > 64 ? 5 : 120]), -70);
		}
	}
}

TEST(KnockSpectrum, SeparatesTwoTones) {
	// 45 degrees at 6000 RPM: the first knock mode of an 86mm bore, and twice that
	auto samples = makeSine(312, 6700, 0.1f);
	auto second = makeSine(312, 13300, 0.05f);

	for (size_t i = 0; i < samples.size(); i++) {
		samples[i] += second[i] - 32768;
	}

	auto packet = getSpectrum(samples);

	EXPECT_NEAR(binToDb(packet.bins[27]), -20, 1);
	EXPECT_NEAR(binToDb(packet.bins[54]), -26, 1);
	// Half way between
	EXPECT_LT(binToDb(packet.bins[41]), -50);
}

TEST(KnockSpectrum, NoSignal) {
	auto packet = getSpectrum(std::vector<uint16_t>(500, 32768));

	// DC isn't signal
	for (auto bin : packet.bins) {
		EXPECT_EQ(bin, 0);
	}
}

TEST(KnockSpectrum, OnlyWhenWanted) {
	static KnockSpectrum dut;
	auto samples = makeSine(312, 6700, 0.1f);
	KnockSpectrumPacket packet{};

	// Nobody has asked yet
	EXPECT_FALSE(dut.isWanted(0));

	// First read has nothing, but asks for one
	EXPECT_FALSE(dut.read(KnockSpectrum::AnyCylinder, packet));
	EXPECT_TRUE(dut.isWanted(0));
	EXPECT_TRUE(dut.isWanted(3));

	KnockSpectrumHeader header{};
	header.cylinder = 3;
	header.channel = 1;
	header.rpm = 6000;
	header.isKnock = true;
	header.filterHz = 13300;
	dut.process(samples.data(), samples.size(), voltsPerCount, sampleRate, header);

	// That satisfies the request
	EXPECT_FALSE(dut.isWanted(0));
	EXPECT_FALSE(dut.isWanted(3));

	// Read it, and ask for one of cylinder 2 only
	EXPECT_TRUE(dut.read(2, packet));
	EXPECT_EQ(packet.header.cylinder, 3);
	EXPECT_EQ(packet.header.channel, 1);
	EXPECT_EQ(packet.header.rpm, 6000);
	EXPECT_EQ(packet.header.isKnock, 1);
	EXPECT_FLOAT_EQ(packet.header.filterHz, 13300);

	EXPECT_FALSE(dut.isWanted(3));
	EXPECT_TRUE(dut.isWanted(2));

	// The same one isn't returned twice
	EXPECT_FALSE(dut.read(2, packet));
}
