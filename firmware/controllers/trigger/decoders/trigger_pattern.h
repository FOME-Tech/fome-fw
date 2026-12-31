/**
 * @file	trigger_pattern.h
 *
 * @date May 18, 2014
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#pragma once

#include <stdint.h>

/**
 * At what point in the cycle each edge of a trigger comes, and the level of every channel after it.
 *
 * The arrays belong to someone else, so that patterns of different capacities can share one type. The
 * owner provides them and is responsible for the bounds.
 */
class TriggerPattern {
public:
	TriggerPattern(float* switchTimes, uint8_t* channelStates)
		: m_switchTimes(switchTimes)
		, m_channelStates(channelStates) {}

	// How far through the cycle this edge comes, in the (0..1] range
	float getSwitchTime(int edgeIndex) const {
		return m_switchTimes[edgeIndex];
	}

	// The level of this channel from this edge until the next one
	bool getChannelState(int channelIndex, int edgeIndex) const {
		return (m_channelStates[edgeIndex] >> channelIndex) & 1;
	}

	// Does this edge go from low to high?
	bool isRise(int edgeIndex) const {
		return m_channelStates[edgeIndex] & riseFlag;
	}

	// Add an edge after the last one: this channel changes to this level, and the others stay as they are
	void addEdge(int channelIndex, float switchTime, bool state);

	// The pattern repeats, so the last edge comes before the first
	int getPreviousIndex(int edgeIndex) const;

	// Is this edge on this channel? If not, it's on another one.
	bool doesChannelChange(int channelIndex, int edgeIndex) const;

	// Make sure the switch times are in order and end at the very end.
	void checkSwitchTimes(float scale) const;

	uint16_t edgeCount = 0;

private:
	static constexpr uint8_t riseFlag = 1 << 7;

	float* const m_switchTimes;
	// One bit per channel, from bit 0 up, plus riseFlag
	uint8_t* const m_channelStates;
};
