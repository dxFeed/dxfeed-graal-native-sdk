// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.login;

import com.devexperts.auth.AuthToken;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.javac.DxfgAuthToken;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CConst;
import org.graalvm.nativeimage.c.type.VoidPointer;
import org.graalvm.nativeimage.c.type.WordPointer;
import org.graalvm.word.PointerBase;

/**
 * The functions of the login handlers in dxfg_v4_endpoint.h (experimental): a handler that an address selects with
 * {@code [login=callback:<name>]}, its current token and its login requests.
 */
@CContext(LoginDirectives.class)
public final class LoginHandlerV4Native {

    private LoginHandlerV4Native() {
    }

    @CEntryPoint(
            name = "dxfg_v4_LoginHandler_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_LoginHandler_new(
            final IsolateThread ignoredThread,
            final @CConst CCharPointer name,
            final DxfgAuthToken initialToken,
            final DxfgLoginHandlerFunction userFunc,
            final VoidPointer userData,
            @DxfgOut final WordPointer handler
    ) {
        checkPointer(handler, "handler");
        checkPointer(name, "name");

        if (userFunc.isNull()) {
            throw new IllegalArgumentException("The `user_func` function is null");
        }

        final AuthToken token = NativeUtils.MAPPER_AUTH_TOKEN.toJava(initialToken);
        final NativeLoginHandler loginHandler = NativeLoginHandler.create(NativeUtils.MAPPER_STRING.toJava(name), token,
                userFunc, userData);
        final DxfgLoginHandlerHandle handle;

        try {
            handle = NativeUtils.MAPPER_LOGIN_HANDLER.toNative(loginHandler);
        } catch (final RuntimeException | Error e) {
            // No handle, so no release would free the name.
            loginHandler.deactivate();
            throw e;
        }

        handler.write(handle);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_LoginHandler_setToken",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_LoginHandler_setToken(
            final IsolateThread ignoredThread,
            final DxfgLoginHandlerHandle handler,
            final DxfgAuthToken token
    ) {
        checkHandle(handler, "handler");

        NativeUtils.MAPPER_LOGIN_HANDLER.toJava(handler).setToken(NativeUtils.MAPPER_AUTH_TOKEN.toJava(token));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_LoginRequest_complete",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_LoginRequest_complete(
            final IsolateThread ignoredThread,
            final DxfgLoginRequestHandle request,
            final DxfgAuthToken token
    ) {
        checkHandle(request, "request");
        checkHandle(token, "token");

        NativeUtils.MAPPER_LOGIN_REQUEST.toJava(request).complete(NativeUtils.MAPPER_AUTH_TOKEN.toJava(token));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_LoginRequest_fail",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_LoginRequest_fail(
            final IsolateThread ignoredThread,
            final DxfgLoginRequestHandle request,
            final @CConst CCharPointer message
    ) {
        checkHandle(request, "request");

        final String text = NativeUtils.MAPPER_STRING.toJava(message);

        NativeUtils.MAPPER_LOGIN_REQUEST.toJava(request).fail(text == null ? "no message" : text);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    private static void checkPointer(final PointerBase pointer, final String name) {
        if (pointer.isNull()) {
            throw new IllegalArgumentException("The `" + name + "` pointer is null");
        }
    }

    private static void checkHandle(final PointerBase handle, final String name) {
        if (handle.isNull()) {
            throw new IllegalArgumentException("The `" + name + "` handle is null");
        }
    }
}
