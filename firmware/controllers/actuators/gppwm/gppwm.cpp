
#include "pch.h"

#include "gppwm_channel.h"

static GppwmChannel channels[GPPWM_CHANNELS];
static SimplePwm pwms[GPPWM_CHANNELS];

using gppwm_Map3D_t = Map3D<GPPWM_RPM_COUNT, GPPWM_LOAD_COUNT, uint8_t, int16_t, int16_t>;

static gppwm_Map3D_t table1;
static gppwm_Map3D_t table2;
static gppwm_Map3D_t table3;
static gppwm_Map3D_t table4;

static gppwm_Map3D_t* const tables[] = {
		&table1,
		&table2,
		&table3,
		&table4,
};

static const char* channelNames[GPPWM_CHANNELS] = {
		"GPPWM#1",
		"GPPWM#2",
		"GPPWM#3",
		"GPPWM#4",
};

// The pin itself is an EnginePins RegisteredOutputPin, claimed and moved by every burn

static bool isChannelWanted(size_t i) {
	return isBrainPinValid(engineConfiguration->gppwm[i].pin);
}

// A frequency of 0 means on-off mode
static bool isPwmWanted(size_t i) {
	return isChannelWanted(i) && engineConfiguration->gppwm[i].pwmFrequency >= 1;
}

void stopGpPwm() {
	for (size_t i = 0; i < efi::size(channels); i++) {
		// Stop updating first: updateGppwm() runs on a higher priority thread, and could otherwise catch the
		// channel half reconfigured. The output holds its state until startGpPwm() attaches it again.
		channels[i].detach();

		if (!isPwmWanted(i)) {
			pwms[i].stop();
		}
	}
}

void startGpPwm(bool /*isStartup*/) {
	for (size_t i = 0; i < efi::size(channels); i++) {
		auto& cfg = engineConfiguration->gppwm[i];
		auto& pin = enginePins.gppwmPins[i];

		if (!isChannelWanted(i)) {
			// At startup there may be a channel attached by an earlier start, which a burn's stopGpPwm() would have
			// detached
			channels[i].detach();
			continue;
		}

		pwms[i].startIfWanted(isPwmWanted(i), channelNames[i], &pin, cfg.pwmFrequency, 0);

		// Set up this channel's lookup table
		tables[i]->init(cfg.table, cfg.loadBins, cfg.rpmBins);

		// Finally configure the channel
		channels[i].init(pwms[i].isRunning(), &pwms[i], &pin, tables[i], &cfg);
	}
}

void updateGppwm() {
	// There are only 8 debug float fields, this will overflow if more channels
	static_assert(efi::size(channels) <= 8);

	for (size_t i = 0; i < efi::size(channels); i++) {
		if (!channels[i].isAttached() && isChannelWanted(i)) {
			// In the middle of a burn (see stopGpPwm()): the output holds its state, so keep reporting that
			continue;
		}

		auto result = channels[i].update();

		engine->outputChannels.gppwmOutput[i] = result.Result;
		engine->outputChannels.gppwmXAxis[i] = result.X;
		engine->outputChannels.gppwmYAxis[i] = result.Y;
	}
}
