package com.rusefi.ui.knock;

import com.rusefi.FileLog;
import com.rusefi.ui.util.UiUtils;

import javax.swing.*;
import java.awt.*;

/**
 * Captures spectra without and with knock, and shows which knock filter frequency tells them apart best.
 */
class BandFinderPanel {
    private static final int DEFAULT_CAPTURE_SIZE = 100;

    private final JPanel content = new JPanel(new BorderLayout());
    private final BandFinder finder = new BandFinder();
    private final BandFinderView view = new BandFinderView();
    private final JLabel status = new JLabel(" ");
    private final SpinnerNumberModel captureSize = new SpinnerNumberModel(DEFAULT_CAPTURE_SIZE, 10, 2000, 10);
    private final JButton cleanButton = new JButton();
    private final JButton knockButton = new JButton();

    private BandFinder.Capture clean;
    private BandFinder.Capture knock;
    /**
     * The one of the two above being filled, or null
     */
    private BandFinder.Capture active;
    private double filterHz;
    private String cylinder = "All";

    BandFinderPanel() {
        cleanButton.addActionListener(e -> {
            if (active != null && active == clean) {
                stop();
            } else {
                clean = start();
            }
            update();
        });
        knockButton.addActionListener(e -> {
            if (active != null && active == knock) {
                stop();
            } else {
                knock = start();
            }
            update();
        });

        JButton clearButton = UiUtils.createClearButton();
        clearButton.addActionListener(e -> {
            clean = knock = active = null;
            update();
        });

        JButton saveImageButton = UiUtils.createSaveImageButton();
        saveImageButton.addActionListener(e ->
                UiUtils.saveImageWithPrompt(FileLog.getDate() + "_knock_band.png", content, view));

        JPanel upperPanel = new JPanel(new FlowLayout(FlowLayout.LEFT, 5, 0));
        upperPanel.add(new JLabel("Spectra per capture"));
        upperPanel.add(new JSpinner(captureSize));
        upperPanel.add(cleanButton);
        upperPanel.add(knockButton);
        upperPanel.add(clearButton);
        upperPanel.add(saveImageButton);

        content.add(upperPanel, BorderLayout.NORTH);
        content.add(view, BorderLayout.CENTER);
        content.add(status, BorderLayout.SOUTH);
        update();
    }

    JComponent getContent() {
        return content;
    }

    private BandFinder.Capture start() {
        active = new BandFinder.Capture(captureSize.getNumber().intValue(), cylinder);
        return active;
    }

    private void stop() {
        active = null;
    }

    /**
     * The spectrogram's cylinder choice, which decides what's captured from now on
     */
    void setCylinder(String cylinder) {
        this.cylinder = cylinder;
        // Don't mix cylinders in one capture
        if (active != null) {
            if (active == clean)
                clean = null;
            else
                knock = null;
            active = null;
            update();
        }
    }

    /**
     * Must be called on the AWT thread
     */
    void add(KnockSpectrum spectrum) {
        boolean isFilterChanged = filterHz != spectrum.filterHz;
        filterHz = spectrum.filterHz;
        if (active == null) {
            if (isFilterChanged)
                update();
            return;
        }

        finder.add(active, spectrum);
        if (active.isComplete())
            active = null;
        update();
    }

    private void update() {
        cleanButton.setText(active != null && active == clean ? "Stop" : "Capture clean");
        knockButton.setText(active != null && active == knock ? "Stop" : "Capture knocking");

        view.setData(clean == null ? null : clean.getLevels(), knock == null ? null : knock.getLevels(), filterHz);

        String text = describe("Clean", clean) + "     " + describe("Knocking", knock);
        if (clean != null && knock != null && !clean.getCylinder().equals(knock.getCylinder()))
            text += "     Different cylinders!";
        status.setText(text);
    }

    private String describe(String name, BandFinder.Capture capture) {
        if (capture == null)
            return name + ": none";

        StringBuilder text = new StringBuilder(name).append(": ");
        if (capture == active)
            text.append("capturing ").append(capture.size()).append("/").append(capture.getWanted());
        else
            text.append(capture.size()).append(" spectra");
        text.append(", cylinder ").append(capture.getCylinder());
        if (capture.size() > 0)
            text.append(", ").append(capture.getMinRpm()).append("-").append(capture.getMaxRpm()).append(" RPM");
        return text.toString();
    }
}
