package com.rusefi.atlas;

import com.rusefi.RusefiTestBase;
import com.rusefi.config.generated.Fields;
import com.rusefi.core.Sensor;
import com.rusefi.enums.engine_type_e;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;

import static com.rusefi.functional_tests.EcuTestHelper.assertSensorSettles;
import static org.junit.Assert.assertEquals;

/**
 * CAN VSS over the rig's CAN loop: Lua fakes a BMW E9x ABS module on CAN2 (can_vss.lua), the ECU decodes it on CAN1.
 * Master only sets CAN VSS up at boot, so the configuration goes in before the script's reboot.
 */
public class CanVssTest extends RusefiTestBase {
    // As sent by can_vss.lua
    private static final double VSS_KPH = 57;
    private static final double LF_KPH = 40;
    private static final double RF_KPH = 42;
    private static final double LR_KPH = 44;
    private static final double RR_KPH = 46;

    /**
     * The output channels are whole kph, truncated
     */
    private static final double TOLERANCE_KPH = 1;

    private LuaScriptRun run;

    @Before
    public void setUpCanVss() {
        ecu.setEngineType(engine_type_e.HW_CI_RIG);
        ecu.readConfigurationFromEcu();
        // A wired VSS would compete with the CAN one
        assertEquals("wired VSS input", 0, (int) ecu.getField(Fields.VEHICLESPEEDSENSORINPUTPIN));

        ecu.writeConfiguration(image -> {
            Fields.ENABLECANVSS.setValue(image, 1);
            Fields.CANVSSNBCTYPE.setValue(image, Fields.CANVSSNBCTYPE.enumIndex("BMW E8x/E9x MK60e5"));
            Fields.WSSTOVSSMODE.setValue(image, Fields.WSSTOVSSMODE.enumIndex("Disable"));
        });
        run = LuaScriptRun.start(ecu, "can_vss.lua");
    }

    @After
    public void clearLuaScript() {
        if (run != null)
            run.close();
        if (ecu != null)
            LuaScriptRun.clear(ecu);
    }

    @Test
    public void testSpeedsFromCan() {
        assertSpeed("vehicle speed frame", VSS_KPH);
        assertSensorSettles("LF", Sensor.wheelSpeedLf, LF_KPH, TOLERANCE_KPH);
        assertSensorSettles("RF", Sensor.wheelSpeedRf, RF_KPH, TOLERANCE_KPH);
        assertSensorSettles("LR", Sensor.wheelSpeedLr, LR_KPH, TOLERANCE_KPH);
        assertSensorSettles("RR", Sensor.wheelSpeedRr, RR_KPH, TOLERANCE_KPH);
        run.assertNoErrors();
    }

    /**
     * The wheel speed to VSS mode is read per frame, so it follows a burn
     */
    @Test
    public void testVssFromWheelSpeeds() {
        assertSpeed("vehicle speed frame", VSS_KPH);

        ecu.setField(Fields.WSSTOVSSMODE, "Average fronts");
        ecu.burn();
        assertSpeed("average fronts", (LF_KPH + RF_KPH) / 2);

        ecu.setField(Fields.WSSTOVSSMODE, "Average rears");
        ecu.burn();
        assertSpeed("average rears", (LR_KPH + RR_KPH) / 2);

        ecu.setField(Fields.WSSTOVSSMODE, "Average all 4");
        ecu.burn();
        assertSpeed("average all 4", (LF_KPH + RF_KPH + LR_KPH + RR_KPH) / 4);
        run.assertNoErrors();
    }

    /**
     * The speed really comes from the bus: stop sending and it goes invalid (reads 0) after its 500 ms timeout
     */
    @Test
    public void testSpeedTimesOutWithoutFrames() {
        assertSpeed("vehicle speed frame", VSS_KPH);
        run.assertNoErrors();

        LuaScriptRun.clear(ecu);
        assertSpeed("after the frames stop", 0);
    }

    private static void assertSpeed(String what, double expected) {
        assertSensorSettles("Vehicle speed from " + what, Sensor.vehicleSpeedKph, expected, TOLERANCE_KPH);
    }
}
