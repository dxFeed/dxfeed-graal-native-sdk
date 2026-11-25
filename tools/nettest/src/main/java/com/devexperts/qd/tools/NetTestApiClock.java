// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.devexperts.qd.tools;

import java.time.Instant;
import java.util.concurrent.TimeUnit;
import java.util.function.LongSupplier;

/**
 * The wall clock of the tool with the resolution of {@link System#nanoTime()}.
 *
 * <p>{@link Instant#now()} alone is not precise enough: on Windows it steps by about 1 ms, so a receive time read from
 * it is truncated to the last tick and the lag reads about 0.5 ms low on average. The clock therefore anchors the wall
 * clock at a tick edge, where its value is exact, and counts from there with {@code nanoTime}. A daemon thread
 * re-anchors it every {@link #REANCHOR_PERIOD_NANOS}, so the drift of {@code nanoTime} against the wall clock and the
 * corrections of the system clock reach the tool within that period.
 */
final class NetTestApiClock {
    private static final long NANOS_PER_SECOND = 1_000_000_000L;

    /** How often the system clock is re-anchored. */
    static final long REANCHOR_PERIOD_NANOS = TimeUnit.SECONDS.toNanos(10);

    /** How long one anchoring waits for a tick edge before it falls back to a plain reading. */
    static final long EDGE_TIMEOUT_NANOS = TimeUnit.MILLISECONDS.toNanos(100);

    /**
     * The attempts of one anchoring; the narrowest one wins, so a thread preempted at one edge does not spoil the
     * offset until the next re-anchoring.
     */
    static final int ATTEMPTS = 3;

    private static final NetTestApiClock SYSTEM = startSystemClock();

    private final LongSupplier wallNanos;
    private final LongSupplier monotonicNanos;
    private volatile long offset; // the wall clock minus the monotonic one, in nanoseconds

    NetTestApiClock(LongSupplier wallNanos, LongSupplier monotonicNanos, int attempts) {
        this.wallNanos = wallNanos;
        this.monotonicNanos = monotonicNanos;
        offset = measureOffset(attempts);
    }

    /** The wall clock in nanoseconds since the epoch. */
    static long epochNanos() {
        return SYSTEM.nanos();
    }

    /** The wall clock of this instance in nanoseconds since the epoch. */
    long nanos() {
        return monotonicNanos.getAsLong() + offset;
    }

    /** Anchors the clock again. */
    void reanchor() {
        offset = measureOffset(ATTEMPTS);
    }

    /**
     * Returns the offset of the narrowest of the attempts. One attempt reads the wall clock until its value changes:
     * at that edge the new value is the exact time, and the edge lies between the monotonic readings around the last
     * unchanged and the first changed reading. Without an edge within {@link #EDGE_TIMEOUT_NANOS} (a frozen clock)
     * the attempt takes a plain reading.
     */
    private long measureOffset(int attempts) {
        long bestOffset = 0;
        long bestWidth = Long.MAX_VALUE;
        for (int i = 0; i < attempts; i++) {
            long start = monotonicNanos.getAsLong();
            long first = wallNanos.getAsLong();
            long lastBefore = start;
            long lastAfter = monotonicNanos.getAsLong();
            while (true) {
                long before = monotonicNanos.getAsLong();
                long wall = wallNanos.getAsLong();
                long after = monotonicNanos.getAsLong();
                if (wall != first) {
                    long width = after - lastBefore;
                    if (width < bestWidth) {
                        bestWidth = width;
                        bestOffset = wall - (lastAfter + (before - lastAfter) / 2);
                    }
                    break;
                }
                if (after - start > EDGE_TIMEOUT_NANOS) {
                    if (bestWidth == Long.MAX_VALUE) {
                        bestOffset = wall - after;
                    }
                    break;
                }
                lastBefore = before;
                lastAfter = after;
            }
        }
        return bestOffset;
    }

    private static long instantNanos() {
        Instant now = Instant.now();
        return now.getEpochSecond() * NANOS_PER_SECOND + now.getNano();
    }

    private static NetTestApiClock startSystemClock() {
        NetTestApiClock clock = new NetTestApiClock(NetTestApiClock::instantNanos, System::nanoTime, ATTEMPTS);
        Thread thread = new Thread(() -> {
            try {
                while (true) {
                    TimeUnit.NANOSECONDS.sleep(REANCHOR_PERIOD_NANOS);
                    clock.reanchor();
                }
            } catch (InterruptedException e) {
                // The JVM is going away: the daemon thread ends.
            }
        }, "NetTestApi-clock");
        thread.setDaemon(true);
        thread.start();
        return clock;
    }
}
