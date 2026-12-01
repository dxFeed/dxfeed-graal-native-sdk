// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.login;

import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CFunctionPointer;
import org.graalvm.nativeimage.c.function.InvokeCFunctionPointer;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CConst;
import org.graalvm.nativeimage.c.type.CTypedef;
import org.graalvm.nativeimage.c.type.VoidPointer;

/**
 * {@code dxfg_v4_login_handler_func}: the function of a login handler that the SDK calls when a server asks for a
 * login.
 */
@CContext(LoginDirectives.class)
@CTypedef(name = "dxfg_v4_login_handler_func")
interface DxfgLoginHandlerFunction extends CFunctionPointer {

    @InvokeCFunctionPointer
    void invoke(final IsolateThread thread, final DxfgLoginRequestHandle request, final @CConst CCharPointer reason,
            final VoidPointer userData);
}
