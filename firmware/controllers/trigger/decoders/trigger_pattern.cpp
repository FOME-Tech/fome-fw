/**
 * @file	trigger_pattern.cpp
 *
 * @date May 18, 2014
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"
#include "trigger_pattern.h"

void TriggerPattern::addEdge(int channelIndex, float switchTime, bool state) {
	// Every channel is low before the first edge
	uint8_t levels = edgeCount == 0 ? 0 : (m_channelStates[edgeCount - 1] & ~riseFlag);
	uint8_t mask = 1 << channelIndex;

	m_switchTimes[edgeCount] = switchTime;
	m_channelStates[edgeCount] = state ? (levels | mask | riseFlag) : (levels & ~mask);
	edgeCount++;
}

int TriggerPattern::getPreviousIndex(int edgeIndex) const {
	return (edgeIndex + edgeCount - 1) % edgeCount;
}

bool TriggerPattern::doesChannelChange(int channelIndex, int edgeIndex) const {
	return getChannelState(channelIndex, getPreviousIndex(edgeIndex)) != getChannelState(channelIndex, edgeIndex);
}

void TriggerPattern::checkSwitchTimes(const float scale) const {
	efiAssertVoid(ObdCode::CUSTOM_ERR_WAVE_1, edgeCount > 0, "trigger pattern cannot be empty");
	if (getSwitchTime(edgeCount - 1) != 1) {
#if EFI_UNIT_TEST
		for (int index = 0; index < edgeCount; index++) {
			printf("switch time index=%d angle=%f\n", index, getSwitchTime(index));
		}
#endif // EFI_UNIT_TEST

		firmwareError(
				ObdCode::CUSTOM_ERR_WAVE_1,
				"[count=%d] last switch time has to be 1/%f not %.2f/%f",
				edgeCount,
				scale,
				getSwitchTime(edgeCount - 1),
				scale * getSwitchTime(edgeCount - 1));
		return;
	}
	for (int i = 0; i < edgeCount - 1; i++) {
		if (getSwitchTime(i) >= getSwitchTime(i + 1)) {
			firmwareError(
					ObdCode::CUSTOM_ERR_WAVE_2,
					"invalid switchTimes @%d: %.2f/%.2f",
					i,
					getSwitchTime(i),
					getSwitchTime(i + 1));
		}
	}
}
