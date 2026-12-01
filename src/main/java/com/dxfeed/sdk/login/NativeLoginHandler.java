// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.login;

import com.devexperts.auth.AuthToken;
import com.devexperts.logging.Logging;
import com.devexperts.qd.qtp.auth.QDLoginHandler;
import com.dxfeed.promise.Promise;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.javac.NativeListener;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import org.graalvm.nativeimage.CurrentIsolate;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.VoidPointer;

/**
 * A QTP login handler that asks a native function for the tokens ({@code dxfg_v4_LoginHandler_new}), registered under a
 * name that {@code [login=callback:<name>]} selects (see {@link CallbackLoginHandlerFactory}).
 *
 * <p>The handler keeps a current token, which the initial token, {@link #setToken(AuthToken)} and the completed requests
 * set. QDS reads it ({@link #getAuthToken()}) in every new connection and on every server challenge and sends a changed
 * token without calling {@link #login(String)}; it calls {@code login} when there is no token or the server rejected the
 * one sent. A version counter orders the writes: a request sets the current token only if nothing replaced it since the
 * request was made, so a slow answer to an old request does not revert a newer token.
 *
 * <p>{@code login} calls the native function with a new request handle and the reason, between {@link #enter()} and
 * {@link #exit()} (a login is not an event delivery, so the muted scope is ignored). The deactivation (the last handle
 * released, {@code dxfg_v4_NativeListener_deactivate}) frees the name, fails the pending requests and makes
 * {@code login} fail at once; the current token stays, so a connection that holds the handler keeps sending it.
 */
public final class NativeLoginHandler extends NativeListener implements QDLoginHandler {

    private static final Logging log = Logging.getLogging(NativeLoginHandler.class);
    // The characters that the address parser would take for its own (with the white space).
    private static final String FORBIDDEN_NAME_CHARACTERS = "[](),";

    private final String name;
    private final DxfgLoginHandlerFunction function;
    private final VoidPointer userData;

    private final Object tokenLock = new Object();
    // Guarded by tokenLock.
    private AuthToken token;
    private long version;
    private boolean closed;
    private final Set<NativeLoginRequest> pending = new HashSet<>();

    private NativeLoginHandler(final String name, final AuthToken token, final DxfgLoginHandlerFunction function,
            final VoidPointer userData) {
        this.name = name;
        this.token = token;
        this.function = function;
        this.userData = userData;
    }

    /**
     * Creates a handler and registers it under the name.
     *
     * @param name     The name for {@code [login=callback:<name>]}: not empty, without white space and {@code [](),}.
     * @param token    The initial token or {@code null}.
     * @param function The native function.
     * @param userData The user data of the native function.
     * @return The new handler.
     * @throws IllegalArgumentException if the name is not valid or a handler with that name exists
     */
    static NativeLoginHandler create(final String name, final AuthToken token, final DxfgLoginHandlerFunction function,
            final VoidPointer userData) {
        checkName(name);

        final NativeLoginHandler handler = new NativeLoginHandler(name, token, function, userData);

        LoginHandlerRegistry.register(handler);

        return handler;
    }

    private static void checkName(final String name) {
        if (name.isEmpty()) {
            throw new IllegalArgumentException("The login handler name is empty");
        }

        for (int i = 0; i < name.length(); i++) {
            final char character = name.charAt(i);

            if (Character.isWhitespace(character) || FORBIDDEN_NAME_CHARACTERS.indexOf(character) >= 0) {
                throw new IllegalArgumentException("The login handler name `" + name
                        + "` contains white space or one of " + FORBIDDEN_NAME_CHARACTERS);
            }
        }
    }

    String getName() {
        return name;
    }

    /**
     * Replaces the current token; {@code null} clears it, so the next login goes through the native function.
     */
    public void setToken(final AuthToken token) {
        synchronized (tokenLock) {
            this.token = token;
            version++;
        }
    }

    @Override
    public AuthToken getAuthToken() {
        synchronized (tokenLock) {
            return token;
        }
    }

    /**
     * The current token and its version, which changes with every replacement of the token (also by the same value).
     *
     * @param token   The current token or {@code null}.
     * @param version The version of the current token.
     */
    record Current(AuthToken token, long version) {
    }

    /**
     * @return The current token and its version, read together.
     */
    Current current() {
        synchronized (tokenLock) {
            return new Current(token, version);
        }
    }

    @Override
    public Promise<AuthToken> login(final String reason) {
        final Promise<AuthToken> promise = new Promise<>();
        final NativeLoginRequest request;

        synchronized (tokenLock) {
            request = new NativeLoginRequest(this, promise, reason, version);

            if (!closed) {
                pending.add(request);
            }
        }

        promise.whenDone(done -> removePending(request));

        if (!enter()) {
            request.fail("the login handler is deactivated");

            return promise;
        }

        try {
            callNative(request, reason);
        } catch (final Throwable e) {
            // The connection must not lose its reader thread: the request fails, as QDS expects of a handler.
            log.error("The login handler `" + name + "` failed to call its function", e);
            request.fail("the call of the login handler function failed: " + e);
        } finally {
            exit();
        }

        return promise;
    }

    private void callNative(final NativeLoginRequest request, final String reason) {
        final CCharPointer nativeReason = NativeUtils.MAPPER_STRING.toNative(reason);

        try {
            // The application owns the request handle and releases it.
            function.invoke(CurrentIsolate.getCurrentThread(), NativeUtils.MAPPER_LOGIN_REQUEST.toNative(request),
                    nativeReason, userData);
        } finally {
            NativeUtils.MAPPER_STRING.release(nativeReason);
        }
    }

    // Sets the token of a completed request as the current one, unless the current token changed since the request.
    void requestCompleted(final NativeLoginRequest request, final AuthToken token) {
        synchronized (tokenLock) {
            if (request.getVersion() == version) {
                this.token = token;
                version++;
            }
        }
    }

    private void removePending(final NativeLoginRequest request) {
        synchronized (tokenLock) {
            pending.remove(request);
        }
    }

    @Override
    protected boolean ignoresMutedScope() {
        return true;
    }

    @Override
    protected void deactivated() {
        final List<NativeLoginRequest> requests;

        synchronized (tokenLock) {
            if (closed) {
                return;
            }

            closed = true;
            requests = new ArrayList<>(pending);
            pending.clear();
        }

        LoginHandlerRegistry.unregister(this);

        for (final NativeLoginRequest request : requests) {
            request.fail("the login handler is released");
        }
    }
}
