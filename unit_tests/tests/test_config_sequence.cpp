#include "pch.h"

#include "config_sequence.h"

#include <string>
#include <vector>

// Fake steps that record each call, and whether it was from scratch
static std::vector<std::string> calls;

#define FAKE_STEP(name)                                                                                                \
	static void stop_##name() {                                                                                        \
		calls.push_back("stop " #name);                                                                                \
	}                                                                                                                  \
	static void start_##name(bool isStartup) {                                                                         \
		calls.push_back(std::string("start " #name) + (isStartup ? " (scratch)" : ""));                                \
	}

FAKE_STEP(hw)
FAKE_STEP(a)
FAKE_STEP(b)

static constexpr ConfigStep fakeSteps[] = {
		{"hw", BootPhase::Hardware, stop_hw, start_hw},
		{"a", BootPhase::Controller, stop_a, start_a},
		{"b", BootPhase::Controller, stop_b, start_b},
};

class ConfigSequenceTest : public ::testing::Test {
protected:
	void SetUp() override {
		calls.clear();
	}

	void boot() {
		dut.boot(BootPhase::Hardware);
		dut.boot(BootPhase::Controller);
		calls.clear();
	}

	void burn() {
		dut.beginChange();
		dut.finishChange();
	}

	ConfigSequence dut{fakeSteps};
};

TEST_F(ConfigSequenceTest, BootStartsEachPhaseInOrder) {
	dut.boot(BootPhase::Hardware);
	EXPECT_EQ(calls, (std::vector<std::string>{"start hw (scratch)"}));

	calls.clear();
	dut.boot(BootPhase::Controller);
	EXPECT_EQ(calls, (std::vector<std::string>{"start a (scratch)", "start b (scratch)"}));
}

TEST_F(ConfigSequenceTest, BurnStopsEverythingInReverseBeforeStartingInOrder) {
	boot();

	burn();

	// Every stop happens before any start
	EXPECT_EQ(calls, (std::vector<std::string>{"stop b", "stop a", "stop hw", "start hw", "start a", "start b"}));
}
