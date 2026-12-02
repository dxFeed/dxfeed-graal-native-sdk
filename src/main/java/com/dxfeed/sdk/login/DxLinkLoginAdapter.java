// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.login;

import com.devexperts.auth.AuthToken;
import com.devexperts.qd.dxlink.websocket.transport.TokenDxLinkLoginHandlerFactory;
import com.devexperts.qd.qtp.auth.QDLoginHandler;
import com.dxfeed.promise.Promise;

/**
 * The login handler of one {@code dxlink:} connector with {@code [login=callback:<name>]}: it answers the dxLink
 * {@code AUTH_STATE} requests with the tokens of a {@link NativeLoginHandler}.
 *
 * <p>The dxLink transport of QDS 3.359 sends a token only in answer to a login request: {@link #getAuthToken()} is always
 * {@code null}, as in QDS's own {@code dxlink:<token>} handler, because the channel must be set up first. A server sends
 * the same reason ({@code UNAUTHORIZED}) to a new connection and after it rejected a token, so the adapter cannot tell
 * them apart. It therefore sends each current token of the handler once without a call of the native function: a login
 * request goes through the function when the handler has no token or when the adapter already sent that same token
 * (the same version, see {@link NativeLoginHandler#current()}). A rejected token is thus never sent again by itself,
 * and a connection that connects again with an unchanged token costs one call.
 *
 * <p>The tokens are sent as dxLink tokens with the value of the handler's token ({@link AuthToken#getValue()}).
 */
final class DxLinkLoginAdapter implements QDLoginHandler {

    private static final String SCHEME = TokenDxLinkLoginHandlerFactory.DXLINK_AUTHORIZATION_SCHEME;
    // The version of no token: the versions of the handler start at 0.
    private static final long NONE = -1;

    private final NativeLoginHandler handler;

    private final Object lock = new Object();
    // Guarded by lock: the highest version of the handler's token that this adapter sent. The versions only grow, and
    // the current token is read outside the lock, so a concurrent request with an older reading never lowers it.
    private long sentVersion = NONE;

    DxLinkLoginAdapter(final NativeLoginHandler handler) {
        this.handler = handler;
    }

    @Override
    public AuthToken getAuthToken() {
        return null;
    }

    @Override
    public Promise<AuthToken> login(final String reason) {
        final NativeLoginHandler.Current current = handler.current();

        synchronized (lock) {
            if (current.token() != null && current.version() > sentVersion) {
                sentVersion = current.version();

                return Promise.completed(toDxLink(current.token()));
            }
        }

        final Promise<AuthToken> answer = handler.login(reason);
        final Promise<AuthToken> result = new Promise<>();

        answer.whenDone(done -> {
            if (done.hasResult()) {
                final AuthToken token = done.getResult();

                markSent(token);
                result.complete(toDxLink(token));
            } else {
                result.completeExceptionally(done.getException());
            }
        });
        // QDS cancels the promise when the connection closes: the request of the handler is not needed any more.
        result.whenDone(done -> {
            if (done.isCancelled()) {
                answer.cancel();
            }
        });

        return result;
    }

    // The token of an answered request is sent: if it became the current token, it is not sent again without a call.
    private void markSent(final AuthToken token) {
        final NativeLoginHandler.Current current = handler.current();

        if (current.token() == token) {
            synchronized (lock) {
                sentVersion = Math.max(sentVersion, current.version());
            }
        }
    }

    private static AuthToken toDxLink(final AuthToken token) {
        return AuthToken.createCustomToken(SCHEME, token.getValue());
    }
}
