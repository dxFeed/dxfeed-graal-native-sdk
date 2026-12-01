// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.login;

import com.devexperts.qd.qtp.MessageAdapterConnectionFactory;
import com.devexperts.qd.qtp.auth.QDLoginHandler;
import com.devexperts.qd.qtp.auth.QDLoginHandlerFactory;
import com.devexperts.util.InvalidFormatException;

/**
 * The factory of the QTP login handlers that the {@code login=callback:<name>} address property selects: it returns the
 * {@link NativeLoginHandler} registered under the name. QDS finds it through the SDK's service file
 * ({@code META-INF/services/com.devexperts.qd.qtp.auth.QDLoginHandlerFactory}) and asks it for every {@code login}
 * value, when a connect creates the connector of an address.
 */
public final class CallbackLoginHandlerFactory implements QDLoginHandlerFactory {

    /**
     * The prefix of the {@code login} values of this factory (compared ignoring case).
     */
    public static final String PREFIX = "callback:";

    @Override
    public QDLoginHandler createLoginHandler(final String login, final MessageAdapterConnectionFactory factory)
            throws InvalidFormatException {
        if (!login.regionMatches(true, 0, PREFIX, 0, PREFIX.length())) {
            return null;
        }

        final String name = login.substring(PREFIX.length());
        final NativeLoginHandler handler = LoginHandlerRegistry.find(name);

        if (handler == null) {
            throw new InvalidFormatException("No login handler named `" + name
                    + "` exists (dxfg_v4_LoginHandler_new) for login=" + login);
        }

        return handler;
    }
}
