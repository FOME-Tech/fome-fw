package com.rusefi;

import com.rusefi.atlas.CanLoopTest;
import com.rusefi.atlas.CanVssTest;
import com.rusefi.atlas.Obd2Test;
import com.rusefi.atlas.OnboardSensorsTest;
import com.rusefi.common.ConfigFieldsTest;
import com.rusefi.common.MiscTest;
import com.rusefi.proteus.EcuTemperatureTest;
import com.rusefi.proteus.FlexLoopTest;
import com.rusefi.proteus.HardwareTriggerTest;
import com.rusefi.proteus.RigPresetTest;

public class HwCiAtlas {
    public static void main(String[] args) {
        CmdJUnitRunner.runHardwareTestAndExit(new Class[] {
                MiscTest.class,
                ConfigFieldsTest.class,
                RigPresetTest.class,
                EcuTemperatureTest.class,
                FlexLoopTest.class,
                HardwareTriggerTest.class,
                OnboardSensorsTest.class,
                CanLoopTest.class,
                CanVssTest.class,
                Obd2Test.class,
        });
    }
}
