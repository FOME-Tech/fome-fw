/**
 * @file	option_byte_repair.h
 *
 * Decides whether to repair STM32F42x/43x option bytes that FOME never sets, but that a corrupted
 * option byte write can. The register access lives in the F4 port (repairFlashOptionBytes()), this is
 * only the logic, so it can be unit tested.
 */

#pragma once

#include <cstdint>

namespace option_byte_repair {

// FLASH_OPTCR bits on STM32F42x/43x
constexpr uint32_t Bfb2 = 1u << 4;
constexpr uint32_t Db1m = 1u << 30;

// The bits FOME never sets on F4. FOME's flash code numbers sectors for the single-bank layout, so
// DB1M (dual-bank mode, only meaningful on 1 MB parts) stops every erase above 0x08080000 from doing
// anything. BFB2 makes the chip start in ST's ROM bootloader, which then picks which bank to run.
constexpr uint32_t badBits(uint16_t flashSizeKb) {
	return Bfb2 | (flashSizeKb == 1024 ? Db1m : 0);
}

enum class Action {
	// Healthy: don't touch the option bytes at all
	None,
	// Clear the bad bits and reset
	Repair,
	// Bad bits still set, but this boot follows a software reset since power-up, which is what a
	// repair attempt ends with. Boot anyway: an ECU that can't save its tune is better than one
	// that resets and rewrites its option bytes forever.
	GiveUp,
};

constexpr Action decide(uint32_t optcr, uint16_t flashSizeKb, bool softResetSincePowerUp) {
	if ((optcr & badBits(flashSizeKb)) == 0) {
		return Action::None;
	}

	if (softResetSincePowerUp) {
		return Action::GiveUp;
	}

	return Action::Repair;
}

} // namespace option_byte_repair
