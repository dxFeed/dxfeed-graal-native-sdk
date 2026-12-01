// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.login;

import com.devexperts.auth.AuthToken;
import com.devexperts.logging.Logging;
import com.dxfeed.promise.Promise;

/**
 * A login request of a {@link NativeLoginHandler}: the promise that QDS got from {@code login(reason)}, which the
 * application completes with a token or fails ({@code dxfg_v4_LoginRequest_complete}/{@code _fail}), inside the call of
 * the native function or later from any thread. The first completion of the promise wins.
 */
public final class NativeLoginRequest {

    private static final Logging log = Logging.getLogging(NativeLoginRequest.class);

    private final NativeLoginHandler handler;
    private final Promise<AuthToken> promise;
    private final String reason;
    // The version of the current token of the handler when the request was made.
    private final long version;

    NativeLoginRequest(final NativeLoginHandler handler, final Promise<AuthToken> promise, final String reason,
            final long version) {
        this.handler = handler;
        this.promise = promise;
        this.reason = reason;
        this.version = version;
    }

    long getVersion() {
        return version;
    }

    /**
     * Completes the request with the token. The token also becomes the current token of the handler, unless the
     * current token was replaced after the request was made. A request that is already completed, failed or cancelled
     * (its connection closed) keeps its result.
     *
     * @param token The token, not {@code null}.
     */
    public void complete(final AuthToken token) {
        if (token == null) {
            throw new IllegalArgumentException("The token is null");
        }

        handler.requestCompleted(this, token);
        promise.complete(token);
    }

    /**
     * Fails the request. QDS 3.359 neither disconnects nor retries on a failed request: the connection stays without
     * data until the server closes it or the application reconnects. A request that is already done is not changed.
     *
     * @param message The message of the failure.
     */
    public void fail(final String message) {
        if (promise.isDone()) {
            return;
        }

        // The reason is the server's text, never a token.
        log.warn("The login request of the login handler `" + handler.getName() + "` failed: " + message
                + " (server reason: " + reason + ")");
        promise.completeExceptionally(new IllegalStateException("The login failed: " + message));
    }
}
