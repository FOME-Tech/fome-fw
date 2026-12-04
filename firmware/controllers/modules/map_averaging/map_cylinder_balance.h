/**
 * @file	map_cylinder_balance.h
 */

#pragma once

/**
 * Learns how far each cylinder's MAP window average sits from the manifold average, so that a steady
 * offset (runner geometry, sensor location, standing waves) can be removed from that cylinder's reading.
 *
 * Each window is compared with the average of the engine cycle centred on it, so learning runs half a
 * cycle behind the newest window. While MAP is rising or falling, every cylinder's latest window was
 * taken at a different point on the ramp, so a plain comparison with the other cylinders' latest
 * windows would mistake the ramp for a cylinder offset. A centred average sits on the ramp at the
 * same point as the window it's compared with.
 */
class MapCylinderBalance {
public:
	// Feed one cylinder's window average, in the order the windows were taken.
	void onSample(float map, uint8_t cylinderNumber, size_t cylinderCount);

	float getOffset(uint8_t cylinderNumber) const {
		return cylinderNumber < MAX_CYLINDER_COUNT ? m_offset[cylinderNumber] : 0;
	}

private:
	struct Sample {
		float map;
		uint8_t cylinderNumber;
	};

	// Newest first: one engine cycle of windows, plus one more
	Sample m_history[MAX_CYLINDER_COUNT + 1] = {};
	size_t m_historyCount = 0;

	float m_offset[MAX_CYLINDER_COUNT] = {};
};
