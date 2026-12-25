/**
 * @file perf_trace.cpp
 *
 * https://github.com/rusefi/rusefi/wiki/Developer-Performance-Tracing
 *
 * See JsonOutput.java in rusEfi console
 */

#include "pch.h"

#ifndef ENABLE_PERF_TRACE
#error ENABLE_PERF_TRACE must be defined!
#endif

enum class EPhase : char {
	Start,
	End,
	InstantThread,
	InstantGlobal,
};

struct TraceEntry {
	PE Event;
	EPhase Phase;
	uint8_t IsrId;
	uint8_t ThreadId;
	uint32_t Timestamp;
};

// Ensure that the struct is the size we think it is - the binary layout is important
static_assert(sizeof(TraceEntry) == 8);

#define TRACE_BUFFER_LENGTH (BIG_BUFFER_SIZE / sizeof(TraceEntry))

// This buffer stores a trace - we write the full buffer once, then disable tracing
static BigBufferHandle s_traceBuffer;
static size_t s_nextIdx = 0;

volatile bool perfTraceIsActive = false;

static void stopTrace() {
	perfTraceIsActive = false;
	s_nextIdx = 0;
}

static void perfEventImpl(PE event, EPhase phase) {
	// Bail if we aren't allowed to trace
	if constexpr (!ENABLE_PERF_TRACE) {
		return;
	}

	// Bail if we aren't tracing. The callers already checked, but it may have stopped since: another event can
	// interrupt this one and fill the buffer.
	if (!perfTraceIsActive || !s_traceBuffer) {
		return;
	}

	uint32_t timestamp = port_rt_get_counter_value();

	size_t idx;

	// Critical section: disable interrupts to reserve an index.
	// We could lock, but this gets called a LOT - so locks could
	// significantly alter the results of the measurement.
	// In addition, if we want to trace lock/unlock events, we can't
	// be locking ourselves from the trace functionality.
	{
		uint32_t prim = __get_PRIMASK();
		__disable_irq();

		idx = s_nextIdx++;
		if (s_nextIdx >= TRACE_BUFFER_LENGTH) {
			stopTrace();
		}

		// Restore previous interrupt state - don't restore if they weren't enabled
		if (!prim) {
			__enable_irq();
		}
	}

	// We can safely write data out of the lock, our spot is reserved
	volatile TraceEntry& entry = s_traceBuffer.get<TraceEntry>()[idx];

	entry.Event = event;
	entry.Phase = phase;
	// Get the current active interrupt - this is the "process ID"
	auto isr = static_cast<uint8_t>(SCB->ICSR & SCB_ICSR_VECTACTIVE_Msk);

	// Get the current thread (if not interrupt) and use as the thread ID
	if (isr == 0) {
		entry.ThreadId = chThdGetSelfX()->threadId;
		entry.IsrId = 0;
	} else {
		entry.IsrId = isr - 16;

		// Interrupts have no thread - all are T0
		entry.ThreadId = 0;
	}

	entry.Timestamp = timestamp;
}

void perfEventBeginImpl(PE event) {
	perfEventImpl(event, EPhase::Start);
}

void perfEventEndImpl(PE event) {
	perfEventImpl(event, EPhase::End);
}

void perfEventInstantGlobalImpl(PE event) {
	perfEventImpl(event, EPhase::InstantGlobal);
}

// For FOME_ON_LOCK_HOOK and FOME_ON_UNLOCK_HOOK in chconf_common.h, which only call these while tracing
void perfTraceOnLock() {
	perfEventInstantGlobalImpl(PE::GlobalLock);
}

void perfTraceOnUnlock() {
	perfEventInstantGlobalImpl(PE::GlobalUnlock);
}

void perfTraceEnable() {
	s_traceBuffer = getBigBuffer(BigBufferUser::PerfTrace);
	perfTraceIsActive = true;
}

static inline uint32_t ticksToNs(uint32_t ticks) {
	const float ratio = 1e9 / STM32_SYSCLK;
	return (uint32_t)(ratio * ticks);
}

const BigBufferHandle perfTraceGetBuffer() {
	// stop tracing if you try to get the buffer early
	stopTrace();

	auto timestampOffset = s_traceBuffer.get<TraceEntry>()[0].Timestamp;

	for (size_t i = 0; i < TRACE_BUFFER_LENGTH; i++) {
		auto& entry = s_traceBuffer.get<TraceEntry>()[i];

		// Remove offset and convert ticks -> nanoseconds
		// (first entry will be zero timestamp)
		entry.Timestamp = ticksToNs(entry.Timestamp - timestampOffset);
	}

	// transfer ownership of the buffer to the caller
	return efi::move(s_traceBuffer);
}
