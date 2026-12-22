package com.rusefi.newparse.outputs;

import com.rusefi.newparse.ParseState;
import com.rusefi.newparse.layout.*;
import com.rusefi.newparse.parsing.Struct;
import com.rusefi.output.GetConfigValueConsumer;

import java.io.IOException;
import java.io.PrintStream;

/**
 * New-parser driven generator for {@code value_lookup_generated.cpp/.md}: the table that the Lua
 * getCalibration/setCalibration lookup (getConfigValueByName/setConfigValueByName) searches. It walks
 * the parsed layout and feeds {@link GetConfigValueConsumer}.
 */
public class ConfigValueLookupWriter {
    private static final String EC_PREFIX = "engineConfiguration.";
    private static final String UNUSED = "unused";

    private final GetConfigValueConsumer consumer;

    public ConfigValueLookupWriter(String cppFile, String mdFile) {
        this.consumer = new GetConfigValueConsumer(cppFile, mdFile);
    }

    public void write(ParseState parser) throws IOException {
        // Assume the last struct is the root config (matches the other new-parser writers)
        Struct s = parser.getStructs().get(parser.getStructs().size() - 1);
        StructLayout sl = new StructLayout(0, "root", s);

        Visitor visitor = new Visitor();
        StructNamePrefixer prefixer = new StructNamePrefixer('.');
        sl.children.forEach(c -> c.visit(visitor, null, prefixer, 0, new int[0]));

        consumer.endFile();
    }

    /**
     * @param dottedPath the member's path from the start of persistent_config_s
     * @return the name Lua uses: settings in engineConfiguration go without that prefix
     */
    private static String getUserName(String dottedPath) {
        return dottedPath.startsWith(EC_PREFIX) ? dottedPath.substring(EC_PREFIX.length()) : dottedPath;
    }

    private class Visitor extends ILayoutVisitor {
        @Override
        public void visit(StructLayout struct, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
            // arrays of structs are not exposed by name, matching the legacy parser
            if (arrayDims.length != 0) {
                return;
            }
            // Always push the member name (even for struct_no_prefix): value_lookup needs the real
            // C member access path (config->engineConfiguration.field -> engineConfiguration->field),
            // which is independent of the TunerStudio no-prefix naming.
            prefixer.push(struct.name);
            struct.children.forEach(c -> c.visit(this, ps, prefixer, offsetAdd, new int[0]));
            prefixer.pop();
        }

        @Override
        public void visit(ScalarLayout scalar, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
            // arrays are not exposed by name; legacy parser skips them too
            if (arrayDims.length > 0) {
                return;
            }
            if (scalar.name.contains(UNUSED)) {
                return;
            }
            String path = prefixer.get(scalar.name);
            long[] mulDiv = scalar.autoscale ? scalar.getScaleMulDiv() : new long[]{1, 1};
            String comment = scalar.options != null && scalar.options.comment != null ? scalar.options.comment : "";
            consumer.addConfigValue(getUserName(path), path, scalar.offset + offsetAdd, scalar.type.tsType,
                    scalar.makeCTypeName(), mulDiv[0], mulDiv[1], comment);
        }

        @Override
        public void visit(BitGroupLayout bitGroup, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
            if (arrayDims.length > 0) {
                return;
            }
            for (int i = 0; i < bitGroup.bits.size(); i++) {
                BitGroupLayout.BitLayout bit = bitGroup.bits.get(i);
                if (bit.name.contains(UNUSED)) {
                    continue;
                }
                consumer.addConfigBit(getUserName(prefixer.get(bit.name)), bitGroup.offset + offsetAdd, i,
                        bit.comment == null ? "" : bit.comment);
            }
        }

        @Override
        public void visit(UnionLayout union, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
            // union members all share the same offset
            union.children.forEach(c -> c.visit(this, ps, prefixer, offsetAdd, new int[0]));
        }

        @Override
        public void visit(EnumLayout e, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
            // enums are not exposed as numeric calibrations
        }

        @Override
        public void visit(StringLayout str, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
            // strings are not exposed as numeric calibrations
        }
    }
}
