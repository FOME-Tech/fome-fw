#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>

#define THD_WORKING_AREA(name, size) uint8_t name[size];
#define NORMALPRIO 1
#define CH_CFG_ST_FREQUENCY 1000000
#define UTILITY_THREAD_STACK_SIZE 400

typedef void (*tfunc_t)(void* p);
typedef int tprio_t;
typedef uint32_t systime_t;
typedef uint32_t sysinterval_t;
typedef int32_t msg_t;

#define MSG_OK (msg_t)0
#define MSG_TIMEOUT (msg_t) - 1
#define MSG_RESET (msg_t) - 2

#define TIME_IMMEDIATE ((sysinterval_t)0)
#define TIME_INFINITE ((sysinterval_t) - 1)
#define TIME_MS2I(ms) ((sysinterval_t)((ms) * (CH_CFG_ST_FREQUENCY / 1000)))

class thread_t {
public:
	const char* name;
	tfunc_t funcp;
	void* arg;

	unsigned char threadId;
};

bool chThdShouldTerminateX(void);
systime_t chVTGetSystemTime(void);
systime_t chThdSleepUntilWindowed(systime_t prev, systime_t next);
void chThdSleepMicroseconds(uint32_t us);
void chThdSleepMilliseconds(uint32_t ms);

thread_t* chThdCreateStatic(void* wsp, size_t size, tprio_t prio, tfunc_t pf, void* arg);

typedef thread_t* thread_reference_t;
struct threads_queue_t {};

// Threads never run in unit tests, so nobody is ever waiting, and nothing would ever end a wait
inline msg_t chThdSuspendS(thread_reference_t*) {
	return MSG_TIMEOUT;
}
inline void chThdResumeS(thread_reference_t*, msg_t) {}
inline msg_t osalThreadEnqueueTimeoutS(threads_queue_t*, sysinterval_t) {
	return MSG_TIMEOUT;
}

#define PAL_MODE_OUTPUT_PUSHPULL 0
#define PAL_MODE_ALTERNATE(n) 0

namespace chibios_rt {
template <int N>
struct BaseStaticThread {
	void start(tprio_t) {}
	virtual void main() = 0;
	void setName(const char*) {}
};

// Threads never run in unit tests, so nothing ever waits
struct CounterSemaphore {
	CounterSemaphore(int) {}
	void signal() {}
	void wait() {}
};

// A real queue, except that it never waits
template <typename T, int N>
class Mailbox {
public:
	msg_t postI(T msg) {
		if (m_queue.size() >= N) {
			return MSG_TIMEOUT;
		}

		m_queue.push_back(msg);
		return MSG_OK;
	}

	msg_t fetchI(T* msg) {
		if (m_queue.empty()) {
			return MSG_TIMEOUT;
		}

		*msg = m_queue.front();
		m_queue.pop_front();
		return MSG_OK;
	}

	msg_t post(T msg, sysinterval_t) {
		return postI(msg);
	}

	msg_t fetch(T* msg, sysinterval_t) {
		return fetchI(msg);
	}

private:
	std::deque<T> m_queue;
};
} // namespace chibios_rt
