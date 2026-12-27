#define THD_WORKING_AREA(name, size) uint8_t name[size];
#define NORMALPRIO 1
#define CH_CFG_ST_FREQUENCY 1000000
#define UTILITY_THREAD_STACK_SIZE 400

typedef void (*tfunc_t)(void* p);
typedef int tprio_t;
typedef uint32_t systime_t;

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

#define PAL_MODE_OUTPUT_PUSHPULL 0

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
} // namespace chibios_rt
