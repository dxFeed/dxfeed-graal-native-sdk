// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.login;

import java.util.HashMap;
import java.util.Map;

/**
 * The login handlers of the isolate by their names (the static fields are per isolate), which
 * {@code [login=callback:<name>]} selects.
 */
final class LoginHandlerRegistry {

    // Guarded by the class.
    private static final Map<String, NativeLoginHandler> HANDLERS = new HashMap<>();

    private LoginHandlerRegistry() {
    }

    /**
     * Registers the handler under its name.
     *
     * @throws IllegalArgumentException if a handler with that name is registered
     */
    static synchronized void register(final NativeLoginHandler handler) {
        final NativeLoginHandler registered = HANDLERS.putIfAbsent(handler.getName(), handler);

        if (registered != null) {
            throw new IllegalArgumentException("A login handler named `" + handler.getName() + "` already exists");
        }
    }

    /**
     * Frees the name of the handler, if the name is still registered for that handler.
     */
    static synchronized void unregister(final NativeLoginHandler handler) {
        HANDLERS.remove(handler.getName(), handler);
    }

    /**
     * @return The handler registered under the name or {@code null}.
     */
    static synchronized NativeLoginHandler find(final String name) {
        return HANDLERS.get(name);
    }
}
