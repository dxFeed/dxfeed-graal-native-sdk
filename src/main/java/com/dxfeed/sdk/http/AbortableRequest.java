// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.http;

import com.dxfeed.promise.Promise;
import com.dxfeed.sdk.system.IsolateResources;
import java.io.IOException;
import java.util.concurrent.Executor;

/**
 * A request whose result is a promise: a task of an executor that runs the exchange on the thread of the executor and
 * completes the promise.
 *
 * <p>Cancelling the promise calls {@link ConnectionAbort#abort()}, which closes the socket of the connection: the
 * blocked connect, handshake or read of the exchange then fails at once and frees the thread. The abort does not block
 * the cancelling thread. It does not end the resolution of the host name.
 *
 * <p>The promise is completed on the thread of the executor, after the exchange, so the handlers of
 * {@link Promise#whenDone} run there (or on the cancelling thread when the promise is cancelled).
 *
 * @param <T> the type of the result
 */
public final class AbortableRequest<T> implements Runnable {

    /**
     * The exchange of a request: connects with {@link AbortableConnect}, reads the response and returns the result.
     */
    @FunctionalInterface
    public interface Exchange<T> {

        T run(ConnectionAbort abort) throws IOException;
    }

    private final Exchange<? extends T> exchange;
    private final Promise<T> promise = new Promise<>();
    private final ConnectionAbort abort = new ConnectionAbort();

    private AbortableRequest(final Exchange<? extends T> exchange) {
        this.exchange = exchange;
    }

    /**
     * Submits a request to the executor and returns its promise: cancelling the promise aborts the request. A rejected
     * task completes the promise exceptionally.
     */
    public static <T> Promise<T> submit(final Exchange<? extends T> exchange, final Executor executor) {
        final AbortableRequest<T> request = new AbortableRequest<>(exchange);
        final Promise<T> promise = request.promise;

        promise.whenDone(done -> {
            if (done.isCancelled()) {
                request.abort.abort();
            }
        });
        IsolateResources.registerRequest(promise);

        try {
            executor.execute(request);
        } catch (final RuntimeException e) {
            promise.completeExceptionally(e);
        }

        return promise;
    }

    void cancel() {
        promise.cancel();
    }

    @Override
    public void run() {
        // A request cancelled before its task started makes no connection.
        if (abort.isAborted()) {
            return;
        }

        try {
            // complete() does nothing on a cancelled promise: a late result is dropped.
            promise.complete(runAndClose());
        } catch (final Throwable e) {
            // Also the failure of a cancelled request (its socket closed), which completeExceptionally() drops.
            promise.completeExceptionally(e);
        }
    }

    private T runAndClose() throws IOException {
        try {
            return exchange.run(abort);
        } finally {
            abort.close();
        }
    }
}