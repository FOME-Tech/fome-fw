package com.rusefi.newparse.outputs;

import com.rusefi.newparse.ParseState;
import com.rusefi.newparse.layout.BitGroupLayout;
import com.rusefi.newparse.layout.EnumLayout;
import com.rusefi.newparse.layout.ScalarLayout;
import com.rusefi.newparse.layout.StructLayout;
import com.rusefi.newparse.layout.StructNamePrefixer;
import com.rusefi.newparse.parsing.FieldOptions;
import com.rusefi.newparse.parsing.Struct;
import com.rusefi.output.ValueLookupTable;
import com.rusefi.util.LazyOutputStream;

import java.io.IOException;
import java.io.PrintStream;

/**
 * Generates the table that getOutputValueByName() searches, for Lua getOutput() (see value_lookup.cpp). Each output
 * channel is found by its offset into the output channel space that the TunerStudio log uses, so no compile time
 * address is needed.
 */
public class OutputLookupWriter {
    private final String outputFile;
    private final ValueLookupTable table = new ValueLookupTable();

    public OutputLookupWriter(final String outputFile) {
        this.outputFile = outputFile;
    }

    public void endFile() throws IOException {
        try (PrintStream ps = new PrintStreamAlwaysUnix(new LazyOutputStream(outputFile))) {
            ps.println("#include \"pch.h\"");
            ps.println("#include \"value_lookup.h\"");
            ps.println();
            ps.println("// Output channels getOutputValueByName() can find, see value_lookup.cpp");
            ps.print(table.getScales("float", "outputLookupMultipliers"));
            ps.print(table.getTable("outputLookups"));
            ps.println("const size_t outputLookupCount = efi::size(outputLookups);");
        }
    }

    // baseOffset is the offset of this struct within the whole output channel space
    public void addOutputLookups(ParseState parser, int baseOffset, String conditional) {
        // Assume the last struct is the one we want...
        Struct s = parser.getStructs().get(parser.getStructs().size() - 1);

        StructLayout sl = new StructLayout(0, "root", s);

        OutputLookupVisitor visitor = new OutputLookupVisitor(conditional);
        StructNamePrefixer prefixer = new StructNamePrefixer('.');

        visitor.visitRoot(sl, null, prefixer, baseOffset);
    }

    private class OutputLookupVisitor extends ILayoutVisitor {
        private final String conditional;

        public OutputLookupVisitor(final String conditional) {
            this.conditional = conditional;
        }

        public void visitRoot(StructLayout sl, PrintStream ps, StructNamePrefixer prefixer, int baseOffset) {
            sl.children.forEach(c -> c.visit(this, ps, prefixer, baseOffset, new int[0]));
        }

        public void visit(StructLayout struct, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
            if (arrayDims.length == 0) {
                visit(struct, ps, prefixer, offsetAdd, struct.name);
            }
        }

        public void visit(ScalarLayout scalar, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
            if (arrayDims.length > 0) {
                return;
            }

            if (scalar.name.startsWith("unused")) {
                return;
            }

            int multiplier = table.getScaleIndex(FieldOptions.tryRound(scalar.options.scale));
            table.add(prefixer.get(scalar.name), scalar.offset + offsetAdd, scalar.type.tsType, multiplier, conditional);
        }

        @Override
        public void visit(EnumLayout e, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
            // Enums are read as plain integers (no scaling)
            int multiplier = table.getScaleIndex("1");
            table.add(prefixer.get(e.name), e.offset + offsetAdd, e.type.tsType, multiplier, conditional);
        }

        public void visit(BitGroupLayout bitGroup, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
            if (arrayDims.length > 0) {
                return;
            }

            for (int i = 0; i < bitGroup.bits.size(); i++) {
                String userName = prefixer.get(bitGroup.bits.get(i).name);
                table.add(userName, bitGroup.offset + offsetAdd, ValueLookupTable.BIT_TYPE, i, conditional);
            }
        }
    }
}
