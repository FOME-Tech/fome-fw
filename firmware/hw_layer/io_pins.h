/**
 * @file	io_pins.h
 * @brief	this file is about general input/output utility methods, not much EFI-specifics
 *
 * @date Jan 24, 2013
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#pragma once

#include "global.h"

#define INITIAL_PIN_STATE -1

// mode >= 0  is always true since that's an unsigned
#define assertOMode(mode)                                                                                              \
	{ efiAssertVoid(ObdCode::OBD_PCM_Processor_Fault, mode <= OM_OPENDRAIN_INVERTED, "invalid pin_output_mode_e"); }

void efiSetPadMode(const char* msg, brain_pin_e pin, iomode_t mode);
void efiSetPadModeWithoutOwnershipAcquisition(const char* msg, brain_pin_e brainPin, iomode_t mode);
void efiSetPadUnused(brain_pin_e brainPin);

bool efiReadPin(brain_pin_e pin);

iomode_t getInputMode(pin_input_mode_e mode);

/**
 * An input pin set up from the configuration. It remembers the pin and mode it holds, so a burn only releases or
 * claims it when the configuration actually changes.
 */
class ConfiguredInputPin {
public:
	explicit ConfiguredInputPin(const char* name)
		: m_name(name) {}

	// Release the pin, unless the configuration still wants exactly it
	void stopUnlessConfiguredAs(brain_pin_e pin, pin_input_mode_e mode);

	// Claim the pin and set it up as an input, unless it's already held
	void start(brain_pin_e pin, pin_input_mode_e mode);

	brain_pin_e getPin() const {
		return m_pin;
	}

private:
	const char* const m_name;
	brain_pin_e m_pin = Gpio::Unassigned;
	pin_input_mode_e m_mode = PI_DEFAULT;
};

void setCanVirtualInput(size_t idx, bool value);

#if !EFI_PROD_CODE
#define BRAIN_PIN_COUNT (1 << 8 * sizeof(brain_pin_e))
extern bool mockPinStates[BRAIN_PIN_COUNT];

void setMockState(brain_pin_e pin, bool state);
#endif
