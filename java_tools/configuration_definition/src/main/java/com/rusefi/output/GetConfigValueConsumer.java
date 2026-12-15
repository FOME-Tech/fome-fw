package com.rusefi.output;

import com.rusefi.output.variables.VariableRecord;
import com.rusefi.util.IoUtils;
import com.rusefi.util.LazyFile;
import org.jetbrains.annotations.NotNull;
import org.jetbrains.annotations.Nullable;

import java.io.IOException;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.concurrent.atomic.AtomicInteger;

import static com.rusefi.output.GetOutputValueConsumer.getHashConflicts;
import static com.rusefi.output.GetOutputValueConsumer.wrapSwitchStatement;

/**
 * Here we generate C++ code for https://github.com/rusefi/rusefi/wiki/Lua-Scripting#getcalibrationname
 * @see GetOutputValueConsumer
 */
@SuppressWarnings("StringConcatenationInsideStringBufferAppend")
public class GetConfigValueConsumer {
    static final String FILE_HEADER = "#include \"pch.h\"\n" +
            "#include \"value_lookup.h\"\n";

    private static final String GET_METHOD_HEADER =
            "expected<float> getConfigValueByName(const char *name) {\n";

    static final String GET_METHOD_FOOTER = "\treturn unexpected;\n" + "}\n";
    private static final String SET_METHOD_HEADER = "void setConfigValueByName(const char *name, float value) {\n";
    private static final String SET_METHOD_FOOTER = "}\n";
    private final List<VariableRecord> variables = new ArrayList<>();
    /**
     * Full names of the fields stored as scaled_channel: they take the float as it is, and scale and round it themselves
     */
    private final Set<String> scaledFullNames = new HashSet<>();
    private final String outputFileName;
    private final String mdOutputFileName;

    private final StringBuilder mdContent = new StringBuilder();

    public GetConfigValueConsumer(String outputFileName, String mdOutputFileName) {
        this.outputFileName = outputFileName;
        this.mdOutputFileName = mdOutputFileName;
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
     * Inject a single config value, used by the new-parser driven
     * {@code com.rusefi.newparse.outputs.ConfigValueLookupWriter}. Mirrors what
     * {@link #processConfig} records for the legacy parser so the generated getter/setter
     * (and markdown) are produced by the same code for both parsers.
     *
     * @param isScaled the field is a scaled_channel (autoscale)
     */
    public void addConfigValue(String userName, String fullName, String cType, boolean isScaled, String comment) {
        variables.add(new VariableRecord(userName, fullName, cType, null));
        if (isScaled)
            scaledFullNames.add(fullName);

        mdContent.append("### " + userName + "\n");
        mdContent.append(comment + "\n\n");
    }

    @NotNull
    private String getAssignment(String cast, String value) {
        return "\t{\n" + "\t\t" + value + " = " + cast +
                "value;\n" +
                "\t\treturn;\n\t}\n";
    }

    @NotNull
    static String getCompareName(String userName) {
        return "\tif (strEqualCaseInsensitive(name, \"" + userName + "\"))\n";
    }

    public String getHeaderAndGetter() {
        return FILE_HEADER +
                getCompleteGetterBody();
    }

    public String getMdContent() {
        return mdContent.toString();
    }

    @NotNull
    public String getCompleteGetterBody() {
        StringBuilder switchBody = new StringBuilder();

        StringBuilder getterBody = GetOutputValueConsumer.getGetters(switchBody, variables);

        String fullSwitch = wrapSwitchStatement(switchBody);

        return GET_METHOD_HEADER +
                fullSwitch +
                getterBody + GET_METHOD_FOOTER;
    }

    private static boolean isFloat(String type) {
        return "float".equals(type) ||
                // todo: something smarter with dynamic type definition?
                type.equalsIgnoreCase("floatms_t") ||
                type.equalsIgnoreCase("percent_t") ||
                type.equalsIgnoreCase("angle_t");
    }

    public String getSetterBody() {
        StringBuilder switchBody = new StringBuilder();

        StringBuilder setterBody = new StringBuilder();
        HashMap<Integer, AtomicInteger> hashConflicts = getHashConflicts(variables);

        for (VariableRecord pair : variables) {
            // Not for a scaled field: that would drop the fraction before scaling, so 2.37 volts would be set as 2
            boolean takesFloat = isFloat(pair.type) || scaledFullNames.contains(pair.getFullName());
            String cast = takesFloat ? "" : "(int)";

            int hash = HashUtil.hash(pair.getUserName());
            String str = getAssignment(cast, pair.getFullName());
            if (hashConflicts.get(hash).get() == 1) {
                switchBody.append("\t\tcase " + hash + ":\n");
                switchBody.append(str);

            } else {

                setterBody.append(getCompareName(pair.getUserName()));
                setterBody.append(str);
            }
        }

        String fullSwitch = wrapSwitchStatement(switchBody);

        return fullSwitch + setterBody;
    }

    public String getContent() {
        return getHeaderAndGetter()
                +
                SET_METHOD_HEADER + getSetterBody() + SET_METHOD_FOOTER
                ;
    }
}
