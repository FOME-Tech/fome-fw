/**
 * @file perf_trace.h
 *
 * https://github.com/rusefi/rusefi/wiki/Developer-Performance-Tracing
 *
 */
#pragma once

#include "big_buffer.h"

// Defines different events we want to trace.  These can be an interval (begin -> end), or an
// instant.  Instants can be global, or specific to one thread.  You probably don't want to use
// each element in PE more than once, as they should each indicate that a specific thing began,
// ended, or occurred.
enum class PE : uint8_t {
	// The tag below is consumed by PerfTraceTool.java which generates EnumNames.java
	// enum_start_tag
	INVALID,
	ISR,
	ContextSwitch,
	OutputPinSetValue,
	DecodeTriggerEvent,
	EnginePeriodicFastCallback,
	EnginePeriodicSlowCallback,
	EngineStatePeriodicFastCallback,
	HandleShaftSignal,
	EventQueueInsertTask,
	EventQueueExecuteAll,
	SingleTimerExecutorDoExecute,
	SingleTimerExecutorScheduleTimerCallback,
	PeriodicControllerPeriodicTask,
	MainLoop,
	AdcCallbackFast,
	AdcProcessSlow,
	AdcConversionSlow,
	AdcConversionFast,
	AdcSubscriptionUpdateSubscribers,
	GetRunningFuel,
	GetInjectionDuration,
	HandleFuel,
	MainTriggerCallback,
	OnTriggerEventSparkLogic,
	ShaftPositionListeners,
	GetBaseFuel,
	GetTpsEnrichment,
	GetSpeedDensityFuel,
	WallFuelAdjust,
	MapAveragingTriggerCallback,
	PredictMap,
	SingleTimerExecutorScheduleByTimestamp,
	GetTimeNowUs,
	EventQueueExecuteCallback,
	PwmGeneratorCallback,
	TunerStudioHandleCrcCommand,
	Unused,
	PwmConfigStateChangeCallback,
	Temporary1,
	Temporary2,
	Temporary3,
	Temporary4,
	EngineSniffer,
	PrepareIgnitionSchedule,
	GlobalLock,
	GlobalUnlock,
	SoftwareKnockProcess,
	LogTriggerTooth,
	LuaTickFunction,
	VvtHandleShaftSignal,
	WifiSpi,
	WifiHandleEvents,
	Idle
	// enum_end_tag
	// The tag above is consumed by PerfTraceTool.java
	// please note that the tool requires a comma at the end of last value
};

// Whether a trace is being recorded. Events are raised very often - on every interrupt, kernel lock and context
// switch - so they check this inline before calling in, which makes them nearly free when nobody is tracing.
extern "C" volatile bool perfTraceIsActive;

void perfEventBeginImpl(PE event);
void perfEventEndImpl(PE event);
void perfEventInstantGlobalImpl(PE event);

#if ENABLE_PERF_TRACE
inline void perfEventBegin(PE event) {
	if (perfTraceIsActive) {
		perfEventBeginImpl(event);
	}
}

inline void perfEventEnd(PE event) {
	if (perfTraceIsActive) {
		perfEventEndImpl(event);
	}
}

inline void perfEventInstantGlobal(PE event) {
	if (perfTraceIsActive) {
		perfEventInstantGlobalImpl(event);
	}
}
#else  // ENABLE_PERF_TRACE
inline void perfEventBegin(PE) {}

inline void perfEventEnd(PE) {}

inline void perfEventInstantGlobal(PE) {}
#endif // ENABLE_PERF_TRACE

// Enable one buffer's worth of perf tracing, and retrieve the buffer size in bytes
void perfTraceEnable();

// Retrieve the trace buffer
const BigBufferHandle perfTraceGetBuffer();

#if ENABLE_PERF_TRACE
class ScopePerf {
public:
	ScopePerf(PE event)
		: m_event(event) {
		perfEventBegin(event);
	}

	~ScopePerf() {
		perfEventEnd(m_event);
	}

private:
	const PE m_event;
};

#else /* if ENABLE_PERF_TRACE */

struct ScopePerf {
	ScopePerf(PE) {}
};

#endif /* ENABLE_PERF_TRACE */
