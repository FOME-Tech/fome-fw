package com.rusefi.output;

import com.rusefi.util.IoUtils;
import com.rusefi.util.LazyFile;
import org.jetbrains.annotations.Nullable;

import java.io.IOException;

/**
 * Generates the table that getConfigValueByName() and setConfigValueByName() search, for Lua getCalibration() and
 * setCalibration() and the console get command (see value_lookup.cpp), and the markdown list of the names.
 * <p>
 * For each field it also checks at compile time that the table's offset and the field's type (with its scale) are
 * what the C++ struct really has.
 */
@SuppressWarnings("StringConcatenationInsideStringBufferAppend")
public class GetConfigValueConsumer {
    private static final String FILE_HEADER = "#include \"pch.h\"\n" +
            "#include \"value_lookup.h\"\n";

    /**
     * Plain fields are scaled by 1/1: the first scale, so that it's index 0
     */
    private static final String UNSCALED = "{ 1, 1 }";

    private final String outputFileName;
    private final String mdOutputFileName;

    private final ValueLookupTable table = new ValueLookupTable();
    private final StringBuilder checks = new StringBuilder();
    private final StringBuilder mdContent = new StringBuilder();

    public GetConfigValueConsumer(String outputFileName, String mdOutputFileName) {
        this.outputFileName = outputFileName;
        this.mdOutputFileName = mdOutputFileName;
        table.getScaleIndex(UNSCALED);
    }

    public static void writeStringToFile(@Nullable String fileName, String content) throws IOException {
        if (fileName != null) {
            LazyFile.writeIfChanged(fileName, content.getBytes(IoUtils.CHARSET));
        }
    }

    public void endFile() throws IOException {
        writeStringToFile(outputFileName, getContent());
        writeStringToFile(mdOutputFileName, getMdContent());
    }

    /**
     * @param userName the name Lua and the console use
     * @param cPath    the member's path from the start of persistent_config_s, like engineConfiguration.launchRpm
     * @param offset   bytes from the start of persistent_config_s
     * @param type     U08...F32
     * @param cType    the member's C++ type, including any scaled_channel
     * @param mul      the scaled_channel multiplier, 1 if not scaled
     * @param div      the scaled_channel divider, 1 if not scaled
     */
    public void addConfigValue(String userName, String cPath, int offset, String type, String cType, long mul, long div, String comment) {
        int scale = table.getScaleIndex("{ " + mul + ", " + div + " }");
        table.add(userName, offset, type, scale, null);

        checks.append("static_assert(offsetof(persistent_config_s, " + cPath + ") == " + offset + ");\n");
        checks.append("static_assert(std::is_same_v<decltype(std::declval<persistent_config_s>()." + cPath + "), " + cType + ">);\n");

        addMd(userName, comment);
    }

    /**
     * @param offset   bytes from the start of persistent_config_s to the uint32_t holding the bit
     * @param bitIndex which bit of that uint32_t
     */
    public void addConfigBit(String userName, int offset, int bitIndex, String comment) {
        table.add(userName, offset, ValueLookupTable.BIT_TYPE, bitIndex, null);
        addMd(userName, comment);
    }

    private void addMd(String userName, String comment) {
        mdContent.append("### " + userName + "\n");
        mdContent.append(comment + "\n\n");
    }

    public String getMdContent() {
        return mdContent.toString();
    }

    public String getContent() {
        return FILE_HEADER +
                "\n// Settings getConfigValueByName() and setConfigValueByName() can find, see value_lookup.cpp\n" +
                table.getScales("ValueLookupScale", "configLookupScales") +
                table.getTable("configLookups") +
                "\n// Check that the table matches the C++ struct\n" +
                checks;
    }
}
