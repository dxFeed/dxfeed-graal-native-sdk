// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.schedule;

import com.dxfeed.sdk.javac.NativeListener;

/**
 * The function of a day or session filter as a listener ({@code dxfg_v4_DayFilterListener_new},
 * {@code dxfg_v4_SessionFilterListener_new}): the filters made with it call {@link #test(Object)}. Its deactivation
 * stops the calls and waits for a call in progress; after it a test fails instead of rejecting the value, so a search
 * that uses the filter fails visibly rather than skipping the days or sessions.
 *
 * @param <T> The tested value: {@code Day} or {@code Session}.
 */
public abstract class FilterListener<T> extends NativeListener {

    FilterListener() {
    }

    /**
     * Calls the native function.
     *
     * @return {@code true} if the function accepts the value.
     */
    protected abstract boolean call(T value);

    /**
     * Tests the value with the native function.
     *
     * @return {@code true} if the function accepts the value.
     * @throws IllegalStateException If the listener is deactivated.
     */
    public final boolean test(final T value) {
        if (!enter()) {
            throw new IllegalStateException(
                    "The filter listener is deactivated (dxfg_v4_NativeListener_deactivate or the release of its last "
                            + "handle): the filter cannot test anymore");
        }

        try {
            return call(value);
        } finally {
            exit();
        }
    }

    // A search never runs inside a task of an event queue, and the filters with user data did not check the scope.
    @Override
    protected boolean ignoresMutedScope() {
        return true;
    }
}
