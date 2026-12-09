// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.candlewebservice;

import com.dxfeed.event.TimeSeriesEvent;
import com.dxfeed.promise.Promise;
import com.dxfeed.sdk.system.IsolateResources;
import java.util.List;
import java.util.concurrent.Executor;

/**
 * A request of {@link HistoryEndpoint#getTimeSeriesPromise}: a task of an executor that runs the HTTP exchange on the
 * thread of the executor and completes the promise.
 *
 * <p>Cancelling the promise calls {@link #abort()}, which closes the socket of the connection (see
 * {@link HistoryConnectionAbort}): the blocked connect, handshake or read of the exchange then fails at once and frees
 * the thread. The abort does not block the cancelling thread. It does not end the resolution of the host name.
 *
 * <p>The promise is completed on the thread of the executor, after the exchange, so the handlers of
 * {@link Promise#whenDone} run there (or on the cancelling thread when the promise is cancelled).
 */
final class HistoryRequest<E extends TimeSeriesEvent<?>> implements Runnable {

    private final HistoryEndpoint endpoint;
    private final Class<? extends E> eventType;
    private final String address;
    private final Promise<List<E>> promise = new Promise<>();
    private final HistoryConnectionAbort abort = new HistoryConnectionAbort();

    HistoryRequest(final HistoryEndpoint endpoint, final Class<? extends E> eventType, final String address) {
        this.endpoint = endpoint;
        this.eventType = eventType;
        this.address = address;
    }

    /**
     * Submits the request to the executor and returns its promise: cancelling the promise aborts the request. A
     * rejected task completes the promise exceptionally.
     */
    Promise<List<E>> submit(final Executor executor) {
        promise.whenDone(done -> {
            if (done.isCancelled()) {
                abort.abort();
            }
        });
        IsolateResources.registerRequest(promise);

        try {
            executor.execute(this);
        } catch (final RuntimeException e) {
            promise.completeExceptionally(e);
        }

        return promise;
    }

    Promise<List<E>> promise() {
        return promise;
    }

    @Override
    public void run() {
        // A request cancelled before its task started makes no connection.
        if (abort.isAborted()) {
            return;
        }

        try {
            // complete() does nothing on a cancelled promise: a late result is dropped.
            promise.complete(endpoint.request(eventType, address, abort));
        } catch (final Throwable e) {
            // Also the failure of a cancelled request (its socket closed), which completeExceptionally() drops.
            promise.completeExceptionally(e);
        }
    }
}
