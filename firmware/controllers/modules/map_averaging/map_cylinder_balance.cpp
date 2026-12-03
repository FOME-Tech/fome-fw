/**
 * @file	map_cylinder_balance.cpp
 */

#include "pch.h"

#include "map_cylinder_balance.h"

// A cylinder's MAP offset comes from intake runner geometry, so real ones are a few kPa at most.
// Bound how large a correction we'll learn, so that a bad reading can only nudge the load axis
// instead of throwing it across the table.
static constexpr float mapCylinderBalanceMaxOffset = 25;

// How much of each new deviation a cylinder's offset takes on, once per engine cycle. Offsets from
// standing waves come and go over a few hundred RPM, which a fast pull crosses in a handful of
// cycles, so this has to settle within about a cycle. The centred comparison, not this filter, is
// what keeps load transients out of the offsets.
static constexpr float mapCylinderBalanceFilterAlpha = 0.7f;

void MapCylinderBalance::onSample(float map, uint8_t cylinderNumber, size_t cylinderCount) {
	if (cylinderNumber >= MAX_CYLINDER_COUNT || cylinderCount < 2 || cylinderCount > MAX_CYLINDER_COUNT) {
		return;
	}

	for (size_t i = efi::size(m_history) - 1; i > 0; i--) {
		m_history[i] = m_history[i - 1];
	}
	m_history[0] = {map, cylinderNumber};
	m_historyCount = std::min(m_historyCount + 1, efi::size(m_history));

	// With an odd cylinder count, one window per cylinder is centred on the middle window. With an
	// even count no window is in the middle of a cycle, so span one window further and give the two
	// end windows (the same cylinder, one cycle apart) half weight each.
	bool evenCount = (cylinderCount % 2) == 0;
	size_t span = evenCount ? cylinderCount + 1 : cylinderCount;

	if (m_historyCount < span) {
		return;
	}

	// Only learn from a clean cycle, every cylinder exactly once. A skipped window, or sampling only
	// one cylinder, fails this.
	uint32_t seen = 0;
	for (size_t i = 0; i < cylinderCount; i++) {
		uint32_t bit = 1u << m_history[i].cylinderNumber;
		if (seen & bit) {
			return;
		}

		seen |= bit;
	}

	if (evenCount && m_history[cylinderCount].cylinderNumber != m_history[0].cylinderNumber) {
		return;
	}

	float cycleSum = 0;
	for (size_t i = 0; i < span; i++) {
		cycleSum += m_history[i].map;
	}

	if (evenCount) {
		cycleSum -= (m_history[0].map + m_history[cylinderCount].map) / 2;
	}

	const auto& middle = m_history[cylinderCount / 2];
	float deviation = std::clamp(
			middle.map - cycleSum / cylinderCount, -mapCylinderBalanceMaxOffset, mapCylinderBalanceMaxOffset);

	auto& offset = m_offset[middle.cylinderNumber];
	offset += mapCylinderBalanceFilterAlpha * (deviation - offset);
}
