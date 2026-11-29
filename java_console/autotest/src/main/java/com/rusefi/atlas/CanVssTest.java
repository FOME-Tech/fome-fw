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
 * CAN VSS over the rig's CAN loop: Lua fakes a BMW E9x ABS module on CAN2 (can_vss.lua), the ECU decodes it on CAN1.
 * One run through everything, with the script sending all along: CAN VSS starts and stops by burn, its wheel speed to
 * VSS mode follows a burn, vehicle speed hands over to and from the wired VSS on frequency loop A in one burn while
 * running, and it goes invalid once the frames stop.
 */
public class CanVssTest extends RusefiTestBase {
    // As sent by can_vss.lua
    private static final double CAN_KPH = 57;
    private static final double LF_KPH = 40;
    private static final double RF_KPH = 42;
    private static final double LR_KPH = 44;
    private static final double RR_KPH = 46;

    // Loop A through the wired VSS: kph = Hz * 3600 / (1000 rev/km * 1 * 4 teeth) = 0.9 * Hz
    private static final double WIRED_KPH = FrequencyLoops.LOOP_A_HZ * 0.9;

    /**
     * The CAN output channels are whole kph, truncated
     */
    private static final double CAN_TOLERANCE_KPH = 1;
    /**
     * The wired VSS is filtered
     */
    private static final double WIRED_TOLERANCE_KPH = 2;

    private static final int RUNNING_RPM = 1000;

    private LuaScriptRun run;

    @Before
    public void setUpCanVssOff() {
        ecu.setEngineType(engine_type_e.HW_CI_RIG);
        ecu.readConfigurationFromEcu();

        ecu.writeConfiguration(image -> {
            // Off to start with: everything below has to start by burn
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
        assertSpeed("CAN VSS off", 0);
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
    public void testCanVss() {
        // Starts and stops by burn, twice
        for (int i = 1; i <= 2; i++) {
            String pass = " (pass " + i + ")";

            setCanVss(true);
            assertSpeed("CAN VSS enabled by burn" + pass, CAN_KPH);
            assertWheelSpeeds("CAN VSS enabled by burn" + pass, LF_KPH, RF_KPH, LR_KPH, RR_KPH);

            setCanVss(false);
            assertSpeed("CAN VSS disabled by burn" + pass, 0);
            assertWheelSpeeds("CAN VSS disabled by burn" + pass, 0, 0, 0, 0);
        }
        setCanVss(true);
        assertSpeed("CAN VSS enabled again", CAN_KPH);

        // The wheel speed to VSS mode is read per frame, so it follows a burn
        ecu.setField(Fields.WSSTOVSSMODE, "Average fronts");
        ecu.burn();
        assertSpeed("average fronts", (LF_KPH + RF_KPH) / 2);

        ecu.setField(Fields.WSSTOVSSMODE, "Average rears");
        ecu.burn();
        assertSpeed("average rears", (LR_KPH + RR_KPH) / 2);

        ecu.setField(Fields.WSSTOVSSMODE, "Average all 4");
        ecu.burn();
        assertSpeed("average all 4", (LF_KPH + RF_KPH + LR_KPH + RR_KPH) / 4);

        ecu.setField(Fields.WSSTOVSSMODE, "Disable");
        ecu.burn();
        assertSpeed("the vehicle speed frame", CAN_KPH);

        // Both register as vehicle speed: each burn has to release one before the other takes it
        ecu.startEngine(RUNNING_RPM);
        assertSpeed("CAN VSS, running", CAN_KPH);
        for (int i = 1; i <= 2; i++) {
            String pass = " (pass " + i + ")";

            ecu.writeConfiguration(image -> {
                Fields.ENABLECANVSS.setValue(image, 0);
                Fields.VEHICLESPEEDSENSORINPUTPIN.setValue(image,
                        Fields.VEHICLESPEEDSENSORINPUTPIN.enumIndex(Rig.FREQUENCY_A_IN));
            });
            ecu.burn();
            assertSensorSettles("Vehicle speed, CAN -> wired while running" + pass, Sensor.vehicleSpeedKph,
                    WIRED_KPH, WIRED_TOLERANCE_KPH);
            TestHelper.INSTANCE.assertNotFatal();

            ecu.writeConfiguration(image -> {
                Fields.VEHICLESPEEDSENSORINPUTPIN.setValue(image, 0);
                Fields.ENABLECANVSS.setValue(image, 1);
            });
            ecu.burn();
            assertSpeed("wired -> CAN while running" + pass, CAN_KPH);
            TestHelper.INSTANCE.assertNotFatal();
        }
        run.assertNoErrors();

        // The speed really comes from the bus: stop sending and it goes invalid (reads 0) after its 500 ms timeout
        LuaScriptRun.clear(ecu);
        assertSpeed("after the frames stop", 0);
    }

    private void setCanVss(boolean enabled) {
        ecu.setField(Fields.ENABLECANVSS, enabled ? 1 : 0);
        ecu.burn();
    }

    private static void assertSpeed(String what, double expected) {
        assertSensorSettles("Vehicle speed, " + what, Sensor.vehicleSpeedKph, expected, CAN_TOLERANCE_KPH);
    }

    private static void assertWheelSpeeds(String when, double lf, double rf, double lr, double rr) {
        assertSensorSettles("LF, " + when, Sensor.wheelSpeedLf, lf, CAN_TOLERANCE_KPH);
        assertSensorSettles("RF, " + when, Sensor.wheelSpeedRf, rf, CAN_TOLERANCE_KPH);
        assertSensorSettles("LR, " + when, Sensor.wheelSpeedLr, lr, CAN_TOLERANCE_KPH);
        assertSensorSettles("RR, " + when, Sensor.wheelSpeedRr, rr, CAN_TOLERANCE_KPH);
    }
}
