#pragma once

#include "big_buffer.h"
#include "efi_timer.h"

// Tracks whether somebody is using the trigger scope. While they are, knock sensing is suspended: they share an ADC.
class TriggerScopeSession {
public:
	void start() {
		m_isStarted = true;
		m_lastActivity.reset();
	}

	// The user is still there: they asked for data
	void onActivity() {
		m_lastActivity.reset();
	}

	void stop() {
		m_isStarted = false;
	}

	// A user that goes away without stopping the scope, like when the cable is unplugged, mustn't leave knock sensing
	// off for good. If they come back and ask for more data, the scope carries on.
	bool isActive() const {
		return m_isStarted && !m_lastActivity.hasElapsedSec(timeoutSeconds);
	}

	static constexpr float timeoutSeconds = 5;

private:
	bool m_isStarted = false;
	Timer m_lastActivity;
};

#if TRIGGER_SCOPE

void triggerScopeEnable();
void triggerScopeDisable();
// Retrieve the captured samples. Call triggerScopeBufferDone() when finished with them, to capture some more.
const BigBufferHandle& triggerScopeGetBuffer();
void triggerScopeBufferDone();

// Knock sensing has to leave the ADC alone while this is true
bool isTriggerScopeActive();

void initTriggerScope();

#else

inline bool isTriggerScopeActive() {
	return false;
}

#endif // TRIGGER_SCOPE
