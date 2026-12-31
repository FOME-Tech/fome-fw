/*
 * test_pwm_generator.cpp
 *
 * What a software PWM's output pin really does: these check the waveform, not how it's scheduled.
 *
 *  @date Dec 8, 2018
 * @author Andrey Belomutskiy, (c) 2012-2020
 */

#include "pch.h"

#include "event_queue.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <random>
#include <utility>

namespace {

// Runs events from a real EventQueue, like SingleTimerExecutor does. Also stands in for things that only
// happen on an ECU: interrupts that run late, and a CPU that stops for a while (writing flash, for example).
class PwmScheduler : public Scheduler {
public:
	~PwmScheduler() {
		m_queue.clear();
	}

	bool schedule(const char* msg, scheduling_s* scheduling, efitick_t time, action_s action) override {
		// The same limit, and the same fatal error, as SingleTimerExecutor
		if (time - getTimeNowNt() >= US2NT(10 * US_PER_SECOND_LL)) {
			firmwareError(ObdCode::CUSTOM_ERR_TASK_TIMER_OVERFLOW, "schedule() too far: %s", msg);
			return false;
		}

		return m_queue.insertTask(scheduling, time, action) != EventQueue::InsertResult::Failed;
	}

	void cancel(scheduling_s* scheduling) override {
		m_queue.remove(scheduling);
	}

	void runUntil(int64_t endUs) {
		int runAtThisTime = 0;
		ASSERT_LT(endUs, std::numeric_limits<int>::max()) << "too long for the mock clock";

		while (auto next = m_queue.getHead()) {
			// Never early: round up to the clock's resolution
			int64_t dueUs = (next->momentX + US_TO_NT_MULTIPLIER - 1) / US_TO_NT_MULTIPLIER;
			if (dueUs > endUs) {
				break;
			}

			int64_t now = getTimeNowUs();
			int64_t runAt = std::max(now, dueUs + latencyUs);
			runAtThisTime = runAt == now ? runAtThisTime + 1 : 0;
			ASSERT_LT(runAtThisTime, 1000) << "endless events at " << now;

			setTimeNowUs(runAt);
			m_queue.executeOne(getTimeNowNt());
			eventCount++;
		}

		if (getTimeNowUs() < endUs) {
			setTimeNowUs(endUs);
		}
	}

	int pending() const {
		return m_queue.size();
	}

	// How late every event runs
	int latencyUs = 0;
	int eventCount = 0;

private:
	EventQueue m_queue;
};

// Runs an event that's already due from inside schedule(), like the simulator's SleepExecutor
class ImmediateScheduler : public PwmScheduler {
public:
	bool schedule(const char* msg, scheduling_s* scheduling, efitick_t time, action_s action) override {
		if (time <= getTimeNowNt()) {
			action.execute();
			return true;
		}

		return PwmScheduler::schedule(msg, scheduling, time, action);
	}
};

struct Edge {
	int64_t timeUs;
	bool state;
};

constexpr int64_t startTimeUs = 1'000'000;

double periodUs(double frequency) {
	return 1e6 / frequency;
}

// How far off an edge may be: clock resolution, or 0.01% of the period if that's more
double toleranceUs(double frequency) {
	return std::max(2.0, periodUs(frequency) * 1e-4);
}

template <typename TScheduler>
class PwmTestBase : public ::testing::Test {
protected:
	PwmTestBase() {
		setTimeNowUs(startTimeUs);
		engine->scheduler.setMockExecutor(&scheduler);

		unitTestOutputPinObserver = [this](OutputPin& p, bool state) {
			if (auto interrupt = std::exchange(m_interruptOnWrite, nullptr)) {
				interrupt();
			}

			if (p.getLogicValue() != state) {
				m_edges[&p].push_back({getTimeNowUs(), state});
			}
		};
	}

	~PwmTestBase() {
		unitTestOutputPinObserver = nullptr;
		engine->scheduler.setMockExecutor(nullptr);
	}

	void start(float frequency, float duty) {
		startSimplePwm(&pwm, "unit_test", &pin, frequency, duty);
	}

	void run(int64_t us) {
		scheduler.runUntil(getTimeNowUs() + us);
	}

	// Time passes, but no events run
	void stall(int64_t us) {
		setTimeNowUs(getTimeNowUs() + us);
	}

	const std::vector<Edge>& edges() {
		return m_edges[&pin];
	}

	std::vector<Edge> edgesBetween(int64_t from, int64_t to) {
		return {firstEdgeFrom(from), firstEdgeFrom(to)};
	}

	bool levelAt(double timeUs) {
		auto next = firstEdgeFrom(std::floor(timeUs) + 1);
		return next != edges().begin() && std::prev(next)->state;
	}

	// Edges are recorded in time order
	std::vector<Edge>::const_iterator firstEdgeFrom(int64_t timeUs) {
		return std::lower_bound(
				edges().begin(), edges().end(), timeUs, [](const Edge& e, int64_t t) { return e.timeUs < t; });
	}

	// Check whole cycles that have already happened, the first of which began at the given time
	void checkCycles(double from, double frequency, double duty, int count) {
		double period = periodUs(frequency);
		double margin = 2 * toleranceUs(frequency);
		ASSERT_LE(from + count * period, getTimeNowUs() + margin) << "hasn't run for long enough";

		for (int i = 0; i < count; i++) {
			double begin = from + i * period;
			double fall = begin + duty * period;

			ASSERT_TRUE(levelAt(begin + margin)) << "start of cycle " << i << " at " << begin;
			ASSERT_TRUE(levelAt(fall - margin)) << "before the falling edge of cycle " << i << " at " << fall;
			ASSERT_FALSE(levelAt(fall + margin)) << "after the falling edge of cycle " << i << " at " << fall;
			ASSERT_FALSE(levelAt(begin + period - margin)) << "end of cycle " << i;
			ASSERT_LE(edgesBetween(begin + margin, begin + period - margin).size(), 1u) << "glitch in cycle " << i;
		}
	}

	// Run on, checking that the output is doing this and nothing else
	void checkSteady(double frequency, double duty, int cycles = 4) {
		int64_t from = getTimeNowUs();
		run(std::ceil(periodUs(frequency) * (cycles + 2)));

		if (duty < 0.01 || duty > 0.99) {
			ASSERT_EQ(edgesBetween(from + 1, getTimeNowUs() + 1).size(), 0u) << "edges on a flat output";
			ASSERT_EQ(pin.getLogicValue(), duty > 0.99);
			return;
		}

		for (auto e = firstEdgeFrom(from + 1); e != edges().end(); ++e) {
			if (e->state) {
				ASSERT_LE(e->timeUs - from, periodUs(frequency) + toleranceUs(frequency)) << "first pulse is late";
				checkCycles(e->timeUs, frequency, duty, cycles);
				return;
			}
		}

		FAIL() << "output is stuck at " << pin.getLogicValue() << ", should be " << frequency << " Hz, " << duty;
	}

	EngineTestHelper eth{engine_type_e::TEST_ENGINE};
	OutputPin pin;
	SimplePwm pwm{"unit_test"};
	std::map<const OutputPin*, std::vector<Edge>> m_edges;
	// Runs once, just before the next write to a pin: the timer interrupt arriving while a thread is part way through
	// a call
	std::function<void()> m_interruptOnWrite;
	// Last, so it lets go of the PWM's event before the PWM is destroyed
	TScheduler scheduler;
};

using Pwm = PwmTestBase<PwmScheduler>;
using PwmImmediate = PwmTestBase<ImmediateScheduler>;

} // namespace

// ---- Steady output ----

TEST_F(Pwm, SteadyWaveform) {
	for (float frequency : {1, 7, 30, 100, 333, 1000, 3000, 10000}) {
		for (float duty : {0.02f, 0.25f, 0.5f, 0.75f, 0.98f}) {
			if (std::min(duty, 1 - duty) * periodUs(frequency) < 5 * toleranceUs(frequency)) {
				// Too short for this test's clock
				continue;
			}

			SCOPED_TRACE(testing::Message() << frequency << " Hz, duty " << duty);

			start(frequency, duty);
			// It starts with a whole pulse, straight away
			int64_t from = getTimeNowUs();
			run(std::ceil(10 * periodUs(frequency)) + 5);
			ASSERT_NO_FATAL_FAILURE(checkCycles(from, frequency, duty, 10));

			pwm.stop();
			run(US_PER_SECOND);
			pin.setValue(0);
			m_edges.clear();
		}
	}
}

// Over a long time the frequency is right too: no error builds up from one cycle to the next
TEST_F(Pwm, LongRunDoesNotDrift) {
	for (float frequency : {3, 128, 300, 1000}) {
		SCOPED_TRACE(testing::Message() << frequency << " Hz");
		m_edges.clear();

		start(frequency, 0.3);
		int64_t from = getTimeNowUs();
		constexpr int cycles = 3000;
		run(cycles * periodUs(frequency) + 0.5 * periodUs(frequency));

		std::vector<int64_t> rises;
		for (const auto& e : edges()) {
			if (e.state) {
				rises.push_back(e.timeUs);
			}
		}

		ASSERT_EQ(rises.size(), cycles + 1u);
		double expected = cycles * periodUs(frequency);
		EXPECT_NEAR(rises.back() - from, expected, 2 + expected * 20e-6);

		pwm.stop();
		run(US_PER_SECOND);
		pin.setValue(0);
	}
}

// Interrupts always run a little late. That must shift the edges, not stretch the period or the pulse.
TEST_F(Pwm, LateInterruptsDoNotAccumulate) {
	start(1000, 0.4);
	scheduler.latencyUs = 7;
	run(500'500);

	std::vector<int64_t> rises;
	for (const auto& e : edges()) {
		if (e.state) {
			rises.push_back(e.timeUs);
		}
	}

	ASSERT_EQ(rises.size(), 501u);
	EXPECT_NEAR(rises.back() - rises[1], 499'000, 10);
	ASSERT_NO_FATAL_FAILURE(checkSteady(1000, 0.4, 20));
}

// Even when they're later than the pulse, or the gap between pulses, is long. The frequency is still right, and there
// is still a pulse and a gap in every cycle.
// The duty isn't, though: whichever of the two is shorter gets longer by however late the interrupts are.
TEST_F(Pwm, InterruptsLaterThanThePulse) {
	for (float duty : {0.02f, 0.98f}) {
		for (int latencyUs : {4, 12, 40}) {
			SCOPED_TRACE(testing::Message() << "duty " << duty << ", latency " << latencyUs);
			m_edges.clear();
			// 5 us pulse or gap
			start(4000, duty);
			scheduler.latencyUs = latencyUs;
			run(US_PER_SECOND);

			const auto& all = edges();
			EXPECT_NEAR(all.size(), 8000, 2);
			for (size_t i = 1; i < all.size(); i++) {
				ASSERT_GT(all[i].timeUs, all[i - 1].timeUs);
			}

			scheduler.latencyUs = 0;
			pwm.stop();
		}
	}
}

// Several at once share one queue without disturbing each other
TEST_F(Pwm, ManyPwmsAreIndependent) {
	constexpr int count = 6;
	constexpr float frequencies[count] = {1, 13, 100, 101, 250, 1000};
	OutputPin pins[count];
	SimplePwm pwms[count];

	for (int i = 0; i < count; i++) {
		startSimplePwm(&pwms[i], "many", &pins[i], frequencies[i], 0.1f + 0.15f * i);
	}

	run(5 * US_PER_SECOND);
	EXPECT_EQ(scheduler.pending(), count);

	for (int i = 0; i < count; i++) {
		SCOPED_TRACE(testing::Message() << frequencies[i] << " Hz");
		m_edges[&pin] = m_edges[&pins[i]];
		ASSERT_NO_FATAL_FAILURE(
				checkCycles(startTimeUs, frequencies[i], 0.1f + 0.15f * i, std::floor(5 * frequencies[i])));
	}

	for (auto& p : pwms) {
		p.stop();
	}
	run(2 * US_PER_SECOND);
	EXPECT_EQ(scheduler.pending(), 0);
}

TEST_F(Pwm, StartNamesThePwm) {
	// Constructed without a name, as most PWMs are
	SimplePwm unnamed;
	startSimplePwm(&unnamed, "Tachometer", &pin, 1000, 0.5);

	// Warnings about this PWM name the output it drives, not "[noname]"
	EXPECT_STREQ("Tachometer", unnamed.m_name);

	unnamed.stop();
	run(10'000);
}

// ---- Duty ----

// 0% and 100% are plain on/off outputs, without so much as a brief pulse
TEST_F(Pwm, FlatDutyHasNoEdges) {
	for (float duty : {0.0f, 1.0f}) {
		SCOPED_TRACE(duty);
		start(100, duty);
		EXPECT_EQ(pin.getLogicValue(), duty == 1);

		scheduler.eventCount = 0;
		ASSERT_NO_FATAL_FAILURE(checkSteady(100, duty, 100));
		// No more interrupts than an output that's switching
		EXPECT_LE(scheduler.eventCount, 205);
	}
}

// Within 1% of either end counts as flat. Just inside that there's still a pulse.
TEST_F(Pwm, NearlyFlatDuty) {
	start(100, 0.5);

	for (float duty : {0.009f, 0.011f, 0.989f, 0.991f}) {
		SCOPED_TRACE(duty);
		pwm.setSimplePwmDutyCycle(duty);
		run(20'000);
		ASSERT_NO_FATAL_FAILURE(checkSteady(100, duty));
	}
}

// Whenever in the cycle the duty changes, to and from anything: flat takes effect at once, anything else from the
// next cycle, which starts when it would have anyway
TEST_F(Pwm, DutyChangeAtAnyMoment) {
	constexpr float duties[] = {0, 0.1f, 0.5f, 0.9f, 1};
	constexpr int period = 10'000;

	for (float from : duties) {
		for (float to : duties) {
			// Straight after the rising edge, during most pulses, exactly on an edge, between pulses, just before the
			// end
			for (int offset : {0, 500, 3000, 5000, 7000, 9999}) {
				SCOPED_TRACE(testing::Message() << from << " -> " << to << " at " << offset);
				m_edges.clear();
				pin.setValue(0);
				m_edges.clear();

				start(100, from);
				int64_t begin = getTimeNowUs();
				run(3 * period + offset);

				int64_t changed = getTimeNowUs();
				pwm.setSimplePwmDutyCycle(to);
				run(begin + 8 * period + 5 - changed);

				if (to == 0 || to == 1) {
					ASSERT_EQ(edgesBetween(changed + 1, getTimeNowUs()).size(), 0u);
					ASSERT_EQ(pin.getLogicValue(), to == 1);
				} else {
					ASSERT_LE(edgesBetween(changed + 1, begin + 4 * period).size(), 1u) << "glitch in the cycle";
					ASSERT_NO_FATAL_FAILURE(checkCycles(begin + 4 * period, 100, to, 4));
				}

				pwm.stop();
				run(2 * period);
				ASSERT_EQ(scheduler.pending(), 0);
			}
		}
	}
}

// Controllers update the duty far more often than the PWM cycles, or far less
TEST_F(Pwm, ConstantDutyUpdatesDoNotDisturb) {
	start(100, 0.5);

	for (int i = 0; i < 1000; i++) {
		pwm.setSimplePwmDutyCycle(i % 2 ? 0.3f : 0.7f);
		pwm.setSimplePwmDutyCycle(0.4);
		run(97);
	}

	ASSERT_NO_FATAL_FAILURE(checkCycles(startTimeUs + 10'000, 100, 0.4, 8));
}

TEST_F(Pwm, InvalidDuty) {
	start(100, 0.5);
	run(1000);
	int warnings = eth.getWarningCounter();

	// Ignored
	pwm.setSimplePwmDutyCycle(NAN);
	EXPECT_EQ(eth.getWarningCounter(), ++warnings);
	ASSERT_NO_FATAL_FAILURE(checkSteady(100, 0.5));

	// Clamped
	for (float tooLow : {-0.1f, -INFINITY}) {
		pwm.setSimplePwmDutyCycle(tooLow);
		ASSERT_NO_FATAL_FAILURE(checkSteady(100, 0));
	}

	for (float tooHigh : {1.1f, INFINITY}) {
		pwm.setSimplePwmDutyCycle(tooHigh);
		ASSERT_NO_FATAL_FAILURE(checkSteady(100, 1));
	}

	EXPECT_GT(eth.getWarningCounter(), warnings);

	pwm.setSimplePwmDutyCycle(0.5);
	run(10'000);
	ASSERT_NO_FATAL_FAILURE(checkSteady(100, 0.5));
}

// Starting is stricter: a duty that's out of range is a critical error
TEST_F(Pwm, StartWithInvalidDutyIsFatal) {
	for (float duty : {-0.1f, 1.1f, NAN}) {
		EXPECT_THROW(start(100, duty), std::logic_error);
		EXPECT_EQ(scheduler.pending(), 0);
		EXPECT_FALSE(pin.getLogicValue());
	}
}

// ---- Frequency ----

// Whenever in the cycle the frequency changes, that cycle finishes as it was and the next is at the new one
TEST_F(Pwm, FrequencyChangeAtAnyMoment) {
	constexpr float frequencies[] = {1, 90, 100, 1000};

	for (float from : frequencies) {
		for (float to : frequencies) {
			for (float phase : {0.0f, 0.1f, 0.5f, 0.8f}) {
				SCOPED_TRACE(testing::Message() << from << " -> " << to << " Hz at " << phase);
				pin.setValue(0);
				m_edges.clear();

				start(from, 0.4);
				double begin = getTimeNowUs();
				run((3 + phase) * periodUs(from) + 1);
				pwm.setFrequency(to);

				double next = begin + 4 * periodUs(from);
				run(next + 5 * periodUs(to) + 5 - getTimeNowUs());
				ASSERT_NO_FATAL_FAILURE(checkCycles(begin, from, 0.4, 4));
				ASSERT_NO_FATAL_FAILURE(checkCycles(next, to, 0.4, 5));

				pwm.stop();
				run(US_PER_SECOND);
				ASSERT_EQ(scheduler.pending(), 0);
			}
		}
	}
}

// The tachometer and speedometer set a slightly different frequency every few ms, for ever
TEST_F(Pwm, ConstantFrequencyUpdates) {
	start(100, 0.5);
	scheduler.latencyUs = 5;

	for (int i = 0; i < 4000; i++) {
		pwm.setFrequency(100 + (i % 7) * 0.1f - 0.3f);
		run(5000);
	}

	// 20 seconds
	int rises = 0;
	for (const auto& e : edges()) {
		rises += e.state;
	}
	EXPECT_NEAR(rises, 2000, 5);
	EXPECT_EQ(scheduler.pending(), 1);
}

// A sweep over the whole range a tachometer sees never leaves the output stuck or squeezes out a pulse
TEST_F(Pwm, FrequencySweep) {
	start(1, 0.5);

	for (float frequency = 1; frequency < 500; frequency *= 1.02f) {
		pwm.setFrequency(frequency);
		run(5000);
	}

	const auto& all = edges();
	ASSERT_GT(all.size(), 100u);
	for (size_t i = 1; i < all.size(); i++) {
		ASSERT_NE(all[i].state, all[i - 1].state);
		ASSERT_GE(all[i].timeUs - all[i - 1].timeUs, 990) << "pulse shorter than half a period at 500 Hz";
	}

	run(20'000);
	ASSERT_LE(getTimeNowUs() - all.back().timeUs, 1100);
}

// ---- Pausing ----

// A frequency of NAN pauses: the output goes low by the end of the cycle and stays there until there's a frequency
TEST_F(Pwm, PauseAndResume) {
	for (float duty : {0.0f, 0.4f, 1.0f}) {
		for (float phase : {0.0f, 0.2f, 0.7f}) {
			for (float from : {2, 100, 1000}) {
				for (float to : {2, 100, 1000}) {
					for (int pausedUs : {1, 50'000, 700'000}) {
						SCOPED_TRACE(
								testing::Message() << "duty " << duty << ", phase " << phase << ", " << from << " -> "
												   << to << " Hz, paused " << pausedUs);
						pin.setValue(0);
						m_edges.clear();
						start(from, duty);
						run((2 + phase) * periodUs(from));

						pwm.setFrequency(NAN);
						run(periodUs(from) + 1);
						ASSERT_FALSE(pin.getLogicValue()) << "still on after pausing";
						int64_t paused = getTimeNowUs();
						run(pausedUs);
						ASSERT_EQ(edgesBetween(paused + 1, getTimeNowUs() + 1).size(), 0u) << "edges while paused";

						// Straight back to a whole cycle
						pwm.setFrequency(to);
						int64_t resumed = getTimeNowUs();
						ASSERT_EQ(pin.getLogicValue(), duty != 0);
						if (duty == 0.4f) {
							run(3 * periodUs(to) + 5);
							ASSERT_NO_FATAL_FAILURE(checkCycles(resumed, to, duty, 3));
						}
						ASSERT_NO_FATAL_FAILURE(checkSteady(to, duty));

						pwm.stop();
						run(US_PER_SECOND);
						ASSERT_EQ(scheduler.pending(), 0);
					}
				}
			}
		}
	}
}

// What the tachometer and speedometer do: started without a frequency, and given one later
TEST_F(Pwm, StartPaused) {
	start(NAN, 0.5);
	run(US_PER_SECOND);
	EXPECT_EQ(edges().size(), 0u);

	pwm.setFrequency(100);
	EXPECT_TRUE(pin.getLogicValue());
	ASSERT_NO_FATAL_FAILURE(checkSteady(100, 0.5));
}

// A speedometer near walking pace can go back and forth between its lowest frequency and none. That mustn't come out as
// anything faster.
TEST_F(Pwm, FlickeringPauseIsNotFaster) {
	start(1, 0.5);

	for (int i = 0; i < 4000; i++) {
		pwm.setFrequency(i % 2 ? 1 : NAN);
		run(5000);
	}

	// 20 seconds
	const auto& all = edges();
	EXPECT_LE(all.size(), 41u);
	EXPECT_GE(all.size(), 38u);
	for (size_t i = 1; i < all.size(); i++) {
		EXPECT_GE(all[i].timeUs - all[i - 1].timeUs, 499'000);
	}
}

// Paused, there's nothing to interrupt for
TEST_F(Pwm, PausedCostsNothing) {
	start(100, 0.5);
	pwm.setFrequency(NAN);
	run(10'000);
	EXPECT_EQ(scheduler.pending(), 0);
}

// A pause that's over before the end of the cycle never happened
TEST_F(Pwm, PauseShorterThanACycle) {
	start(100, 0.4);
	run(21'000);
	pwm.setFrequency(NAN);
	run(1000);
	pwm.setFrequency(100);
	run(38'005);

	ASSERT_NO_FATAL_FAILURE(checkCycles(startTimeUs, 100, 0.4, 6));
}

// The duty still follows while paused
TEST_F(Pwm, DutyChangeWhilePaused) {
	start(100, 0.4);
	pwm.setFrequency(NAN);
	run(200'000);

	pwm.setSimplePwmDutyCycle(0.7);
	run(200'000);
	EXPECT_FALSE(pin.getLogicValue());

	pwm.setSimplePwmDutyCycle(0);
	run(200'000);
	EXPECT_FALSE(pin.getLogicValue());

	pwm.setSimplePwmDutyCycle(0.2);
	pwm.setFrequency(100);
	ASSERT_NO_FATAL_FAILURE(checkSteady(100, 0.2));
}

// 100% normally turns the output on right away
TEST_F(Pwm, FullDutyWhilePausedStaysLow) {
	start(NAN, 0.5);
	run(50'000);

	for (int i = 0; i < 100; i++) {
		pwm.setSimplePwmDutyCycle(1);
		run(5000);
	}

	EXPECT_EQ(edges().size(), 0u);
}

// Too low, or not a frequency at all, so there's nothing to output
TEST_F(Pwm, ImpossibleFrequencyPauses) {
	for (float frequency : {0.0f, 0.99f, -10.0f, INFINITY, -INFINITY}) {
		SCOPED_TRACE(frequency);
		start(100, 0.5);
		run(12'000);

		ASSERT_NO_THROW({
			pwm.setFrequency(frequency);
			run(US_PER_SECOND);
		});
		EXPECT_FALSE(pin.getLogicValue());

		pwm.setFrequency(100);
		ASSERT_NO_FATAL_FAILURE(checkSteady(100, 0.5));
	}
}

// ---- The CPU stops for a while ----

// However long it stops for, and wherever in the cycle, the output is right again within a cycle or so
TEST_F(Pwm, RecoversFromStall) {
	for (float frequency : {2, 100, 1000, 5000}) {
		for (float duty : {0.0f, 0.1f, 0.5f, 0.9f, 1.0f}) {
			for (float phase : {0.05f, 0.3f, 0.95f}) {
				for (int stallUs : {50, 900, 5000, 9900, 10'100, 60'000, 3'000'000}) {
					SCOPED_TRACE(
							testing::Message()
							<< frequency << " Hz, duty " << duty << ", phase " << phase << ", stalled " << stallUs);
					pin.setValue(0);
					m_edges.clear();
					start(frequency, duty);
					run((5 + phase) * periodUs(frequency));

					stall(stallUs);
					scheduler.eventCount = 0;
					run(0);
					// It doesn't work through everything it missed
					ASSERT_LE(scheduler.eventCount, 10'000 / periodUs(frequency) * 2 + 4);

					run(2 * periodUs(frequency));
					ASSERT_NO_FATAL_FAILURE(checkSteady(frequency, duty));
					ASSERT_EQ(scheduler.pending(), 1);

					pwm.stop();
					run(US_PER_SECOND);
					ASSERT_EQ(scheduler.pending(), 0);
				}
			}
		}
	}
}

// A stall that ends in the same cycle only delays the edge it covered
TEST_F(Pwm, ShortStallKeepsTheCycle) {
	start(10, 0.5);
	run(230'000);
	stall(40'000);
	run(130'005);

	ASSERT_NO_FATAL_FAILURE(checkCycles(startTimeUs + 300'000, 10, 0.5, 1));
	EXPECT_EQ(edgesBetween(startTimeUs + 200'000, startTimeUs + 300'000).size(), 2u);
}

// Cycles that were missed are skipped, not played back all at once
TEST_F(Pwm, StallDoesNotBurst) {
	for (float duty : {0.1f, 0.5f, 0.9f}) {
		for (int offset : {0, 50, 200, 700, 950}) {
			for (int stallUs = 25; stallUs < 12'000; stallUs += 75) {
				SCOPED_TRACE(testing::Message() << "duty " << duty << ", offset " << offset << ", stalled " << stallUs);
				pin.setValue(0);
				m_edges.clear();
				start(1000, duty);
				run(5000 + offset);
				stall(stallUs);
				run(5000);

				// One late edge may leave one pulse and one gap shorter than they should be, but not missing
				const auto& all = edges();
				int shortened = 0;
				for (size_t i = 1; i < all.size(); i++) {
					float width = all[i].timeUs - all[i - 1].timeUs;
					ASSERT_GT(width, 0) << "at " << all[i].timeUs - startTimeUs;
					shortened += width < 1000 * (all[i - 1].state ? duty : 1 - duty) - 2;
				}
				ASSERT_LE(shortened, 2);

				pwm.stop();
			}
		}
	}
}

// ---- Stopping and starting ----

TEST_F(Pwm, StoppedMeansStopped) {
	for (float duty : {0.0f, 0.4f, 1.0f}) {
		for (float phase : {0.0f, 0.2f, 0.7f}) {
			SCOPED_TRACE(testing::Message() << "duty " << duty << ", phase " << phase);
			start(100, duty);
			run((3 + phase) * 10'000);

			pwm.stop();
			EXPECT_FALSE(pin.getLogicValue());
			size_t count = edges().size();
			// Nothing brings it back
			for (float d : {1.0f, 0.5f, 0.0f, 1.0f}) {
				pwm.setSimplePwmDutyCycle(d);
				pwm.setFrequency(500);
				pwm.stop();
				run(20'000);
			}

			EXPECT_EQ(edges().size(), count);
			EXPECT_EQ(scheduler.pending(), 0);
		}
	}
}

// Stopping while paused, and before ever starting
TEST_F(Pwm, StopWhenNotOutputting) {
	pwm.stop();
	run(10'000);
	EXPECT_EQ(scheduler.pending(), 0);

	start(NAN, 0.5);
	run(10'000);
	pwm.stop();
	EXPECT_EQ(scheduler.pending(), 0);

	start(100, 0.5);
	ASSERT_NO_FATAL_FAILURE(checkSteady(100, 0.5));
}

// A PWM that's stopped and started again, as a burn does to an output it moves or switches off, must be able to do
// that any number of times
TEST_F(Pwm, RestartManyTimes) {
	for (int i = 0; i < 50; i++) {
		SCOPED_TRACE(i);
		pin.setValue(0);
		m_edges.clear();

		// Each one different from the last
		float frequency = 50 + 37 * (i % 5);
		float duty = 0.2f + 0.3f * (i % 3);
		start(frequency, duty);
		int64_t begin = getTimeNowUs();
		run(3 * periodUs(frequency) + 5);
		ASSERT_NO_FATAL_FAILURE(checkCycles(begin, frequency, duty, 3));

		run((i % 7) * 0.13 * periodUs(frequency));
		pwm.stop();
		run(periodUs(frequency));
		ASSERT_EQ(scheduler.pending(), 0);
	}
}

// Started while its last event is still to come: stopped only just before, or never stopped at all (as when a Lua
// script calls startPwm again). There's only ever one PWM on the pin, and it settles down.
TEST_F(Pwm, RestartWhileEventPendingSettles) {
	for (bool stopFirst : {false, true}) {
		for (float phase : {0.0f, 0.2f, 0.7f}) {
			for (float from : {2, 100, 1000}) {
				for (float to : {2, 100, 1000}) {
					SCOPED_TRACE(
							testing::Message() << "stop first " << stopFirst << ", phase " << phase << ", " << from
											   << " -> " << to << " Hz");
					pin.setValue(0);
					m_edges.clear();
					start(from, 0.4);
					run((3 + phase) * periodUs(from));

					if (stopFirst) {
						pwm.stop();
					}
					start(to, 0.6);
					ASSERT_EQ(scheduler.pending(), 1);

					run(periodUs(from) + 2 * periodUs(to));
					ASSERT_NO_FATAL_FAILURE(checkSteady(to, 0.6));
					ASSERT_EQ(scheduler.pending(), 1);

					pwm.stop();
					run(US_PER_SECOND);
					ASSERT_EQ(scheduler.pending(), 0);
				}
			}
		}
	}
}

// As above, and it's right from the first cycle, whatever was still to come from before
TEST_F(Pwm, RestartWhileEventPendingStartsCleanly) {
	for (bool stopFirst : {false, true}) {
		for (float from : {2.0f, 50.0f, NAN}) {
			for (int offset : {0, 3000, 15'000}) {
				SCOPED_TRACE(testing::Message() << "stop first " << stopFirst << ", " << from << " Hz, at " << offset);
				pin.setValue(0);
				m_edges.clear();
				start(from, 0.4);
				run(offset);

				if (stopFirst) {
					pwm.stop();
				}
				start(1000, 0.1);
				int64_t begin = getTimeNowUs();
				run(20'005);
				ASSERT_NO_FATAL_FAILURE(checkCycles(begin, 1000, 0.1, 20));

				pwm.stop();
				ASSERT_EQ(scheduler.pending(), 0);
			}
		}
	}
}

// Threads start PWMs and set duties, and the timer interrupt that switches the pin can arrive in the middle of that
TEST_F(Pwm, InterruptDuringCall) {
	for (float phase : {0.0f, 0.4f}) {
		for (float to : {0.0f, 0.3f, 1.0f}) {
			for (bool restart : {false, true}) {
				SCOPED_TRACE(testing::Message() << "phase " << phase << ", duty " << to << ", restart " << restart);
				pin.setValue(0);
				m_edges.clear();
				start(100, 0.4);
				run((3 + phase) * 10'000 - 1);
				// Now there's an edge due, which hasn't run yet
				stall(1);

				m_interruptOnWrite = [this] { run(0); };
				if (restart) {
					start(100, to);
				} else {
					pwm.setSimplePwmDutyCycle(to);
				}
				m_interruptOnWrite = nullptr;

				run(20'000);
				ASSERT_EQ(scheduler.pending(), 1);
				ASSERT_NO_FATAL_FAILURE(checkSteady(100, to));

				pwm.stop();
				run(20'000);
				ASSERT_EQ(scheduler.pending(), 0);
			}
		}
	}
}

// Writing to a pin on some output chips lets other threads run, lock or no lock. So anything can happen to a PWM while
// it's part way through anything else.
TEST_F(Pwm, AnythingDuringAnyPinWrite) {
	using Operation = std::function<void()>;
	const std::pair<const char*, Operation> operations[] = {
			{"start", [&] { start(200, 0.4); }},
			{"start on", [&] { start(100, 1); }},
			{"stop", [&] { pwm.stop(); }},
			{"duty 0", [&] { pwm.setSimplePwmDutyCycle(0); }},
			{"duty 1", [&] { pwm.setSimplePwmDutyCycle(1); }},
			{"duty 0.7", [&] { pwm.setSimplePwmDutyCycle(0.7); }},
			{"frequency", [&] { pwm.setFrequency(300); }},
			{"pause", [&] { pwm.setFrequency(NAN); }},
			{"next edge", [&] { run(5000); }},
	};
	const std::pair<const char*, Operation> states[] = {
			{"running", [&] { start(100, 0.5); }},
			{"between pulses",
			 [&] {
				 start(100, 0.5);
				 run(7000);
			 }},
			{"paused", [&] { start(NAN, 0.5); }},
			{"stopped", [&] { pwm.stop(); }},
	};

	for (const auto& [stateName, state] : states) {
		for (const auto& [name, operation] : operations) {
			for (const auto& [duringName, during] : operations) {
				SCOPED_TRACE(testing::Message() << stateName << ": " << duringName << ", during " << name);
				state();

				m_interruptOnWrite = during;
				operation();
				m_interruptOnWrite = nullptr;

				// Whichever of them won, there's one PWM or none
				ASSERT_LE(scheduler.pending(), 1);
				run(100'000);
				ASSERT_LE(scheduler.pending(), 1);

				// and it still does as it's told
				start(100, 0.3);
				int64_t begin = getTimeNowUs();
				run(50'005);
				ASSERT_NO_FATAL_FAILURE(checkCycles(begin, 100, 0.3, 5));
				pwm.stop();
				ASSERT_EQ(scheduler.pending(), 0);
				ASSERT_FALSE(pin.getLogicValue());
			}
		}
	}
}

// As the tachometer might, when its pin is taken away: its callback keeps setting the frequency
TEST_F(Pwm, FrequencyDuringStopDoesNotRevive) {
	start(100, 0.5);
	m_interruptOnWrite = [&] { pwm.setFrequency(120); };
	pwm.stop();

	EXPECT_EQ(scheduler.pending(), 0);
	size_t count = edges().size();
	run(100'000);
	EXPECT_EQ(edges().size(), count);
	EXPECT_FALSE(pin.getLogicValue());
}

// Refused with a warning. The output isn't touched, and starting properly afterwards works.
TEST_F(Pwm, StartWithLowFrequencyIsRefused) {
	for (float frequency : {0.0f, 0.99f, -100.0f}) {
		int warnings = eth.getWarningCounter();
		start(frequency, 1);
		EXPECT_GT(eth.getWarningCounter(), warnings);
		EXPECT_EQ(scheduler.pending(), 0);
		run(US_PER_SECOND);
		EXPECT_EQ(edges().size(), 0u);
	}

	start(1, 0.5);
	ASSERT_NO_FATAL_FAILURE(checkSteady(1, 0.5));
}

// Setting a duty first doesn't touch the pin it doesn't have yet, and doesn't outlive the start
TEST_F(Pwm, DutyBeforeStart) {
	pwm.setSimplePwmDutyCycle(1);
	pwm.setSimplePwmDutyCycle(0.7);
	pwm.setSimplePwmDutyCycle(0);
	EXPECT_EQ(edges().size(), 0u);

	start(100, 0.3);
	ASSERT_NO_FATAL_FAILURE(checkSteady(100, 0.3));
}

TEST_F(Pwm, RestartOnAnotherPin) {
	start(100, 0.5);
	run(32'000);
	pwm.stop();
	run(10'000);

	size_t count = edges().size();
	OutputPin other;
	startSimplePwm(&pwm, "other", &other, 100, 0.5);
	run(50'000);

	EXPECT_EQ(edges().size(), count);
	EXPECT_NEAR(m_edges[&other].size(), 10, 1);

	pwm.stop();
	run(10'000);
}

// Without stopping it first: the pin it leaves is turned off
TEST_F(Pwm, MoveToAnotherPin) {
	OutputPin other;
	start(100, 1);
	run(32'000);
	startSimplePwm(&pwm, "other", &other, 100, 0.5);
	EXPECT_FALSE(pin.getLogicValue());

	size_t count = edges().size();
	run(50'000);
	EXPECT_EQ(edges().size(), count);
	EXPECT_NEAR(m_edges[&other].size(), 10, 1);
	EXPECT_EQ(scheduler.pending(), 1);
	pwm.stop();
}

// ---- The simulator's scheduler ----

TEST_F(PwmImmediate, SteadyWaveform) {
	start(100, 0.3);
	ASSERT_NO_FATAL_FAILURE(checkSteady(100, 0.3, 20));
}

TEST_F(PwmImmediate, RecoversFromStall) {
	start(100, 0.3);
	run(12'000);

	for (int stallUs : {5000, 30'000, 1'000'000}) {
		stall(stallUs);
		run(20'000);
		ASSERT_NO_FATAL_FAILURE(checkSteady(100, 0.3));
	}
}

// Edges that are due already run nested here, so there mustn't be a long run of them
TEST_F(PwmImmediate, StallAtHighFrequency) {
	start(3000, 0.5);
	run(5000);
	stall(9000);

	ASSERT_NO_THROW(run(5000));
	ASSERT_NO_FATAL_FAILURE(checkSteady(3000, 0.5));
}

// ---- Everything at once ----

// Whatever is done to a PWM, in whatever order and at whatever moment, it ends up doing what it was last told to
TEST_F(Pwm, RandomOperationsAlwaysSettle) {
	constexpr float frequencies[] = {1, 3, 20, 100, 333, 1000, 4000};
	constexpr float duties[] = {0, 0.02f, 0.3f, 0.5f, 0.8f, 0.98f, 1};

	for (int seed = 0; seed < 60; seed++) {
		std::mt19937 rng(seed);
		auto pick = [&](int n) { return static_cast<int>(rng() % n); };

		// Nothing is scheduled, so it's safe to go back. The mock clock only has room for 35 minutes.
		ASSERT_EQ(scheduler.pending(), 0);
		setTimeNowUs(startTimeUs);
		pin.setValue(0);
		m_edges.clear();
		// Less than the shortest pulse, which is 5 us
		scheduler.latencyUs = pick(3) ? 0 : pick(5);

		bool running = false;
		float frequency = NAN;
		float duty = 0;
		std::string history;

		for (int round = 0; round < 6; round++) {
			for (int i = pick(12); i >= 0; i--) {
				switch (pick(8)) {
					case 0:
						pwm.stop();
						running = false;
						history += " stop";
						break;
					case 1:
					case 2:
						frequency = frequencies[pick(7)];
						duty = duties[pick(7)];
						start(frequency, duty);
						running = true;
						history += " start(" + std::to_string(frequency) + "," + std::to_string(duty) + ")";
						break;
					case 3:
						frequency = pick(4) ? frequencies[pick(7)] : NAN;
						pwm.setFrequency(frequency);
						history += " freq(" + std::to_string(frequency) + ")";
						break;
					case 4:
					case 5:
						if (running) {
							duty = duties[pick(7)];
							pwm.setSimplePwmDutyCycle(duty);
							history += " duty(" + std::to_string(duty) + ")";
						}
						break;
					case 6: {
						int us = pick(2) ? pick(500) : pick(50'000);
						stall(us);
						history += " stall(" + std::to_string(us) + ")";
						break;
					}
				}

				int us = pick(3) ? pick(3000) : pick(300'000);
				run(us);
				history += " run(" + std::to_string(us) + ")";
				ASSERT_LE(scheduler.pending(), 1);
			}

			SCOPED_TRACE(testing::Message() << "seed " << seed << ":" << history);

			// The longest anything can take to notice: a cycle at 1 Hz, and then another
			run(2 * US_PER_SECOND);
			m_edges.clear();

			if (!running) {
				ASSERT_EQ(scheduler.pending(), 0);
				size_t count = edges().size();
				run(US_PER_SECOND);
				ASSERT_EQ(edges().size(), count);
			} else if (std::isnan(frequency)) {
				ASSERT_EQ(scheduler.pending(), 0);
				ASSERT_NO_FATAL_FAILURE(checkSteady(100, 0));
			} else {
				ASSERT_EQ(scheduler.pending(), 1);
				ASSERT_NO_FATAL_FAILURE(checkSteady(frequency, duty));
			}
			history += " |";
		}

		pwm.stop();
		run(2 * US_PER_SECOND);
	}
}
