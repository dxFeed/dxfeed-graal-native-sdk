// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.login;

import com.dxfeed.sdk.javac.JavaObjectHandler;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.struct.CStruct;

/**
 * {@code dxfg_v4_login_handler_t}: the handle of a {@link NativeLoginHandler}.
 */
@CContext(LoginDirectives.class)
@CStruct("dxfg_v4_login_handler_t")
public interface DxfgLoginHandlerHandle extends JavaObjectHandler<NativeLoginHandler> {
}
