/**
 * @file config_sequence.cpp
 */

#include "config_sequence.h"

void ConfigSequence::boot(BootPhase phase) {
	for (size_t i = 0; i < m_count; i++) {
		const auto& step = m_steps[i];

		if (step.phase == phase && step.start) {
			step.start(true);
		}
	}

	// Everything just started with the current configuration
	m_rebootRequired = false;
}

void ConfigSequence::beginChange() {
	for (size_t i = m_count; i-- > 0;) {
		const auto& step = m_steps[i];

		if (appliesChanges(step) && step.stop) {
			step.stop();
		}
	}
}

void ConfigSequence::finishChange() {
	for (size_t i = 0; i < m_count; i++) {
		const auto& step = m_steps[i];

		if (appliesChanges(step) && step.start) {
			step.start(false);
		}
	}

	updateRebootRequired();
}

void ConfigSequence::updateRebootRequired() {
	bool required = false;

	for (size_t i = 0; i < m_count; i++) {
		const auto& step = m_steps[i];

		if (step.when == ApplyWhen::RebootOnly && step.needsReboot) {
			required |= step.needsReboot();
		}
	}

	m_rebootRequired = required;
}
