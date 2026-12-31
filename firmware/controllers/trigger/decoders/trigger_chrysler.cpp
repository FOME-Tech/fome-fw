/**
 * @file	trigger_chrysler.cpp
 *
 * @date Mar 24, 2014
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

#include "trigger_chrysler.h"
#include "trigger_universal.h"

void initDodgeRam(TriggerWaveform* s) {

	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::Rise);

	s->isSynchronizationNeeded = false;

	addSkippedToothTriggerEvents(TriggerWheel::T_SECONDARY, s, 8, 0, 0.06, -25, 360, 0, 720);

	s->addEvent720(360, true, TriggerWheel::T_PRIMARY);

	addSkippedToothTriggerEvents(TriggerWheel::T_SECONDARY, s, 8, 0, 0.06, 360 - 25, 360, 0, 720);

	s->addEvent720(720, false, TriggerWheel::T_PRIMARY);
}

void configureNeon2003TriggerWaveformCam(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::Rise);

	s->tdcPosition = 496;

	/**
	 * ratio sequence is:
gap=2.17/1.46
gap=0.33/2.17
gap=1.06/0.33
gap=2.73/1.06
gap=0.47/2.73
gap=0.71/0.47
gap=1.43/0.71
	 *
	 */

	// these values only work well for 'useFronOnly' mode!!!
	s->setTriggerSynchronizationGap2(0.75, 1.5);
	s->setTriggerSynchronizationGap3(1, 0.65, 1.25);

	s->addEvent720(144, true, TriggerWheel::T_PRIMARY);
	s->addEvent720(180, false, TriggerWheel::T_PRIMARY);

	s->addEvent720(216, true, TriggerWheel::T_PRIMARY);
	s->addEvent720(252, false, TriggerWheel::T_PRIMARY);

	s->addEvent720(288, true, TriggerWheel::T_PRIMARY);
	s->addEvent720(324, false, TriggerWheel::T_PRIMARY);

	s->addEvent720(360, true, TriggerWheel::T_PRIMARY);	 // width = 144
	s->addEvent720(504, false, TriggerWheel::T_PRIMARY); // width = 36
	s->addEvent720(540, true, TriggerWheel::T_PRIMARY);
	s->addEvent720(576, false, TriggerWheel::T_PRIMARY);
	s->addEvent720(612, true, TriggerWheel::T_PRIMARY);
	s->addEvent720(648, false, TriggerWheel::T_PRIMARY);
	s->addEvent720(684, true, TriggerWheel::T_PRIMARY);
	s->addEvent720(720, false, TriggerWheel::T_PRIMARY);
}

void configureDodgeStratusTriggerWaveform(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::RiseOnly);
	s->tdcPosition = 150;

	s->setTriggerSynchronizationGap2(CHRYSLER_NGC6_GAP - 0.25, CHRYSLER_NGC6_GAP + 0.4);

	// Groups of 2, 3, 2, 1, 3 and 1 teeth, starting every 60 degrees
	for (int fall : {60, 70, 120, 130, 140, 180, 190, 240, 300, 310, 320, 360}) {
		s->addTooth(fall, 3.5);
	}
}

void configureNeon1995TriggerWaveformOnlyCrank(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CRANK_SENSOR, SyncEdge::Rise);

	// Nominal gap 3.25
	s->setTriggerSynchronizationGap3(0, 1.6, 4.5);

	// Nominal gap 1.0
	s->setTriggerSynchronizationGap3(1, 0.5, 1.5);
	s->setTriggerSynchronizationGap3(2, 0.5, 1.5);

	// Nominal gap 0.168
	s->setTriggerSynchronizationGap3(3, 0.1, 0.3);

	s->tdcPosition = 279;

	// voodoo magic - we always need 720 at the end
	int base = 59;

	s->addEvent360(base + 0, true, TriggerWheel::T_PRIMARY);
	s->addEvent360(base + 60, false, TriggerWheel::T_PRIMARY);
	s->addEvent360(base + 75, true, TriggerWheel::T_PRIMARY);
	s->addEvent360(base + 82, false, TriggerWheel::T_PRIMARY);
	s->addEvent360(base + 96, true, TriggerWheel::T_PRIMARY);
	s->addEvent360(base + 102, false, TriggerWheel::T_PRIMARY);
	s->addEvent360(base + 116, true, TriggerWheel::T_PRIMARY);
	s->addEvent360(base + 122, false, TriggerWheel::T_PRIMARY);

	s->addEvent360(base + 235, true, TriggerWheel::T_PRIMARY);
	s->addEvent360(base + 242, false, TriggerWheel::T_PRIMARY);
	s->addEvent360(base + 255, true, TriggerWheel::T_PRIMARY);
	s->addEvent360(base + 261, false, TriggerWheel::T_PRIMARY);
	s->addEvent360(base + 275, true, TriggerWheel::T_PRIMARY);
	s->addEvent360(base + 281, false, TriggerWheel::T_PRIMARY);
	s->addEvent360(base + 295, true, TriggerWheel::T_PRIMARY);
	s->addEvent360(base + 301, false, TriggerWheel::T_PRIMARY);
}

void initJeep18_2_2_2(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::RiseOnly);
	s->isSynchronizationNeeded = false;
	s->tdcPosition = 581;

	float off = 212;

	s->addEvent720(534 - 720 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(536 - 720 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(554 - 720 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(556 - 720 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(574 - 720 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(576 - 720 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(594 - 720 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(596 - 720 + off, false, TriggerWheel::T_SECONDARY);

	s->addEvent720(654 - 720 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(656 - 720 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(674 - 720 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(676 - 720 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(694 - 720 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(696 - 720 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(714 - 720 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(716 - 720 + off, false, TriggerWheel::T_SECONDARY);

	s->addEvent720(54 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(56 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(74 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(76 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(94 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(96 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(114 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(116 + off, false, TriggerWheel::T_SECONDARY);

	s->addEvent720(148 + off, true, TriggerWheel::T_PRIMARY); // 360

	s->addEvent720(174 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(176 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(194 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(196 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(214 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(216 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(234 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(236 + off, false, TriggerWheel::T_SECONDARY);

	s->addEvent720(294 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(296 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(314 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(316 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(334 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(336 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(354 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(356 + off, false, TriggerWheel::T_SECONDARY);

	s->addEvent720(414 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(416 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(434 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(436 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(454 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(456 + off, false, TriggerWheel::T_SECONDARY);
	s->addEvent720(474 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(476 + off, false, TriggerWheel::T_SECONDARY);

	s->addEvent720(508 + off, false, TriggerWheel::T_PRIMARY); // 720
}

static void add4cylblock(int off, TriggerWaveform* s) {
	s->addEvent720(114 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(114 + off + 2, false, TriggerWheel::T_SECONDARY);

	s->addEvent720(134 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(134 + off + 2, false, TriggerWheel::T_SECONDARY);

	s->addEvent720(154 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(154 + off + 2, false, TriggerWheel::T_SECONDARY);

	s->addEvent720(174 + off, true, TriggerWheel::T_SECONDARY);
	s->addEvent720(174 + off + 2, false, TriggerWheel::T_SECONDARY);
}

// trigger_type_e::TT_JEEP_4_CYL
void initJeep_XJ_4cyl_2500(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::RiseOnly);
	s->isSynchronizationNeeded = false;
	s->tdcPosition = 720 - 236;

	float offset = 124;

	add4cylblock(offset - 180, s);
	add4cylblock(offset, s);

	s->addEvent720(236 + offset, true, TriggerWheel::T_PRIMARY); // 360

	add4cylblock(offset + 180, s);
	add4cylblock(offset + 360, s);

	s->addEvent720(596 + offset, false, TriggerWheel::T_PRIMARY); // 720
}

void configureChryslerNGC_36_2_2(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_CAM_SENSOR, SyncEdge::RiseOnly);

	float wide = 30 * 2;
	float narrow = 10 * 2;

	s->setTriggerSynchronizationGap(3.5);
	for (int i = 1; i < 15; i++) {
		s->setTriggerSynchronizationGap3(/*gapIndex*/ i, TRIGGER_GAP_DEVIATION_LOW, TRIGGER_GAP_DEVIATION_HIGH);
	}
	s->setTriggerSynchronizationGap3(
			/*gapIndex*/ 15, 0.4 * TRIGGER_GAP_DEVIATION_LOW, 0.4 * TRIGGER_GAP_DEVIATION_HIGH);

	float base = 0;

	for (int i = 0; i < 14; i++) {
		s->addEventAngle(base + narrow / 2, true, TriggerWheel::T_PRIMARY);
		s->addEventAngle(base + narrow, false, TriggerWheel::T_PRIMARY);
		base += narrow;
	}

	s->addEventAngle(base + narrow / 2, true, TriggerWheel::T_PRIMARY);
	base += narrow / 2;
	s->addEventAngle(base + wide, false, TriggerWheel::T_PRIMARY);
	base += wide;

	for (int i = 0; i < 16; i++) {
		s->addEventAngle(base + narrow / 2, true, TriggerWheel::T_PRIMARY);
		s->addEventAngle(base + narrow, false, TriggerWheel::T_PRIMARY);
		base += narrow;
	}

	// one small tooth at the end of the engine cycle
	s->addEventAngle(s->getCycleDuration() - narrow / 2, true, TriggerWheel::T_PRIMARY);
	s->addEventAngle(s->getCycleDuration(), false, TriggerWheel::T_PRIMARY);
}

/**
 * Dodge Viper V10 crank wheel: 90 degree bank angle, one tooth at every cylinder TDC.
 * Looking at rising edges only: two teeth 18 degrees apart, pattern repeats 5 times per crank
 * revolution (every 72 degrees). Cam signal resolves which of the 5 repeats we are in.
 */
void initializeViperV10Crank(TriggerWaveform* s) {
	s->initialize(FOUR_STROKE_FIVE_TIMES_CRANK_SENSOR, SyncEdge::RiseOnly);

	// Cylinder #1 TDC offset within the 720 degree engine cycle — adjust per install.
	s->tdcPosition = 0;

	// Two teeth per 72 degree cycle give alternating 18/54 degree gaps.
	// Sync tooth (end of cycle) arrives after the 54 degree gap: ratio 54/18 = 3.
	s->setTriggerSynchronizationGap(3);
	// Previous tooth (mid cycle) arrives after the 18 degree gap: ratio 18/54 = 0.333.
	s->setSecondTriggerSynchronizationGap(1.0f / 3);

	constexpr float toothWidth = 4;

	s->addEventAngle(18 - toothWidth, false, TriggerWheel::T_PRIMARY);
	s->addEventAngle(18, true, TriggerWheel::T_PRIMARY);
	s->addEventAngle(72 - toothWidth, false, TriggerWheel::T_PRIMARY);
	s->addEventAngle(72, true, TriggerWheel::T_PRIMARY);
}
