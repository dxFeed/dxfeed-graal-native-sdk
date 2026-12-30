// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.orcs;

import com.dxfeed.event.candle.CandleSymbol;
import com.dxfeed.event.market.Order;
import com.dxfeed.event.market.OrderSource;
import com.dxfeed.orcs.PriceLevelChecker;
import com.dxfeed.orcs.api.AuthOrderSource;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.events.DxfgEventTypeListPointer;
import com.dxfeed.sdk.events.DxfgEventTypeListPointerPointer;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.javac.DxfgCStringListPointer;
import com.dxfeed.sdk.orcs.mappers.Mappers;
import com.dxfeed.sdk.source.DxfgIndexedEventSourcePointer;
import com.dxfeed.sdk.symbol.DxfgSymbol;
import java.io.IOException;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.stream.Collectors;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CConst;

/**
 * The entry points of dxfg_v4_orcs.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(OrcsDirectives.class)
public final class OrcsNative {

    private OrcsNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceLevelService_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceLevelService_new(
            final IsolateThread ignoredThread,
            @CConst final CCharPointer address,
            @DxfgOut final DxfgPriceLevelServiceHandlePointer service
    ) {
        if (service.isNull()) {
            throw new IllegalArgumentException("The `service` pointer is null");
        }

        service.write(
                Mappers.PRICE_LEVEL_SERVICE_MAPPER.toNative(
                        new PriceLevelServiceHolder(NativeUtils.MAPPER_STRING.toJava(address))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceLevelService_getOrdersWithCaller",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceLevelService_getOrdersWithCaller(
            final IsolateThread ignoredThread,
            final DxfgPriceLevelServiceHandle service,
            final DxfgSymbol candleSymbol,
            final DxfgIndexedEventSourcePointer orderSource,
            final long from,
            final long to,
            @CConst final CCharPointer caller,
            @DxfgOut final DxfgEventTypeListPointerPointer orders
    ) {
        if (orders.isNull()) {
            throw new IllegalArgumentException("The `orders` pointer is null");
        }

        //noinspection DataFlowIssue
        orders.write(
                NativeUtils.MAPPER_EVENTS.toNativeList(Mappers.PRICE_LEVEL_SERVICE_MAPPER.toJava(service)
                        .getOrders((CandleSymbol) NativeUtils.MAPPER_SYMBOL.toJava(candleSymbol),
                                (OrderSource) NativeUtils.MAPPER_INDEXED_EVENT_SOURCE.toJava(orderSource), from, to,
                                NativeUtils.MAPPER_STRING.toJava(caller)
                        )));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceLevelService_getOrders",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceLevelService_getOrders(
            final IsolateThread ignoredThread,
            final DxfgPriceLevelServiceHandle service,
            final DxfgSymbol candleSymbol,
            final DxfgIndexedEventSourcePointer orderSource,
            final long from,
            final long to,
            @DxfgOut final DxfgEventTypeListPointerPointer orders
    ) {
        if (orders.isNull()) {
            throw new IllegalArgumentException("The `orders` pointer is null");
        }

        //noinspection DataFlowIssue
        orders.write(
                NativeUtils.MAPPER_EVENTS.toNativeList(Mappers.PRICE_LEVEL_SERVICE_MAPPER.toJava(service)
                        .getOrders((CandleSymbol) NativeUtils.MAPPER_SYMBOL.toJava(candleSymbol),
                                (OrderSource) NativeUtils.MAPPER_INDEXED_EVENT_SOURCE.toJava(orderSource), from, to
                        )));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceLevelService_getAuthOrderSource",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceLevelService_getAuthOrderSource(
            final IsolateThread ignoredThread,
            final DxfgPriceLevelServiceHandle service,
            @DxfgOut final DxfgAuthOrderSourceHandlePointer authOrderSource
    ) {
        if (authOrderSource.isNull()) {
            throw new IllegalArgumentException("The `authOrderSource` pointer is null");
        }

        //noinspection DataFlowIssue
        authOrderSource.write(
                Mappers.AUTH_ORDER_SOURCE_MAPPER.toNative(Mappers.PRICE_LEVEL_SERVICE_MAPPER.toJava(service)
                        .getAuthOrderSource()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceLevelService_getQuotesWithCaller",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceLevelService_getQuotesWithCaller(
            final IsolateThread ignoredThread,
            final DxfgPriceLevelServiceHandle service,
            final DxfgSymbol candleSymbol,
            final long from,
            final long to,
            @CConst final CCharPointer caller,
            @DxfgOut final DxfgEventTypeListPointerPointer quotes
    ) {
        if (quotes.isNull()) {
            throw new IllegalArgumentException("The `quotes` pointer is null");
        }

        //noinspection DataFlowIssue
        quotes.write(
                NativeUtils.MAPPER_EVENTS.toNativeList(Mappers.PRICE_LEVEL_SERVICE_MAPPER.toJava(service)
                        .getQuotes((CandleSymbol) NativeUtils.MAPPER_SYMBOL.toJava(candleSymbol),
                                from, to,
                                NativeUtils.MAPPER_STRING.toJava(caller)
                        )));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceLevelService_getQuotes",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceLevelService_getQuotes(
            final IsolateThread ignoredThread,
            final DxfgPriceLevelServiceHandle service,
            final DxfgSymbol candleSymbol,
            final long from,
            final long to,
            @DxfgOut final DxfgEventTypeListPointerPointer quotes
    ) {
        if (quotes.isNull()) {
            throw new IllegalArgumentException("The `quotes` pointer is null");
        }

        //noinspection DataFlowIssue
        quotes.write(
                NativeUtils.MAPPER_EVENTS.toNativeList(Mappers.PRICE_LEVEL_SERVICE_MAPPER.toJava(service)
                        .getQuotes((CandleSymbol) NativeUtils.MAPPER_SYMBOL.toJava(candleSymbol),
                                from, to
                        )));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceLevelService_setRequestSendingTimeout",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceLevelService_setRequestSendingTimeout(
            final IsolateThread ignoredThread,
            final DxfgPriceLevelServiceHandle service,
            final long timeoutInMillis
    ) {
        toJava(service).setRequestSendingTimeout(timeoutInMillis);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceLevelService_setRequestRunningTimeout",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceLevelService_setRequestRunningTimeout(
            final IsolateThread ignoredThread,
            final DxfgPriceLevelServiceHandle service,
            final long timeoutInMillis
    ) {
        toJava(service).setRequestRunningTimeout(timeoutInMillis);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceLevelService_close",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceLevelService_close(
            final IsolateThread ignoredThread,
            final DxfgPriceLevelServiceHandle service
    ) throws IOException {
        //noinspection DataFlowIssue
        Mappers.PRICE_LEVEL_SERVICE_MAPPER.toJava(service).close();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthOrderSource_getByIds",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthOrderSource_getByIds(
            final IsolateThread ignoredThread,
            final DxfgAuthOrderSourceHandle authOrderSource,
            @DxfgOut final DxfgSymbolsByOrderSourceIdMapEntryListPointerPointer symbolsByOrderSourceIdMapEntryList
    ) {
        if (symbolsByOrderSourceIdMapEntryList.isNull()) {
            throw new IllegalArgumentException("The `symbolsByOrderSourceIdMapEntryList` pointer is null");
        }

        //noinspection DataFlowIssue
        symbolsByOrderSourceIdMapEntryList.write(
                Mappers.SYMBOLS_BY_ORDER_SOURCE_ID_MAP_ENTRY_LIST_MAPPER.toNativeList(
                        Mappers.AUTH_ORDER_SOURCE_MAPPER.toJava(authOrderSource)
                                .getByIds().entrySet()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_symbols_by_order_source_id_map_entry_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_symbols_by_order_source_id_map_entry_list_release(
            final IsolateThread ignoredThread,
            @CConst final DxfgSymbolsByOrderSourceIdMapEntryListPointer list
    ) {
        Mappers.SYMBOLS_BY_ORDER_SOURCE_ID_MAP_ENTRY_LIST_MAPPER.release(list);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthOrderSource_getByOrderSources",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthOrderSource_getByOrderSources(
            final IsolateThread ignoredThread,
            final DxfgAuthOrderSourceHandle authOrderSource,
            @DxfgOut final DxfgSymbolsByOrderSourceMapEntryListPointerPointer symbolsByOrderSourceMapEntryList
    ) {
        if (symbolsByOrderSourceMapEntryList.isNull()) {
            throw new IllegalArgumentException("The `symbolsByOrderSourceMapEntryList` pointer is null");
        }

        //noinspection DataFlowIssue
        symbolsByOrderSourceMapEntryList.write(
                Mappers.SYMBOLS_BY_ORDER_SOURCE_MAP_ENTRY_LIST_MAPPER.toNativeList(
                        Mappers.AUTH_ORDER_SOURCE_MAPPER.toJava(authOrderSource)
                                .getByOrderSources().entrySet()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_symbols_by_order_source_map_entry_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_symbols_by_order_source_map_entry_list_release(
            final IsolateThread ignoredThread,
            @CConst final DxfgSymbolsByOrderSourceMapEntryListPointer list
    ) {
        Mappers.SYMBOLS_BY_ORDER_SOURCE_MAP_ENTRY_LIST_MAPPER.release(list);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PriceLevelChecker_validate",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PriceLevelChecker_validate(
            final IsolateThread ignoredThread,
            final DxfgEventTypeListPointer orders,
            final long timeGapBound,
            final int printQuotes,
            @DxfgOut final CInt32Pointer isValid
    ) {
        if (isValid.isNull()) {
            throw new IllegalArgumentException("The `isValid` pointer is null");
        }

        List<Order> list = NativeUtils.MAPPER_EVENTS.toJavaList(orders).stream().map(eventType -> (Order) eventType)
                .collect(Collectors.toList());

        isValid.write(
                PriceLevelChecker.validate(list,
                        timeGapBound,
                        printQuotes != 0)
                        ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthOrderSource_create",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthOrderSource_create(
            final IsolateThread ignoredThread,
            @CConst final DxfgSymbolsByOrderSourceIdMapEntryListPointer symbolsByOrderSourceIdMapEntryList,
            @DxfgOut final DxfgAuthOrderSourceHandlePointer authOrderSource
    ) {
        if (authOrderSource.isNull()) {
            throw new IllegalArgumentException("The `authOrderSource` pointer is null");
        }

        // The whole list is checked before Java sees it.
        final Map<Integer, Set<String>> symbolsByOrderSourceId = toSymbolsByOrderSourceId(
                symbolsByOrderSourceIdMapEntryList);

        authOrderSource.write(Mappers.AUTH_ORDER_SOURCE_MAPPER.toNative(
                AuthOrderSource.create(Collections.unmodifiableMap(symbolsByOrderSourceId))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    private static PriceLevelServiceHolder toJava(final DxfgPriceLevelServiceHandle service) {
        if (service.isNull()) {
            throw new IllegalArgumentException("The `service` handle is null");
        }

        return Mappers.PRICE_LEVEL_SERVICE_MAPPER.toJava(service);
    }

    // The map of the entries: a NULL list, entry, symbol list or symbol and a duplicate identifier are errors.
    private static Map<Integer, Set<String>> toSymbolsByOrderSourceId(
            final DxfgSymbolsByOrderSourceIdMapEntryListPointer entries
    ) {
        if (entries.isNull()) {
            throw new IllegalArgumentException("The `symbolsByOrderSourceIdMapEntryList` list is null");
        }

        final int size = entries.getSize();

        if (size < 0) {
            throw new IllegalArgumentException("The size of the list is negative: " + size);
        }

        if (size > 0 && entries.getElements().isNull()) {
            throw new IllegalArgumentException("The elements of the list are null");
        }

        final Map<Integer, Set<String>> result = new HashMap<>(Math.max(16, size * 2));

        for (int i = 0; i < size; i++) {
            final DxfgSymbolsByOrderSourceIdMapEntryPointer entry = entries.getElements().addressOf(i).read();

            if (entry.isNull()) {
                throw new IllegalArgumentException("The entry " + i + " is null");
            }

            final int orderSourceId = entry.getOrderSourceId();

            if (result.containsKey(orderSourceId)) {
                throw new IllegalArgumentException("The order source identifier " + orderSourceId
                        + " is duplicated (the entry " + i + ")");
            }

            result.put(orderSourceId, toSymbols(entry.getSymbols(), i));
        }

        return result;
    }

    private static Set<String> toSymbols(final DxfgCStringListPointer symbols, final int entryIndex) {
        if (symbols.isNull()) {
            throw new IllegalArgumentException("The symbol list of the entry " + entryIndex + " is null");
        }

        final int size = symbols.getSize();

        if (size < 0) {
            throw new IllegalArgumentException(
                    "The size of the symbol list of the entry " + entryIndex + " is negative: " + size);
        }

        if (size > 0 && symbols.getElements().isNull()) {
            throw new IllegalArgumentException("The symbols of the entry " + entryIndex + " are null");
        }

        final Set<String> result = new HashSet<>(Math.max(16, size * 2));

        for (int i = 0; i < size; i++) {
            final String symbol = NativeUtils.MAPPER_STRING.toJava(symbols.getElements().addressOf(i).read());

            if (symbol == null) {
                throw new IllegalArgumentException("The symbol " + i + " of the entry " + entryIndex + " is null");
            }

            result.add(symbol);
        }

        return Collections.unmodifiableSet(result);
    }
}
