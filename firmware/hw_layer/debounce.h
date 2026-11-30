/**
 * @file        debounce.h
 * @brief       Generic button debounce class
 *              https://en.wikipedia.org/wiki/Switch#Contact_bounce
 *              If we don't 'debounce' our button inputs, we may mistakenly
 *              read a single button press as multiple events.
 *
 * @date Aug 31, 2020
 * @author David Holdeman, (c) 2020
 */
#pragma once

#include "io_pins.h"

class ButtonDebounce {
public:
	explicit ButtonDebounce(const char* name);
	void init(efidur_t threshold, brain_pin_e& pin, pin_input_mode_e& mode);
	// Change the debounce time of an initialized instance
	void setThreshold(efidur_t threshold) {
		m_threshold = threshold;
	}
	void stopConfiguration();
	void startConfiguration();
	bool readPinEvent();
	bool readPinState();
	static void stopConfigurationList();
	static void startConfigurationList();
	static void debug();

private:
	const char* const m_name;
	efidur_t m_threshold;
	efitick_t timeLast;
	brain_pin_e* m_pin;
	brain_pin_e active_pin = Gpio::Unassigned;
	pin_input_mode_e* m_mode;
	pin_input_mode_e active_mode = PI_DEFAULT;
	bool storedValue = false;
	bool isInstanceRegisteredInGlobalList = false;
	bool needsPinInitialization = true;
	ButtonDebounce* nextDebounce = nullptr;
	static ButtonDebounce* s_firstDebounce;
};

void initButtonDebounce();

struct engine_configuration_s;

// The "button inputs" configuration step (config_steps.cpp): every initialized ButtonDebounce follows its pin
void stopButtonInputs(const engine_configuration_s* prev);
void startButtonInputs(const engine_configuration_s* prev);
