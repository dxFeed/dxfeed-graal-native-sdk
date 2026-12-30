// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.events;

import com.dxfeed.api.osub.WildcardSymbol;
import com.dxfeed.event.EventMappers;
import com.dxfeed.event.IndexedEventSource;
import com.dxfeed.event.candle.CandleSymbol;
import com.dxfeed.event.market.OrderSource;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.source.DxfgIndexedEventSourcePointer;
import com.dxfeed.sdk.source.DxfgIndexedEventSourcePointerPointer;
import com.dxfeed.sdk.symbol.DxfgSymbol;
import com.dxfeed.sdk.symbol.DxfgSymbolList;
import com.dxfeed.sdk.symbol.DxfgSymbolType;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_events.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(EventsDirectives.class)
public final class EventsNative {

    private EventsNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_Symbol_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Symbol_new(
            final IsolateThread ignoredThread,
            final CCharPointer symbol,
            final DxfgSymbolType symbolType,
            @DxfgOut final WordPointer newSymbol
    ) {
        if (newSymbol.isNull()) {
            throw new IllegalArgumentException("The `newSymbol` pointer is null");
        }

        final Object javaSymbol = switch (symbolType) {
            case STRING -> NativeUtils.MAPPER_STRING.toJava(symbol);
            case CANDLE -> CandleSymbol.valueOf(NativeUtils.MAPPER_STRING.toJava(symbol));
            case WILDCARD -> WildcardSymbol.ALL;
            default -> throw new IllegalStateException();
        };

        newSymbol.write(NativeUtils.MAPPER_SYMBOL.toNative(javaSymbol));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Symbol_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Symbol_release(
            final IsolateThread ignoredThread,
            final DxfgSymbol symbol
    ) {
        NativeUtils.MAPPER_SYMBOL.release(symbol);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_EventType_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_EventType_new(
            final IsolateThread ignoredThread,
            final CCharPointer symbol,
            final DxfgEventClazz dxfgEventClazz,
            @DxfgOut final WordPointer event
    ) {
        if (event.isNull()) {
            throw new IllegalArgumentException("The `event` pointer is null");
        }

        event.write(((EventMappers) NativeUtils.MAPPER_EVENT).createNativeEvent(dxfgEventClazz, symbol));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_EventType_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_EventType_release(
            final IsolateThread ignoredThread,
            final DxfgEventType dxfgEventType
    ) {
        NativeUtils.MAPPER_EVENT.release(dxfgEventType);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_event_type_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_event_type_list_release(
            final IsolateThread ignoredThread,
            final DxfgEventTypeListPointer events
    ) {
        NativeUtils.MAPPER_EVENTS.release(events);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_event_clazz_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_event_clazz_list_release(
            final IsolateThread ignoredThread,
            final DxfgEventClazzList eventClazzList
    ) {
        NativeUtils.MAPPER_EVENT_TYPES.release(eventClazzList);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_symbol_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_symbol_list_release(
            final IsolateThread ignoredThread,
            final DxfgSymbolList symbolList
    ) {
        NativeUtils.MAPPER_SYMBOLS.release(symbolList);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEvent_getSource",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEvent_getSource(
            final IsolateThread ignoredThread,
            final DxfgEventType event,
            @DxfgOut final WordPointer source
    ) {
        if (source.isNull()) {
            throw new IllegalArgumentException("The `source` pointer is null");
        }

        final DxfgEventClazz eventClazz = DxfgEventClazz.fromCValue(event.getClazz());
        final IndexedEventSource javaSource = switch (eventClazz) {
            case DXFG_EVENT_GREEKS,
                 DXFG_EVENT_CANDLE,
                 DXFG_EVENT_DAILY_CANDLE,
                 DXFG_EVENT_TIME_AND_SALE,
                 DXFG_EVENT_UNDERLYING,
                 DXFG_EVENT_THEO_PRICE,
                 DXFG_EVENT_SERIES -> IndexedEventSource.DEFAULT;
            case DXFG_EVENT_ORDER_BASE,
                 DXFG_EVENT_SPREAD_ORDER,
                 DXFG_EVENT_ORDER,
                 DXFG_EVENT_ANALYTIC_ORDER -> {
                final long index = ((DxfgOrderBase) event).getIndex();
                int sourceId = (int) (index >> 48);

                if (!OrderSource.isSpecialSourceId(sourceId)) {
                    sourceId = (int) (index >> 32);
                }

                yield OrderSource.valueOf(sourceId);
            }
            default -> throw new ClassCastException(
                    eventClazz.clazz.getCanonicalName() + " is not Class<? extends IndexedEvent>");
        };

        source.write(NativeUtils.MAPPER_INDEXED_EVENT_SOURCE.toNative(javaSource));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventSource_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventSource_new(
            final IsolateThread ignoredThread,
            final CCharPointer source,
            @DxfgOut final WordPointer newSource
    ) {
        if (newSource.isNull()) {
            throw new IllegalArgumentException("The `newSource` pointer is null");
        }

        newSource.write(NativeUtils.MAPPER_INDEXED_EVENT_SOURCE.toNative(
                source.isNull()
                        ? IndexedEventSource.DEFAULT
                        : OrderSource.valueOf(NativeUtils.MAPPER_STRING.toJava(source))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventSource_newWithId",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventSource_newWithId(
            final IsolateThread ignoredThread,
            final int sourceId,
            @DxfgOut final DxfgIndexedEventSourcePointerPointer source
    ) {
        if (source.isNull()) {
            throw new IllegalArgumentException("The `source` pointer is null");
        }

        source.write(NativeUtils.MAPPER_INDEXED_EVENT_SOURCE.toNative(
                sourceId == 0 ? IndexedEventSource.DEFAULT : OrderSource.valueOf(sourceId)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventSource_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventSource_release(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventSourcePointer source
    ) {
        NativeUtils.MAPPER_INDEXED_EVENT_SOURCE.release(source);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_indexed_event_source_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_indexed_event_source_list_release(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventSourceList list
    ) {
        NativeUtils.MAPPER_INDEXED_EVENT_SOURCES.release(list);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
