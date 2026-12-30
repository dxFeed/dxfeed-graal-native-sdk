// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.common;

import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.UnmanagedMemory;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.VoidPointer;

/**
 * The entry points of dxfg_v4_common.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(CommonDirectives.class)
public final class CommonNative {

    private CommonNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_free",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_free(
            final IsolateThread ignoredThread,
            final VoidPointer pointer
    ) {
        UnmanagedMemory.free(pointer);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
