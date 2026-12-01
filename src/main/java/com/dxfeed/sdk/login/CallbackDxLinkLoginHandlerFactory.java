// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.login;

import com.devexperts.qd.dxlink.websocket.application.DxLinkWebSocketApplicationConnectionFactory;
import com.devexperts.qd.dxlink.websocket.transport.DxLinkLoginHandlerFactory;
import com.devexperts.qd.qtp.auth.QDLoginHandler;
import com.devexperts.util.InvalidFormatException;

/**
 * The factory of the dxLink login handlers that the {@code login=callback:<name>} property of a {@code dxlink:} address
 * selects: it wraps the {@link NativeLoginHandler} registered under the name in a {@link DxLinkLoginAdapter}, one per
 * connector. QDS finds it through the SDK's service file
 * ({@code META-INF/services/com.devexperts.qd.dxlink.websocket.transport.DxLinkLoginHandlerFactory}); the dxLink
 * transport does not ask the QTP factories ({@link CallbackLoginHandlerFactory}).
 */
public final class CallbackDxLinkLoginHandlerFactory implements DxLinkLoginHandlerFactory {

    @Override
    public QDLoginHandler createLoginHandler(final String login,
            final DxLinkWebSocketApplicationConnectionFactory factory) throws InvalidFormatException {
        final String prefix = CallbackLoginHandlerFactory.PREFIX;

        if (!login.regionMatches(true, 0, prefix, 0, prefix.length())) {
            return null;
        }

        final String name = login.substring(prefix.length());
        final NativeLoginHandler handler = LoginHandlerRegistry.find(name);

        if (handler == null) {
            throw new InvalidFormatException("No login handler named `" + name
                    + "` exists (dxfg_v4_LoginHandler_new) for login=" + login);
        }

        return new DxLinkLoginAdapter(handler);
    }
}
