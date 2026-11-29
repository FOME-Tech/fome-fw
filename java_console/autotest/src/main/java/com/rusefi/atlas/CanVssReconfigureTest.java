package com.rusefi.atlas;

import com.rusefi.Rig;
import com.rusefi.RusefiTestBase;
import com.rusefi.config.generated.Fields;
import com.rusefi.core.Sensor;
import com.rusefi.enums.engine_type_e;
import com.rusefi.functional_tests.TestHelper;
import com.rusefi.proteus.FrequencyLoops;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;

import static com.rusefi.functional_tests.EcuTestHelper.assertSensorSettles;

/**
 * CAN VSS switched by burn, with can_vss.lua sending all along (see CanVssTest for the decoding): it starts without a
 * reboot, stops, and hands vehicle speed to and from the wired VSS on frequency loop A in one burn while running.
 */
public class CanVssReconfigureTest extends RusefiTestBase {
    // As sent by can_vss.lua
    private static final double CAN_KPH = 57;
    private static final double CAN_LF_KPH = 40;

    // Loop A through the wired VSS: kph = Hz * 3600 / (1000 rev/km * 1 * 4 teeth) = 0.9 * Hz
    private static final double WIRED_KPH = FrequencyLoops.LOOP_A_HZ * 0.9;

    /**
     * The CAN output channels are whole kph, truncated; the wired one is filtered
     */
    private static final double TOLERANCE_KPH = 2;

    private static final int RUNNING_RPM = 1000;

    private LuaScriptRun run;

    @Before
    public void setUpCanVssOff() {
        ecu.setEngineType(engine_type_e.HW_CI_RIG);
        // setEngineType leaves the stimulator running
        ecu.stopEngine();
        ecu.readConfigurationFromEcu();

        ecu.writeConfiguration(image -> {
            // Off at boot: everything below has to start by burn
            Fields.ENABLECANVSS.setValue(image, 0);
            Fields.CANVSSNBCTYPE.setValue(image, Fields.CANVSSNBCTYPE.enumIndex("BMW E8x/E9x MK60e5"));
            Fields.WSSTOVSSMODE.setValue(image, Fields.WSSTOVSSMODE.enumIndex("Disable"));

            // The wired VSS's source and calibration, with its input unassigned for now
            FrequencyLoops.writeSources(image, 50);
            Fields.DRIVEWHEELREVPERKM.setValue(image, 1000);
            // autoscale 0.001
            Fields.VSSGEARRATIO.setValue(image, 1000);
            Fields.VSSTOOTHCOUNT.setValue(image, 4);
            Fields.VEHICLESPEEDSENSORINPUTPIN.setValue(image, 0);
        });
        run = LuaScriptRun.start(ecu, "can_vss.lua");

        // Frames are arriving, but nothing listens for them
        assertSpeed("CAN VSS off at boot", 0);
    }

    @After
    public void stopEngineAndClearLuaScript() {
        if (run != null)
            run.close();
        if (ecu == null)
            return;
        ecu.stopEngine();
        LuaScriptRun.clear(ecu);
    }

    @Test
    public void testEnableAndDisableByBurn() {
        for (int i = 1; i <= 2; i++) {
            String pass = " (pass " + i + ")";

            ecu.setField(Fields.ENABLECANVSS, 1);
            ecu.burn();
            assertSpeed("CAN VSS enabled by burn" + pass, CAN_KPH);
            assertSensorSettles("LF wheel speed, CAN VSS enabled by burn" + pass, Sensor.wheelSpeedLf, CAN_LF_KPH, TOLERANCE_KPH);

            ecu.setField(Fields.ENABLECANVSS, 0);
            ecu.burn();
            assertSpeed("CAN VSS disabled by burn" + pass, 0);
            assertSensorSettles("LF wheel speed, CAN VSS disabled by burn" + pass, Sensor.wheelSpeedLf, 0, TOLERANCE_KPH);
        }
        run.assertNoErrors();
        TestHelper.INSTANCE.assertNotFatal();
    }

    /**
     * Both register as vehicle speed: the burn has to release one before the other takes it
     */
    @Test
    public void testHandoverWhileRunning() {
        ecu.setField(Fields.VEHICLESPEEDSENSORINPUTPIN, Rig.FREQUENCY_A_IN);
        ecu.burn();
        assertSpeed("wired VSS", WIRED_KPH);

        ecu.startEngine(RUNNING_RPM);
        assertSpeed("wired VSS, running", WIRED_KPH);

        for (int i = 1; i <= 2; i++) {
            String pass = " (pass " + i + ")";

            ecu.writeConfiguration(image -> {
                Fields.VEHICLESPEEDSENSORINPUTPIN.setValue(image, 0);
                Fields.ENABLECANVSS.setValue(image, 1);
            });
            ecu.burn();
            assertSpeed("wired -> CAN while running" + pass, CAN_KPH);
            TestHelper.INSTANCE.assertNotFatal();

            ecu.writeConfiguration(image -> {
                Fields.ENABLECANVSS.setValue(image, 0);
                Fields.VEHICLESPEEDSENSORINPUTPIN.setValue(image,
                        Fields.VEHICLESPEEDSENSORINPUTPIN.enumIndex(Rig.FREQUENCY_A_IN));
            });
            ecu.burn();
            assertSpeed("CAN -> wired while running" + pass, WIRED_KPH);
            TestHelper.INSTANCE.assertNotFatal();
        }
        run.assertNoErrors();
    }

    private static void assertSpeed(String what, double expected) {
        assertSensorSettles("Vehicle speed, " + what, Sensor.vehicleSpeedKph, expected, TOLERANCE_KPH);
    }
}
