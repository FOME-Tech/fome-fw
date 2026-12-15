package com.rusefi.ui.knock;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * Helps pick the knock filter frequency: compares spectra captured while the engine knocks with spectra captured while
 * it doesn't. Each spectrum is passed through the same band-pass filter that knock detection uses, at each candidate
 * center frequency, which gives the level knock detection would have seen with that setting.
 */
public class BandFinder {
    /**
     * Same as software_knock.cpp
     */
    static final double FILTER_Q = 3;

    // The range of the 'knockBandCustom' setting, a little narrowed at the bottom where nothing knocks
    static final double MIN_HZ = 2000;
    static final double MAX_HZ = 20000;
    static final double STEP_HZ = 100;

    /**
     * Knock comes and goes, so an average would dilute it with all the cycles that didn't knock. A threshold has to sit
     * above most clean cycles, and the cycles that knock have to get above it, so compare the loud end of each.
     */
    static final double PERCENTILE = 0.9;

    private static final double[] CENTERS = new double[(int) Math.round((MAX_HZ - MIN_HZ) / STEP_HZ) + 1];

    static {
        for (int i = 0; i < CENTERS.length; i++)
            CENTERS[i] = MIN_HZ + i * STEP_HZ;
    }

    private double gainsSampleRate;
    private int gainsBinCount;
    /**
     * Power gain of the filter at each center frequency (first index) for each bin (second index)
     */
    private double[][] gains;

    public static double[] getCenters() {
        return CENTERS.clone();
    }

    static int getCenterCount() {
        return CENTERS.length;
    }

    static double getCenter(int index) {
        return CENTERS[index];
    }

    /**
     * Power gain of Biquad::configureBandpass, as used by knock detection
     */
    static double getFilterPowerGain(double sampleRate, double centerHz, double hz) {
        double k = Math.tan(Math.PI * centerHz / sampleRate);
        double norm = 1 / (1 + k / FILTER_Q + k * k);
        double a0 = k / FILTER_Q * norm;
        double b1 = 2 * (k * k - 1) * norm;
        double b2 = (1 - k / FILTER_Q + k * k) * norm;

        // H(z) = a0 (1 - z^-2) / (1 + b1 z^-1 + b2 z^-2)
        double w = 2 * Math.PI * hz / sampleRate;
        double numerator = a0 * a0 * (2 - 2 * Math.cos(2 * w));
        double re = 1 + b1 * Math.cos(w) + b2 * Math.cos(2 * w);
        double im = b1 * Math.sin(w) + b2 * Math.sin(2 * w);
        return numerator / (re * re + im * im);
    }

    /**
     * @return level after the knock filter at each candidate center frequency, dBv RMS
     */
    double[] getFilteredLevels(KnockSpectrum spectrum) {
        int binCount = spectrum.getBinCount();
        double sampleRate = spectrum.getSampleRate();
        if (gains == null || sampleRate != gainsSampleRate || binCount != gainsBinCount) {
            gains = new double[CENTERS.length][binCount];
            for (int c = 0; c < CENTERS.length; c++) {
                for (int bin = 0; bin < binCount; bin++)
                    gains[c][bin] = getFilterPowerGain(sampleRate, CENTERS[c], bin * spectrum.binWidthHz);
            }
            gainsSampleRate = sampleRate;
            gainsBinCount = binCount;
        }

        double[] power = new double[binCount];
        for (int bin = 0; bin < binCount; bin++)
            power[bin] = spectrum.getPower(bin);

        double noiseBandwidth = spectrum.getNoiseBandwidthBins();
        double[] levels = new double[CENTERS.length];
        for (int c = 0; c < CENTERS.length; c++) {
            double sum = 0;
            for (int bin = 0; bin < binCount; bin++)
                sum += gains[c][bin] * power[bin];
            levels[c] = 10 * Math.log10(sum / noiseBandwidth + 1e-15);
        }
        return levels;
    }

    /**
     * Spectra collected under one condition: knocking, or not
     */
    public static class Capture {
        private final int wanted;
        private final String cylinder;
        private final List<double[]> levels = new ArrayList<>();
        private int minRpm = Integer.MAX_VALUE;
        private int maxRpm = Integer.MIN_VALUE;

        public Capture(int wanted, String cylinder) {
            this.wanted = wanted;
            this.cylinder = cylinder;
        }

        void add(double[] filteredLevels, int rpm) {
            if (isComplete())
                return;
            levels.add(filteredLevels);
            minRpm = Math.min(minRpm, rpm);
            maxRpm = Math.max(maxRpm, rpm);
        }

        public int size() {
            return levels.size();
        }

        public int getWanted() {
            return wanted;
        }

        public boolean isComplete() {
            return levels.size() >= wanted;
        }

        public String getCylinder() {
            return cylinder;
        }

        public int getMinRpm() {
            return minRpm;
        }

        public int getMaxRpm() {
            return maxRpm;
        }

        /**
         * @return PERCENTILE level at each candidate center frequency, or null if empty
         */
        public double[] getLevels() {
            if (levels.isEmpty())
                return null;

            double[] result = new double[CENTERS.length];
            double[] values = new double[levels.size()];
            for (int c = 0; c < CENTERS.length; c++) {
                for (int i = 0; i < values.length; i++)
                    values[i] = levels.get(i)[c];
                result[c] = percentile(values, PERCENTILE);
            }
            return result;
        }
    }

    public void add(Capture capture, KnockSpectrum spectrum) {
        capture.add(getFilteredLevels(spectrum), spectrum.rpm);
    }

    static double percentile(double[] values, double fraction) {
        double[] sorted = values.clone();
        Arrays.sort(sorted);
        int index = (int) Math.ceil(fraction * sorted.length) - 1;
        return sorted[Math.max(0, Math.min(sorted.length - 1, index))];
    }

    /**
     * @return index of the center frequency with the most difference between knock and clean
     */
    static int getBestIndex(double[] clean, double[] knock) {
        int best = 0;
        for (int i = 1; i < clean.length; i++) {
            if (knock[i] - clean[i] > knock[best] - clean[best])
                best = i;
        }
        return best;
    }
}
