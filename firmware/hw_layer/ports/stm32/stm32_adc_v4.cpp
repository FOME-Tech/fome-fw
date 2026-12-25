/**
 * @file        stm32_adc_v4.cpp
 * @brief       Port implementation for the STM32 "v4" ADC found on the STM32H7
 *
 * @date February 25, 2021
 * @author Matthew Kennedy, (c) 2021
 */

#include "pch.h"

#if HAL_USE_ADC

#include "mpu_util.h"
#include "mpu_regions.h"
#include "software_knock.h"

// All ADCs should be running at 40MHz
static_assert(STM32_ADC12_CLOCK == 40000000);
static_assert(STM32_ADC3_CLOCK == 40000000);

#ifdef ADC_MUX_PIN
#error "ADC mux not yet supported on STM32H7"
#endif

#ifndef H7_ADC_SPEED
#define H7_ADC_SPEED (10000)
#endif

#ifndef H7_ADC_OVERSAMPLE
#define H7_ADC_OVERSAMPLE (4)
#endif

static_assert((H7_ADC_OVERSAMPLE & (H7_ADC_OVERSAMPLE - 1)) == 0, "H7_ADC_OVERSAMPLE must be a power of 2");

static constexpr size_t log2_int(size_t x) {
	size_t result = 0;
	while (x >>= 1) {
		result++;
	}
	return result;
}

// poor man's unit test
static_assert(log2_int(4) == 2);
static_assert(log2_int(16) == 4);

// Shift the result by log2(N) bits to divide by N
static constexpr int H7_ADC_SHIFT_BITS = log2_int(H7_ADC_OVERSAMPLE);

// ADC3 is in the AHB4 domain, which is only accessible by the BDMA controller
// BDMA can only access AHB4, which means we have to put the buffers in SRAM4. That's this one, and the big buffer for
// the trigger scope (see dma_buffers.cpp).
// knocksample_t is 16-bit on H7, see software_knock.h for why. That only holds while dual mode is on.
static_assert(STM32_ADC_DUAL_MODE && STM32_ADC_SAMPLES_SIZE == 32, "knocksample_t must match ADC3 BDMA width");
static_assert(STM32_ADC_ADC3_USE_BDMA, "ADC3 must use BDMA");
__attribute__((section(".ram4"))) __attribute__((aligned(4))) knocksample_t knockSampleBuffer[2048];

void portInitAdc() {
	{
		// All of SRAM4
		mpuConfigureRegion(
				MPU_REGION_SRAM4,
				D3_SRAM_BASE,
				MPU_RASR_ATTR_AP_RW_RW | MPU_RASR_ATTR_NON_CACHEABLE | MPU_RASR_ATTR_S | MPU_RASR_SIZE_64K |
						MPU_RASR_ENABLE);
		mpuEnable(MPU_CTRL_PRIVDEFENA);

		/* Invalidating data cache to make sure that the MPU settings are taken
		immediately.*/
		SCB_CleanInvalidateDCache();
	}

	// Init slow ADC
	adcStart(&ADCD1, NULL);

	// Knock/trigger scope ADC
	adcStart(&ADCD3, nullptr);

	// Connect the analog switches between {PA0_C, PA1_C, PC2_C, PC3_C} and their non-C counterparts
	// This lets us use normal (non-direct) analog on those channels
	SYSCFG->PMCR &= ~(SYSCFG_PMCR_PA0SO | SYSCFG_PMCR_PA1SO | SYSCFG_PMCR_PC2SO | SYSCFG_PMCR_PC3SO);
}

float getMcuTemperature() {
	// Ugh, internal temp sensor is wired to ADC3, which makes it nearly useless on the H7.
	return 0;
}

static void adc_callback(ADCDriver* adcp) {
	// State may not be complete if we get a callback for "half done"
	if (adcp->state == ADC_COMPLETE) {
		onFastAdcComplete(adcp->samples);
	}

	assertInterruptPriority(__func__, EFI_IRQ_ADC_PRIORITY);
}

// The ADC runs at half its 40MHz kernel clock: 20MHz
// 16.5 sampling + 8.5 conversion (16 bits) = 25 cycles per sample total
// 10 channels on each of ADC1 and ADC2 at once * 4x oversample = 40 samples per batch
// (25 * 40) / 20MHz -> 50 microseconds to sample all channels
// We sample at 10khz, or a period of 100us
#define ADC_SAMPLING_SLOW ADC_SMPR_SMP_16P5

// Sample the 16 channels that line up with the STM32F4/F7, plus PF11/12/13/14
constexpr size_t slowChannelCount = 20;

// Conversion group for slow channels
// This simply samples every channel in sequence
static constexpr ADCConversionGroup convGroupSlow = {
		.circular = true, // Continuous mode means we will auto re-trigger on every timer event
		.num_channels = slowChannelCount,
		.end_cb = adc_callback,
		.error_cb = nullptr,
		.cfgr = ADC_CFGR_EXTEN_0 | (4 << ADC_CFGR_EXTSEL_Pos) | // External trigger ch4, rising edge: TIM3 TRGO
				ADC_CFGR_OVRMOD, // OVRMOD=1 is required by H7 errata: ES0392 section 2.9.6. If OVRMOD is not set, it is
								 // possible for the secondary ADC's data to be shifted from where it was supposed to
								 // be.
		.cfgr2 = (H7_ADC_OVERSAMPLE - 1) << ADC_CFGR2_OVSR_Pos | // Oversample by Nx (register contains N-1)
				 H7_ADC_SHIFT_BITS << ADC_CFGR2_OVSS_Pos |		 // shift the result right log2(N) bits to make a 16 bit
																 // result out of the internal oversample sum
				 ADC_CFGR2_ROVSE,								 // Enable oversampling
		.ccr = 0,
		.pcsel = 0xFFFFFFFF, // enable analog switches on all channels
		// Thresholds aren't used
		.ltr1 = 0,
		.htr1 = 0,
		.ltr2 = 0,
		.htr2 = 0,
		.ltr3 = 0,
		.htr3 = 0,
		.awd2cr = 0,
		.awd3cr = 0,
		.smpr =
				{// Configure all channels to use ADC_SAMPLING_SLOW time
				 ADC_SMPR1_SMP_AN0(ADC_SAMPLING_SLOW) | ADC_SMPR1_SMP_AN1(ADC_SAMPLING_SLOW) |
						 ADC_SMPR1_SMP_AN2(ADC_SAMPLING_SLOW) | ADC_SMPR1_SMP_AN3(ADC_SAMPLING_SLOW) |
						 ADC_SMPR1_SMP_AN4(ADC_SAMPLING_SLOW) | ADC_SMPR1_SMP_AN5(ADC_SAMPLING_SLOW) |
						 ADC_SMPR1_SMP_AN6(ADC_SAMPLING_SLOW) | ADC_SMPR1_SMP_AN7(ADC_SAMPLING_SLOW) |
						 ADC_SMPR1_SMP_AN8(ADC_SAMPLING_SLOW) | ADC_SMPR1_SMP_AN9(ADC_SAMPLING_SLOW),
				 ADC_SMPR2_SMP_AN10(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN11(ADC_SAMPLING_SLOW) |
						 ADC_SMPR2_SMP_AN12(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN13(ADC_SAMPLING_SLOW) |
						 ADC_SMPR2_SMP_AN14(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN15(ADC_SAMPLING_SLOW) |
						 ADC_SMPR2_SMP_AN16(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN17(ADC_SAMPLING_SLOW) |
						 ADC_SMPR2_SMP_AN18(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN19(ADC_SAMPLING_SLOW)},
		.sqr =
				{							  // ADC1 samples the first 10 channels: PA0-5, PB0-1, PF11-12
				 ADC_SQR1_SQ1_N(16) |		  // PA0 (aka PA0_C)
						 ADC_SQR1_SQ2_N(17) | // PA1 (aka PA1_C)
						 ADC_SQR1_SQ3_N(14) | // PA2
						 ADC_SQR1_SQ4_N(15),  // PA3
				 ADC_SQR2_SQ5_N(18) |		  // PA4
						 ADC_SQR2_SQ6_N(19) | // PA5
						 ADC_SQR2_SQ7_N(9) |  // PB0
						 ADC_SQR2_SQ8_N(5) |  // PB1
						 ADC_SQR2_SQ9_N(2),	  // PF11
				 ADC_SQR3_SQ10_N(6),		  // PF12
				 0},

		// Thresholds aren't used
		.sltr1 = 0,
		.shtr1 = 0,
		.sltr2 = 0,
		.shtr2 = 0,
		.sltr3 = 0,
		.shtr3 = 0,
		.sawd2cr = 0,
		.sawd3cr = 0,
		.ssmpr =
				{// Configure all channels to use ADC_SAMPLING_SLOW time
				 ADC_SMPR1_SMP_AN0(ADC_SAMPLING_SLOW) | ADC_SMPR1_SMP_AN1(ADC_SAMPLING_SLOW) |
						 ADC_SMPR1_SMP_AN2(ADC_SAMPLING_SLOW) | ADC_SMPR1_SMP_AN3(ADC_SAMPLING_SLOW) |
						 ADC_SMPR1_SMP_AN4(ADC_SAMPLING_SLOW) | ADC_SMPR1_SMP_AN5(ADC_SAMPLING_SLOW) |
						 ADC_SMPR1_SMP_AN6(ADC_SAMPLING_SLOW) | ADC_SMPR1_SMP_AN7(ADC_SAMPLING_SLOW) |
						 ADC_SMPR1_SMP_AN8(ADC_SAMPLING_SLOW) | ADC_SMPR1_SMP_AN9(ADC_SAMPLING_SLOW),
				 ADC_SMPR2_SMP_AN10(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN11(ADC_SAMPLING_SLOW) |
						 ADC_SMPR2_SMP_AN12(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN13(ADC_SAMPLING_SLOW) |
						 ADC_SMPR2_SMP_AN14(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN15(ADC_SAMPLING_SLOW) |
						 ADC_SMPR2_SMP_AN16(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN17(ADC_SAMPLING_SLOW) |
						 ADC_SMPR2_SMP_AN18(ADC_SAMPLING_SLOW) | ADC_SMPR2_SMP_AN19(ADC_SAMPLING_SLOW)},
		.ssqr =
				{							  // ADC2 samples the second 10 channels: PA6-7, PC0-5, PF11-14
				 ADC_SQR1_SQ1_N(3) |		  // PA6 (aka PA0_C)
						 ADC_SQR1_SQ2_N(7) |  // PA7 (aka PA1_C)
						 ADC_SQR1_SQ3_N(10) | // PC0
						 ADC_SQR1_SQ4_N(11),  // PC1
				 ADC_SQR2_SQ5_N(12) |		  // PC2
						 ADC_SQR2_SQ6_N(13) | // PC3
						 ADC_SQR2_SQ7_N(4) |  // PC4
						 ADC_SQR2_SQ8_N(8) |  // PC5
						 ADC_SQR2_SQ9_N(2),	  // PF13
				 ADC_SQR3_SQ10_N(6),		  // PF14
				 0},
};

static bool didStart = false;

// In dual mode, each 32-bit DMA transfer contains two 16-bit samples:
// lower 16 bits from ADC1, upper 16 bits from ADC2.
// Use a union to provide both views of the buffer.
static NO_CACHE union {
	adcsample_t samples32[slowChannelCount / 2]; // 32-bit view for HAL/DMA
	uint16_t samples16[slowChannelCount];		 // 16-bit view for reading
} sampleBuffer;

bool readSlowAnalogInputs() {
	// This only needs to happen once, as the timer will continue firing the ADC and writing to the buffer without our
	// help
	if (didStart) {
		return true;
	}
	didStart = true;

	setArrayValues(sampleBuffer.samples16, 0);

	{
		chibios_rt::CriticalSectionLocker csl;
		// Oversampling and right-shift happen in hardware, so we can sample directly to the output buffer
		// Pass the 32-bit view to the HAL - it will receive slowChannelCount/2 32-bit samples in dual mode
		adcStartConversionI(&ADCD1, &convGroupSlow, sampleBuffer.samples32, 1);
	}

	constexpr uint32_t samplingRate = H7_ADC_SPEED;
	constexpr uint32_t timerCountFrequency = samplingRate * 10;
	constexpr uint32_t timerPeriod = timerCountFrequency / samplingRate;

	static constexpr GPTConfig gptCfg = {
			timerCountFrequency,
			nullptr,
			TIM_CR2_MMS_1, // TRGO on update event
			0};

	// Start timer
	gptStart(&GPTD3, &gptCfg);
	gptStartContinuous(&GPTD3, timerPeriod);

	// Return true if OK
	return true;
}

static adcsample_t getSample(size_t index) {
	// Maps ADC channel to index in the interleaved 16-bit sample buffer.
	// In dual mode, samples are interleaved: ADC1[0], ADC2[0], ADC1[1], ADC2[1], ...
	// ADC1 channels (seq 0-9) map to even indices, ADC2 channels (seq 0-9) map to odd indices.
	static const uint8_t descramble[20] = {
			0,	2,	4, 6,  8,  10, // ADC1: PA0-5 (seq 0-5 -> indices 0,2,4,6,8,10)
			1,	3,				   // ADC2: PA6/7 (seq 0-1 -> indices 1,3)
			12, 14,				   // ADC1: PB0/1 (seq 6-7 -> indices 12,14)
			5,	7,	9, 11, 13, 15, // ADC2: PC0-5 (seq 2-7 -> indices 5,7,9,11,13,15)
			16, 18,				   // ADC1: PF11/12 (seq 8-9 -> indices 16,18)
			17, 19				   // ADC2: PF13/14 (seq 8-9 -> indices 17,19)
	};

	auto bufferPosition = descramble[index];
	return sampleBuffer.samples16[bufferPosition];
}

struct Stm32AdcV4Provider final : public Stm32AdcProviderBase {
	Stm32AdcV4Provider() {
		registerAdcProvider(*this, /*firstIndex*/ 0, /*size*/ 20);
	}

	const char* name() const override {
		return "STM32 ADC v4";
	}

	float get(size_t idx) const override {
		auto sample = getSample(idx);

		return ADC_VCC / ADC_MAX_VALUE * sample;
	}
};

static Stm32AdcV4Provider provider;

static constexpr FastAdcToken invalidToken = InvalidFastAdcToken;

FastAdcToken enableFastAdcChannel(const char*, adc_channel_e channel) {
	if (!isAdcChannelValid(channel)) {
		return invalidToken;
	}

	// H7 always samples all fast channels, nothing to do here but return channel as token
	return static_cast<FastAdcToken>(channel);
}

void resetFastAdcChannels() {
	// Nothing to undo, see enableFastAdcChannel()
}

float getFastAdc(FastAdcToken token) {
	if (token == invalidToken) {
		return 0;
	}

	return ADC_VCC / ADC_MAX_VALUE * getSample(token - EFI_ADC_0);
}

#ifdef EFI_SOFTWARE_KNOCK
#include "knock_config.h"

static_assert((H7_KNOCK_OVERSAMPLE & (H7_KNOCK_OVERSAMPLE - 1)) == 0, "H7_KNOCK_OVERSAMPLE must be a power of 2");
static constexpr int H7_KNOCK_ADC_SHIFT_BITS = log2_int(H7_KNOCK_OVERSAMPLE);

static void knockCompletionCallback(ADCDriver* adcp) {
	if (adcp->state == ADC_COMPLETE) {
		onKnockSamplingComplete();
	}

	assertInterruptPriority(__func__, EFI_IRQ_ADC_PRIORITY);
}

static void knockErrorCallback(ADCDriver*, adcerror_t) {}

static const uint32_t smpr1 = ADC_SMPR1_SMP_AN0(KNOCK_SAMPLE_TIME) | ADC_SMPR1_SMP_AN1(KNOCK_SAMPLE_TIME) |
							  ADC_SMPR1_SMP_AN2(KNOCK_SAMPLE_TIME) | ADC_SMPR1_SMP_AN3(KNOCK_SAMPLE_TIME) |
							  ADC_SMPR1_SMP_AN4(KNOCK_SAMPLE_TIME) | ADC_SMPR1_SMP_AN5(KNOCK_SAMPLE_TIME) |
							  ADC_SMPR1_SMP_AN6(KNOCK_SAMPLE_TIME) | ADC_SMPR1_SMP_AN7(KNOCK_SAMPLE_TIME) |
							  ADC_SMPR1_SMP_AN8(KNOCK_SAMPLE_TIME) | ADC_SMPR1_SMP_AN9(KNOCK_SAMPLE_TIME);

static const uint32_t smpr2 = ADC_SMPR2_SMP_AN10(KNOCK_SAMPLE_TIME) | ADC_SMPR2_SMP_AN11(KNOCK_SAMPLE_TIME) |
							  ADC_SMPR2_SMP_AN12(KNOCK_SAMPLE_TIME) | ADC_SMPR2_SMP_AN13(KNOCK_SAMPLE_TIME) |
							  ADC_SMPR2_SMP_AN14(KNOCK_SAMPLE_TIME) | ADC_SMPR2_SMP_AN15(KNOCK_SAMPLE_TIME) |
							  ADC_SMPR2_SMP_AN16(KNOCK_SAMPLE_TIME) | ADC_SMPR2_SMP_AN17(KNOCK_SAMPLE_TIME) |
							  ADC_SMPR2_SMP_AN18(KNOCK_SAMPLE_TIME) | ADC_SMPR2_SMP_AN19(KNOCK_SAMPLE_TIME);

static const ADCConversionGroup adcConvGroupCh1 = {
		.circular = false,
		.num_channels = 1,
		.end_cb = &knockCompletionCallback,
		.error_cb = &knockErrorCallback,
		.cfgr = ADC_CFGR_CONT,
		.cfgr2 = (H7_KNOCK_OVERSAMPLE - 1) << ADC_CFGR2_OVSR_Pos | // Oversample by Nx (register contains N-1)
				 H7_KNOCK_ADC_SHIFT_BITS << ADC_CFGR2_OVSS_Pos | // shift the result right log2(N) bits to make a 16 bit
																 // result out of the internal oversample sum
				 ADC_CFGR2_ROVSE,								 // Enable oversampling
		.ccr = 0,
		.pcsel = 0xFFFFFFFF, // enable analog switches on all channels
		// Thresholds aren't used
		.ltr1 = 0,
		.htr1 = 0,
		.ltr2 = 0,
		.htr2 = 0,
		.ltr3 = 0,
		.htr3 = 0,
		.awd2cr = 0,
		.awd3cr = 0,
		.smpr = {smpr1, smpr2},
		.sqr = {ADC_SQR1_SQ1_N(KNOCK_ADC_CH1), 0, 0},

		// Dual mode isn't used on knock ADC, so all zeroes
		.sltr1 = 0,
		.shtr1 = 0,
		.sltr2 = 0,
		.shtr2 = 0,
		.sltr3 = 0,
		.shtr3 = 0,
		.sawd2cr = 0,
		.sawd3cr = 0,
		.ssmpr = {0, 0},
		.ssqr = {0, 0, 0, 0},
};

// Not all boards have a second channel - configure it if it exists
#if KNOCK_HAS_CH2
static const ADCConversionGroup adcConvGroupCh2 = {
		.circular = false,
		.num_channels = 1,
		.end_cb = &knockCompletionCallback,
		.error_cb = &knockErrorCallback,
		.cfgr = ADC_CFGR_CONT,
		.cfgr2 = (H7_KNOCK_OVERSAMPLE - 1) << ADC_CFGR2_OVSR_Pos | // Oversample by Nx (register contains N-1)
				 H7_KNOCK_ADC_SHIFT_BITS << ADC_CFGR2_OVSS_Pos | // shift the result right log2(N) bits to make a 16 bit
																 // result out of the internal oversample sum
				 ADC_CFGR2_ROVSE,								 // Enable oversampling
		.ccr = 0,
		.pcsel = 0xFFFFFFFF, // enable analog switches on all channels
		// Thresholds aren't used
		.ltr1 = 0,
		.htr1 = 0,
		.ltr2 = 0,
		.htr2 = 0,
		.ltr3 = 0,
		.htr3 = 0,
		.awd2cr = 0,
		.awd3cr = 0,
		.smpr = {smpr1, smpr2},
		.sqr = {ADC_SQR1_SQ1_N(KNOCK_ADC_CH2), 0, 0},

		// Dual mode isn't used on knock ADC, so all zeroes
		.sltr1 = 0,
		.shtr1 = 0,
		.sltr2 = 0,
		.shtr2 = 0,
		.sltr3 = 0,
		.shtr3 = 0,
		.sawd2cr = 0,
		.sawd3cr = 0,
		.ssmpr = {0, 0},
		.ssqr = {0, 0, 0, 0},
};
#endif // KNOCK_HAS_CH2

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
		.circular = false,
		.num_channels = 2,
		.end_cb = &triggerScopeCompletionCallback,
		.error_cb = &triggerScopeErrorCallback,
		.cfgr = ADC_CFGR_CONT | ADC_CFGR_RES_8BITS,
		.cfgr2 = 0, // No oversampling
		.ccr = 0,
		.pcsel = (1 << TRIGGER_SCOPE_ADC_CH1) | (1 << TRIGGER_SCOPE_ADC_CH2),
		// Thresholds aren't used
		.ltr1 = 0,
		.htr1 = 0,
		.ltr2 = 0,
		.htr2 = 0,
		.ltr3 = 0,
		.htr3 = 0,
		.awd2cr = 0,
		.awd3cr = 0,
		.smpr =
				{ADC_SMPR1_SMP_AN0(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR1_SMP_AN1(TRIGGER_SCOPE_SAMPLE_TIME) |
						 ADC_SMPR1_SMP_AN2(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR1_SMP_AN3(TRIGGER_SCOPE_SAMPLE_TIME) |
						 ADC_SMPR1_SMP_AN4(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR1_SMP_AN5(TRIGGER_SCOPE_SAMPLE_TIME) |
						 ADC_SMPR1_SMP_AN6(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR1_SMP_AN7(TRIGGER_SCOPE_SAMPLE_TIME) |
						 ADC_SMPR1_SMP_AN8(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR1_SMP_AN9(TRIGGER_SCOPE_SAMPLE_TIME),
				 ADC_SMPR2_SMP_AN10(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR2_SMP_AN11(TRIGGER_SCOPE_SAMPLE_TIME) |
						 ADC_SMPR2_SMP_AN12(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR2_SMP_AN13(TRIGGER_SCOPE_SAMPLE_TIME) |
						 ADC_SMPR2_SMP_AN14(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR2_SMP_AN15(TRIGGER_SCOPE_SAMPLE_TIME) |
						 ADC_SMPR2_SMP_AN16(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR2_SMP_AN17(TRIGGER_SCOPE_SAMPLE_TIME) |
						 ADC_SMPR2_SMP_AN18(TRIGGER_SCOPE_SAMPLE_TIME) | ADC_SMPR2_SMP_AN19(TRIGGER_SCOPE_SAMPLE_TIME)},
		.sqr = {ADC_SQR1_SQ1_N(TRIGGER_SCOPE_ADC_CH1) | ADC_SQR1_SQ2_N(TRIGGER_SCOPE_ADC_CH2), 0, 0},

		// Dual mode isn't used on the trigger scope ADC, so all zeroes
		.sltr1 = 0,
		.shtr1 = 0,
		.sltr2 = 0,
		.shtr2 = 0,
		.sltr3 = 0,
		.shtr3 = 0,
		.sawd2cr = 0,
		.sawd3cr = 0,
		.ssmpr = {0, 0},
		.ssqr = {0, 0, 0, 0},
};

void startTriggerScopeSampling(uint8_t* buffer, size_t sampleCount) {
	// The driver sets up its DMA for the size of knock samples. It only looks at this as the conversion starts, so
	// switch to 8 bits just for that, and leave it as it was for knock.
	auto dmaMode = TRIGGER_SCOPE_ADC.dmamode;
	TRIGGER_SCOPE_ADC.dmamode =
			(dmaMode & ~STM32_BDMA_CR_SIZE_MASK) | STM32_BDMA_CR_PSIZE_BYTE | STM32_BDMA_CR_MSIZE_BYTE;

	adcStartConversionI(
			&TRIGGER_SCOPE_ADC, &triggerScopeConvGroup, reinterpret_cast<adcsample_t*>(buffer), sampleCount);

	TRIGGER_SCOPE_ADC.dmamode = dmaMode;
}

#endif // TRIGGER_SCOPE

#endif // HAL_USE_ADC
