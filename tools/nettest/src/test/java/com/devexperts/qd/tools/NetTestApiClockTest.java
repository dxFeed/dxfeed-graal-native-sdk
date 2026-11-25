// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.devexperts.qd.tools;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import java.time.Instant;
import java.util.concurrent.TimeUnit;
import org.junit.After;
import org.junit.Test;

/** The anchoring of the tool's clock and the switch of the TimeSyncTracker. */
public class NetTestApiClockTest {
    private static final long MILLI = TimeUnit.MILLISECONDS.toNanos(1);

    @After
    public void clearProperties() {
        System.clearProperty(NetTestApi.TIME_SYNC_TRACKER_ENABLE_PROPERTY);
        System.clearProperty(NetTestApi.TIME_SYNC_TRACKER_DISABLE_PROPERTY);
    }

    /**
     * A wall clock that steps by 1 ms like Instant.now() on Windows; the monotonic clock advances by 10 ns per
     * reading. At the anchoring the clock takes the exact time of the edge, not the truncated reading.
     */
    @Test
    public void theClockAnchorsAtTheEdgeOfACoarseWallClock() {
        FakeTime time = new FakeTime(1_000_000_000_000L + 400_000L, 1_000_000_000_000L);
        NetTestApiClock clock = new NetTestApiClock(time::wall, time::monotonic, 1);
        // The true time is the monotonic one plus the epoch base: the clock must agree within the step of a reading.
        long error = clock.nanos() - time.trueNow();
        assertTrue("error " + error + " ns", Math.abs(error) <= 20);
    }

    /**
     * The thread stalls for 500 us at the first edge (the 5th monotonic reading lands past it), so the first attempt
     * places the edge about 250 us off; the next attempts are narrow and win.
     */
    @Test
    public void theNarrowestOfTheAttemptsWins() {
        FakeTime time = new FakeTime(1_000_000_000_000L + 999_000L, 1_000_000_000_000L);
        time.stallAt(5, 500_000);
        NetTestApiClock clock = new NetTestApiClock(time::wall, time::monotonic, NetTestApiClock.ATTEMPTS);
        long error = clock.nanos() - time.trueNow();
        assertTrue("error " + error + " ns", Math.abs(error) <= 20);
    }

    /** The same stall with one attempt: the error shows, so the test above depends on the choice of the attempt. */
    @Test
    public void oneAttemptKeepsTheErrorOfAStall() {
        FakeTime time = new FakeTime(1_000_000_000_000L + 999_000L, 1_000_000_000_000L);
        time.stallAt(5, 500_000);
        NetTestApiClock clock = new NetTestApiClock(time::wall, time::monotonic, 1);
        long error = clock.nanos() - time.trueNow();
        assertTrue("error " + error + " ns", Math.abs(error) > 100_000);
    }

    @Test
    public void aFrozenWallClockFallsBackToAPlainReading() {
        long[] monotonic = {0};
        NetTestApiClock clock = new NetTestApiClock(() -> 5_000_000_000L, () -> monotonic[0] += MILLI, 1);
        // No edge within the timeout: the offset is the frozen wall time minus the monotonic time of the last reading,
        // and the next reading is 1 ms later.
        assertEquals(5_000_000_000L + MILLI, clock.nanos());
    }

    @Test
    public void reanchoringFollowsAWallClockThatWasSet() {
        FakeTime time = new FakeTime(1_000_000_000_000L, 1_000_000_000_000L);
        NetTestApiClock clock = new NetTestApiClock(time::wall, time::monotonic, 1);
        time.epochBase += 3_000 * MILLI; // the system clock is set 3 s forward
        assertTrue(clock.nanos() < time.trueNow() - 2_000 * MILLI);
        clock.reanchor();
        long error = clock.nanos() - time.trueNow();
        assertTrue("error " + error + " ns", Math.abs(error) <= 20);
    }

    /** The system clock: no coarser than 10 us and within 50 ms of Instant.now() (a 15.6 ms timer is coarse). */
    @Test
    public void theSystemClockHasAFineResolution() {
        long previous = NetTestApiClock.epochNanos();
        long minStep = Long.MAX_VALUE;
        long end = System.nanoTime() + 20 * MILLI;
        while (System.nanoTime() < end) {
            long now = NetTestApiClock.epochNanos();
            if (now != previous) {
                minStep = Math.min(minStep, now - previous);
                previous = now;
            }
        }
        assertTrue("minimal step " + minStep + " ns", minStep < TimeUnit.MICROSECONDS.toNanos(10));
        Instant instant = Instant.now();
        long difference = NetTestApiClock.epochNanos() - (instant.getEpochSecond() * 1_000_000_000L + instant.getNano());
        assertTrue("difference " + difference + " ns", Math.abs(difference) < 50 * MILLI);
    }

    @Test
    public void theTimeSyncTrackerIsDisabledByDefault() {
        NetTestApi.disableTimeSyncTrackerByDefault();
        assertEquals("true", System.getProperty(NetTestApi.TIME_SYNC_TRACKER_DISABLE_PROPERTY));
    }

    @Test
    public void theEnablePropertyKeepsTheTimeSyncTracker() {
        System.setProperty(NetTestApi.TIME_SYNC_TRACKER_ENABLE_PROPERTY, "true");
        NetTestApi.disableTimeSyncTrackerByDefault();
        assertEquals(null, System.getProperty(NetTestApi.TIME_SYNC_TRACKER_DISABLE_PROPERTY));
    }

    @Test
    public void anExplicitDisableValueIsKept() {
        System.setProperty(NetTestApi.TIME_SYNC_TRACKER_DISABLE_PROPERTY, "yes");
        NetTestApi.disableTimeSyncTrackerByDefault();
        assertEquals("yes", System.getProperty(NetTestApi.TIME_SYNC_TRACKER_DISABLE_PROPERTY));
    }

    /**
     * The true time is {@code epochBase + monotonic}; the wall clock shows it truncated to 1 ms. Every monotonic
     * reading advances the time by 10 ns, so the wall clock reaches its next edge after some readings.
     */
    private static final class FakeTime {
        long epochBase;
        long monotonic;
        private int readings;
        private int stallReading;
        private long stallNanos;

        FakeTime(long trueStart, long monotonicStart) {
            this.monotonic = monotonicStart;
            this.epochBase = trueStart - monotonicStart;
        }

        /** The given monotonic reading (counting from 1) comes after a stall of the thread. */
        void stallAt(int reading, long nanos) {
            stallReading = reading;
            stallNanos = nanos;
        }

        long monotonic() {
            monotonic += 10;
            if (++readings == stallReading) {
                monotonic += stallNanos;
            }
            return monotonic;
        }

        long wall() {
            long now = epochBase + monotonic;
            return now - Math.floorMod(now, MILLI);
        }

        long trueNow() {
            return epochBase + monotonic;
        }
    }
}
