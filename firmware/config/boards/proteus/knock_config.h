/**
 * @file knock_config.h
 */

#pragma once

// Knock is on ADC3
#define KNOCK_ADC ADCD3

// knock 1 - pin PF4
#define KNOCK_PIN_CH1 Gpio::F4

// knock 2 - pin PF5
#define KNOCK_HAS_CH2 true
#define KNOCK_PIN_CH2 Gpio::F5

// Sample rate & time - depends on the exact MCU
#if defined(STM32H7XX)
// H7
#define KNOCK_ADC_CH1 9
#define KNOCK_ADC_CH2 4

// Each sample is 32.5 cycles of sampling and 8.5 of conversion (16 bits), oversampled 2x. The ADC runs at half its
// kernel clock (revision V parts): 20MHz / (2 * 41) = 243.9kHz. The knock thread measures the real rate and warns if
// it's different.
#define H7_KNOCK_OVERSAMPLE 2
#define KNOCK_SAMPLE_TIME ADC_SMPR_SMP_32P5
#define KNOCK_SAMPLE_RATE (STM32_ADC3_CLOCK / 2 / (H7_KNOCK_OVERSAMPLE * 41))

static_assert(KNOCK_SAMPLE_RATE == 243902);
static_assert(STM32_ADCCLK == 40000000);
static_assert(STM32_ADC3_CLOCK == 40000000);

#else
// F4/F7
#define KNOCK_ADC_CH1 ADC_CHANNEL_IN14
#define KNOCK_ADC_CH2 ADC_CHANNEL_IN15

#define KNOCK_SAMPLE_TIME ADC_SAMPLE_84
#define KNOCK_SAMPLE_RATE (STM32_PCLK2 / (4 * (84 + 12)))
#endif
