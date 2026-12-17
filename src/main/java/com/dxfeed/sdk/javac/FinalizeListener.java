// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.javac;

import com.dxfeed.sdk.NativeUtils;
import java.lang.ref.Reference;
import java.util.ArrayList;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;

/**
 * The listener of {@code dxfg_v4_FinalizeListener_new}: calls its native function after each object added with
 * {@link #add(Object)} is garbage collected. Its deactivation cancels the registrations that have not fired yet and
 * waits for a call in progress, so no call happens after it returns.
 *
 * <p>The registrations refer to the listener, so the listener stays reachable while one of them is pending.
 */
public abstract class FinalizeListener extends NativeListener {

    private final NativeUtils.Finalizer finalizer;
    // The registrations that have not fired yet.
    private final Set<Registration> registrations = ConcurrentHashMap.newKeySet();

    /**
     * @param finalizer The finalizer that watches the objects ({@code NativeUtils.FINALIZER} for the SDK).
     */
    protected FinalizeListener(final NativeUtils.Finalizer finalizer) {
        this.finalizer = finalizer;
    }

    /**
     * Calls the native function: once for each object added with {@link #add(Object)} and collected while the
     * listener is active.
     */
    protected abstract void call();

    // A finalizer never runs inside a task of an event queue, and dxfg_v4_Object_finalize did not check the scope.
    @Override
    protected boolean ignoresMutedScope() {
        return true;
    }

    /**
     * Calls the function after the object is garbage collected, unless the listener is deactivated before. An object
     * added to a deactivated listener is not watched.
     */
    public void add(final Object object) {
        final Registration registration = new Registration();
        registrations.add(registration);
        registration.reference = finalizer.register(object, registration);
        Reference.reachabilityFence(object);

        // deactivated() may have run before the reference was set: it could not cancel this registration then.
        if (!isActive()) {
            cancel(registration);
        }
    }

    /**
     * @return The number of the registrations that have not fired and are not cancelled.
     */
    int pendingRegistrations() {
        return registrations.size();
    }

    @Override
    protected void deactivated() {
        // NativeListener registers the listener before the fields of this class are set: deactivateAll() on another
        // thread may come here first. There is nothing to cancel then, and add() checks isActive() after registering.
        if (registrations == null) {
            return;
        }

        for (final Registration registration : new ArrayList<>(registrations)) {
            cancel(registration);
        }
    }

    private void cancel(final Registration registration) {
        registrations.remove(registration);
        final Reference<Object> reference = registration.reference;
        if (reference != null) {
            finalizer.remove(reference);
        }
    }

    // Refers to the listener, never to the watched object.
    private final class Registration implements Runnable {
        volatile Reference<Object> reference;

        @Override
        public void run() {
            try {
                if (enter()) {
                    try {
                        call();
                    } finally {
                        exit();
                    }
                }
            } finally {
                registrations.remove(this);
            }
        }
    }
}
