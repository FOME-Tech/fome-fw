/*
 * test_pwm_generator.cpp
 *
 *  @date Dec 8, 2018
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

#define LOW_VALUE 0
#define HIGH_VALUE 1
static int expectedTimeOfNextEvent;

static void assertNextEvent(const char* msg, int expectedPinState, TestExecutor* executor, OutputPin& pin) {
	printf("PWM_test: Asserting event [%s]\r\n", msg);
	// only one action expected in queue
	ASSERT_EQ(1, executor->size()) << "PWM_test: schedulingQueue size";

	// move time to next event timestamp
	setTimeNowUs(expectedTimeOfNextEvent);

	// execute pending actions and assert that only one action was executed
	ASSERT_EQ(1, executor->executeAll(getTimeNowUs())) << msg << " executed";
	ASSERT_EQ(expectedPinState, pin.m_currentLogicValue) << msg << " pin state";

	// assert that we have one new action in queue
	ASSERT_EQ(1, executor->size()) << "PWM_test: queue.size";
}

TEST(PWM, test100dutyCycle) {
	printf("*************************************** test100dutyCycle\r\n");

	expectedTimeOfNextEvent = 0;
	setTimeNowUs(0);

	OutputPin pin;
	SimplePwm pwm("test PWM1");
	TestExecutor executor;

	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engine->scheduler.setMockExecutor(&executor);

	startSimplePwm(&pwm, "unit_test", &pin, 1000 /* frequency */, 1.0 /* duty cycle */);

	expectedTimeOfNextEvent += 1000;
	EXPECT_EQ(expectedTimeOfNextEvent, executor.getForUnitTest(0)->momentX);

	assertNextEvent("exec@100", HIGH_VALUE, &executor, pin);

	expectedTimeOfNextEvent += 1000;
	assertNextEvent("exec2@100", HIGH_VALUE, &executor, pin);

	expectedTimeOfNextEvent += 1000;
	assertNextEvent("exec3@100", HIGH_VALUE, &executor, pin);
}

TEST(PWM, testSwitchToNanPeriod) {
	expectedTimeOfNextEvent = 0;
	setTimeNowUs(0);

	OutputPin pin;
	SimplePwm pwm("test PWM1");
	TestExecutor executor;

	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engine->scheduler.setMockExecutor(&executor);

	startSimplePwm(&pwm, "unit_test", &pin, 1000 /* frequency */, 0.60 /* duty cycle */);

	expectedTimeOfNextEvent += 600;
	EXPECT_EQ(expectedTimeOfNextEvent, executor.getForUnitTest(0)->momentX);

	assertNextEvent("exec@70", LOW_VALUE, &executor, pin);
	ASSERT_EQ(600, getTimeNowUs()) << "time1";

	expectedTimeOfNextEvent += 400;
	assertNextEvent("exec2@70", HIGH_VALUE, &executor, pin);

	pwm.setFrequency(NAN);

	expectedTimeOfNextEvent += 600;
	EXPECT_EQ(expectedTimeOfNextEvent, executor.getForUnitTest(0)->momentX);
	assertNextEvent("exec2@NAN", LOW_VALUE, &executor, pin);

	expectedTimeOfNextEvent += MS2US(NAN_FREQUENCY_SLEEP_PERIOD_MS);
	EXPECT_EQ(expectedTimeOfNextEvent, executor.getForUnitTest(0)->momentX);
	assertNextEvent("exec3@NAN", LOW_VALUE, &executor, pin);
}

TEST(PWM, testPwmGenerator) {
	expectedTimeOfNextEvent = 0;
	setTimeNowUs(0);

	OutputPin pin;
	SimplePwm pwm("test PWM3");
	TestExecutor executor;

	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engine->scheduler.setMockExecutor(&executor);

	startSimplePwm(&pwm, "unit_test", &pin, 1000 /* frequency */, 0.80 /* duty cycle */);

	expectedTimeOfNextEvent += 800;
	EXPECT_EQ(expectedTimeOfNextEvent, executor.getForUnitTest(0)->momentX);

	assertNextEvent("exec@0", LOW_VALUE, &executor, pin);
	ASSERT_EQ(800, getTimeNowUs()) << "time1";

	expectedTimeOfNextEvent += 200;
	EXPECT_EQ(expectedTimeOfNextEvent, executor.getForUnitTest(0)->momentX);

	// above we had vanilla duty cycle, now let's handle a special case
	pwm.setSimplePwmDutyCycle(0);
	EXPECT_EQ(expectedTimeOfNextEvent, executor.getForUnitTest(0)->momentX);

	assertNextEvent("exec@1", LOW_VALUE, &executor, pin);
	ASSERT_EQ(1000, getTimeNowUs()) << "time2";

	expectedTimeOfNextEvent += 1000;
	EXPECT_EQ(expectedTimeOfNextEvent, executor.getForUnitTest(0)->momentX);

	assertNextEvent("exec@2", LOW_VALUE /* pin value */, &executor, pin);
	ASSERT_EQ(2000, getTimeNowUs()) << "time3";
	expectedTimeOfNextEvent += 1000;
	EXPECT_EQ(expectedTimeOfNextEvent, executor.getForUnitTest(0)->momentX);

	assertNextEvent("exec@3", LOW_VALUE /* pin value */, &executor, pin);
	ASSERT_EQ(3000, getTimeNowUs()) << "time4";
	expectedTimeOfNextEvent += 1000;
	EXPECT_EQ(expectedTimeOfNextEvent, executor.getForUnitTest(0)->momentX);

	assertNextEvent("exec@4", LOW_VALUE /* pin value */, &executor, pin);
	expectedTimeOfNextEvent += 1000;
	EXPECT_EQ(expectedTimeOfNextEvent, executor.getForUnitTest(0)->momentX);

	assertNextEvent("exec@5", LOW_VALUE /* pin value */, &executor, pin);
	expectedTimeOfNextEvent += 1000;
	ASSERT_EQ(5000, getTimeNowUs()) << "time4";
	EXPECT_EQ(expectedTimeOfNextEvent, executor.getForUnitTest(0)->momentX);

	assertNextEvent("exec@6", LOW_VALUE /* pin value */, &executor, pin);
}

// A PWM that's stopped and started again, as a burn does to an output it moves or switches off, must be able to do
// that any number of times. The stopping callback used to leave the nesting counter up by one, so the 25th stop was
// a "PWM nesting issue" fatal.
TEST(PWM, stopAndRestartManyTimes) {
	setTimeNowUs(0);

	OutputPin pin;
	SimplePwm pwm("test PWM1");
	TestExecutor executor;

	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engine->scheduler.setMockExecutor(&executor);

	for (int i = 0; i < 50; i++) {
		startSimplePwm(&pwm, "unit_test", &pin, 1000 /* frequency */, 0.5 /* duty cycle */);
		ASSERT_EQ(1, executor.size()) << "started, cycle " << i;

		// one edge while running
		setTimeNowUs(executor.getForUnitTest(0)->momentX);
		ASSERT_EQ(1, executor.executeAll(getTimeNowUs())) << "running, cycle " << i;
		ASSERT_EQ(1, executor.size()) << "rescheduled, cycle " << i;

		// the next edge sees the stop and doesn't reschedule
		pwm.stop();
		setTimeNowUs(executor.getForUnitTest(0)->momentX);
		ASSERT_EQ(1, executor.executeAll(getTimeNowUs())) << "stopping, cycle " << i;
		ASSERT_EQ(0, executor.size()) << "stopped, cycle " << i;

		EXPECT_EQ(0, pwm.dbgNestingLevel) << "after stopping, cycle " << i;
	}
}

TEST(PWM, startNamesThePwm) {
	OutputPin pin;
	// Constructed without a name, as most PWMs are
	SimplePwm pwm;
	TestExecutor executor;

	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engine->scheduler.setMockExecutor(&executor);

	startSimplePwm(&pwm, "Tachometer", &pin, 1000 /* frequency */, 0.5 /* duty cycle */);

	// Warnings about this PWM name the output it drives, not "[noname]"
	EXPECT_STREQ("Tachometer", pwm.m_name);
}
