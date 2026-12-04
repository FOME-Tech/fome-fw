package com.rusefi.proteus;

import com.rusefi.RusefiTestBase;
import com.rusefi.core.Sensor;
import org.junit.Test;

import static com.rusefi.functional_tests.EcuTestHelper.assertSensorSettles;

/**
 * ECU temperature is the onboard LPS25's when the board has one (Atlas), otherwise the MCU's own sensor, which runs
 * warmer. Either way the rig is indoors and the ECU isn't on fire.
 */
public class EcuTemperatureTest extends RusefiTestBase {
    private static final double MIN_C = 10;
    private static final double MAX_C = 50;

    @Test
    public void testEcuTemperature() {
        assertSensorSettles("ECU temperature", Sensor.INT_TEMP, (MIN_C + MAX_C) / 2, (MAX_C - MIN_C) / 2);
    }
}
