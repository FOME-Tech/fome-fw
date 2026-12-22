package com.rusefi;

import org.junit.runner.Request;
import org.junit.runner.Result;
import org.junit.runner.Runner;
import org.junit.runner.notification.Failure;
import org.junit.runner.notification.RunListener;
import org.junit.runner.notification.RunNotifier;
import org.junit.runner.notification.StoppedByUserException;

import java.util.Set;

public class CmdJUnitRunner {
    /**
     * Set to run the whole suite whatever fails. By default the run stops at the first failure: every test runs on
     * one ECU without a reboot, so after one fails (a fatal, say, which every later test then reports too) the rest
     * mostly show its aftermath.
     */
    private static final String KEEP_GOING_ENV = "HW_CI_KEEP_GOING";

    public static void runHardwareTestAndExit(Class[] classes) {
        boolean isOk = runHardwareTest(classes);
        Set<Thread> threads = Thread.getAllStackTraces().keySet();
        System.out.println("Have we left any non-daemon threads?");
        System.out.printf("%-15s \t %-15s \t %-15s \t %s\n", "Name", "State", "Priority", "isDaemon");
        for (Thread t : threads) {
            System.out.printf("%-15s \t %-15s \t %-15d \t %s\n", t.getName(), t.getState(), t.getPriority(), t.isDaemon());
        }
        System.exit(isOk ? 0 : -1);
    }

    /**
     * @param classes
     * @return true if test is a SUCCESS, false if a FAILURE
     */
    public static boolean runHardwareTest(Class[] classes) {
        boolean keepGoing = System.getenv(KEEP_GOING_ENV) != null;

        Runner runner = Request.classes(classes).getRunner();
        int total = runner.testCount();

        RunNotifier notifier = new RunNotifier();
        Result result = new Result();
        notifier.addFirstListener(result.createListener());
        if (!keepGoing) {
            // Stops at the next test start; the failing test's @After methods still run
            notifier.addListener(new RunListener() {
                @Override
                public void testFailure(Failure failure) {
                    notifier.pleaseStop();
                }
            });
        }

        boolean stopped = false;
        notifier.fireTestRunStarted(runner.getDescription());
        try {
            runner.run(notifier);
        } catch (StoppedByUserException e) {
            stopped = true;
        }
        notifier.fireTestRunFinished(result);

        // Print a summary of tests run
        System.out.println("Ran " + result.getRunCount() + " of " + total + " tests.");
        System.out.println("Ignored " + result.getIgnoreCount() + " tests.");
        System.out.println("Failed " + result.getFailureCount() + " tests.");
        if (stopped) {
            System.out.println("Stopped at the first failure, " + (total - result.getRunCount() - result.getIgnoreCount())
                    + " tests not run. Set " + KEEP_GOING_ENV + "=1 to run them all.");
        }

        result.getFailures().forEach(f -> {
            System.out.println(f.toString());

            System.out.println("Test failed: " + f.getTestHeader() + " because " + f.getMessage());
            System.out.println("Exception:");

            f.getException().printStackTrace();
        });
        return result.getRunCount() > 0 && result.getFailureCount() == 0;
    }
}
