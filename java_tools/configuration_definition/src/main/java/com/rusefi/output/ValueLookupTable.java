package com.rusefi.output;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * Generates a table of fields that can be looked up by name: see ValueLookup in value_lookup.h. It's sorted by the hash
 * of the name, for a binary search, and refers to a small table of scales so that each entry is only 8 bytes.
 */
public class ValueLookupTable {
    public static final String BIT_TYPE = "Bit";

    private static class Entry {
        final String name;
        final int hash;
        final int offset;
        final String type;
        final int extra;
        final String conditional;

        Entry(String name, int offset, String type, int extra, String conditional) {
            this.name = name;
            this.hash = HashUtil.hash(name);
            this.offset = offset;
            this.type = type;
            this.extra = extra;
            this.conditional = conditional;
        }
    }

    private final List<Entry> entries = new ArrayList<>();
    private final List<String> scales = new ArrayList<>();

    /**
     * @param initializer the scale as a C initializer, in whatever form the table of scales uses
     * @return its index in the table of scales, added if it's new
     */
    public int getScaleIndex(String initializer) {
        int index = scales.indexOf(initializer);
        if (index >= 0)
            return index;
        if (scales.size() > 255)
            throw new IllegalStateException("Too many different scales for a value lookup table");
        scales.add(initializer);
        return scales.size() - 1;
    }

    /**
     * @param type        ValueLookup::Type: U08...F32, or BIT_TYPE
     * @param extra       the bit number for BIT_TYPE, otherwise from getScaleIndex()
     * @param conditional a preprocessor condition the field depends on, or null
     */
    public void add(String name, int offset, String type, int extra, String conditional) {
        if (offset < 0 || offset > 0xFFFF)
            throw new IllegalStateException("Offset of " + name + " doesn't fit a value lookup table: " + offset);
        if (extra < 0 || extra > 0xFF)
            throw new IllegalStateException("Bit or scale of " + name + " doesn't fit a value lookup table: " + extra);
        entries.add(new Entry(name, offset, type, extra, conditional));
    }

    public String getScales(String cType, String tableName) {
        StringBuilder sb = new StringBuilder();
        sb.append("const ").append(cType).append(" ").append(tableName).append("[] = {\n");
        for (String scale : scales)
            sb.append("\t").append(scale).append(",\n");
        sb.append("};\n");
        return sb.toString();
    }

    public String getTable(String tableName) {
        checkHashes();

        List<Entry> sorted = new ArrayList<>(entries);
        sorted.sort(Comparator.comparingInt(e -> e.hash));

        StringBuilder sb = new StringBuilder();
        sb.append("const ValueLookup ").append(tableName).append("[] = {\n");
        for (Entry e : sorted) {
            if (e.conditional != null)
                sb.append("#if ").append(e.conditional).append("\n");
            sb.append("\t{ ").append(e.hash).append(", ").append(e.offset)
                    .append(", ValueLookup::Type::").append(e.type)
                    .append(", ").append(e.extra).append(" }, // ").append(e.name).append("\n");
            if (e.conditional != null)
                sb.append("#endif\n");
        }
        sb.append("};\n");
        return sb.toString();
    }

    /**
     * The lookup only compares hashes, so two names with the same one would find the wrong field
     */
    private void checkHashes() {
        Map<Integer, Entry> byHash = new HashMap<>();
        for (Entry e : entries) {
            Entry other = byHash.put(e.hash, e);
            if (other != null) {
                throw new IllegalStateException("Value lookup names have the same hash, rename one: "
                        + other.name + " and " + e.name);
            }
        }
    }
}
