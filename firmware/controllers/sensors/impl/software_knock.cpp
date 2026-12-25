#include "pch.h"

#include "biquad.h"
#include "thread_controller.h"
#include "knock_logic.h"
#include "software_knock.h"
#include "knock_spectrum.h"
#include "trigger_scope.h"

#if EFI_SOFTWARE_KNOCK

#include "knock_config.h"
#include "ch.hpp"

static uint8_t currentCylinderNumber = 0;
static uint8_t currentChannelIdx = 0;
static efitick_t lastKnockSampleTime;
static efitick_t lastKnockCompleteTime;
static Biquad knockFilter;

static bool knockNeedsProcess = false;
static size_t sampleCount = 0;

chibios_rt::BinarySemaphore knockSem(/* taken =*/true);

static NamedOutputPin knockSnifferPin("knock window", "kn");

void onKnockSamplingComplete() {
	lastKnockCompleteTime = getTimeNowNt();
	knockSnifferPin.setLow();

	knockNeedsProcess = true;

	// Notify the processing thread that it's time to process this sample
	chSysLockFromISR();
	knockSem.signalI();
	chSysUnlockFromISR();
}

void onStartKnockSampling(uint8_t cylinderNumber, float samplingSeconds, uint8_t channelIdx) {
	if (!engineConfiguration->enableSoftwareKnock) {
		return;
	}

	// The trigger scope uses the same ADC, and has priority
	if (isTriggerScopeActive()) {
		return;
	}

	// Cancel if ADC isn't ready: the states adcStartConversionI() accepts. Not ADC_COMPLETE: that only lasts while
	// the driver runs the end callback, and the scheduling timer that fires sparks (and calls this) can preempt the
	// ADC's DMA interrupt right there. Starting then fails a ChibiOS assertion, which halts the ECU.
	if (!((KNOCK_ADC.state == ADC_READY) || (KNOCK_ADC.state == ADC_ERROR))) {
		return;
	}

	// If there's pending processing, skip this event
	if (knockNeedsProcess) {
		return;
	}

	// Convert sampling time to number of samples
	constexpr int sampleRate = KNOCK_SAMPLE_RATE;
	sampleCount =
			0xFFFFFFFE &
			static_cast<size_t>(std::clamp<float>(samplingSeconds * sampleRate, 100, efi::size(knockSampleBuffer)));

	// Select the appropriate conversion group - it will differ depending on which sensor this cylinder should listen on
	auto conversionGroup = getKnockConversionGroup(channelIdx);

	// Stash the current cylinder's number so we can store the result appropriately
	currentCylinderNumber = cylinderNumber;
	currentChannelIdx = channelIdx;

	// knocksample_t may be narrower than adcsample_t, see software_knock.h
	adcStartConversionI(&KNOCK_ADC, conversionGroup, reinterpret_cast<adcsample_t*>(knockSampleBuffer), sampleCount);
	lastKnockSampleTime = getTimeNowNt();
	knockSnifferPin.setHigh();
}

// The FFT needs more stack
static constexpr int knockStackSize = EFI_KNOCK_SPECTRUM ? 1024 : 512;

class KnockThread : public ThreadController<knockStackSize> {
public:
	KnockThread()
		: ThreadController("knock", PRIO_KNOCK_PROCESS) {}
	void ThreadTask() override;
};

static CCM_OPTIONAL KnockThread kt;

// Knock filter center frequency the configuration wants, 0 for none. The knock thread applies it at the
// start of an event (appliedFilterHz), so the coefficients never change in the middle of filtering.
static float wantedFilterHz = 0;
static float appliedFilterHz = 0;
static bool knockPinsSet = false;

static float getWantedFilterHz() {
	if (!engineConfiguration->enableSoftwareKnock) {
		return 0;
	}

	float freqKhz;

	if (engineConfiguration->knockBandCustom != 0) {
		freqKhz = engineConfiguration->knockBandCustom;

		// A center frequency this far below the sample rate can't be represented by the filter
		if (1000 * freqKhz < KNOCK_SAMPLE_RATE / 1000.0f) {
			firmwareError("Invalid knock band frequency: %.2f khz", freqKhz);
			return 0;
		}
	} else {
		float bore = engineConfiguration->cylinderBore;

		if (bore == 0) {
			efiPrintf("Knock sense disabled due to invalid freq/bore");
			return 0;
		}

		if (bore < 10 || bore > 200) {
			firmwareError("Invalid knock cylinder bore: %.1f", bore);
			return 0;
		}

		// derived from https://phormula.com/knock-frequency-calculator/
		freqKhz = 1140.0f / bore;
	}

	return 1000 * freqKhz;
}

void startSoftwareKnock(bool /*isStartup*/) {
	float filterHz = getWantedFilterHz();

	// Nothing to do unless the filter changes. Starts at 0, which needs nothing.
	if (filterHz == wantedFilterHz) {
		return;
	}

	wantedFilterHz = filterHz;

	// Sampling checks enableSoftwareKnock itself, so turning it off needs nothing more here
	if (filterHz == 0) {
		return;
	}

	efiPrintf("Knock sense configuring filter with frequency %.2f khz", filterHz / 1000);

	// The knock inputs are fixed by the board: set them up once, and keep them
	if (!knockPinsSet) {
		efiSetPadMode("knock ch1", KNOCK_PIN_CH1, PAL_MODE_INPUT_ANALOG);
#if KNOCK_HAS_CH2
		efiSetPadMode("knock ch2", KNOCK_PIN_CH2, PAL_MODE_INPUT_ANALOG);
#endif
		knockPinsSet = true;
	}

	// Only starts it the first time
	kt.startThread();
}

static void processLastKnockEvent() {
	if (!knockNeedsProcess) {
		return;
	}

	float sumSq = 0;

	float vcc = ADC_VCC;

	// Ratio in units of volts per ADC count
	float ratio = vcc / ADC_MAX_VALUE;

	size_t localCount = sampleCount;

	// Check that the ADC really samples at the rate everything here assumes. The time is from just after starting to
	// the end of the last sample, which leaves it a few microseconds short of the real time, in a window of at least
	// 100 samples.
	float sampleTimeUs = NT2US(lastKnockCompleteTime - lastKnockSampleTime);
	float measuredSampleRate = sampleTimeUs > 0 ? localCount / sampleTimeUs * 1e6f : 0;
	if (std::abs(measuredSampleRate - KNOCK_SAMPLE_RATE) > 0.05f * KNOCK_SAMPLE_RATE) {
		warning(ObdCode::CUSTOM_OBD_KNOCK_PROCESSOR,
				"Knock ADC sampled at %.0f Hz, expected %d Hz",
				measuredSampleRate,
				static_cast<int>(KNOCK_SAMPLE_RATE));
	}

	// Follow a filter frequency change from a burn, between events
	float filterHz = wantedFilterHz;

	if (filterHz == 0) {
		// Knock sense was turned off, or has no valid frequency
		knockNeedsProcess = false;
		return;
	}

	if (filterHz != appliedFilterHz) {
		knockFilter.configureBandpass(KNOCK_SAMPLE_RATE, filterHz, 3);
		appliedFilterHz = filterHz;
	}

	// Prepare the steady state at vcc/2 so that there isn't a step
	// when samples begin
	knockFilter.cookSteadyState(vcc / 2);

	// Compute the sum of squares
	for (size_t i = 0; i < localCount; i++) {
		float volts = ratio * knockSampleBuffer[i];

		float filtered = knockFilter.filter(volts);

		sumSq += filtered * filtered;
	}

	// mean of squares (not yet root)
	float meanSquares = sumSq / localCount;

	// RMS
	float db = 10 * log10(meanSquares);

	// clamp to reasonable range
	db = std::clamp<float>(db, -100, 100);

	[[maybe_unused]] bool isKnock = engine->module<KnockController>()->onKnockSenseCompleted(
			currentCylinderNumber, currentChannelIdx, db, lastKnockSampleTime);

#if EFI_KNOCK_SPECTRUM
	// This holds on to the buffer for longer, so at high RPM the next event may be skipped. That's only once per
	// spectrum the console asks for, so detection barely notices.
	if (getKnockSpectrum().isWanted(currentCylinderNumber)) {
		KnockSpectrumHeader header{};
		header.filterHz = filterHz;
		header.rpm = Sensor::getOrZero(SensorType::Rpm);
		header.cylinder = currentCylinderNumber;
		header.channel = currentChannelIdx;
		header.isKnock = isKnock;
		header.measuredSampleRateHz = measuredSampleRate;

		getKnockSpectrum().process(knockSampleBuffer, localCount, ratio, KNOCK_SAMPLE_RATE, header);
	}
#endif // EFI_KNOCK_SPECTRUM

	// We're done with the buffer (and the details of this event), another sample can be taken
	knockNeedsProcess = false;
}

void KnockThread::ThreadTask() {
	while (1) {
		knockSem.wait();

		ScopePerf perf(PE::SoftwareKnockProcess);
		processLastKnockEvent();
	}
}

#endif // EFI_SOFTWARE_KNOCK
