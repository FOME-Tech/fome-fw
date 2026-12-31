/**
 * @file    pwm_generator_logic.cpp
 *
 * Each edge schedules the next one: beginCycle() turns the output on and schedules endPulse(), which turns it off again
 * and schedules the next beginCycle(). An output that isn't switching (0%, 100%) only has beginCycle().
 *
 * Cycles follow on from when the last one was due, not from when its interrupt ran, so that interrupts running a little
 * late don't add up.
 *
 * Everything here is under lock, but writing to a pin on some output chips lets other threads run even so. After a
 * write that isn't the last thing a function does, the PWM may have been stopped or restarted.
 *
 * @date Mar 2, 2014
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

#include <utility>

#if EFI_PROD_CODE
#include "mpu_util.h"
#endif // EFI_PROD_CODE

// 1% duty cycle
#define ZERO_PWM_THRESHOLD 0.01
// 99% duty cycle
#define FULL_PWM_THRESHOLD 0.99

static float flattenDuty(float dutyCycle) {
	if (dutyCycle < ZERO_PWM_THRESHOLD) {
		return 0;
	} else if (dutyCycle > FULL_PWM_THRESHOLD) {
		return 1;
	} else {
		return dutyCycle;
	}
}

static uint32_t getPeriodNt(float frequency) {
	// Also false for NAN
	if (frequency >= 1) {
		return USF2NT(frequency2periodUs(frequency)) + 0.5f;
	}

	return 0;
}

void SimplePwm::start(const char* name, OutputPin* output, float frequency, float dutyCycle) {
	chibios_rt::CriticalSectionLocker csl;

	if (m_output != output) {
		stop();
	}

	if (m_cycling) {
		engine->scheduler.cancel(&m_scheduling);
	}

	m_name = name;
	m_output = output;
	m_duty = flattenDuty(dutyCycle);
	m_periodNt = getPeriodNt(frequency);
	m_nextCycle = getTimeNowNt();

	beginCycle();
}

void SimplePwm::stop() {
	chibios_rt::CriticalSectionLocker csl;

	if (!m_output) {
		return;
	}

	if (m_cycling) {
		engine->scheduler.cancel(&m_scheduling);
		m_cycling = false;
	}

	// Last, when we're already stopped, so nothing can start it again in the middle of this
	std::exchange(m_output, nullptr)->setValue(0);
}

void SimplePwm::setSimplePwmDutyCycle(float dutyCycle) {
	if (std::isnan(dutyCycle)) {
		warning(ObdCode::CUSTOM_DUTY_INVALID, "%s spwd:dutyCycle %.2f", m_name, dutyCycle);
		return;
	} else if (dutyCycle < 0) {
		warning(ObdCode::CUSTOM_DUTY_TOO_LOW, "%s dutyCycle too low %.2f", m_name, dutyCycle);
		dutyCycle = 0;
	} else if (dutyCycle > 1) {
		warning(ObdCode::CUSTOM_PWM_DUTY_TOO_HIGH, "%s duty too high %.2f", m_name, dutyCycle);
		dutyCycle = 1;
	}

#if EFI_PROD_CODE
	if (hardPwm) {
		hardPwm->setDuty(dutyCycle);
		return;
	}
#endif

	dutyCycle = flattenDuty(dutyCycle);

	chibios_rt::CriticalSectionLocker csl;

	m_duty = dutyCycle;

	// Not switching: there's nothing to wait for
	if (m_cycling && (dutyCycle == 0 || dutyCycle == 1)) {
		m_output->setValue(dutyCycle == 1);
	}
}

void SimplePwm::setFrequency(float frequency) {
	uint32_t periodNt = getPeriodNt(frequency);

	chibios_rt::CriticalSectionLocker csl;

	m_periodNt = periodNt;

	// It was paused, and now it isn't
	if (m_output && !m_cycling && periodNt != 0) {
		m_nextCycle = getTimeNowNt();
		beginCycle();
	}
}

// Runs at m_nextCycle, or a little later
void SimplePwm::beginCycle() {
	ScopePerf perf(PE::PwmGeneratorCallback);

	m_cycling = m_periodNt != 0;
	if (!m_cycling) {
		m_output->setValue(0);
		return;
	}

	m_output->setValue(m_duty != 0);
	if (!m_cycling) {
		// Stopped during the write
		return;
	}

	efitick_t now = getTimeNowNt();
	efitick_t begin = m_nextCycle;
	if (begin + efidur_t{m_periodNt} <= now) {
		// This whole cycle has been missed, and perhaps more, as when the CPU stops for a while to write flash. Skip
		// them, and carry on from here.
		begin = now;
	}
	m_nextCycle = begin + efidur_t{m_periodNt};

	if (m_duty == 0 || m_duty == 1) {
		scheduleBeginCycle(m_nextCycle);
	} else {
		efidur_t onTime{getOnTimeNt()};
		efitick_t endOfPulse = begin + onTime;
		if (endOfPulse <= now) {
			// Running late, but still do the whole pulse. The next cycle isn't affected. If interrupts are always later
			// than the pulse is long, that makes the duty higher than it should be.
			endOfPulse = now + onTime;
		}

		engine->scheduler.schedule(m_name, &m_scheduling, endOfPulse, {+[](SimplePwm* pwm) { pwm->endPulse(); }, this});
	}
}

void SimplePwm::endPulse() {
	ScopePerf perf(PE::PwmGeneratorCallback);

	// Unless it was set to 100% since this cycle began
	if (m_duty != 1) {
		m_output->setValue(0);
		if (!m_cycling) {
			// Stopped during the write
			return;
		}
	}

	// As in beginCycle(): do the whole gap even if it's running late, and skip cycles that were missed altogether
	efitick_t now = getTimeNowNt();
	efitick_t endOfGap = m_nextCycle;
	if (endOfGap <= now) {
		endOfGap = now + efidur_t{m_periodNt - getOnTimeNt()};
	}

	scheduleBeginCycle(endOfGap);
}

void SimplePwm::scheduleBeginCycle(efitick_t time) {
	engine->scheduler.schedule(m_name, &m_scheduling, time, {+[](SimplePwm* pwm) { pwm->beginCycle(); }, this});
}

uint32_t SimplePwm::getOnTimeNt() const {
	return m_duty * m_periodNt;
}

void startSimplePwm(SimplePwm* state, const char* msg, OutputPin* output, float frequency, float dutyCycle) {
	efiAssertVoid(ObdCode::CUSTOM_ERR_PWM_DUTY_ASSERT, dutyCycle >= 0 && dutyCycle <= 1, "dutyCycle");

	// NAN is fine: it starts paused
	if (frequency < 1) {
		warning(ObdCode::OBD_PCM_Processor_Fault, "low frequency %.2f %s", frequency, msg);
		return;
	}

	state->start(msg, output, frequency, dutyCycle);
}

void startSimplePwmExt(
		SimplePwm* state, const char* msg, brain_pin_e brainPin, OutputPin* output, float frequency, float dutyCycle) {

	output->initPin(msg, brainPin);

	startSimplePwm(state, msg, output, frequency, dutyCycle);
}

/**
 * @param dutyCycle value between 0 and 1
 */
void startSimplePwmHard(
		SimplePwm* state, const char* msg, brain_pin_e brainPin, OutputPin* output, float frequency, float dutyCycle) {
#if EFI_PROD_CODE && HAL_USE_PWM
	auto hardPwm = hardware_pwm::tryInitPin(msg, brainPin, frequency, dutyCycle);

	if (hardPwm) {
		state->hardPwm = hardPwm;
		state->m_name = msg;
	} else {
#endif
		startSimplePwmExt(state, msg, brainPin, output, frequency, dutyCycle);
#if EFI_PROD_CODE && HAL_USE_PWM
	}
#endif
}

void ConfiguredPwm::stopIfUnwanted(bool wanted) {
	if (m_running && !wanted) {
		m_pwm.stop();
		m_running = false;
	}
}

void ConfiguredPwm::startIfWanted(
		bool isStartup, bool wanted, const char* msg, OutputPin* output, float frequency, float dutyCycle) {
	if (isStartup) {
		m_running = false;
	}

	startIfWanted(wanted, msg, output, frequency, dutyCycle);
}

void ConfiguredPwm::startIfWanted(bool wanted, const char* msg, OutputPin* output, float frequency, float dutyCycle) {
	if (m_running || !wanted) {
		return;
	}

	startSimplePwm(&m_pwm, msg, output, frequency, dutyCycle);

	// startSimplePwm refuses a frequency below 1 Hz (with a warning). NAN is fine: it starts paused.
	m_running = !(frequency < 1);
}
