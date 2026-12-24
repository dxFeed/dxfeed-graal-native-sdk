// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.ipf;

import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import java.io.IOException;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CConst;
import org.graalvm.nativeimage.c.type.CIntPointer;
import org.graalvm.nativeimage.c.type.CLongPointer;
import org.graalvm.nativeimage.c.type.WordPointer;
import org.graalvm.word.PointerBase;

/**
 * The functions of {@code dxfg_v4_ipf_symbol_filter_t} (dxfg_v4_ipf.h), see {@link IpfSymbolFilter}. v4-only: no older
 * twins.
 */
@CContext(IpfV4Directives.class)
public final class IpfSymbolFilterV4Native {

    private IpfSymbolFilterV4Native() {
    }

    @CEntryPoint(
            name = "dxfg_v4_IPFSymbolFilter_create",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IPFSymbolFilter_create(
            final IsolateThread ignoredThread,
            @CConst final CCharPointer spec,
            @DxfgOut final WordPointer filter
    ) {
        checkPointer(filter, "filter");

        filter.write(NativeUtils.MAPPER_IPF_SYMBOL_FILTER.toNative(
                IpfSymbolFilter.create(NativeUtils.MAPPER_STRING.toJava(spec))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IPFSymbolFilter_update",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IPFSymbolFilter_update(
            final IsolateThread ignoredThread,
            final DxfgIpfSymbolFilterHandle filter
    ) throws IOException {
        toJava(filter).update();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IPFSymbolFilter_forceUpdate",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IPFSymbolFilter_forceUpdate(
            final IsolateThread ignoredThread,
            final DxfgIpfSymbolFilterHandle filter
    ) throws IOException {
        toJava(filter).forceUpdate();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IPFSymbolFilter_getNumberOfSymbols",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IPFSymbolFilter_getNumberOfSymbols(
            final IsolateThread ignoredThread,
            final DxfgIpfSymbolFilterHandle filter,
            @DxfgOut final CIntPointer numberOfSymbols
    ) {
        checkPointer(numberOfSymbols, "numberOfSymbols");
        numberOfSymbols.write(toJava(filter).getNumberOfSymbols());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IPFSymbolFilter_getLastModified",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IPFSymbolFilter_getLastModified(
            final IsolateThread ignoredThread,
            final DxfgIpfSymbolFilterHandle filter,
            @DxfgOut final CLongPointer lastModified
    ) {
        checkPointer(lastModified, "lastModified");
        lastModified.write(toJava(filter).getLastModified());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IPFSymbolFilter_getLastLoaded",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IPFSymbolFilter_getLastLoaded(
            final IsolateThread ignoredThread,
            final DxfgIpfSymbolFilterHandle filter,
            @DxfgOut final CLongPointer lastLoaded
    ) {
        checkPointer(lastLoaded, "lastLoaded");
        lastLoaded.write(toJava(filter).getLastLoaded());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IPFSymbolFilter_getLastChecked",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IPFSymbolFilter_getLastChecked(
            final IsolateThread ignoredThread,
            final DxfgIpfSymbolFilterHandle filter,
            @DxfgOut final CLongPointer lastChecked
    ) {
        checkPointer(lastChecked, "lastChecked");
        lastChecked.write(toJava(filter).getLastChecked());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IPFSymbolFilter_getUpdateMillis",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IPFSymbolFilter_getUpdateMillis(
            final IsolateThread ignoredThread,
            final DxfgIpfSymbolFilterHandle filter,
            @DxfgOut final CLongPointer updateMillis
    ) {
        checkPointer(updateMillis, "updateMillis");
        updateMillis.write(toJava(filter).getUpdateMillis());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IPFSymbolFilter_isDynamic",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IPFSymbolFilter_isDynamic(
            final IsolateThread ignoredThread,
            final DxfgIpfSymbolFilterHandle filter,
            @DxfgOut final CIntPointer dynamic
    ) {
        checkPointer(dynamic, "dynamic");
        dynamic.write(toJava(filter).isDynamic() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IPFSymbolFilter_accept",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IPFSymbolFilter_accept(
            final IsolateThread ignoredThread,
            final DxfgIpfSymbolFilterHandle filter,
            @CConst final CCharPointer symbol,
            @DxfgOut final CIntPointer accepted
    ) {
        checkPointer(accepted, "accepted");
        accepted.write(toJava(filter).accept(NativeUtils.MAPPER_STRING.toJava(symbol)) ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    private static IpfSymbolFilter toJava(final DxfgIpfSymbolFilterHandle filter) {
        if (filter.isNull()) {
            throw new IllegalArgumentException("The `filter` handle is null");
        }

        return NativeUtils.MAPPER_IPF_SYMBOL_FILTER.toJava(filter);
    }

    private static void checkPointer(final PointerBase pointer, final String name) {
        if (pointer.isNull()) {
            throw new IllegalArgumentException("The `" + name + "` pointer is null");
        }
    }
}
