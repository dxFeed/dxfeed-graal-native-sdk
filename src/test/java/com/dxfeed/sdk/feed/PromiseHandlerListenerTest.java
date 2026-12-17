// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.feed;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import com.dxfeed.promise.Promise;
import com.dxfeed.sdk.javac.NativeListener;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.function.BooleanSupplier;
import org.junit.Test;

/**
 * {@link PromiseHandlerListener} (dxfg_v4_PromiseHandler_new, dxfg_v4_Promise_whenDoneWithHandler,
 * dxfg_v4_Promise_whenDoneAsyncWithHandler) with Java promises. The native promise is not needed: the handler passes
 * it to {@link PromiseHandlerListener#call(DxfgPromise)} as is, so the tests pass null.
 */
public class PromiseHandlerListenerTest {

    private static final long TIMEOUT_SECONDS = 10;

    private static final class CountingHandler extends PromiseHandlerListener {
        final AtomicInteger calls = new AtomicInteger();
        volatile Runnable body = () -> {};

        @Override
        protected void call(final DxfgPromise promise) {
            calls.incrementAndGet();
            body.run();
        }
    }

    @Test
    public void theFunctionIsCalledForEachPromiseItWasGivenTo() {
        final CountingHandler handler = new CountingHandler();
        final Promise<Object> first = new Promise<>();
        final Promise<Object> second = new Promise<>();

        first.whenDone(handler.handlerFor(null));
        second.whenDone(handler.handlerFor(null));
        second.whenDone(handler.handlerFor(null));
        assertEquals(0, handler.calls.get());

        first.complete("first");
        second.cancel();
        assertEquals(3, handler.calls.get());

        final Promise<Object> done = Promise.completed("done");
        done.whenDone(handler.handlerFor(null));
        assertEquals("a done promise calls the function at once", 4, handler.calls.get());
    }

    @Test
    public void aDeactivatedHandlerIsNotCalled() {
        final CountingHandler handler = new CountingHandler();
        final Promise<Object> pending = new Promise<>();

        pending.whenDone(handler.handlerFor(null));
        handler.deactivate();
        pending.complete("result");
        assertEquals(0, handler.calls.get());

        // Given to a promise after the deactivation, also an already done one.
        Promise.completed("done").whenDone(handler.handlerFor(null));
        final Promise<Object> later = new Promise<>();
        later.whenDone(handler.handlerFor(null));
        later.completeExceptionally(new IllegalStateException("test"));
        assertEquals(0, handler.calls.get());
    }

    @Test
    public void aQueuedAsyncCallDoesNothingAfterTheDeactivation() {
        final CountingHandler handler = new CountingHandler();
        final List<Runnable> queue = new ArrayList<>();
        final Promise<Object> promise = new Promise<>();

        promise.whenDoneAsync(handler.handlerFor(null), queue::add);
        promise.complete("result");
        assertEquals("the call is queued on the executor", 1, queue.size());

        handler.deactivate();
        queue.forEach(Runnable::run);
        assertEquals(0, handler.calls.get());
    }

    @Test
    public void aQueuedAsyncCallRunsWhileTheHandlerIsActive() {
        final CountingHandler handler = new CountingHandler();
        final List<Runnable> queue = new ArrayList<>();
        final Promise<Object> promise = new Promise<>();

        promise.whenDoneAsync(handler.handlerFor(null), queue::add);
        promise.complete("result");
        queue.forEach(Runnable::run);
        assertEquals(1, handler.calls.get());
    }

    @Test
    public void deactivationWaitsForTheCallInProgress() throws Exception {
        final CountingHandler handler = new CountingHandler();
        final CountDownLatch entered = new CountDownLatch(1);
        final CountDownLatch released = new CountDownLatch(1);
        final Promise<Object> promise = new Promise<>();

        handler.body = () -> {
            entered.countDown();
            await(released);
        };
        promise.whenDone(handler.handlerFor(null));
        final Thread completing = start(() -> promise.complete("result"));
        assertTrue(entered.await(TIMEOUT_SECONDS, TimeUnit.SECONDS));

        final Thread deactivating = start(handler::deactivate);
        assertTrue("the deactivation waits for the call on the other thread",
            awaitCondition(() -> deactivating.getState() == Thread.State.WAITING));

        released.countDown();
        deactivating.join(TimeUnit.SECONDS.toMillis(TIMEOUT_SECONDS));
        completing.join(TimeUnit.SECONDS.toMillis(TIMEOUT_SECONDS));
        assertFalse(deactivating.isAlive());
        assertFalse(completing.isAlive());
        assertEquals(1, handler.calls.get());
    }

    @Test
    public void deactivationFromTheOwnCallDoesNotWait() {
        final CountingHandler handler = new CountingHandler();
        final Promise<Object> promise = new Promise<>();

        handler.body = handler::deactivate;
        promise.whenDone(handler.handlerFor(null));
        promise.whenDone(handler.handlerFor(null));
        promise.complete("result");
        assertEquals("the first call deactivates the handler, the second is not made", 1, handler.calls.get());
    }

    @Test
    public void theHandlerIsMutedLikeTheOtherListeners() {
        final CountingHandler handler = new CountingHandler();
        final Promise<Object> promise = new Promise<>();

        promise.whenDone(handler.handlerFor(null));
        NativeListener.runMuted(() -> promise.complete("result"));
        assertEquals(0, handler.calls.get());
        assertTrue(handler.isActive());
    }

    private static Thread start(final Runnable task) {
        final Thread thread = new Thread(task, "PromiseHandlerListenerTest");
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
