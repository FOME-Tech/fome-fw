package com.rusefi.ui.knock;

import org.junit.Test;

import java.util.Arrays;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

public class BandFinderTest {
    private static final double SAMPLE_RATE = 250000;
    private static final double BIN_WIDTH = SAMPLE_RATE / KnockSpectrum.FFT_SIZE;

    /**
     * @param levelDb level of each bin, rounded to the 0.5 dB steps the ECU sends
     */
    private static KnockSpectrum makeSpectrum(double[] levelDb, int sampleCount) {
        int[] bins = new int[levelDb.length];
        for (int i = 0; i < bins.length; i++)
            bins[i] = (int) Math.round((levelDb[i] + 100) * 2);
        return new KnockSpectrum(KnockSpectrumTest.makePacket(0, false, bins, sampleCount));
    }

    private static double[] flat(double levelDb) {
        double[] result = new double[128];
        Arrays.fill(result, levelDb);
        return result;
    }

    /**
     * A sine in the middle of a bin, through a Hann window: its neighbours get a quarter of the amplitude
     */
    private static void addTone(double[] levelDb, int bin, double rmsDb) {
        double[] power = {Math.pow(10, (rmsDb - 6.0206) / 10), Math.pow(10, rmsDb / 10), Math.pow(10, (rmsDb - 6.0206) / 10)};
        for (int i = 0; i < 3; i++) {
            int index = bin - 1 + i;
            levelDb[index] = 10 * Math.log10(Math.pow(10, levelDb[index] / 10) + power[i]);
        }
    }

    @Test
    public void filterMatchesFirmware() {
        double center = 13000;
        assertEquals(1, BandFinder.getFilterPowerGain(SAMPLE_RATE, center, center), 1e-9);
        assertEquals(0, BandFinder.getFilterPowerGain(SAMPLE_RATE, center, 0), 1e-12);

        // Q = 3: the -3 dB points are a third of the center frequency apart
        double half = center / 6;
        double lower = Math.sqrt(center * center + half * half) - half;
        double upper = lower + center / 3;
        assertEquals(0.5, BandFinder.getFilterPowerGain(SAMPLE_RATE, center, lower), 0.02);
        assertEquals(0.5, BandFinder.getFilterPowerGain(SAMPLE_RATE, center, upper), 0.02);
    }

    @Test
    public void toneReadsItsLevel() {
        int bin = 40;
        double[] levels = flat(-100);
        addTone(levels, bin, -20);

        double[] filtered = new BandFinder().getFilteredLevels(makeSpectrum(levels, 1024));
        int center = (int) Math.round((bin * BIN_WIDTH - BandFinder.MIN_HZ) / BandFinder.STEP_HZ);
        // Within the 0.5 dB steps, and the center is up to 50 Hz off the tone
        assertEquals(-20, filtered[center], 0.5);
    }

    @Test
    public void noiseReadsTheSameWhateverTheWindowLength() {
        // White noise of a given total power reads lower in each bin of a longer window, because the bins are narrower
        double total = 1e-4;
        int shortWindow = 256;
        double perBinShort = total / (KnockSpectrum.FFT_SIZE / 2.0) * 1.5 * KnockSpectrum.FFT_SIZE / shortWindow;
        double perBinLong = total / (KnockSpectrum.FFT_SIZE / 2.0) * 1.5;

        BandFinder finder = new BandFinder();
        double[] fromShort = finder.getFilteredLevels(makeSpectrum(flat(10 * Math.log10(perBinShort)), shortWindow));
        double[] fromLong = finder.getFilteredLevels(makeSpectrum(flat(10 * Math.log10(perBinLong)), 1024));
        for (int i = 0; i < fromShort.length; i++)
            assertEquals(fromLong[i], fromShort[i], 0.5);
    }

    private static final int KNOCK_BIN = (int) Math.round(11000 / BIN_WIDTH);

    /**
     * @param noiseHz frequency of loud engine noise, or 0 for none
     * @return best center frequency for an engine that knocks at 11 kHz in a fifth of cycles
     */
    private static double findBest(double noiseHz) {
        BandFinder finder = new BandFinder();
        BandFinder.Capture clean = new BandFinder.Capture(100, "All");
        BandFinder.Capture knock = new BandFinder.Capture(100, "All");

        for (int i = 0; i < 100; i++) {
            double[] levels = flat(-60);
            if (noiseHz != 0)
                addTone(levels, (int) Math.round(noiseHz / BIN_WIDTH), -25);
            finder.add(clean, makeSpectrum(levels, 900));

            if (i % 5 == 0)
                addTone(levels, KNOCK_BIN, -30);
            finder.add(knock, makeSpectrum(levels, 900));
        }

        assertTrue(clean.isComplete());
        assertEquals(100, knock.size());

        return BandFinder.getCenter(BandFinder.getBestIndex(clean.getLevels(), knock.getLevels()));
    }

    @Test
    public void findsTheKnockFrequency() {
        assertEquals(KNOCK_BIN * BIN_WIDTH, findBest(0), 100);
    }

    @Test
    public void movesAwayFromNoise() {
        // Moving up from the knock loses less of it than it loses of the noise below
        double best = findBest(6000);
        double knockHz = KNOCK_BIN * BIN_WIDTH;
        assertTrue("best " + best, best > knockHz + 100 && best < knockHz + 1500);
    }

    @Test
    public void captureStopsWhenFull() {
        BandFinder finder = new BandFinder();
        BandFinder.Capture capture = new BandFinder.Capture(3, "2");
        for (int i = 0; i < 5; i++) {
            KnockSpectrum spectrum = makeSpectrum(flat(-50), 500);
            finder.add(capture, spectrum);
        }
        assertEquals(3, capture.size());
        assertTrue(capture.isComplete());
    }

    @Test
    public void percentile() {
        double[] values = {5, 1, 4, 2, 3, 10, 9, 8, 7, 6};
        assertEquals(9, BandFinder.percentile(values, 0.9), 0);
        assertEquals(1, BandFinder.percentile(values, 0), 0);
        assertEquals(10, BandFinder.percentile(values, 1), 0);
    }
}
