/**
 * @file	adc_inputs.h
 * @brief	Low level internal ADC code
 *
 * @date Jan 14, 2013
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#pragma once

#include "global.h"

float getAnalogInputDividerCoefficient(adc_channel_e);

inline bool isAdcChannelValid(adc_channel_e hwChannel) {
	if (hwChannel <= EFI_ADC_NONE) {
		return false;
	} else if (hwChannel >= EFI_ADC_LAST_CHANNEL) {
		/* this should not happen!
		 * if we have enum out of range somewhere in settings
		 * that means something goes terribly wrong
		 * TODO: should we say something?
		 */
		return false;
	} else {
		return true;
	}
}

#if HAL_USE_ADC

enum class AdcChannelMode : char {
	Off,
	Slow,
	Fast
};

void updateSlowAdc(efitick_t nowNt);

// deprecated - migrate to 'getAdcChannelBrainPin'
int getAdcChannelPin(adc_channel_e hwChannel);

// deprecated - migrate to 'getAdcChannelBrainPin'
ioportid_t getAdcChannelPort(const char* msg, adc_channel_e hwChannel);

adc_channel_e getAdcChannel(brain_pin_e pin);
brain_pin_e getAdcChannelBrainPin(const char* msg, adc_channel_e hwChannel);

// wait until slow ADC readings are valid
void waitForSlowAdc();

float getMCUInternalTemperature();

#if !defined(GPT_FREQ_FAST) || !defined(GPT_PERIOD_FAST)
/**
 * 8000 RPM is 133Hz
 * If we want to sample MAP once per 5 degrees we need 133Hz * (360 / 5) = 9576Hz of fast ADC
 */
// todo: migrate to continuous ADC mode? probably not - we cannot afford the callback in
// todo: continuous mode. todo: look into our options
#define GPT_FREQ_FAST 100000 /* PWM clock frequency. I wonder what does this setting mean?  */
#define GPT_PERIOD_FAST 10	 /* PWM period (in PWM ticks).    */
#endif						 /* GPT_FREQ_FAST GPT_PERIOD_FAST */

// ADC reference voltage. A board with a different reference overrides this.
#ifndef ADC_VCC
#define ADC_VCC 3.3f
#endif

/* Depth of the conversion buffer, channels are sampled X times each.*/
#ifndef ADC_BUF_DEPTH_FAST
#define ADC_BUF_DEPTH_FAST 4
#endif

// This callback is called by the ADC driver when a new fast ADC sample is ready
void onFastAdcComplete(adcsample_t* samples);

using FastAdcToken = size_t;

// What enableFastAdcChannel() returns for no channel. getFastAdc() reads it as 0.
inline constexpr FastAdcToken InvalidFastAdcToken = static_cast<FastAdcToken>(-1);

// Add a channel to the fast ADC sampling list. Each call adds one: to change the list, reset it first.
FastAdcToken enableFastAdcChannel(const char* msg, adc_channel_e channel);
// Empty the fast ADC sampling list, invalidating every token. Call with the system locked, together with
// the enableFastAdcChannel() calls that rebuild it, so the fast ADC never samples a half-built list.
void resetFastAdcChannels();
float getFastAdc(FastAdcToken token);
const ADCConversionGroup* getKnockConversionGroup(uint8_t channelIdx);
void onKnockSamplingComplete();

#if TRIGGER_SCOPE
// Fill the buffer with sampleCount 8 bit samples of each of the two trigger scope channels, alternating between them.
// Call with the system locked, and the ADC ready.
void startTriggerScopeSampling(uint8_t* buffer, size_t sampleCount);
// One of these is called when it's done, from the ADC's interrupt
void onTriggerScopeSamplingComplete();
void onTriggerScopeSamplingError();
#endif // TRIGGER_SCOPE
#endif // HAL_USE_ADC
