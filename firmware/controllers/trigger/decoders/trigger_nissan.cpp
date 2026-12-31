/**
 * @file	trigger_nissan.cpp
 *
 * https://rusefi.com/forum/viewtopic.php?f=3&t=1194&start=150#p27784
 *
 * @date Sep 19, 2015
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

#include "trigger_nissan.h"

/**
 * 8,2,2,2 Nissan pattern
 */
void initializeNissanSR20VE_4(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::Both);

	s->tdcPosition = 630;

	s->setTriggerSynchronizationGap2(9.67 * 0.75, 16);

	// One wide tooth and three narrow ones
	s->addTooth(90, 8);
	s->addTooth(180, 2);
	s->addTooth(270, 2);
	s->addTooth(360, 2);
}

void initializeNissanVQvvt(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::RiseOnly);

	for (int fall : {120, 180, 200, 240, 260, 360}) {
		s->addTooth(fall, 10);
	}

	s->setTriggerSynchronizationGap2(4, 6);
	s->setSecondTriggerSynchronizationGap2(0.35f, 0.7f);
}

void initializeNissanVQ35crank(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_THREE_TIMES_CRANK_SENSOR, SyncEdge::RiseOnly);

	s->tdcPosition = 675;

	// 6 cylinder = 36 tooth wheel, missing 2 teeth in 3 spots
	s->addToothedWheel(36, {0, 1});
	s->setTriggerSynchronizationGap3(/*gapIndex*/ 0, 0.2, 0.5);
	s->setTriggerSynchronizationGap3(/*gapIndex*/ 1, 2, 4);
	s->setTriggerSynchronizationGap3(/*gapIndex*/ 2, 0.6, 1.4);
}

void initializeNissanMR18crank(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_SYMMETRICAL_CRANK_SENSOR, SyncEdge::RiseOnly);

	s->tdcPosition = 80;

	// 4 cylinder = 36 tooth wheel, missing 2 teeth in 2 spots
	s->addToothedWheel(36, {0, 1});
	s->setTriggerSynchronizationGap(0.33);
}

void initializeNissanQR25crank(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_SYMMETRICAL_CRANK_SENSOR, SyncEdge::RiseOnly);
	s->setTriggerSynchronizationGap(0.33);
	s->setSecondTriggerSynchronizationGap(3);

	s->tdcPosition = 585;

	// 36 tooth wheel, missing 2 teeth in 2 spots
	s->addToothedWheel(36, {0, 1});
}

// yes, this is CAM shaft shape NOT crank shaft shape!
// we will add crank shape once Pavel makes progress
void initializeNissanVQ30cam(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::RiseOnly);

	s->tdcPosition = 120;

	// Teeth within a group are 9 degrees apart
	constexpr int teeth[] = {
			52,	 61,  70,				  // 3
			115, 124, 133, 142, 151, 160, // 6
			176,						  // 1
			233, 242, 251, 260,			  // 4
			291, 300, 309, 318, 327,	  // 5
			351, 360,					  // 2
	};
	for (int fall : teeth) {
		s->addTooth(fall, 4);
	}

	s->setTriggerSynchronizationGap3(
			/*gapIndex*/ 0, 5.78 * TRIGGER_GAP_DEVIATION_LOW, 5.78 * TRIGGER_GAP_DEVIATION_HIGH);
	s->setTriggerSynchronizationGap3(
			/*gapIndex*/ 1, 0.38 * TRIGGER_GAP_DEVIATION_LOW, 0.38 * TRIGGER_GAP_DEVIATION_HIGH);
	s->setTriggerSynchronizationGap3(
			/*gapIndex*/ 2, 2.67 * TRIGGER_GAP_DEVIATION_LOW, 2.67 * TRIGGER_GAP_DEVIATION_HIGH);
}

void initializeNissanMRvvt(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::RiseOnly);
	s->tdcPosition = 0;

	int x = 73;

	// All "groups" start every 90 degrees of cam rotation
	// The groups have 1, 3, 4, 2 teeth each (which is the firing order?)

	// Teeth within a group are spaced 17 cam degrees apart
	int toothSpacing = 17;
	int toothWidth = 4;

	// "1"
	s->addTooth(x + 0, toothWidth); // <-- sync point here

	// "3"
	s->addTooth(x + 90 + 0 * toothSpacing, toothWidth);
	s->addTooth(x + 90 + 1 * toothSpacing, toothWidth);
	s->addTooth(x + 90 + 2 * toothSpacing, toothWidth);

	// "4"
	s->addTooth(x + 180 + 0 * toothSpacing, toothWidth);
	s->addTooth(x + 180 + 1 * toothSpacing, toothWidth);
	s->addTooth(x + 180 + 2 * toothSpacing, toothWidth);
	s->addTooth(x + 180 + 3 * toothSpacing, toothWidth);

	// "2"
	s->addTooth(x + 270 + 0 * toothSpacing, toothWidth);
	s->addTooth(x + 270 + 1 * toothSpacing, toothWidth);

	// nominal gap 4.31
	s->setTriggerSynchronizationGap2(3.8, 5);

	// nominal gap 0.44
	s->setSecondTriggerSynchronizationGap2(0.3, 0.55);
}
