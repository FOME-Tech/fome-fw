#pragma once

#define TRIGGER_SCOPE_ADC ADCD3

// Each sample is 64.5 cycles of sampling and 4.5 of conversion (8 bits), at 20MHz: 290kHz, shared by two channels
#define TRIGGER_SCOPE_SAMPLE_TIME ADC_SMPR_SMP_64P5

// PF10 is channel 6 of ADC3 on the H7, not 8 like on the F4 and F7
#define TRIGGER_SCOPE_PIN_CH1 Gpio::F10
#define TRIGGER_SCOPE_ADC_CH1 ADC_CHANNEL_IN6

#define TRIGGER_SCOPE_HAS_CH2 false
#define TRIGGER_SCOPE_ADC_CH2 ADC_CHANNEL_IN6
