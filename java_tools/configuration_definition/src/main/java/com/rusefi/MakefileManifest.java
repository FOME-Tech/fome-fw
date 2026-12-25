package com.rusefi;

import com.rusefi.newparse.outputs.PrintStreamAlwaysUnix;

import java.io.IOException;
import java.io.PrintStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.Collection;
import java.util.LinkedHashSet;

/**
 * Tells make which files a generator read and wrote. These are lists rather than rules, with paths relative to the
 * firmware directory, because several builds include them from different directories (see fome_generated.mk).
 */
public class MakefileManifest {
    public static void write(String destination, String prefix, Collection<String> inputFiles, Collection<String> outputFiles) throws IOException {
        Path path = Paths.get(destination);
        Files.createDirectories(path.getParent());

        try (PrintStream f = new PrintStreamAlwaysUnix(Files.newOutputStream(path))) {
            writeList(f, prefix + "_INPUT_FILES", inputFiles);
            writeList(f, prefix + "_GENERATED_FILES", outputFiles);
        }
    }

    private static void writeList(PrintStream f, String variable, Collection<String> files) {
        f.print(variable + " +=");
        // The same file can be read more than once, only list it once
        for (String file : new LinkedHashSet<>(files)) {
            f.print(" \\\n\t" + file);
        }
        f.println();
    }
}
