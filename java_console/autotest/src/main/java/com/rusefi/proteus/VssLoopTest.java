package com.rusefi.proteus;

import com.rusefi.Rig;
import com.rusefi.RusefiTestBase;
import com.rusefi.config.generated.Fields;
import com.rusefi.core.Sensor;
import com.rusefi.enums.engine_type_e;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;

import static com.rusefi.functional_tests.EcuTestHelper.assertSensorSettles;
import static com.rusefi.proteus.FrequencyLoops.LOOP_A_HZ;

/**
 * Wired VSS on frequency loop A (GPPWM 1 on Ign 9 -> Digital 3), only what master supports: it's set up at boot,
 * keeps reading through stopped and running burns, and an unassigned VSS goes invalid. FrequencyLoopTest covers
 * moving it and aux speed, which need the config change work.
 */
public class VssLoopTest extends RusefiTestBase {
    // VSS kph = Hz * 3600 / (wheel rev/km * gear ratio * teeth) = Hz * 3600 / (1000 * 1 * 4) = 0.9 * Hz
    private static final double KPH_PER_HZ = 0.9;
    private static final double KPH_TOLERANCE = 2;

    private static final int RUNNING_RPM = 1000;

    @Before
    public void setUpVss() {
        ecu.setEngineType(engine_type_e.HW_CI_RIG);
        // setEngineType leaves the stimulator running
        ecu.stopEngine();
        ecu.readConfigurationFromEcu();

        ecu.writeConfiguration(image -> {
            FrequencyLoops.writeSources(image, 50);

            Fields.DRIVEWHEELREVPERKM.setValue(image, 1000);
            // autoscale 0.001
            Fields.VSSGEARRATIO.setValue(image, 1000);
            Fields.VSSTOOTHCOUNT.setValue(image, 4);

            Fields.VEHICLESPEEDSENSORINPUTPIN.setValue(image, Fields.VEHICLESPEEDSENSORINPUTPIN.enumIndex(Rig.FREQUENCY_A_IN));
        });
        ecu.burn();

        // GPPWM outputs start at boot, so start from a clean boot with everything in place
        ecu.reboot();

        assertVss("after boot", LOOP_A_HZ);
    }

    @After
    public void stopEngineAfter() {
        if (ecu != null)
            ecu.stopEngine();
    }

    @Test
    public void testVssSurvivesStoppedBurn() {
        ecu.burnUnrelatedChange();
        assertVss("after a stopped burn", LOOP_A_HZ);
    }

    @Test
    public void testVssWhileRunning() {
        ecu.startEngine(RUNNING_RPM);
        assertVss("with the engine running", LOOP_A_HZ);

        ecu.burnUnrelatedChange();
        assertVss("after a running burn", LOOP_A_HZ);
    }

    @Test
    public void testUnassignVss() {
        ecu.setField(Fields.VEHICLESPEEDSENSORINPUTPIN, Rig.NONE);
        ecu.burn();
        assertVss("after unassigning it", 0);
    }

    private static void assertVss(String when, double hz) {
        assertSensorSettles("VSS " + when, Sensor.vehicleSpeedKph, hz * KPH_PER_HZ, KPH_TOLERANCE);
    }
}
