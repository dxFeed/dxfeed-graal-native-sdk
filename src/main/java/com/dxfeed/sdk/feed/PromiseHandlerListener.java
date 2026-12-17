// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.feed;

import com.dxfeed.promise.Promise;
import com.dxfeed.promise.PromiseHandler;
import com.dxfeed.sdk.javac.NativeListener;

/**
 * The listener of {@code dxfg_v4_PromiseHandler_new}: one native function that many promises call when they are done
 * ({@link #handlerFor(DxfgPromise)}). Its deactivation stops the calls and waits for a call in progress, including a
 * call already queued on the executor of {@code Promise.whenDoneAsync}: the gate is checked when the call runs.
 *
 * <p>A promise refers to its handlers until it is done, so the listener stays reachable while it is attached to a
 * pending promise.
 */
public abstract class PromiseHandlerListener extends NativeListener {

    /**
     * Calls the native function.
     *
     * @param promise The pointer that the caller gave when it attached the listener to the promise.
     */
    protected abstract void call(DxfgPromise promise);

    /**
     * @param promise The pointer to pass to the function: the caller's handle of the promise.
     * @return A new handler of the promise that calls the function while the listener is active. The check of
     *         {@link NativeListener#isMuted()} is part of the gate, as in the handlers of {@code dxfg_v4_Promise_whenDone}.
     */
    public PromiseHandler<Object> handlerFor(final DxfgPromise promise) {
        return new PromiseHandler<>() {
            @Override
            public void promiseDone(final Promise<?> ignoredPromise) {
                if (enter()) {
                    try {
                        call(promise);
                    } finally {
                        exit();
                    }
                }
            }
        };
    }
}
