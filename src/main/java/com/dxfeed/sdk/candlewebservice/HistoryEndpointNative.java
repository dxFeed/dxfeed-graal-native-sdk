// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.candlewebservice;

import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.events.DxfgEventClazz;
import com.dxfeed.sdk.events.DxfgEventTypeListPointerPointer;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.symbol.DxfgSymbol;
import java.io.IOException;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_candlewebservice.h. Each one returns a status and its result through an out parameter
 * (see dxfg_v4_api.h).
 */
@CContext(CandleWebServiceDirectives.class)
public final class HistoryEndpointNative {

    private HistoryEndpointNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_HistoryEndpoint_newBuilder",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_HistoryEndpoint_newBuilder(
            final IsolateThread ignoredThread,
            @DxfgOut final DxfgHistoryEndpointBuilderHandlePointer builder
    ) {
        if (builder.isNull()) {
            throw new IllegalArgumentException("The `builder` pointer is null");
        }

        builder.write(NativeUtils.MAPPER_HISTORY_ENDPOINT_BUILDER.toNative(HistoryEndpoint.newBuilder()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_HistoryEndpoint_getTimeSeries",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_HistoryEndpoint_getTimeSeries(
            final IsolateThread ignoredThread,
            final DxfgHistoryEndpointHandle historyEndpoint,
            final DxfgEventClazz dxfgClazz,
            final DxfgSymbol dxfgSymbol,
            final long fromTime,
            final long toTime,
            @DxfgOut final DxfgEventTypeListPointerPointer events
    ) throws IOException {
        if (events.isNull()) {
            throw new IllegalArgumentException("The `events` pointer is null");
        }

        //noinspection DataFlowIssue
        events.write(NativeUtils.MAPPER_EVENTS.toNativeList(
                NativeUtils.MAPPER_HISTORY_ENDPOINT.toJava(historyEndpoint).getTimeSeries(
                        dxfgClazz.eventClass(),
                        NativeUtils.MAPPER_SYMBOL.toJava(dxfgSymbol),
                        fromTime,
                        toTime
                )));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_HistoryEndpoint_getTimeSeriesPromise",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_HistoryEndpoint_getTimeSeriesPromise(
            final IsolateThread ignoredThread,
            final DxfgHistoryEndpointHandle historyEndpoint,
            final DxfgEventClazz dxfgClazz,
            final DxfgSymbol dxfgSymbol,
            final long fromTime,
            final long toTime,
            @DxfgOut final WordPointer promise
    ) {
        if (promise.isNull()) {
            throw new IllegalArgumentException("The `promise` pointer is null");
        }

        final HistoryEndpoint endpoint = NativeUtils.MAPPER_HISTORY_ENDPOINT.toJava(historyEndpoint);

        if (endpoint == null) {
            throw new IllegalArgumentException("The `endpoint` handle is null");
        }

        if (dxfgSymbol.isNull()) {
            throw new IllegalArgumentException("The `symbol` is null");
        }

        promise.write(NativeUtils.MAPPER_PROMISE.toNative(endpoint.getTimeSeriesPromise(
                dxfgClazz.eventClass(),
                NativeUtils.MAPPER_SYMBOL.toJava(dxfgSymbol),
                fromTime,
                toTime)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
