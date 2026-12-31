/*
 * trigger_misc.cpp
 *
 *  Created on: Oct 30, 2018
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

#include "trigger_misc.h"

// trigger_type_e::TT_FIAT_IAW_P8
void configureFiatIAQ_P8(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::Rise);

	s->tdcPosition = 60;

	s->addTooth(90, 60);
	s->addTooth(360, 240);

	s->setTriggerSynchronizationGap(3);
}

/**
 * based on https://fordsix.com/threads/understanding-standard-and-signature-pip-thick-film-ignition.81515/
 * based on https://www.w8ji.com/distributor_stabbing.htm
 */
void configureFordPip(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::Rise);

	s->tdcPosition = 662.5;

	s->setTriggerSynchronizationGap(0.66);
	s->setSecondTriggerSynchronizationGap(1.25);

	// Sensor is mounted on the distributor, which turns at cam speed. One tooth per cylinder, and the one for
	// cylinder #1 is narrow.
	s->addTooth(45, 11.25);
	s->addToothedWheel(8, {0});
}

void configureFordST170(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::RiseOnly);

	for (int fall : {45, 90, 180, 270, 360}) {
		s->addTooth(fall, 5);
	}
}

void configureDaihatsu4(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::RiseOnly);

	s->setTriggerSynchronizationGap(0.125);

	for (int fall : {15, 120, 240, 360}) {
		s->addTooth(fall, 5);
	}
}

void configureBarra3plus1cam(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::RiseOnly);

	// This wheel has four teeth
	// two short gaps, and two long gaps
	// short = 60 deg
	// long = 120 deg

	for (int fall : {60, 120, 240, 360}) {
		s->addTooth(fall, 5);
	}

	// sync tooth is the zero tooth, the first short gap after two long gaps
	s->setTriggerSynchronizationGap3(0, 1.6f, 2.4f);
	// previous gap should be 1.0
	s->setTriggerSynchronizationGap3(1, 0.8f, 1.2f);
}

void configureBenelli(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CRANK_SENSOR, SyncEdge::RiseOnly);

	// 24 slots with two missing, and the first tooth after them is wide
	s->addTooth(45, 22.5);
	s->addToothedWheel(24, {0, 1, 2});
}
