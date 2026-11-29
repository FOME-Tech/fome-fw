package com.rusefi.atlas;

import com.rusefi.RusefiTestBase;
import com.rusefi.enums.engine_type_e;
import org.junit.After;
import org.junit.Test;

import static org.junit.Assert.assertTrue;

/**
 * OBD2 over the rig's CAN loop: Lua plays scan tool on CAN2 (obd2.lua), the ECU answers on CAN1. The script checks
 * the replies against the ECU's own readings; RPM needs the engine turning, so the stimulator runs.
 */
public class Obd2Test extends RusefiTestBase {
    private static final int RPM = 1500;

    @Test
    public void testObd2() throws InterruptedException {
        ecu.setEngineType(engine_type_e.HW_CI_RIG);
        // setEngineType leaves the stimulator running
        ecu.stopEngine();
        ecu.readConfigurationFromEcu();

        try (LuaScriptRun run = LuaScriptRun.start(ecu, "obd2.lua")) {
            ecu.startEngine(RPM);
            String verdict = run.awaitVerdict("OBD2", 40);
            System.out.println(verdict);
            assertTrue(verdict, verdict.startsWith("OBD2 PASS"));
        }
    }

    @After
    public void stopEngineAndClearLuaScript() {
        if (ecu == null)
            return;
        ecu.stopEngine();
        LuaScriptRun.clear(ecu);
    }
}
