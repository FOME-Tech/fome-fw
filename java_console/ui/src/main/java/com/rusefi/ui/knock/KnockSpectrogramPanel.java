package com.rusefi.ui.knock;

import com.devexperts.logging.Logging;
import com.rusefi.FileLog;
import com.rusefi.binaryprotocol.BinaryProtocol;
import com.rusefi.config.generated.Fields;
import com.rusefi.io.LinkManager;
import com.rusefi.ui.UIContext;
import com.rusefi.ui.util.UiUtils;

import javax.swing.*;
import java.awt.*;
import java.util.ArrayDeque;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;

import static com.devexperts.logging.Logging.getLogging;
import static com.rusefi.binaryprotocol.IoHelper.checkResponseCode;

/**
 * Rolling spectrogram of the knock sensor. The ECU only calculates spectra while this asks for them, so it only asks
 * while the tab is visible.
 * <p>
 * The ECU keeps one spectrum at a time, so this asks again as soon as each reply arrives: that gets up to one per knock
 * event, however fast the engine runs.
 */
public class KnockSpectrogramPanel {
    private static final Logging log = getLogging(KnockSpectrogramPanel.class);

    /**
     * Starts polling again after a pause, or when the tab is shown
     */
    private static final int POLL_RESTART_PERIOD_MS = 100;
    /**
     * After a reply with nothing new: don't keep the ECU and the link busy asking while the engine is slow or stopped
     */
    private static final int EMPTY_RETRY_MS = 2;
    /**
     * Retry time once nothing has arrived for IDLE_AFTER_MS, as with the engine stopped
     */
    private static final int IDLE_RETRY_MS = 40;
    private static final int IDLE_AFTER_MS = 1000;
    /**
     * The spectrogram is drawn this far behind, so that each column is complete before it's first shown, and moves at a
     * steady pace however the spectra arrive
     */
    private static final int DISPLAY_DELAY_MS = 100;
    private static final int DISPLAY_PERIOD_MS = 16;
    private static final ScheduledExecutorService RETRY = Executors.newSingleThreadScheduledExecutor(r -> {
        Thread thread = new Thread(r, "knock spectrum retry");
        thread.setDaemon(true);
        return thread;
    });
    private static final int NO_DATA_TIMEOUT_MS = 2000;
    private static final byte ANY_CYLINDER = (byte) 0xff;

    private static final int DEFAULT_MIN_DB = -60;
    private static final int DEFAULT_MAX_DB = 0;

    private final UIContext uiContext;
    private final JPanel content = new JPanel(new BorderLayout());
    private final SpectrogramView view = new SpectrogramView(DEFAULT_MIN_DB, DEFAULT_MAX_DB);
    private final JLabel status = new JLabel(" ");
    private final JComboBox<String> cylinder = new JComboBox<>();
    private final BandFinderPanel bandFinder = new BandFinderPanel();

    private boolean isPaused;
    private boolean isPollPending;
    private volatile long lastDataTimeMs;
    /**
     * When the spectra of the last second arrived, to show the rate
     */
    private final ArrayDeque<Long> recentTimesMs = new ArrayDeque<>();
    /**
     * Connection to an ECU that doesn't know the command. Don't keep asking, it logs an error each time.
     */
    private volatile BinaryProtocol unsupported;

    public KnockSpectrogramPanel(UIContext uiContext) {
        this.uiContext = uiContext;

        JButton pauseButton = UiUtils.createPauseButton();
        pauseButton.addActionListener(e -> {
            isPaused = !isPaused;
            UiUtils.setPauseButtonText(pauseButton, isPaused);
        });

        JButton clearButton = UiUtils.createClearButton();
        clearButton.addActionListener(e -> view.clear());

        JButton saveImageButton = UiUtils.createSaveImageButton();
        saveImageButton.addActionListener(e ->
                UiUtils.saveImageWithPrompt(FileLog.getDate() + "_knock_spectrogram.png", content, view));

        cylinder.addItem("All");
        for (int i = 1; i <= Fields.MAX_CYLINDER_COUNT; i++)
            cylinder.addItem(Integer.toString(i));
        // Don't mix cylinders that the user didn't ask for in to the picture
        cylinder.addActionListener(e -> {
            view.clear();
            bandFinder.setCylinder((String) cylinder.getSelectedItem());
        });

        SpinnerNumberModel minDb = new SpinnerNumberModel(DEFAULT_MIN_DB, -100, 20, 5);
        SpinnerNumberModel maxDb = new SpinnerNumberModel(DEFAULT_MAX_DB, -95, 25, 5);
        minDb.addChangeListener(e -> {
            if (minDb.getNumber().intValue() >= maxDb.getNumber().intValue())
                maxDb.setValue(minDb.getNumber().intValue() + 5);
            view.setRange(minDb.getNumber().intValue(), maxDb.getNumber().intValue());
        });
        maxDb.addChangeListener(e -> {
            if (maxDb.getNumber().intValue() <= minDb.getNumber().intValue())
                minDb.setValue(maxDb.getNumber().intValue() - 5);
            view.setRange(minDb.getNumber().intValue(), maxDb.getNumber().intValue());
        });

        JPanel upperPanel = new JPanel(new FlowLayout(FlowLayout.LEFT, 5, 0));
        upperPanel.add(clearButton);
        upperPanel.add(saveImageButton);
        upperPanel.add(pauseButton);
        upperPanel.add(new JLabel("Cylinder"));
        upperPanel.add(cylinder);
        upperPanel.add(new JLabel("Color range, dBv"));
        upperPanel.add(new JSpinner(minDb));
        upperPanel.add(new JLabel("to"));
        upperPanel.add(new JSpinner(maxDb));

        JPanel spectrogram = new JPanel(new BorderLayout());
        spectrogram.add(view, BorderLayout.CENTER);
        spectrogram.add(status, BorderLayout.SOUTH);

        JSplitPane split = new JSplitPane(JSplitPane.VERTICAL_SPLIT, spectrogram, bandFinder.getContent());
        split.setResizeWeight(0.5);
        split.setContinuousLayout(true);

        content.add(upperPanel, BorderLayout.NORTH);
        content.add(split, BorderLayout.CENTER);

        if (uiContext != null)
            new Timer(POLL_RESTART_PERIOD_MS, e -> poll()).start();

        // Not while paused, so the picture holds still
        new Timer(DISPLAY_PERIOD_MS, e -> {
            if (!isPaused && content.isShowing())
                view.setNow(System.currentTimeMillis() - DISPLAY_DELAY_MS);
        }).start();
    }

    public JComponent getContent() {
        return content;
    }

    /**
     * Must be called on the AWT thread
     */
    public void add(KnockSpectrum spectrum, long timeMs) {
        // One that was already on its way when the selection changed
        int selected = cylinder.getSelectedIndex() - 1;
        if (selected >= 0 && spectrum.cylinder != selected)
            return;

        lastDataTimeMs = timeMs;
        view.add(spectrum, timeMs);
        bandFinder.add(spectrum);

        recentTimesMs.addLast(timeMs);
        while (timeMs - recentTimesMs.peekFirst() >= 1000)
            recentTimesMs.removeFirst();

        int peak = spectrum.getPeakBin();
        status.setText(String.format("%d spectra/s. Latest: cylinder %d, channel %d, %d RPM, %d samples, peak %.1f dBv at %.1f kHz, FFT took %d us, sample rate %.1f kHz (measured %.1f)",
                recentTimesMs.size(), spectrum.cylinder + 1, spectrum.channel + 1, spectrum.rpm, spectrum.sampleCount,
                spectrum.getLevelDb(peak), peak * spectrum.binWidthHz / 1000, spectrum.computeTimeUs,
                spectrum.getSampleRate() / 1000, spectrum.measuredSampleRateHz / 1000));
    }

    private void poll() {
        if (isPaused || isPollPending || !content.isShowing())
            return;

        if (System.currentTimeMillis() - lastDataTimeMs > NO_DATA_TIMEOUT_MS && unsupported == null)
            status.setText("Waiting for the knock sensor: needs the engine running, and software knock enabled");

        int selected = cylinder.getSelectedIndex() - 1;
        byte[] request = {selected < 0 ? ANY_CYLINDER : (byte) selected};

        isPollPending = true;
        LinkManager linkManager = uiContext.getLinkManager();
        linkManager.submit(() -> {
            // Without a working connection, leave it to the slow timer
            Reply reply = Reply.FAILED;
            try {
                reply = request(linkManager.getCurrentStreamState(), request);
            } catch (RuntimeException e) {
                log.error("Knock spectrum: " + e, e);
            } finally {
                if (reply == Reply.NEW)
                    SwingUtilities.invokeLater(this::pollAgain);
                else if (reply == Reply.NOTHING_NEW)
                    RETRY.schedule(() -> SwingUtilities.invokeLater(this::pollAgain), getRetryMs(), TimeUnit.MILLISECONDS);
                else
                    SwingUtilities.invokeLater(() -> isPollPending = false);
            }
        });
    }

    private long getRetryMs() {
        return System.currentTimeMillis() - lastDataTimeMs > IDLE_AFTER_MS ? IDLE_RETRY_MS : EMPTY_RETRY_MS;
    }

    private void pollAgain() {
        isPollPending = false;
        poll();
    }

    /**
     * Runs on the communication thread
     */
    private enum Reply {
        NEW,
        NOTHING_NEW,
        FAILED,
    }

    private Reply request(BinaryProtocol bp, byte[] request) {
        if (bp == null || bp == unsupported)
            return Reply.FAILED;

        byte[] response = bp.executeCommand(Fields.TS_GET_KNOCK_SPECTRUM, request, "knock spectrum");

        if (checkResponseCode(response, (byte) Fields.TS_RESPONSE_UNRECOGNIZED_COMMAND)) {
            unsupported = bp;
            SwingUtilities.invokeLater(() -> status.setText("This ECU can't do a knock spectrogram, it needs an STM32F7 or H7"));
            return Reply.FAILED;
        }

        if (!checkResponseCode(response, (byte) Fields.TS_RESPONSE_OK))
            return Reply.FAILED;

        // Just the response code: nothing new
        if (response.length == 1)
            return Reply.NOTHING_NEW;

        KnockSpectrum spectrum = new KnockSpectrum(response);
        long timeMs = System.currentTimeMillis();
        SwingUtilities.invokeLater(() -> add(spectrum, timeMs));
        return Reply.NEW;
    }
}
