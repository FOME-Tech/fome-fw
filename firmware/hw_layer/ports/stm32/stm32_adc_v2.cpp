/**
 * @file        stm32_adc_v2.cpp
 * @brief       Port implementation for the STM32 "v2" ADC found on the STM32F4 and STM32F7
 *
 * @date February 9, 2021
 * @author Matthew Kennedy, (c) 2021
 */

#include "pch.h"

#if HAL_USE_ADC

/* Depth of the conversion buffer, channels are sampled X times each.*/
#define SLOW_ADC_OVERSAMPLE 8

#ifdef ADC_MUX_PIN
static OutputPin muxControl;
#endif // ADC_MUX_PIN

#if EFI_USE_FAST_ADC
static void fast_adc_timer_callback(GPTDriver*);
static const GPTConfig fast_adc_timer_config = {GPT_FREQ_FAST, fast_adc_timer_callback, 0, 0};
#endif

void portInitAdc() {
	// Init slow ADC
	adcStart(&ADCD1, NULL);

#ifdef ADC_MUX_PIN
	muxControl.initPin("ADC Mux", ADC_MUX_PIN);
#endif // ADC_MUX_PIN

#if EFI_USE_FAST_ADC
	// Init fast ADC (MAP sensor)
	adcStart(&ADCD2, NULL);

	gptStart(EFI_INTERNAL_FAST_ADC_GPT, &fast_adc_timer_config);
	gptStartContinuous(EFI_INTERNAL_FAST_ADC_GPT, GPT_PERIOD_FAST);
#endif

	// Enable internal temperature reference
	adcSTM32EnableTSVREFE(); // Internal temperature sensor

#if defined(STM32F7XX)
	/* the temperature sensor is internally
	 * connected to the same input channel as VBAT. Only one conversion,
	 * temperature sensor or VBAT, must be selected at a time. */
	adcSTM32DisableVBATE();
#endif

	/* Enable this code only when you absolutly sure
	 * that there is no possible errors from ADC */
#if 0
	/* All ADC use DMA and DMA calls end_cb from its IRQ
	 * If none of ADC users need error callback - we can disable
	 * shared ADC IRQ and save some CPU ticks */
	if ((adcgrpcfgSlow.error_cb == NULL) &&
		(adcgrpcfgFast.error_cb == NULL)
		/* TODO: Add ADC3? */) {
		nvicDisableVector(STM32_ADC_NUMBER);
	}
#endif

#if defined(EFI_SOFTWARE_KNOCK) || TRIGGER_SCOPE
	// Knock/trigger scope ADC
	adcStart(&ADCD3, nullptr);
#endif // EFI_SOFTWARE_KNOCK || TRIGGER_SCOPE
}

/*
 * ADC conversion group.
 */
static const ADCConversionGroup tempSensorConvGroup = {
		.circular = FALSE,
		.num_channels = 1,
		.end_cb = nullptr,
		.error_cb = nullptr,
		/* HW dependent part below */
		.cr1 = 0,
		.cr2 = ADC_CR2_SWSTART,
		// sample times for channels 10...18
		.smpr1 = ADC_SMPR1_SMP_VBAT(ADC_SAMPLE_144) |  /* input18 - temperature and vbat input on some STM32F7xx */
				 ADC_SMPR1_SMP_SENSOR(ADC_SAMPLE_144), /* input16 - temperature sensor input on STM32F4xx */
		.smpr2 = 0,
		.htr = 0,
		.ltr = 0,
		.sqr1 = 0,
		.sqr2 = 0,
#if defined(STM32F4XX)
		.sqr3 = ADC_SQR3_SQ1_N(16),
#endif
#if defined(STM32F7XX)
		.sqr3 = ADC_SQR3_SQ1_N(18),
#endif
};

// 4x oversample is plenty
static constexpr int oversample = 4;
static adcsample_t samples[oversample];

float getMcuTemperature() {
	// Temperature sensor is only physically wired to ADC1
	adcConvert(&ADCD1, &tempSensorConvGroup, samples, oversample);

	uint32_t sum = 0;
	for (size_t i = 0; i < oversample; i++) {
		sum += samples[i];
	}

	float volts = (float)sum / (4095 * oversample);
	volts *= ADC_VCC;

	volts -= 0.760f;				 // Subtract the reference voltage at 25 deg C
	float degrees = volts / 0.0025f; // Divide by slope 2.5mV

	degrees += 25.0; // Add the 25 deg C

	if (degrees > 150.0f || degrees < -50.0f) {
		/*
		 * we have a sporadic issue with this check todo https://github.com/rusefi/rusefi/issues/2552
				firmwareError("Invalid CPU temperature measured %f", degrees);
		 */
	}

	return degrees;
}

// See https://github.com/rusefi/rusefi/issues/976 for discussion on these values
#define ADC_SAMPLING_SLOW ADC_SAMPLE_56
#define ADC_SAMPLING_FAST ADC_SAMPLE_28

// Slow ADC has 16 channels we can sample, or 32 if ADC mux mode is enabled.
constexpr size_t adcChannelCount = 16;

// Conversion group for slow channels
// This simply samples every channel in sequence
static constexpr ADCConversionGroup convGroupSlow = {
		.circular = FALSE,
		.num_channels = adcChannelCount,
		.end_cb = nullptr,
		.error_cb = nullptr,
		/* HW dependent part.*/
		.cr1 = 0,
		.cr2 = ADC_CR2_SWSTART,
		// Configure all channels to ADC_SAMPLING_SLOW sample time
		.smpr1 = ADC_SMPR1_SMP_AN10(ADC_SAMPLING_SLOW) | ADC_SMPR1_SMP_AN11(ADC_SAMPLING_SLOW) |
				 ADC_SMPR1_SMP_AN12(ADC_SAMPLING_SLOW) | ADC_SMPR1_SMP_AN13(ADC_SAMPLING_SLOW) |
				 ADC_SMPR1_SMP_AN14(ADC_SAMPLING_SLOW) | ADC_SMPR1_SMP_AN15(ADC_SAMPLING_SLOW),
		.smpr2 = ADC_SMPR2_SMP_AN0(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN1(ADC_SAMPLING_SLOW) |
				 ADC_SMPR2_SMP_AN2(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN3(ADC_SAMPLING_SLOW) |
				 ADC_SMPR2_SMP_AN4(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN5(ADC_SAMPLING_SLOW) |
				 ADC_SMPR2_SMP_AN6(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN7(ADC_SAMPLING_SLOW) |
				 ADC_SMPR2_SMP_AN8(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN9(ADC_SAMPLING_SLOW),
		.htr = 0,
		.ltr = 0,
		// Simply sequence every channel in order
		.sqr1 = ADC_SQR1_SQ13_N(12) | ADC_SQR1_SQ14_N(13) | ADC_SQR1_SQ15_N(14) | ADC_SQR1_SQ16_N(15) |
				ADC_SQR1_NUM_CH(16), // Conversion group sequence 13...16 + sequence length
		.sqr2 = ADC_SQR2_SQ7_N(6) | ADC_SQR2_SQ8_N(7) | ADC_SQR2_SQ9_N(8) | ADC_SQR2_SQ10_N(9) | ADC_SQR2_SQ11_N(10) |
				ADC_SQR2_SQ12_N(11), // Conversion group sequence 7...12
		.sqr3 = ADC_SQR3_SQ1_N(0) | ADC_SQR3_SQ2_N(1) | ADC_SQR3_SQ3_N(2) | ADC_SQR3_SQ4_N(3) | ADC_SQR3_SQ5_N(4) |
				ADC_SQR3_SQ6_N(5), // Conversion group sequence 1...6
};

static NO_CACHE adcsample_t slowSampleBuffer[SLOW_ADC_OVERSAMPLE * adcChannelCount];

static bool readBatch(adcsample_t* convertedSamples) {
	msg_t result = adcConvert(&ADCD1, &convGroupSlow, slowSampleBuffer, SLOW_ADC_OVERSAMPLE);

	// If something went wrong - try again later
	if (result != MSG_OK) {
		return false;
	}

	// Average samples to get some noise filtering and oversampling
	for (size_t i = 0; i < adcChannelCount; i++) {
		uint32_t sum = 0;
		size_t index = i;
		for (size_t j = 0; j < SLOW_ADC_OVERSAMPLE; j++) {
			sum += slowSampleBuffer[index];
			index += adcChannelCount;
		}

		adcsample_t value = static_cast<adcsample_t>(sum / SLOW_ADC_OVERSAMPLE);
		convertedSamples[i] = value;
	}

	return true;
}

#ifndef SLOW_ADC_CHANNEL_COUNT
#ifdef ADC_MUX_PIN
#define SLOW_ADC_CHANNEL_COUNT 32
#else // not ADC_MUX_PIN
#define SLOW_ADC_CHANNEL_COUNT 16
#endif // def ADC_MUX_PIN
#endif // SLOW_ADC_CHANNEL_COUNT

static adcsample_t convertedAdcSamples[SLOW_ADC_CHANNEL_COUNT];

bool readSlowAnalogInputs() {
	bool result = true;

	result &= readBatch(convertedAdcSamples);

#ifdef ADC_MUX_PIN
	muxControl.setValue(1);
	// read the second batch, starting where we left off
	result &= readBatch(convertedAdcSamples + adcChannelCount);
	muxControl.setValue(0);
#endif

	return result;
}

struct Stm32AdcV2Provider final : public Stm32AdcProviderBase {
	Stm32AdcV2Provider() {
		registerAdcProvider(*this, /*firstIndex*/ 0, /*size*/ SLOW_ADC_CHANNEL_COUNT);
	}

	const char* name() const override {
		return "STM32 ADC v2";
	}

	float get(size_t idx) const override {
		auto sample = convertedAdcSamples[idx];

		return ADC_VCC / ADC_MAX_VALUE * sample;
	}
};

static Stm32AdcV2Provider provider;

#if EFI_USE_FAST_ADC

static void adc_callback_fast(ADCDriver* adcp) {
	// State may not be complete if we get a callback for "half done"
	if (adcp->state == ADC_COMPLETE) {
		onFastAdcComplete(adcp->samples);
	}

	assertInterruptPriority(__func__, EFI_IRQ_ADC_PRIORITY);
}

ADCConversionGroup adcgrpcfgFast = {
		.circular = FALSE,
		.num_channels = 0,
		.end_cb = adc_callback_fast,
		.error_cb = nullptr,
		/* HW dependent part.*/
		.cr1 = 0,
		.cr2 = ADC_CR2_SWSTART,
		// Configure sample time for all channels. We'll only actually use
		// one or two (MAP sensors, etc), but setting sample time for unused
		// channels doesn't do anything.
		.smpr1 = ADC_SMPR1_SMP_AN10(ADC_SAMPLING_FAST) | ADC_SMPR1_SMP_AN11(ADC_SAMPLING_FAST) |
				 ADC_SMPR1_SMP_AN12(ADC_SAMPLING_FAST) | ADC_SMPR1_SMP_AN13(ADC_SAMPLING_FAST) |
				 ADC_SMPR1_SMP_AN14(ADC_SAMPLING_FAST) | ADC_SMPR1_SMP_AN15(ADC_SAMPLING_FAST),
		.smpr2 = ADC_SMPR2_SMP_AN0(ADC_SAMPLING_FAST) | ADC_SMPR2_SMP_AN1(ADC_SAMPLING_FAST) |
				 ADC_SMPR2_SMP_AN2(ADC_SAMPLING_FAST) | ADC_SMPR2_SMP_AN3(ADC_SAMPLING_FAST) |
				 ADC_SMPR2_SMP_AN4(ADC_SAMPLING_FAST) | ADC_SMPR2_SMP_AN5(ADC_SAMPLING_FAST) |
				 ADC_SMPR2_SMP_AN6(ADC_SAMPLING_FAST) | ADC_SMPR2_SMP_AN7(ADC_SAMPLING_FAST) |
				 ADC_SMPR2_SMP_AN8(ADC_SAMPLING_FAST) | ADC_SMPR2_SMP_AN9(ADC_SAMPLING_FAST),
		.htr = 0,
		.ltr = 0,
		.sqr1 = 0, // Conversion group sequence 13...16 + sequence length
		.sqr2 = 0, // Conversion group sequence 7...12
		.sqr3 = 0, // Conversion group sequence 1...6
};

static const size_t maxFastChannels = 8;
static size_t fastAdcChannelCount = 0;

static constexpr FastAdcToken invalidToken = InvalidFastAdcToken;

FastAdcToken enableFastAdcChannel(const char* msg, adc_channel_e channel) {
	if (!isAdcChannelValid(channel)) {
		return invalidToken;
	}

	if (fastAdcChannelCount >= maxFastChannels) {
		firmwareError("too many fast ADC channels, attempted channel was %s", msg);
	}

	// hwChannel = which external pin are we using
	// adcChannelIndex = 0-based index of the ADC channel (ch0 == 0, ch5 == 5, etc)
	// adcIndex = position of this channel in the sample buffer
	size_t adcChannelIndex = channel - EFI_ADC_0;
	size_t adcIndex = fastAdcChannelCount++;

	if (adcIndex < 6) {
		adcgrpcfgFast.sqr3 |= adcChannelIndex << (5 * adcIndex);
	} else if (adcIndex < 12) {
		adcgrpcfgFast.sqr2 |= adcChannelIndex << (5 * (adcIndex - 6));
	} else if (adcIndex < 18) {
		adcgrpcfgFast.sqr1 |= adcChannelIndex << (5 * (adcIndex - 12));
	}

	adcgrpcfgFast.num_channels++;

	return adcIndex;
}

void resetFastAdcChannels() {
	fastAdcChannelCount = 0;

	adcgrpcfgFast.num_channels = 0;
	adcgrpcfgFast.sqr1 = 0;
	adcgrpcfgFast.sqr2 = 0;
	adcgrpcfgFast.sqr3 = 0;
}

static NO_CACHE adcsample_t fastAdcSampleBuf[ADC_BUF_DEPTH_FAST * maxFastChannels];

float getFastAdc(FastAdcToken token) {
	if (token == invalidToken) {
		return 0;
	}

	if (token >= efi::size(fastAdcSampleBuf)) {
		firmwareError("bad ADC token: %zu", token);
		return 0;
	}

	return ADC_VCC / ADC_MAX_VALUE * fastAdcSampleBuf[token];
}

auto& ADC_FAST_DEVICE = ADCD2;

static void fast_adc_timer_callback(GPTDriver*) {
	chibios_rt::CriticalSectionLocker csl;

	if (ADC_FAST_DEVICE.state != ADC_READY && ADC_FAST_DEVICE.state != ADC_COMPLETE &&
		ADC_FAST_DEVICE.state != ADC_ERROR) {
		return;
	}

	if (adcgrpcfgFast.num_channels == 0 || adcgrpcfgFast.num_channels > maxFastChannels) {
		// No channels configured (yet), don't attempt to sample
		// with an invalid configuration
		return;
	}

	adcStartConversionI(&ADC_FAST_DEVICE, &adcgrpcfgFast, fastAdcSampleBuf, ADC_BUF_DEPTH_FAST);

	assertInterruptPriority(__func__, EFI_IRQ_ADC_PRIORITY);
}

#endif // EFI_USE_FAST_ADC

#ifdef EFI_SOFTWARE_KNOCK
#include "knock_config.h"

static void knockCompletionCallback(ADCDriver* adcp) {
	if (adcp->state == ADC_COMPLETE) {
		onKnockSamplingComplete();
	}

	assertInterruptPriority(__func__, EFI_IRQ_ADC_PRIORITY);
}

static void knockErrorCallback(ADCDriver*, adcerror_t) {}

static const uint32_t smpr1 = ADC_SMPR1_SMP_AN10(KNOCK_SAMPLE_TIME) | ADC_SMPR1_SMP_AN11(KNOCK_SAMPLE_TIME) |
							  ADC_SMPR1_SMP_AN12(KNOCK_SAMPLE_TIME) | ADC_SMPR1_SMP_AN13(KNOCK_SAMPLE_TIME) |
							  ADC_SMPR1_SMP_AN14(KNOCK_SAMPLE_TIME) | ADC_SMPR1_SMP_AN15(KNOCK_SAMPLE_TIME);

static const uint32_t smpr2 = ADC_SMPR2_SMP_AN0(KNOCK_SAMPLE_TIME) | ADC_SMPR2_SMP_AN1(KNOCK_SAMPLE_TIME) |
							  ADC_SMPR2_SMP_AN2(KNOCK_SAMPLE_TIME) | ADC_SMPR2_SMP_AN3(KNOCK_SAMPLE_TIME) |
							  ADC_SMPR2_SMP_AN4(KNOCK_SAMPLE_TIME) | ADC_SMPR2_SMP_AN5(KNOCK_SAMPLE_TIME) |
							  ADC_SMPR2_SMP_AN6(KNOCK_SAMPLE_TIME) | ADC_SMPR2_SMP_AN7(KNOCK_SAMPLE_TIME) |
							  ADC_SMPR2_SMP_AN8(KNOCK_SAMPLE_TIME) | ADC_SMPR2_SMP_AN9(KNOCK_SAMPLE_TIME);

static const ADCConversionGroup adcConvGroupCh1 = {
		.circular = FALSE,
		.num_channels = 1,
		.end_cb = &knockCompletionCallback,
		.error_cb = &knockErrorCallback,
		.cr1 = 0,
		.cr2 = ADC_CR2_SWSTART,
		// sample times for channels 10...18
		.smpr1 = smpr1,
		// sample times for channels 0...9
		.smpr2 = smpr2,

		.htr = 0,
		.ltr = 0,

		.sqr1 = 0,
		.sqr2 = 0,
		.sqr3 = ADC_SQR3_SQ1_N(KNOCK_ADC_CH1)};

// Not all boards have a second channel - configure it if it exists
#if KNOCK_HAS_CH2
static const ADCConversionGroup adcConvGroupCh2 = {
		.circular = FALSE,
		.num_channels = 1,
		.end_cb = &knockCompletionCallback,
		.error_cb = &knockErrorCallback,
		.cr1 = 0,
		.cr2 = ADC_CR2_SWSTART,
		// sample times for channels 10...18
		.smpr1 = smpr1,
		// sample times for channels 0...9
		.smpr2 = smpr2,

		.htr = 0,
		.ltr = 0,

		.sqr1 = 0,
		.sqr2 = 0,
		.sqr3 = ADC_SQR3_SQ1_N(KNOCK_ADC_CH2)};
#endif // KNOCK_HAS_CH2

NO_CACHE adcsample_t knockSampleBuffer[2048];

const ADCConversionGroup* getKnockConversionGroup(uint8_t channelIdx) {
#if KNOCK_HAS_CH2
	if (channelIdx == 1) {
		return &adcConvGroupCh2;
	}
#else
	(void)channelIdx;
#endif // KNOCK_HAS_CH2

	return &adcConvGroupCh1;
}

#endif // EFI_SOFTWARE_KNOCK

#if TRIGGER_SCOPE
#include "trigger_scope_config.h"

static void triggerScopeCompletionCallback(ADCDriver* adcp) {
	if (adcp->state == ADC_COMPLETE) {
		onTriggerScopeSamplingComplete();
	}
}

static void triggerScopeErrorCallback(ADCDriver*, adcerror_t) {
	onTriggerScopeSamplingError();
}

static const ADCConversionGroup triggerScopeConvGroup = {
		.circular = FALSE,
		.num_channels = 2,
		.end_cb = &triggerScopeCompletionCallback,
		.error_cb = &triggerScopeErrorCallback,
		.cr1 = ADC_CR1_RES_1, // Sample in 8-bit mode
		.cr2 = ADC_CR2_SWSTART,
		// sample times for channels 10...18
		.smpr1 = ADC_SMPR1_SMP_AN10(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR1_SMP_AN11(TRIGGER_SCOPE_SAMPLE_TIME) |
				 ADC_SMPR1_SMP_AN12(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR1_SMP_AN13(TRIGGER_SCOPE_SAMPLE_TIME) |
				 ADC_SMPR1_SMP_AN14(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR1_SMP_AN15(TRIGGER_SCOPE_SAMPLE_TIME),
		// sample times for channels 0...9
		.smpr2 = ADC_SMPR2_SMP_AN0(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR2_SMP_AN1(TRIGGER_SCOPE_SAMPLE_TIME) |
				 ADC_SMPR2_SMP_AN2(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR2_SMP_AN3(TRIGGER_SCOPE_SAMPLE_TIME) |
				 ADC_SMPR2_SMP_AN4(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR2_SMP_AN5(TRIGGER_SCOPE_SAMPLE_TIME) |
				 ADC_SMPR2_SMP_AN6(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR2_SMP_AN7(TRIGGER_SCOPE_SAMPLE_TIME) |
				 ADC_SMPR2_SMP_AN8(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR2_SMP_AN9(TRIGGER_SCOPE_SAMPLE_TIME),

		.htr = 0,
		.ltr = 0,

		.sqr1 = 0,
		.sqr2 = 0,
		.sqr3 = ADC_SQR3_SQ1_N(TRIGGER_SCOPE_ADC_CH1) | ADC_SQR3_SQ2_N(TRIGGER_SCOPE_ADC_CH2)};

void startTriggerScopeSampling(uint8_t* buffer, size_t sampleCount) {
	// The driver sets up its DMA for the size of knock samples. It only looks at this as the conversion starts, so
	// switch to 8 bits just for that, and leave it as it was for knock.
	auto dmaMode = TRIGGER_SCOPE_ADC.dmamode;
	TRIGGER_SCOPE_ADC.dmamode = (dmaMode & ~(STM32_DMA_CR_PSIZE_MASK | STM32_DMA_CR_MSIZE_MASK)) |
								STM32_DMA_CR_PSIZE_BYTE | STM32_DMA_CR_MSIZE_BYTE;

	adcStartConversionI(
			&TRIGGER_SCOPE_ADC, &triggerScopeConvGroup, reinterpret_cast<adcsample_t*>(buffer), sampleCount);

	TRIGGER_SCOPE_ADC.dmamode = dmaMode;
}

#endif // TRIGGER_SCOPE

#endif // HAL_USE_ADC
