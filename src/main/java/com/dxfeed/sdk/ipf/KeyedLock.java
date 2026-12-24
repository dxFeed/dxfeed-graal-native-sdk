// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.ipf;

import java.util.HashMap;
import java.util.Map;

/**
 * Runs the tasks of one key one at a time; the tasks of different keys do not wait for each other. A task
 * may run another one of its key on its thread.
 */
public final class KeyedLock {

    /**
     * A task that throws only the exceptions of its type.
     */
    @FunctionalInterface
    public interface Task<T, E extends Exception> {

        T call() throws E;
    }

    private final Map<String, Thread> owners = new HashMap<>();

    public <T, E extends Exception> T call(final String key, final Task<T, E> task) throws E {
        if (!lock(key)) {
            return task.call();
        }

        try {
            return task.call();
        } finally {
            unlock(key);
        }
    }

    // Returns false if the thread already has the key.
    private synchronized boolean lock(final String key) {
        if (owners.get(key) == Thread.currentThread()) {
            return false;
        }

        boolean interrupted = false;

        while (owners.putIfAbsent(key, Thread.currentThread()) != null) {
            try {
                wait();
            } catch (final InterruptedException e) {
                interrupted = true;
            }
        }

        if (interrupted) {
            Thread.currentThread().interrupt();
        }

        return true;
    }

    private synchronized void unlock(final String key) {
        owners.remove(key);
        notifyAll();
    }
}