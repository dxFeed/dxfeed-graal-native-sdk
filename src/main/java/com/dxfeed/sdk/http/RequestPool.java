// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.http;

import java.util.concurrent.Executor;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.ThreadPoolExecutor;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

/**
 * A default executor of the {@link AbortableRequest}s of the isolate: daemon threads "&lt;name&gt;-N", at most
 * {@value #MAX_THREADS} of them with a queue for further requests; an idle thread ends after 60 seconds. The threads
 * are created on the first request that needs them. Each kind of requests has a pool of its own, so one kind does not
 * wait for the other.
 */
public final class RequestPool {

    static final int MAX_THREADS = 16;

    /** The history requests: threads "HistoryEndpoint-N". */
    public static final RequestPool HISTORY = new RequestPool("HistoryEndpoint");

    /** The reads of the instrument profiles: threads "InstrumentProfileReader-N". */
    public static final RequestPool INSTRUMENT_PROFILES = new RequestPool("InstrumentProfileReader");

    private final String name;
    private ThreadPoolExecutor pool;

    private RequestPool(final String name) {
        this.name = name;
    }

    /** Returns the executor of the pool, creates it if there is none. */
    public synchronized Executor get() {
        if (pool == null) {
            final AtomicInteger index = new AtomicInteger();
            // There is no security manager since JDK 24, so the threads join the group of the creating thread.
            final ThreadGroup group = Thread.currentThread().getThreadGroup();

            pool = new ThreadPoolExecutor(MAX_THREADS, MAX_THREADS, 60, TimeUnit.SECONDS, new LinkedBlockingQueue<>(),
                    runnable -> {
                        final Thread thread = new Thread(group, runnable, name + "-" + index.incrementAndGet());
                        thread.setDaemon(true);
                        return thread;
                    });
            pool.allowCoreThreadTimeOut(true);
        }

        return pool;
    }

    /**
     * Stops the pools that were created: the waiting requests are cancelled and the threads end once their requests
     * end, so they do not hold the tear-down of the isolate. An interrupt does not end a request that blocks in a
     * socket operation: {@link com.dxfeed.sdk.system.IsolateResources#closeAllAndAwaitTermination} cancels the requests
     * in flight first, which closes their connections. A later request creates a new pool.
     */
    public static void shutdownAll() {
        HISTORY.shutdown();
        INSTRUMENT_PROFILES.shutdown();
    }

    private void shutdown() {
        final ThreadPoolExecutor stopped;

        synchronized (this) {
            stopped = pool;
            pool = null;
        }

        if (stopped != null) {
            for (final Runnable task : stopped.shutdownNow()) {
                if (task instanceof AbortableRequest<?> request) {
                    request.cancel();
                }
            }
        }
    }
}