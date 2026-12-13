#include "pch.h"

#include "fallback_sensor.h"
#include "proxy_sensor.h"
#include "redundant_sensor.h"

// Sensors that read other sensors can't be set up so that one ends up reading itself: that would recurse
// until it overflows the stack.
class SensorCycles : public ::testing::Test {
protected:
	void SetUp() override {
		Sensor::resetRegistry();
	}

	void TearDown() override {
		Sensor::resetRegistry();
	}

	// Registering is refused, and leaves nothing behind
	void expectRefused(Sensor& sensor) {
		EXPECT_FATAL_ERROR(sensor.Register());
		EXPECT_EQ(nullptr, Sensor::getSensorOfType(sensor.type()));
	}
};

TEST_F(SensorCycles, ReadsItselfDirectly) {
	ProxySensor proxy(SensorType::Tps1);
	EXPECT_FATAL_ERROR(proxy.setProxiedSensor(SensorType::Tps1));

	FallbackSensor fallbackPrimary(SensorType::Map, SensorType::Map, SensorType::MapSlow);
	expectRefused(fallbackPrimary);

	FallbackSensor fallbackSecondary(SensorType::Map, SensorType::MapFast, SensorType::Map);
	expectRefused(fallbackSecondary);

	RedundantSensor redundantFirst(SensorType::Tps1, SensorType::Tps1, SensorType::Tps1Secondary);
	expectRefused(redundantFirst);

	RedundantSensor redundantSecond(SensorType::Tps1, SensorType::Tps1Primary, SensorType::Tps1);
	expectRefused(redundantSecond);
}

TEST_F(SensorCycles, ReadsItselfThroughOthers) {
	// Tps1 -> Tps2 -> Map -> Tps1. The loop can be closed by whichever is registered last.
	RedundantSensor redundant(SensorType::Tps1, SensorType::Tps1Primary, SensorType::Tps2);
	FallbackSensor fallback(SensorType::Tps2, SensorType::Tps2Primary, SensorType::Map);
	ProxySensor proxy(SensorType::Map);
	proxy.setProxiedSensor(SensorType::Tps1);

	Sensor* sensors[] = {&redundant, &fallback, &proxy};

	for (size_t last = 0; last < 3; last++) {
		Sensor::resetRegistry();

		EXPECT_TRUE(sensors[(last + 1) % 3]->Register());
		EXPECT_TRUE(sensors[(last + 2) % 3]->Register());
		expectRefused(*sensors[last]);

		// What did get registered is still safe to read
		for (auto type : {SensorType::Tps1, SensorType::Tps2, SensorType::Map}) {
			EXPECT_FALSE(Sensor::get(type));
		}
	}
}

TEST_F(SensorCycles, ProxyChangedWhileRegistered) {
	MockSensor primary(SensorType::Tps1Primary);
	RedundantSensor redundant(SensorType::Tps1, SensorType::Tps1Primary, SensorType::Tps1Secondary);
	redundant.configure(5, /*ignoreSecondSensor=*/true);
	ProxySensor outer(SensorType::DriverThrottleIntent);
	ProxySensor inner(SensorType::Tps1Secondary);

	outer.setProxiedSensor(SensorType::Tps1);
	inner.setProxiedSensor(SensorType::Tps2);

	EXPECT_TRUE(primary.Register());
	EXPECT_TRUE(redundant.Register());
	EXPECT_TRUE(outer.Register());
	EXPECT_TRUE(inner.Register());

	primary.set(25);
	EXPECT_FLOAT_EQ(25, Sensor::getOrZero(SensorType::DriverThrottleIntent));

	// DriverThrottleIntent -> Tps1 -> Tps1Secondary -> back to either of the others
	EXPECT_FATAL_ERROR(inner.setProxiedSensor(SensorType::Tps1));
	EXPECT_FATAL_ERROR(inner.setProxiedSensor(SensorType::DriverThrottleIntent));

	// It still has its old setting
	EXPECT_TRUE(Sensor::dependsOn(SensorType::Tps1Secondary, SensorType::Tps2));
	EXPECT_FALSE(Sensor::dependsOn(SensorType::Tps1Secondary, SensorType::Tps1));
	EXPECT_FLOAT_EQ(25, Sensor::getOrZero(SensorType::DriverThrottleIntent));
}

TEST_F(SensorCycles, NotACycle) {
	// Two sensors that read the same one are fine, and so is setting things up again, as a burn does
	MockSensor shared(SensorType::Tps1Primary);
	FallbackSensor a(SensorType::Tps1, SensorType::Tps1Primary, SensorType::Tps1Secondary);
	FallbackSensor b(SensorType::Tps2, SensorType::Tps1Primary, SensorType::Tps1);
	ProxySensor proxy(SensorType::DriverThrottleIntent);

	for (int i = 0; i < 2; i++) {
		EXPECT_TRUE(shared.Register());
		EXPECT_TRUE(a.Register());
		EXPECT_TRUE(b.Register());
		proxy.setProxiedSensor(SensorType::Tps1);
		proxy.setProxiedSensor(SensorType::Tps2);
		EXPECT_TRUE(proxy.Register());
	}

	shared.set(30);
	EXPECT_FLOAT_EQ(30, Sensor::getOrZero(SensorType::DriverThrottleIntent));
}
