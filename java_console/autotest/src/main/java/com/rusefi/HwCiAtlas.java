package com.rusefi;

import com.rusefi.atlas.BootloaderUpdateTest;
import com.rusefi.atlas.CanLoopTest;
import com.rusefi.atlas.CanVssReconfigureTest;
import com.rusefi.atlas.CanVssTest;
import com.rusefi.atlas.Obd2Test;
import com.rusefi.atlas.OnboardSensorsTest;
import com.rusefi.common.ConfigFieldsTest;
import com.rusefi.common.MiscTest;
import com.rusefi.proteus.EcuTemperatureTest;
import com.rusefi.proteus.FlexLoopTest;
import com.rusefi.proteus.FrequencyLoopTest;
import com.rusefi.proteus.HardwareTriggerTest;
import com.rusefi.proteus.HighRevTest;
import com.rusefi.proteus.OutputFrequencyTest;
import com.rusefi.proteus.RigPresetTest;

public class HwCiAtlas {
    public static void main(String[] args) {
        CmdJUnitRunner.runHardwareTestAndExit(new Class[] {
                // First: checks what the first boot after the OpenBLT update did, which a reboot forgets
                // BootloaderUpdateTest.class,
                MiscTest.class,
                ConfigFieldsTest.class,
                RigPresetTest.class,
                EcuTemperatureTest.class,
                FlexLoopTest.class,
                FrequencyLoopTest.class,
                OutputFrequencyTest.class,
                HardwareTriggerTest.class,
                HighRevTest.class,
                OnboardSensorsTest.class,
                CanLoopTest.class,
                CanVssTest.class,
                CanVssReconfigureTest.class,
                Obd2Test.class,
        });
    }
}
