/**
 * @file late_scheduler.h
 *
 * Runs events from a real EventQueue, like SingleTimerExecutor does. Also stands in for things that only happen on an
 * ECU: interrupts that run late, and a CPU that stops for a while (writing flash, for example).
 *
 * For a stall, move the clock forward with setTimeNowUs(): what was missed then runs late, at the time it is now.
 * EngineTestHelper's own methods can't do that. They run a late event by moving the clock back to when it was due.
 *
 * Use it with engine->scheduler.setMockExecutor(), and set that back to nullptr before this is destroyed.
 */

#pragma once

#include "event_queue.h"

#include <algorithm>
#include <limits>

class LateScheduler : public Scheduler {
public:
	~LateScheduler() {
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
