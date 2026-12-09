// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.candlewebservice;

import java.util.concurrent.Executor;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.ThreadPoolExecutor;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

/**
 * The default executor of the history requests of the isolate: daemon threads "HistoryEndpoint-N", at most
 * {@value #MAX_THREADS} of them with a queue for further requests; an idle thread ends after 60 seconds. It is created
 * on the first request that needs it.
 */
public final class HistoryRequestPool {

    static final int MAX_THREADS = 16;

    private static ThreadPoolExecutor pool;

    private HistoryRequestPool() {
    }

    static synchronized Executor get() {
        if (pool == null) {
            final AtomicInteger index = new AtomicInteger();
            // There is no security manager since JDK 24, so the threads join the group of the creating thread.
            final ThreadGroup group = Thread.currentThread().getThreadGroup();

            pool = new ThreadPoolExecutor(MAX_THREADS, MAX_THREADS, 60, TimeUnit.SECONDS, new LinkedBlockingQueue<>(),
                    runnable -> {
                        final Thread thread = new Thread(group, runnable, "HistoryEndpoint-" + index.incrementAndGet());
                        thread.setDaemon(true);
                        return thread;
                    });
            pool.allowCoreThreadTimeOut(true);
        }

        return pool;
    }

    /**
     * Stops the pool, if there is one: the waiting requests are cancelled and the threads end once their requests end,
     * so they do not hold the tear-down of the isolate. An interrupt does not end a request that blocks in a socket
     * operation: {@link com.dxfeed.sdk.system.IsolateResources#closeAllAndAwaitTermination} cancels the requests in
     * flight first, which closes their connections. A later request creates a new pool.
     */
    public static void shutdown() {
        final ThreadPoolExecutor stopped;

        synchronized (HistoryRequestPool.class) {
            stopped = pool;
            pool = null;
        }

        if (stopped != null) {
            for (final Runnable task : stopped.shutdownNow()) {
                if (task instanceof HistoryRequest<?> request) {
                    request.promise().cancel();
                }
            }
        }
    }
}
