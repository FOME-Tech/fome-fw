/**
 * @file config_sequence.h
 *
 * Startup and configuration changes ("burn") run through the same ordered list of steps, so that a
 * setting written from TunerStudio takes effect the same way it would after a reboot with it.
 *
 * At startup each step's start() runs with isStartup set. On a burn, every step has stop() called, in reverse order,
 * before any of them has start() called, in forward order: a pin released by one step may be claimed by another. Order
 * in the list is therefore dependency order.
 *
 * Each step keeps its own record of what it applied, and compares the configuration with that: there's no
 * copy of the previous configuration to compare with.
 *
 * A burn applies at once, whether or not the engine is running. Steps keep that safe by touching only what
 * the change affects (see ConfigStep::stop), so a burn that doesn't change a setting leaves whatever
 * depends on it undisturbed. Changing something while the engine runs that it needs to run is the
 * operator's business.
 */

#pragma once

#include <cstddef>
#include <cstdint>

// Which part of startup a step first starts in
enum class BootPhase : uint8_t {
	// initHardware(): before the consoles, Lua and engine control start
	Hardware,
	// commonInitEngineController()
	Controller,
	// The end of commonInitEngineController(), once the controllers have set themselves up
	Late,
};

struct ConfigStep {
	const char* name;
	BootPhase phase;

	// Optional. Release whatever the new configuration (engineConfiguration) no longer wants, and nothing
	// else: other threads keep using what stays. Never called at startup.
	void (*stop)();

	// Apply the current configuration. isStartup means start from scratch, forgetting anything an earlier
	// start applied. Re-applying something that didn't change must not disturb it.
	void (*start)(bool isStartup);
};

class ConfigSequence {
public:
	template <size_t N>
	constexpr ConfigSequence(const ConfigStep (&stepList)[N])
		: m_steps(stepList)
		, m_count(N) {}

	// Start every step of this phase, from scratch
	void boot(BootPhase phase);

	// A burn is beginChange() then finishChange(). Only once every phase has booted: the caller makes sure
	// of that (see configStepsStartupFinished()).
	void beginChange();
	void finishChange();

private:
	const ConfigStep* const m_steps;
	const size_t m_count;
};
