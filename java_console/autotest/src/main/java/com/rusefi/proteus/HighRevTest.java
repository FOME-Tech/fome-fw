package com.rusefi.proteus;

import com.rusefi.RusefiTestBase;
import com.rusefi.config.generated.Fields;
import com.rusefi.enums.engine_type_e;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;

import static com.rusefi.functional_tests.EcuTestHelper.FAIL;
import static com.rusefi.functional_tests.EcuTestHelper.assertRpmDoesNotJump;

/**
 * Scheduling load: 60-2 at 6000 rpm on the self stimulator, with 4 and 12 cylinders of fuel and spark to schedule.
 * RPM has to hold steady. Matters most on F4, the slowest chip. The rig preset keeps the rig's outputs off the coils
 * whatever the cylinder count, so 12 cylinders only drive coils 1-7.
 */
public class HighRevTest extends RusefiTestBase {
    private static final int START_RPM = 900;
    private static final int HIGH_RPM = 6000;

    @Before
    public void setUpRig() {
        ecu.setEngineType(engine_type_e.HW_CI_RIG);
        // setEngineType leaves the stimulator running
        ecu.stopEngine();
        ecu.readConfigurationFromEcu();
    }

    @After
    public void stopEngineAfter() {
        if (ecu != null)
            ecu.stopEngine();
    }

    @Test
    public void test4CylinderHighRev() {
        startEngine("1-3-4-2");
        assertRpmDoesNotJump(HIGH_RPM, 5, 40, FAIL, ecu.commandQueue);
    }

    @Test
    public void test12CylinderHighRev() {
        startEngine("1-7-5-11-3-9-6-12-2-8-4-10");
        assertRpmDoesNotJump(HIGH_RPM, 5, 30, FAIL, ecu.commandQueue);
        // rusefi #1873: dropping straight to a crawl after high rpm
        assertRpmDoesNotJump(60, 5, 30, FAIL, ecu.commandQueue);
    }

    private void startEngine(String firingOrder) {
        ecu.writeConfiguration(image -> {
            Fields.FIRINGORDER.setValue(image, Fields.FIRINGORDER.enumIndex(firingOrder));
            Fields.TRIGGER_TYPE.setValue(image, Fields.TRIGGER_TYPE.enumIndex("60/2"));
        });
        ecu.burn();
        ecu.startEngine(START_RPM);
    }
}
