/**
 * @file	signal_executor_sleep.cpp
 * @brief   Asynchronous output signal code
 *
 * Here we have the simplest, thread-based implementation of signal executor.
 * TODO: https://sourceforge.net/p/rusefi/tickets/6/
 *
 * @date Feb 10, 2013
 * @author Andrey Belomutskiy, (c) 2012-2020
 *
 * This file is part of rusEfi - see http://rusefi.com
 *
 * rusEfi is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License as published by the Free Software Foundation; either
 * version 3 of the License, or (at your option) any later version.
 *
 * rusEfi is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
 * even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <http://www.gnu.org/licenses/>.
 */

#include "pch.h"

#include "scheduler.h"
#include "main_trigger_callback.h"

#if EFI_SIGNAL_EXECUTOR_SLEEP

static void doScheduleForLater(scheduling_s* scheduling, int delayUs, action_s action);

bool SleepExecutor::schedule(const char* msg, scheduling_s* scheduling, efitick_t timeNt, action_s action) {
	doScheduleForLater(scheduling, NT2US(timeNt) - getTimeNowUs(), action);
	return true;
}

// Events that aren't in use, for callers that don't bring their own. They're reused instead of deleted because ChibiOS
// 21.11 looks at the timer again after its callback returns.
static scheduling_s* freeList = nullptr;

// Call with the kernel locked
static scheduling_s* takeFromPool() {
	scheduling_s* scheduling = freeList;
	if (scheduling) {
		freeList = scheduling->next;
		scheduling->next = nullptr;
	} else {
		scheduling = new scheduling_s;
		chVTObjectInit(&scheduling->timer);
	}

	return scheduling;
}

static void returnToPool(scheduling_s* scheduling) {
	chibios_rt::CriticalSectionLocker csl;

	scheduling->next = freeList;
	freeList = scheduling;
}

// ChibiOS 21.11 passes the timer to its callback, 20.3 doesn't
#if CH_KERNEL_MAJOR < 7
#define TIMER_CALLBACK_ARGS void* arg
#else
#define TIMER_CALLBACK_ARGS virtual_timer_t*, void* arg
#endif

static void timerCallback(TIMER_CALLBACK_ARGS) {
	auto scheduling = static_cast<scheduling_s*>(arg);

	// Grab the action but clear it in the event so we can reschedule from the action's execution
	action_s action = scheduling->action;
	scheduling->action = {};

	action.execute();
}

static void pooledTimerCallback(TIMER_CALLBACK_ARGS) {
	auto scheduling = static_cast<scheduling_s*>(arg);

	action_s action = scheduling->action;
	scheduling->action = {};

	// Before executing, so that the action can use it again
	returnToPool(scheduling);

	action.execute();
}

static void doScheduleForLater(scheduling_s* scheduling, int delayUs, action_s action) {
	int delaySt = MY_US2ST(delayUs);
	if (delaySt <= 0) {
		/**
		 * in case of zero delay, we should invoke the callback
		 */
		action.execute();
		return;
	}

	chibios_rt::CriticalSectionLocker csl;

	vtfunc_t callback = timerCallback;
	if (!scheduling) {
		scheduling = takeFromPool();
		callback = pooledTimerCallback;
	}

	scheduling->action = action;
	int isArmed = chVTIsArmedI(&scheduling->timer);
	if (isArmed) {
		/**
		 * timer reuse is normal for example in case of sudden RPM increase
		 */
		chVTResetI(&scheduling->timer);
	}

	chVTSetI(&scheduling->timer, delaySt, callback, scheduling);
}

void SleepExecutor::cancel(scheduling_s* s) {
	chibios_rt::CriticalSectionLocker csl;

	if (chVTIsArmedI(&s->timer)) {
		chVTResetI(&s->timer);
	}

	s->action = {};
}

#endif /* EFI_SIGNAL_EXECUTOR_SLEEP */
