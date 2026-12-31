/**
 * @file    pwm_generator_logic.h
 *
 * @date Mar 2, 2014
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#pragma once

#include "global.h"
#include "scheduler.h"
#include "efi_gpio.h"

#define PERCENT_TO_DUTY(x) (x) * 0.01

struct hardware_pwm;

struct IPwm {
	virtual void setSimplePwmDutyCycle(float dutyCycle) = 0;
};

/**
 * PWM on any output pin, switched by timer interrupts. Or by a timer directly, for a pin that has one: see
 * startSimplePwmHard.
 *
 * Frequency and duty can be changed at any time, from any thread. Changes apply from the next cycle, except that 0% and
 * 100% duty switch the output at once.
 */
class SimplePwm : public IPwm {
public:
	SimplePwm() = default;
	SimplePwm(const char* name)
		: m_name(name) {}

	// Starts with a whole new cycle, even if it was already running. Use startSimplePwm.
	void start(const char* name, OutputPin* output, float frequency, float dutyCycle);

	// Turns the output off, and ignores changes until it's started again. Does nothing to a hardware PWM.
	void stop();

	/**
	 * @param dutyCycle value between 0 and 1. Within 1% of either end, the output is simply off or on.
	 */
	void setSimplePwmDutyCycle(float dutyCycle) override;

	/**
	 * @param frequency in Hz. NAN, or anything below 1 Hz, pauses with the output off, once the current cycle is over.
	 */
	void setFrequency(float frequency);

	const char* m_name = "[noname]";
	hardware_pwm* hardPwm = nullptr;

private:
	void beginCycle();
	void endPulse();
	void scheduleBeginCycle(efitick_t time);

	// The part of a cycle that the output is on for
	uint32_t getOnTimeNt() const;

	// Null when stopped
	OutputPin* m_output = nullptr;

	// Exactly 0 or 1 when the output isn't switching
	float m_duty = 0;

	// 0 when paused
	uint32_t m_periodNt = 0;

	scheduling_s m_scheduling;

	// Whether there's an event scheduled: always, unless stopped or paused
	bool m_cycling = false;

	// When the next cycle is due to begin. If it's running late, the event for it may be scheduled a little after this.
	efitick_t m_nextCycle;
};

/**
 * Start a one-channel software PWM driver.
 */
void startSimplePwm(SimplePwm* state, const char* msg, OutputPin* output, float frequency, float dutyCycle);

/**
 * initialize GPIO pin and start a one-channel software PWM driver.
 */
void startSimplePwmExt(
		SimplePwm* state, const char* msg, brain_pin_e brainPin, OutputPin* output, float frequency, float dutyCycle);

void startSimplePwmHard(
		SimplePwm* state, const char* msg, brain_pin_e brainPin, OutputPin* output, float frequency, float dutyCycle);

/**
 * A SimplePwm that a configuration step (config_steps.cpp) or an engine module starts and stops as the
 * configuration wants it. Its output pin is re-initialized by every burn on its own, so the PWM only has to
 * start the first time it's wanted and stop when it isn't any more. Frequency and duty can be changed
 * while it runs.
 */
class ConfiguredPwm {
public:
	explicit ConfiguredPwm(SimplePwm& pwm)
		: m_pwm(pwm) {}

	// For a step's stop: stop the PWM if it's running and no longer wanted. The output pin stays claimed while its pin
	// setting does.
	void stopIfUnwanted(bool wanted);

	// For a step's start: start the PWM if it's wanted and not running
	void startIfWanted(bool wanted, const char* msg, OutputPin* output, float frequency, float dutyCycle);

	// The same, for a ConfiguredPwm that outlives a startup (a static, which unit tests start again): at
	// startup it starts from scratch, forgetting whether a previous start left it running
	void
	startIfWanted(bool isStartup, bool wanted, const char* msg, OutputPin* output, float frequency, float dutyCycle);

	bool isRunning() const {
		return m_running;
	}

private:
	SimplePwm& m_pwm;
	bool m_running = false;
};
