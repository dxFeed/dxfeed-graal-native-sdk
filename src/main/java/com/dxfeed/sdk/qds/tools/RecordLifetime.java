// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.qds.tools;

import com.devexperts.logging.Logging;
import com.devexperts.qd.qtp.MessageConnector;
import com.devexperts.qd.qtp.MessageConnectorListener;
import com.devexperts.qd.qtp.QDEndpoint;
import java.util.List;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.locks.Condition;
import java.util.concurrent.locks.ReentrantLock;

/**
 * The lifetime of a {@code Qds record} run, on a thread of its own that QD's {@code Tools} joins
 * ({@code mustWaitForThread}). It waits for the first of: the end of the sources (every connector is inactive, as a
 * {@code file:} connector becomes at the end of its file), the time limit, or an error of the tape. Then it stops the
 * connectors and waits for their reading threads, closes the tape (the writer writes the rest) and logs the counts.
 *
 * <p>The tool does not let {@code Tools} wait for its connectors: a socket connector stays active while it reconnects,
 * so after a tape error the run would go on against a broken tape.
 */
final class RecordLifetime implements Runnable, MessageConnectorListener {

    private static final Logging log = Logging.getLogging(RecordLifetime.class);

    private final QDEndpoint endpoint;
    private final TapeSink sink;
    private final RecordingAdapter.Factory factory;
    private final long stopAfterMillis; // 0: no limit
    private final long statPeriodMillis; // 0: no periodic log
    private final ReentrantLock lock = new ReentrantLock();
    private final Condition changed = lock.newCondition();
    private final Thread thread;

    private volatile String failure;

    RecordLifetime(final QDEndpoint endpoint, final TapeSink sink, final RecordingAdapter.Factory factory,
            final long stopAfterMillis, final long statPeriodMillis)
    {
        this.endpoint = endpoint;
        this.sink = sink;
        this.factory = factory;
        this.stopAfterMillis = stopAfterMillis;
        this.statPeriodMillis = statPeriodMillis;
        this.thread = new Thread(this, "QdsRecordLifetime");
    }

    Thread thread() {
        return thread;
    }

    /** The error that ends the run with a non-zero exit code, or {@code null}; known when the thread has ended. */
    String failure() {
        return failure;
    }

    /** Wakes the thread: the state of a connector or of the tape has changed. */
    void wake() {
        lock.lock();

        try {
            changed.signalAll();
        } finally {
            lock.unlock();
        }
    }

    @Override
    public void stateChanged(final MessageConnector connector) {
        wake();
    }

    void start(final List<MessageConnector> connectors) {
        for (final MessageConnector connector : connectors) {
            connector.addMessageConnectorListener(this);
        }

        thread.start();
    }

    @Override
    public void run() {
        final String reason;

        try {
            reason = await();
        } catch (final InterruptedException e) {
            Thread.currentThread().interrupt();
            stop("the run is interrupted");
            return;
        }

        stop(reason);
    }

    private String await() throws InterruptedException {
        final long start = System.nanoTime();
        long nextStat = statPeriodMillis > 0 ? start + TimeUnit.MILLISECONDS.toNanos(statPeriodMillis) : Long.MAX_VALUE;

        lock.lock();

        try {
            while (true) {
                if (sink.failure() != null) {
                    return "the tape failed";
                }

                if (endpoint.getConnectors().stream().noneMatch(MessageConnector::isActive)) {
                    return "the sources ended";
                }

                final long now = System.nanoTime();

                if (stopAfterMillis > 0 && now - start >= TimeUnit.MILLISECONDS.toNanos(stopAfterMillis)) {
                    return "the time limit (--stop-after) passed";
                }

                if (now >= nextStat) {
                    log.info("Records written: " + sink.recordsWritten());
                    nextStat += TimeUnit.MILLISECONDS.toNanos(statPeriodMillis);
                }

                // A connector listener or the tape wakes it; the poll is a fallback and the clock of the limits.
                changed.await(100, TimeUnit.MILLISECONDS);
            }
        } finally {
            lock.unlock();
        }
    }

    private void stop(final String reason) {
        log.info("Stopping: " + reason);

        for (final MessageConnector connector : endpoint.getConnectors()) {
            connector.removeMessageConnectorListener(this);

            try {
                connector.stopAndWait();
            } catch (final InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        }

        final String error = sink.close();

        for (final RecordingAdapter adapter : factory.adapters()) {
            final String dropped = adapter.getPeerDroppedRecordsStr();

            // The counts of the peer by contract ("0" when it dropped nothing).
            if (dropped != null && dropped.matches(".*[1-9].*")) {
                log.warn("The peer of " + adapter + " reported dropped records: " + dropped);
            }
        }

        log.info("Records written: " + sink.recordsWritten() + " to " + sink.address());

        if (error != null) {
            log.error("The tape failed: " + error);
            failure = error;
        }
    }
}
