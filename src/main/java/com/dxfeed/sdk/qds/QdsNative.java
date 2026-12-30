// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.qds;

import com.devexperts.qd.QDFactory;
import com.devexperts.qd.tools.Tools;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.javac.DxfgCStringListPointer;
import java.util.Arrays;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_qds.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(QdsDirectives.class)
public final class QdsNative {

    private QdsNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_Tools_parseSymbols",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Tools_parseSymbols(
            final IsolateThread ignoredThread,
            final CCharPointer symbolList,
            @DxfgOut final WordPointer symbols
    ) {
        if (symbols.isNull()) {
            throw new IllegalArgumentException("The `symbols` pointer is null");
        }

        symbols.write(NativeUtils.MAPPER_STRINGS.toNativeList(
                Arrays.asList(
                        Tools.parseSymbols(NativeUtils.MAPPER_STRING.toJava(symbolList), QDFactory.getDefaultScheme())
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Tools_main",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Tools_main(
            final IsolateThread ignoredThread,
            final DxfgCStringListPointer dxfgCStringListPointer
    ) {
        Tools.main(NativeUtils.MAPPER_STRINGS.toJavaList(dxfgCStringListPointer).toArray(new String[0]));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
