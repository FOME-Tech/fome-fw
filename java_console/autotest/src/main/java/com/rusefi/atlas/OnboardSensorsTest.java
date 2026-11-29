package com.rusefi.atlas;

import com.rusefi.RusefiTestBase;
import com.rusefi.config.generated.Fields;
import com.rusefi.core.Sensor;
import com.rusefi.enums.engine_type_e;
import org.junit.Before;
import org.junit.Test;

import com.rusefi.functional_tests.TestHelper;
import org.junit.After;

import static com.rusefi.functional_tests.EcuTestHelper.assertSensorSettles;
import static org.junit.Assert.assertEquals;

/**
 * Sensors built in to Atlas, which need no configuration and no rig wiring. Each reads 0 when it isn't registered
 * or its reading has gone stale, so a believable value means it was set up at boot and is still being read.
 */
public class OnboardSensorsTest extends RusefiTestBase {
    /**
     * LPS25/LPS22 on bit-banged I2C, used as baro when no analog baro is configured.
     * Indoor air from sea level up to ~2000 m, with weather on top: 75 to 108 kPa
     */
    private static final double BARO_KPA = 91.5;
    private static final double BARO_TOLERANCE_KPA = 16.5;

    private static final double SENSOR_SUPPLY_VOLTS = 5;
    private static final double SENSOR_SUPPLY_TOLERANCE_VOLTS = 0.2;

    /**
     * The analog baro's calibration is flat at this, so it reads the same whatever the unwired input floats at, and
     * well away from anything the LPS25 reads
     */
    private static final double ANALOG_BARO_KPA = 150;
    private static final double ANALOG_BARO_TOLERANCE_KPA = 1;
    // Nothing on the rig is wired to it
    private static final String ANALOG_BARO_INPUT = "Analog Volt 11";

    private static final int RUNNING_RPM = 1000;

    private static final double VBOOST_VOLTS = 8;
    private static final double VBOOST_TOLERANCE_VOLTS = 0.5;

    @Before
    public void setUpOnboardSensors() {
        ecu.setEngineType(engine_type_e.HW_CI_RIG);
        ecu.stopEngine();
        ecu.readConfigurationFromEcu();
        // An analog baro would take precedence over the onboard one
        assertEquals("analog baro channel", 0, (int) ecu.getField(Fields.BAROSENSOR_HWCHANNEL));
    }

    @After
    public void stopEngineAfter() {
        if (ecu != null)
            ecu.stopEngine();
    }

    @Test
    public void testOnboardSensors() {
        assertOnboardSensors("");
    }

    @Test
    public void testOnboardSensorsSurviveStoppedBurn() {
        ecu.burnUnrelatedChange();
        assertOnboardSensors(" after a stopped burn");
    }

    /**
     * An analog baro takes over from the LPS25 by burn, and the LPS25 comes back when it's unassigned. Assigning one
     * while the LPS25 is registered used to be a duplicate registration fatal; unassigning it left no baro at all.
     */
    @Test
    public void testAnalogBaroHandover() {
        assertBaroHandover("stopped");
    }

    @Test
    public void testAnalogBaroHandoverWhileRunning() {
        ecu.startEngine(RUNNING_RPM);
        assertBaroHandover("running");
    }

    private void assertBaroHandover(String when) {
        for (int i = 1; i <= 2; i++) {
            String pass = " (" + when + ", pass " + i + ")";

            ecu.writeConfiguration(image -> {
                Fields.BAROSENSOR_TYPE.setValue(image, Fields.BAROSENSOR_TYPE.enumIndex("Custom"));
                Fields.BAROSENSOR_LOWVALUE.setValue(image, ANALOG_BARO_KPA);
                Fields.BAROSENSOR_HIGHVALUE.setValue(image, ANALOG_BARO_KPA);
                Fields.BAROSENSOR_HWCHANNEL.setValue(image, Fields.BAROSENSOR_HWCHANNEL.enumIndex(ANALOG_BARO_INPUT));
            });
            ecu.burn();
            assertSensorSettles("Analog baro" + pass, Sensor.BARO, ANALOG_BARO_KPA, ANALOG_BARO_TOLERANCE_KPA);
            TestHelper.INSTANCE.assertNotFatal();

            ecu.setField(Fields.BAROSENSOR_HWCHANNEL, 0);
            ecu.burn();
            assertSensorSettles("Onboard baro back" + pass, Sensor.BARO, BARO_KPA, BARO_TOLERANCE_KPA);
            TestHelper.INSTANCE.assertNotFatal();
        }
    }

    private static void assertOnboardSensors(String when) {
        assertSensorSettles("Onboard baro" + when, Sensor.BARO, BARO_KPA, BARO_TOLERANCE_KPA);
        assertSensorSettles("Sensor supply" + when, Sensor.SENSOR_SUPPLY, SENSOR_SUPPLY_VOLTS, SENSOR_SUPPLY_TOLERANCE_VOLTS);
        assertSensorSettles("Vboost" + when, Sensor.VBOOST, VBOOST_VOLTS, VBOOST_TOLERANCE_VOLTS);
    }
}
