/*
 * @file trigger_vw.cpp
 *
 * @date Aug 25, 2018
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"
#include "trigger_vw.h"

void setSkodaFavorit(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CRANK_SENSOR, SyncEdge::Rise);

	s->addTooth(177, 131);
	s->addTooth(183, 3);
	s->addTooth(360, 134);

	s->tdcPosition = 180 - 46;
	s->setTriggerSynchronizationGap(3.91);
}

void setVwConfiguration(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CRANK_SENSOR, SyncEdge::RiseOnly);

	// 60-2, where the last tooth is wider than the rest
	s->addToothedWheel(60, {57, 58, 59});
	s->addTooth(360, 9);

	s->setTriggerSynchronizationGap2(1.6, 4);
	s->setSecondTriggerSynchronizationGap(1); // this gap is not required to synch on perfect signal but is needed to
											  // handle to reject cranking transition noise
	s->setThirdTriggerSynchronizationGap(1);
}
