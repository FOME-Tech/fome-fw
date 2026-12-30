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
}

void ConfigSequence::beginChange() {
	for (size_t i = m_count; i-- > 0;) {
		const auto& step = m_steps[i];

		if (step.stop) {
			step.stop();
		}
	}
}

void ConfigSequence::finishChange() {
	for (size_t i = 0; i < m_count; i++) {
		const auto& step = m_steps[i];

		if (step.start) {
			step.start(false);
		}
	}
}
