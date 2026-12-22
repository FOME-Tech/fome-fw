package com.rusefi.newparse.outputs;

import com.rusefi.newparse.layout.*;
import com.rusefi.newparse.parsing.FieldOptions;

import java.io.PrintStream;
import java.util.ArrayList;
import java.util.List;

public class TsLayoutVisitor extends ILayoutVisitor {
    private final TsMetadata meta;

    public TsLayoutVisitor(TsMetadata meta) {
        this.meta = meta;
    }

    @Override
    public void visit(StructLayout struct, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
        if (arrayDims.length != 0) {
            throw new IllegalStateException("TS layout struct array not supported");
        }

        visit(struct, ps, prefixer, offsetAdd, struct.name);
    }

    @Override
    public void visit(EnumLayout e, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
        String name = prefixer.get(e.name);
        ps.print(name);
        ps.print(" = bits, ");
        ps.print(e.type.tsType);
        ps.print(", ");
        ps.print(e.offset + offsetAdd);
        ps.print(", ");

        ps.print("[0:");
        ps.print(e.endBit);
        ps.print("], ");

        // Reference the shared list emitted by TsWriter instead of repeating it - some enums (pin
        // names in particular) are thousands of characters long and used by dozens of fields.
        ps.print('$');
        ps.println(TsWriter.enumDefineName(e.enumType));

        meta.addComment(name, e.options.comment);
    }

    @Override
    public void visit(StringLayout str, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
        String name = prefixer.get(str.name);
        ps.print(name);
        ps.print(" = string, ASCII, ");
        ps.print(str.offset + offsetAdd);
        ps.print(", ");
        ps.print(str.size);

        ps.println();

        if (str.comment != null && !str.comment.isEmpty()) {
            meta.addComment(name, str.comment);
        }
    }

    private void printBeforeArrayLength(ScalarLayout scalar, PrintStream ps, TsMetadata meta, StructNamePrefixer prefixer, String fieldType, int offsetAdd, boolean addComment) {
        String name = prefixer.get(scalar.name);
        ps.print(name);
        ps.print(" = " + fieldType + ", ");
        ps.print(scalar.type.tsType);
        ps.print(", ");
        ps.print(scalar.offset + offsetAdd);
        ps.print(", ");

        if (addComment) {
            meta.addComment(name, scalar.options.comment);
        }
    }

    private void printAfterArrayLength(FieldOptions options, PrintStream ps) {
        options.printTsFormat(ps);

        ps.println();
    }

    // Emit a single TS field line (plain scalar or array) using the given display options.
    private void emitField(ScalarLayout scalar, FieldOptions options, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims, boolean addComment) {
        if (arrayDims.length == 0) {
            // plain scalar, not array
            printBeforeArrayLength(scalar, ps, meta, prefixer, "scalar", offsetAdd, addComment);
            printAfterArrayLength(options, ps);
        } else {
            printBeforeArrayLength(scalar, ps, meta, prefixer, "array", offsetAdd, addComment);

            // Inner dimensions of 1 add nothing to the shape
            List<Integer> dims = new ArrayList<>();
            dims.add(arrayDims[0]);
            for (int i = 1; i < arrayDims.length; i++) {
                if (arrayDims[i] != 1) {
                    dims.add(arrayDims[i]);
                }
            }

            // The config (and C) declares [rows x cols], C's [rows][cols] with the column index varying
            // fastest. TunerStudio's shape is [columns x rows] (ECU Definition spec, "Shape" - array),
            // with the same memory order, so the dimensions go out in reverse. Square tables don't care,
            // but a non-square one comes out transposed in TunerStudio otherwise.
            ps.print("[");
            for (int i = dims.size() - 1; i >= 0; i--) {
                ps.print(dims.get(i));
                if (i > 0) {
                    ps.print('x');
                }
            }

            ps.print("], ");

            printAfterArrayLength(options, ps);
        }
    }

    @Override
    public void visit(ScalarLayout scalar, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
        if (arrayDims.length != 0) {
            if (arrayDims[0] == 0) {
                // Skip zero length arrays, they may be used for dynamic padding but TS doesn't like them
                return;
            } else if (arrayDims[0] == 1) {
                // For 1-length arrays, emit as a plain scalar instead
                visit(scalar, ps, prefixer, offsetAdd, new int[0]);
                return;
            }
        }

        if (scalar.autotemp) {
            // Emit both a Fahrenheit and a Celsius variant of the same field, guarded by the
            // USE_FAHRENHEIT preprocessor symbol. TunerStudio picks one based on the user's unit
            // choice; Celsius is the default (#else) when USE_FAHRENHEIT is not defined.
            ps.println("#if USE_FAHRENHEIT");
            emitField(scalar, scalar.options.celsiusToFahrenheit(), ps, prefixer, offsetAdd, arrayDims, false);
            ps.println("#else");
            emitField(scalar, scalar.options, ps, prefixer, offsetAdd, arrayDims, true);
            ps.println("#endif");
        } else {
            emitField(scalar, scalar.options, ps, prefixer, offsetAdd, arrayDims, true);
        }
    }

    @Override
    public void visit(BitGroupLayout b, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
        int actualOffset = b.offset + offsetAdd;

        for (int i = 0; i < b.bits.size(); i++) {
            BitGroupLayout.BitLayout bit = b.bits.get(i);

            String name = prefixer.get(bit.name);

            ps.print(name);
            ps.print(" = bits, U32, ");
            ps.print(actualOffset);
            ps.print(", [");
            ps.print(i + ":" + i);

            ps.print("], " + bit.falseValue + ", " + bit.trueValue);

            ps.println();

            meta.addComment(name, bit.comment);
        }
    }

    @Override
    public void visit(UnionLayout u, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
        u.children.forEach(c -> c.visit(this, ps, prefixer, offsetAdd, new int[0]));
    }

    @Override
    public void visit(UnusedLayout u, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
        ps.println("; unused " + u.size + " bytes at offset " + (u.offset + offsetAdd));
    }

    @Override
    public void visit(ArrayIterateScalarLayout arr, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
        offsetAdd += arr.offset;

        for (int i = 0; i < arrayDims[0]; i++) {
            // Set element's position within the array
            arr.prototypeLayout.setOffset(offsetAdd + arr.prototypeLayout.getSize() * i);

            // Put a 1-based index on the end of the name to distinguish in TS
            prefixer.setIndex(i);
            arr.prototypeLayout.visit(this, ps, prefixer, 0, new int[0]);
            prefixer.clearIndex();
        }
    }

    @Override
    public void visit(ArrayIterateStructLayout arr, PrintStream ps, StructNamePrefixer prefixer, int offsetAdd, int[] arrayDims) {
        for (int i = 0; i < arrayDims[0]; i++) {
            // Put a 1-based index on the end of the name to distinguish in TS
            prefixer.setIndex(i);
            arr.prototypeLayout.visit(this, ps, prefixer, arr.offset + offsetAdd + arr.prototypeLayout.getSize() * i, new int[0]);
            prefixer.clearIndex();
        }
    }
}
