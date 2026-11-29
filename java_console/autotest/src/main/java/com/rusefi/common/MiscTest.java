package com.rusefi.common;

import com.rusefi.RusefiTestBase;
import com.rusefi.autotest.ControllerConnectorState;
import com.rusefi.config.Field;
import com.rusefi.config.generated.Fields;
import org.junit.Test;

import static com.rusefi.IoUtil.sleepSeconds;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;
import static org.junit.Assert.fail;

public class MiscTest extends RusefiTestBase {
    /**
     * A burned value survives a reboot, and one written but not burned doesn't
     */
    @Test
    public void testBurnSurvivesReboot() {
        // Harmless with no engine, and a plain uint16
        Field field = Fields.ENGINESNIFFERRPMTHRESHOLD;
        double original = ecu.getField(field);
        double burned = original == 2345 ? 2346 : 2345;
        double notBurned = burned + 1;

        try {
            ecu.setFieldAndBurn(field, burned);
            ecu.setField(field, notBurned);

            // The unburned write did reach the ECU's RAM
            ecu.readConfigurationFromEcu();
            assertEquals(notBurned, ecu.getField(field), 0);

            ecu.reboot();
            assertEquals("burned value after reboot", burned, ecu.getField(field), 0);
        } finally {
            ecu.setFieldAndBurn(field, original);
        }
    }

    /**
     * A command the ECU doesn't know, or one whose arguments it rejects, has to fail the test
     * rather than pass silently
     */
    @Test
    public void testRejectedCommandsFail() {
        assertRejected("no_such_command");
        assertRejected("set no_such_setting 1");
        assertRejected("enable no_such_setting");
        assertRejected("get no_such_setting");
        assertRejected("set_idle_pin xyz");
        assertRejected("set_trigger_input_pin 7 none");

        // and a good command after them still works
        ecu.sendCommand("set date 2022-12-07T11:14:22");
    }

    private void assertRejected(String command) {
        try {
            ecu.sendCommand(command);
        } catch (IllegalStateException e) {
            assertTrue(e.getMessage(), e.getMessage().contains("rejected"));
            return;
        }
        fail("Expected the ECU to reject [" + command + "]");
    }

    /**
     * The ECU reports its version as text, some time after connecting
     */
    @Test
    public void testFirmwareVersionArrived() {
        long deadline = System.currentTimeMillis() + 10_000;
        while (ControllerConnectorState.firmwareVersion == null && System.currentTimeMillis() < deadline)
            sleepSeconds(1);
        assertNotNull("firmware version from the ECU", ControllerConnectorState.firmwareVersion);
    }

    @Test
    public void testSetDate() {
        // set some random time
        ecu.sendCommand("set date 2022-12-07T11:14:22");

        // If things are going to crash, let it happen in this test
        sleepSeconds(5);
    }
}
