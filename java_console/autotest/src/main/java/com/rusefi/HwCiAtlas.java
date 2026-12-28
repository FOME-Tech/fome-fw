package com.rusefi;

import com.rusefi.atlas.OnboardSensorsTest;
import com.rusefi.common.ConfigFieldsTest;
import com.rusefi.common.MiscTest;
import com.rusefi.proteus.BootloaderUpdateTest;
import com.rusefi.proteus.ButtonInputTest;
import com.rusefi.proteus.CanLoopTest;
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
                BootloaderUpdateTest.class,
                MiscTest.class,
                ConfigFieldsTest.class,
                RigPresetTest.class,
                EcuTemperatureTest.class,
                FlexLoopTest.class,
                FrequencyLoopTest.class,
                OutputFrequencyTest.class,
                ButtonInputTest.class,
                HardwareTriggerTest.class,
                HighRevTest.class,
                OnboardSensorsTest.class,
                CanLoopTest.class,
        });
    }
}
