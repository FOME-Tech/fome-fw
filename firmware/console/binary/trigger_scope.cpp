#include "pch.h"

#include "trigger_scope.h"

#if TRIGGER_SCOPE

#include "trigger_scope_config.h"

static BigBufferHandle buffer;
static TriggerScopeSession session;

// True from when a capture starts until it completes, fails or is stopped
static bool isCapturing = false;

static scheduling_s retryTimer;

// Two channels of 8 bit samples
static constexpr size_t sampleCount = BIG_BUFFER_SIZE / (2 * sizeof(uint8_t));

static void startCapture(void* = nullptr);

static void retryCapture() {
	engine->scheduler.schedule("trigger scope", &retryTimer, getTimeNowNt() + MS2NT(5), startCapture);
}

void onTriggerScopeSamplingComplete() {
	isCapturing = false;
	engine->outputChannels.triggerScopeReady = true;
}

void onTriggerScopeSamplingError() {
	isCapturing = false;
	retryCapture();
}

static void startCapture(void*) {
	chibios_rt::CriticalSectionLocker csl;

	if (!buffer || !session.isActive() || isCapturing) {
		return;
	}

	// Not ADC_COMPLETE, see onStartKnockSampling()
	if (TRIGGER_SCOPE_ADC.state != ADC_READY && TRIGGER_SCOPE_ADC.state != ADC_ERROR) {
		// Knock sensing was already listening when the scope started. It won't start again, so wait for it to finish.
		retryCapture();
		return;
	}

	isCapturing = true;
	startTriggerScopeSampling(buffer.get<uint8_t>(), sampleCount);
}

void triggerScopeEnable() {
	// It may still be running, if whoever used it last went away without stopping it
	triggerScopeDisable();

	buffer = getBigBuffer(BigBufferUser::TriggerScope);

	if (!buffer) {
		// Something else is using the buffer, so leave knock sensing alone
		return;
	}

	{
		chibios_rt::CriticalSectionLocker csl;
		session.start();
	}

	startCapture();
}

void triggerScopeDisable() {
	{
		chibios_rt::CriticalSectionLocker csl;

		session.stop();
		engine->scheduler.cancel(&retryTimer);

		// The ADC has to stop writing to the buffer before somebody else can have it
		if (isCapturing) {
			adcStopConversionI(&TRIGGER_SCOPE_ADC);
			isCapturing = false;
		}

		engine->outputChannels.triggerScopeReady = false;
	}

	// we're done with the buffer - let somebody else have it
	buffer = {};
}

const BigBufferHandle& triggerScopeGetBuffer() {
	chibios_rt::CriticalSectionLocker csl;

	engine->outputChannels.triggerScopeReady = false;
	session.onActivity();

	return buffer;
}

void triggerScopeBufferDone() {
	{
		chibios_rt::CriticalSectionLocker csl;
		session.onActivity();
	}

	startCapture();
}

bool isTriggerScopeActive() {
	return session.isActive();
}

void initTriggerScope() {
	efiSetPadMode("trg ch1", TRIGGER_SCOPE_PIN_CH1, PAL_MODE_INPUT_ANALOG);
#if TRIGGER_SCOPE_HAS_CH2
	efiSetPadMode("trg ch2", TRIGGER_SCOPE_PIN_CH2, PAL_MODE_INPUT_ANALOG);
#endif
}

#endif // TRIGGER_SCOPE
