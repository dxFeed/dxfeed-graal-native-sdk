// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.javac;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import com.dxfeed.sdk.NativeUtils;
import java.lang.reflect.Field;
import java.util.Set;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.function.BooleanSupplier;
import org.junit.Test;

/**
 * {@link FinalizeListener} (dxfg_v4_FinalizeListener_new, dxfg_v4_Object_finalizeWithListener) with a finalizer of its
 * own, run by the test instead of the daemon thread of the SDK.
 */
public class FinalizeListenerTest {

    private static final long TIMEOUT_SECONDS = 10;

    private final NativeUtils.Finalizer finalizer = new NativeUtils.Finalizer();

    private final class CountingListener extends FinalizeListener {
        final AtomicInteger calls = new AtomicInteger();
        volatile Runnable body = () -> {};

        CountingListener() {
            super(finalizer);
        }

        @Override
        protected void call() {
            calls.incrementAndGet();
            body.run();
        }
    }

    @Test
    public void theFunctionIsCalledOnceForEachCollectedObject() throws Exception {
        final CountingListener listener = new CountingListener();

        addGarbage(listener);
        addGarbage(listener);
        assertEquals(2, listener.pendingRegistrations());

        assertTrue(awaitCondition(() -> {
            collect();
            return listener.calls.get() == 2;
        }));
        assertEquals("a fired registration is dropped", 0, listener.pendingRegistrations());
        assertEquals(0, finalizerRegistrations());

        collect();
        assertEquals(2, listener.calls.get());
    }

    @Test
    public void deactivationCancelsThePendingRegistrations() throws Exception {
        final CountingListener listener = new CountingListener();
        Object watched = new Object();

        listener.add(watched);
        listener.add(watched);
        assertEquals(2, listener.pendingRegistrations());
        assertEquals(2, finalizerRegistrations());

        listener.deactivate();
        assertEquals(0, listener.pendingRegistrations());
        assertEquals("the registrations are removed from the finalizer", 0, finalizerRegistrations());

        // Idempotent: a second deactivation (e.g. dxfg_v4_NativeListener_deactivate and then the release of the last
        // handle) finds nothing to cancel.
        listener.deactivate();
        assertEquals(0, finalizerRegistrations());

        watched = null;
        collectForAWhile();
        assertEquals(0, listener.calls.get());
    }

    @Test
    public void aRegistrationCollectedBeforeTheDeactivationIsNotRun() throws Exception {
        final CountingListener listener = new CountingListener();
        final NativeUtils.Finalizer other = new NativeUtils.Finalizer();
        final CountDownLatch otherCollected = new CountDownLatch(1);

        // The same object in another finalizer tells when the object is collected and its reference enqueued.
        addGarbage(listener, other, otherCollected::countDown);
        assertTrue(awaitCondition(() -> {
            System.gc();
            other.finalizeResources();
            return otherCollected.getCount() == 0;
        }));

        listener.deactivate();
        finalizer.finalizeResources();
        assertEquals(0, listener.calls.get());
        assertEquals(0, finalizerRegistrations());
    }

    @Test
    public void anObjectAddedToADeactivatedListenerIsNotWatched() throws Exception {
        final CountingListener listener = new CountingListener();

        listener.deactivate();
        addGarbage(listener);
        assertEquals(0, listener.pendingRegistrations());
        assertEquals(0, finalizerRegistrations());

        collectForAWhile();
        assertEquals(0, listener.calls.get());
    }

    @Test
    public void deactivationWaitsForTheCallInProgress() throws Exception {
        final CountingListener listener = new CountingListener();
        final CountDownLatch entered = new CountDownLatch(1);
        final CountDownLatch released = new CountDownLatch(1);

        listener.body = () -> {
            entered.countDown();
            await(released);
        };
        addGarbage(listener);
        final Thread finalizerThread = start(() -> {
            while (entered.getCount() > 0) {
                collect();
            }
        });
        assertTrue(entered.await(TIMEOUT_SECONDS, TimeUnit.SECONDS));

        final Thread deactivating = start(listener::deactivate);
        assertTrue("the deactivation waits for the call on the other thread",
            awaitCondition(() -> deactivating.getState() == Thread.State.WAITING));

        released.countDown();
        deactivating.join(TimeUnit.SECONDS.toMillis(TIMEOUT_SECONDS));
        finalizerThread.join(TimeUnit.SECONDS.toMillis(TIMEOUT_SECONDS));
        assertFalse(deactivating.isAlive());
        assertFalse(finalizerThread.isAlive());
        assertEquals(1, listener.calls.get());
    }

    @Test
    public void deactivationFromTheOwnCallDoesNotWait() throws Exception {
        final CountingListener listener = new CountingListener();

        listener.body = listener::deactivate;
        addGarbage(listener);
        addGarbage(listener);

        assertTrue(awaitCondition(() -> {
            collect();
            return listener.calls.get() == 1 && listener.pendingRegistrations() == 0;
        }));
        collectForAWhile();
        assertEquals("the first call cancels the second registration", 1, listener.calls.get());
    }

    // NativeListener registers the listener before the fields of FinalizeListener are set, so deactivateAll() on
    // another thread may deactivate it in between; the test recreates that state with reflection.
    @Test
    public void deactivationBeforeTheFieldsAreSetDoesNotFail() throws Exception {
        final CountingListener listener = new CountingListener();
        final Field registrations = FinalizeListener.class.getDeclaredField("registrations");
        registrations.setAccessible(true);
        registrations.set(listener, null);

        listener.deactivate();

        assertFalse(listener.isActive());
        assertEquals(0, listener.calls.get());
    }

    // The object is unreachable once the method returns.
    private static void addGarbage(final FinalizeListener listener) {
        listener.add(new Object());
    }

    private static void addGarbage(
            final FinalizeListener listener,
            final NativeUtils.Finalizer other,
            final Runnable otherTask
    ) {
        final Object object = new Object();
        listener.add(object);
        other.register(object, otherTask);
    }

    private void collect() {
        System.gc();
        finalizer.finalizeResources();
    }

    private void collectForAWhile() throws InterruptedException {
        for (int i = 0; i < 5; i++) {
            collect();
            Thread.sleep(10);
        }
    }

    private int finalizerRegistrations() throws ReflectiveOperationException {
        final Field holder = NativeUtils.Finalizer.class.getDeclaredField("holder");
        holder.setAccessible(true);
        return ((Set<?>) holder.get(finalizer)).size();
    }

    private static Thread start(final Runnable task) {
        final Thread thread = new Thread(task, "FinalizeListenerTest");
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
