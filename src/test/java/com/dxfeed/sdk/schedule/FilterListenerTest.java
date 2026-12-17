// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.schedule;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;

import com.dxfeed.sdk.javac.NativeListener;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.function.BooleanSupplier;
import org.junit.Test;

/**
 * {@link FilterListener} (dxfg_v4_DayFilterListener_new, dxfg_v4_SessionFilterListener_new): a deactivated listener
 * fails the test instead of rejecting the value.
 */
public class FilterListenerTest {

    private static final long TIMEOUT_SECONDS = 10;

    private static final class EvenFilter extends FilterListener<Integer> {
        final AtomicInteger calls = new AtomicInteger();
        volatile Runnable body = () -> {};

        @Override
        protected boolean call(final Integer value) {
            calls.incrementAndGet();
            body.run();
            return value % 2 == 0;
        }
    }

    @Test
    public void anActiveListenerAnswersWithItsFunction() {
        final EvenFilter filter = new EvenFilter();

        assertTrue(filter.test(2));
        assertFalse(filter.test(3));
        assertEquals(2, filter.calls.get());
    }

    @Test
    public void aDeactivatedListenerThrowsInsteadOfRejecting() {
        final EvenFilter filter = new EvenFilter();

        filter.deactivate();
        final IllegalStateException e = assertThrows(IllegalStateException.class, () -> filter.test(2));
        assertTrue(e.getMessage(), e.getMessage().contains("deactivated"));
        assertEquals(0, filter.calls.get());
    }

    @Test
    public void aMutedScopeDoesNotStopTheFilter() {
        final EvenFilter filter = new EvenFilter();
        final boolean[] accepted = new boolean[1];

        // A search may run inside a task of an event queue: a filter is not a delivery.
        NativeListener.runMuted(() -> accepted[0] = filter.test(4));
        assertTrue(accepted[0]);
        assertEquals(1, filter.calls.get());
    }

    @Test
    public void deactivationWaitsForTheCallInProgress() throws Exception {
        final EvenFilter filter = new EvenFilter();
        final CountDownLatch entered = new CountDownLatch(1);
        final CountDownLatch released = new CountDownLatch(1);

        filter.body = () -> {
            entered.countDown();
            await(released);
        };
        final Thread searching = start(() -> filter.test(2));
        assertTrue(entered.await(TIMEOUT_SECONDS, TimeUnit.SECONDS));

        final Thread deactivating = start(filter::deactivate);
        assertTrue("the deactivation waits for the call on the other thread",
            awaitCondition(() -> deactivating.getState() == Thread.State.WAITING));

        released.countDown();
        deactivating.join(TimeUnit.SECONDS.toMillis(TIMEOUT_SECONDS));
        searching.join(TimeUnit.SECONDS.toMillis(TIMEOUT_SECONDS));
        assertFalse(deactivating.isAlive());
        assertFalse(searching.isAlive());
        assertThrows(IllegalStateException.class, () -> filter.test(2));
        assertEquals(1, filter.calls.get());
    }

    private static Thread start(final Runnable task) {
        final Thread thread = new Thread(task, "FilterListenerTest");
        thread.setDaemon(true);
        thread.start();
        return thread;
    }

    private static boolean awaitCondition(final BooleanSupplier condition) throws InterruptedException {
        final long deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(TIMEOUT_SECONDS);
        while (!condition.getAsBoolean()) {
            if (System.nanoTime() - deadline > 0) {
                return false;
            }
            Thread.sleep(1);
        }
        return true;
    }

    private static void await(final CountDownLatch latch) {
        try {
            latch.await();
        } catch (final InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }
}
