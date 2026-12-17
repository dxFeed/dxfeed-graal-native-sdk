// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import java.lang.ref.Reference;
import java.lang.reflect.Field;
import java.util.Set;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.function.BooleanSupplier;
import org.junit.Test;

/**
 * {@link NativeUtils.Finalizer}: the registrations of dxfg_v4_Object_finalize ({@code createFinalizer}) and of the
 * finalize listeners ({@code register} and {@code remove}), run by the test instead of the daemon thread of the SDK.
 */
public class FinalizerTest {

    private static final long TIMEOUT_SECONDS = 10;

    private final NativeUtils.Finalizer finalizer = new NativeUtils.Finalizer();

    @Test
    public void aCreatedFinalizerRunsOnceAfterTheObjectIsCollected() throws Exception {
        final AtomicInteger runs = new AtomicInteger();
        createGarbageFinalizer(runs::incrementAndGet);
        assertEquals(1, registrations());

        assertTrue(awaitCondition(() -> {
            collect();
            return runs.get() == 1;
        }));
        assertEquals("a finalizer that has run is dropped", 0, registrations());

        collectForAWhile();
        assertEquals(1, runs.get());
    }

    @Test
    public void aRegistrationRemovedBeforeTheCollectionDoesNotRun() throws Exception {
        final AtomicInteger runs = new AtomicInteger();
        final Reference<Object> registration = registerGarbage(runs::incrementAndGet);

        finalizer.remove(registration);
        assertEquals(0, registrations());

        collectForAWhile();
        assertEquals(0, runs.get());
    }

    @Test
    public void aRegistrationRemovedAfterTheCollectionDoesNotRun() throws Exception {
        final AtomicInteger runs = new AtomicInteger();
        final Reference<Object> registration = registerGarbage(runs::incrementAndGet);

        // A phantom reference is cleared when it is enqueued: the registration is on its way to the queue.
        assertTrue(awaitCondition(() -> {
            System.gc();
            return registration.refersTo(null);
        }));
        finalizer.remove(registration);

        collectForAWhile();
        assertEquals(0, runs.get());
        assertEquals(0, registrations());
    }

    @Test
    public void removingTwiceDoesNothing() throws Exception {
        final Reference<Object> registration = registerGarbage(() -> {});

        finalizer.remove(registration);
        finalizer.remove(registration);

        assertEquals(0, registrations());
    }

    @Test
    public void aFinalizerThatThrowsIsDroppedToo() throws Exception {
        createGarbageFinalizer(() -> {
            throw new IllegalStateException("the finalizer fails");
        });

        assertTrue(awaitCondition(() -> {
            System.gc();
            try {
                finalizer.finalizeResources();
            } catch (final IllegalStateException e) {
                return true;
            }
            return false;
        }));
        assertEquals(0, registrations());

        collectForAWhile();
    }

    // The object is unreachable once the method returns.
    private void createGarbageFinalizer(final Runnable task) {
        finalizer.createFinalizer(new Object(), task);
    }

    // The object is unreachable once the method returns.
    private Reference<Object> registerGarbage(final Runnable task) {
        return finalizer.register(new Object(), task);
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

    private int registrations() throws ReflectiveOperationException {
        final Field holder = NativeUtils.Finalizer.class.getDeclaredField("holder");
        holder.setAccessible(true);
        return ((Set<?>) holder.get(finalizer)).size();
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
}
