// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.model;

import com.dxfeed.event.IndexedEvent;
import com.dxfeed.model.IndexedEventModel;
import com.dxfeed.model.ObservableListModelListener;
import com.dxfeed.model.TimeSeriesEventModel;
import com.dxfeed.model.market.OrderBookModel;
import com.dxfeed.model.market.OrderBookModelFilter;
import com.dxfeed.model.market.OrderBookModelListener;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.events.DxfgEventClazz;
import com.dxfeed.sdk.events.DxfgEventTypeListPointer;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.feed.DxfgFeed;
import com.dxfeed.sdk.javac.DxfgExecutorHandle;
import com.dxfeed.sdk.javac.NativeListener;
import com.dxfeed.sdk.symbol.DxfgSymbol;
import org.graalvm.nativeimage.CurrentIsolate;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CLongPointer;
import org.graalvm.nativeimage.c.type.VoidPointer;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_event_model.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(ModelDirectives.class)
public final class EventModelNative {

    private EventModelNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_new(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer orderBookModel
    ) {
        if (orderBookModel.isNull()) {
            throw new IllegalArgumentException("The `orderBookModel` pointer is null");
        }

        orderBookModel.write(NativeUtils.MAPPER_ORDER_BOOK_MODEL.toNative(new OrderBookModel()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventModel_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventModel_new(
            final IsolateThread ignoredThread,
            final DxfgEventClazz clazz,
            @DxfgOut final WordPointer indexedEventModel
    ) {
        if (indexedEventModel.isNull()) {
            throw new IllegalArgumentException("The `indexedEventModel` pointer is null");
        }

        indexedEventModel.write(NativeUtils.MAPPER_INDEXED_EVENT_MODEL.toNative(
                new IndexedEventModel<>(clazz.eventClass())));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesEventModel_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesEventModel_new(
            final IsolateThread ignoredThread,
            final DxfgEventClazz clazz,
            @DxfgOut final WordPointer timeSeriesEventModel
    ) {
        if (timeSeriesEventModel.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesEventModel` pointer is null");
        }

        timeSeriesEventModel.write(NativeUtils.MAPPER_TIME_SERIES_EVENT_MODEL.toNative(
                new TimeSeriesEventModel<>(clazz.eventClass())));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_attach",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_attach(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel,
            final DxfgFeed feed
    ) {
        NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel).attach(NativeUtils.MAPPER_FEED.toJava(feed));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_detach",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_detach(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel,
            final DxfgFeed feed
    ) {
        NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel).detach(NativeUtils.MAPPER_FEED.toJava(feed));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_close",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_close(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel
    ) {
        NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel).close();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_getExecutor",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_getExecutor(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel,
            @DxfgOut final WordPointer executor
    ) {
        if (executor.isNull()) {
            throw new IllegalArgumentException("The `executor` pointer is null");
        }

        executor.write(NativeUtils.MAPPER_EXECUTOR.toNative(
                NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel).getExecutor()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_setExecutor",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_setExecutor(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel,
            final DxfgExecutorHandle executor
    ) {
        NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel)
                .setExecutor(NativeUtils.MAPPER_EXECUTOR.toJava(executor));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_clear",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_clear(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel
    ) {
        NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel).clear();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventModel_attach",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventModel_attach(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventModel dxfgIndexedEventModel,
            final DxfgFeed feed
    ) {
        NativeUtils.MAPPER_INDEXED_EVENT_MODEL.toJava(dxfgIndexedEventModel)
                .attach(NativeUtils.MAPPER_FEED.toJava(feed));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventModel_detach",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventModel_detach(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventModel dxfgIndexedEventModel,
            final DxfgFeed feed
    ) {
        NativeUtils.MAPPER_INDEXED_EVENT_MODEL.toJava(dxfgIndexedEventModel)
                .detach(NativeUtils.MAPPER_FEED.toJava(feed));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventModel_close",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventModel_close(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventModel dxfgIndexedEventModel
    ) {
        NativeUtils.MAPPER_INDEXED_EVENT_MODEL.toJava(dxfgIndexedEventModel).close();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventModel_getExecutor",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventModel_getExecutor(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventModel dxfgIndexedEventModel,
            @DxfgOut final WordPointer executor
    ) {
        if (executor.isNull()) {
            throw new IllegalArgumentException("The `executor` pointer is null");
        }

        executor.write(NativeUtils.MAPPER_EXECUTOR.toNative(
                NativeUtils.MAPPER_INDEXED_EVENT_MODEL.toJava(dxfgIndexedEventModel).getExecutor()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventModel_setExecutor",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventModel_setExecutor(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventModel dxfgIndexedEventModel,
            final DxfgExecutorHandle executor
    ) {
        NativeUtils.MAPPER_INDEXED_EVENT_MODEL.toJava(dxfgIndexedEventModel)
                .setExecutor(NativeUtils.MAPPER_EXECUTOR.toJava(executor));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventModel_clear",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventModel_clear(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventModel dxfgIndexedEventModel
    ) {
        NativeUtils.MAPPER_INDEXED_EVENT_MODEL.toJava(dxfgIndexedEventModel).clear();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesEventModel_attach",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesEventModel_attach(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesEventModel dxfgTimeSeriesEventModel,
            final DxfgFeed feed
    ) {
        NativeUtils.MAPPER_TIME_SERIES_EVENT_MODEL.toJava(dxfgTimeSeriesEventModel)
                .attach(NativeUtils.MAPPER_FEED.toJava(feed));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesEventModel_detach",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesEventModel_detach(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesEventModel dxfgTimeSeriesEventModel,
            final DxfgFeed feed
    ) {
        NativeUtils.MAPPER_TIME_SERIES_EVENT_MODEL.toJava(dxfgTimeSeriesEventModel)
                .detach(NativeUtils.MAPPER_FEED.toJava(feed));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesEventModel_close",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesEventModel_close(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesEventModel dxfgTimeSeriesEventModel
    ) {
        NativeUtils.MAPPER_TIME_SERIES_EVENT_MODEL.toJava(dxfgTimeSeriesEventModel).close();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesEventModel_getExecutor",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesEventModel_getExecutor(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesEventModel dxfgTimeSeriesEventModel,
            @DxfgOut final WordPointer executor
    ) {
        if (executor.isNull()) {
            throw new IllegalArgumentException("The `executor` pointer is null");
        }

        executor.write(NativeUtils.MAPPER_EXECUTOR.toNative(
                NativeUtils.MAPPER_TIME_SERIES_EVENT_MODEL.toJava(dxfgTimeSeriesEventModel).getExecutor()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesEventModel_setExecutor",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesEventModel_setExecutor(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesEventModel dxfgTimeSeriesEventModel,
            final DxfgExecutorHandle executor
    ) {
        NativeUtils.MAPPER_TIME_SERIES_EVENT_MODEL.toJava(dxfgTimeSeriesEventModel)
                .setExecutor(NativeUtils.MAPPER_EXECUTOR.toJava(executor));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesEventModel_clear",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesEventModel_clear(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesEventModel dxfgTimeSeriesEventModel
    ) {
        NativeUtils.MAPPER_TIME_SERIES_EVENT_MODEL.toJava(dxfgTimeSeriesEventModel).clear();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_getFilter",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_getFilter(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel,
            @DxfgOut final CInt32Pointer filter
    ) {
        if (filter.isNull()) {
            throw new IllegalArgumentException("The `filter` pointer is null");
        }

        final OrderBookModelFilter javaFilter = NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel)
                .getFilter();

        if (javaFilter == OrderBookModelFilter.ALL) {
            filter.write(DxfgOrderBookModelFilter.ALL.getCValue());
        } else if (javaFilter == OrderBookModelFilter.REGIONAL) {
            filter.write(DxfgOrderBookModelFilter.REGIONAL.getCValue());
        } else if (javaFilter == OrderBookModelFilter.AGGREGATE) {
            filter.write(DxfgOrderBookModelFilter.AGGREGATE.getCValue());
        } else if (javaFilter == OrderBookModelFilter.ORDER) {
            filter.write(DxfgOrderBookModelFilter.ORDER.getCValue());
        } else if (javaFilter == OrderBookModelFilter.COMPOSITE_REGIONAL) {
            filter.write(DxfgOrderBookModelFilter.COMPOSITE_REGIONAL.getCValue());
        } else if (javaFilter == OrderBookModelFilter.COMPOSITE_REGIONAL_AGGREGATE) {
            filter.write(DxfgOrderBookModelFilter.COMPOSITE_REGIONAL_AGGREGATE.getCValue());
        } else if (javaFilter == OrderBookModelFilter.COMPOSITE) {
            filter.write(DxfgOrderBookModelFilter.COMPOSITE.getCValue());
        } else {
            // a filter without a C value
            filter.write(-1);
        }

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_setFilter",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_setFilter(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel,
            final DxfgOrderBookModelFilter dxfgOrderBookModelFilter
    ) {
        NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel).setFilter(dxfgOrderBookModelFilter.filter);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_getSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_getSymbol(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel,
            @DxfgOut final WordPointer symbol
    ) {
        if (symbol.isNull()) {
            throw new IllegalArgumentException("The `symbol` pointer is null");
        }

        symbol.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel).getSymbol()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_setSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_setSymbol(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel,
            final CCharPointer symbol
    ) {
        NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel)
                .setSymbol(NativeUtils.MAPPER_STRING.toJava(symbol));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventModel_getSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventModel_getSymbol(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventModel dxfgIndexedEventModel,
            @DxfgOut final WordPointer symbol
    ) {
        if (symbol.isNull()) {
            throw new IllegalArgumentException("The `symbol` pointer is null");
        }

        symbol.write(NativeUtils.MAPPER_SYMBOL.toNative(
                NativeUtils.MAPPER_INDEXED_EVENT_MODEL.toJava(dxfgIndexedEventModel).getSymbol()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventModel_setSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventModel_setSymbol(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventModel dxfgIndexedEventModel,
            final DxfgSymbol symbol
    ) {
        NativeUtils.MAPPER_INDEXED_EVENT_MODEL.toJava(dxfgIndexedEventModel)
                .setSymbol(NativeUtils.MAPPER_SYMBOL.toJava(symbol));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesEventModel_getSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesEventModel_getSymbol(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesEventModel dxfgTimeSeriesEventModel,
            @DxfgOut final WordPointer symbol
    ) {
        if (symbol.isNull()) {
            throw new IllegalArgumentException("The `symbol` pointer is null");
        }

        symbol.write(NativeUtils.MAPPER_SYMBOL.toNative(
                NativeUtils.MAPPER_TIME_SERIES_EVENT_MODEL.toJava(dxfgTimeSeriesEventModel).getSymbol()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesEventModel_setSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesEventModel_setSymbol(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesEventModel dxfgTimeSeriesEventModel,
            final DxfgSymbol symbol
    ) {
        NativeUtils.MAPPER_TIME_SERIES_EVENT_MODEL.toJava(dxfgTimeSeriesEventModel)
                .setSymbol(NativeUtils.MAPPER_SYMBOL.toJava(symbol));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_getLotSize",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_getLotSize(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel,
            @DxfgOut final CInt32Pointer lotSize
    ) {
        if (lotSize.isNull()) {
            throw new IllegalArgumentException("The `lotSize` pointer is null");
        }

        lotSize.write(NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel).getLotSize());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_setLotSize",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_setLotSize(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel,
            final int lotSize
    ) {
        NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel).setLotSize(lotSize);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventModel_getSizeLimit",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventModel_getSizeLimit(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventModel dxfgIndexedEventModel,
            @DxfgOut final CInt32Pointer sizeLimit
    ) {
        if (sizeLimit.isNull()) {
            throw new IllegalArgumentException("The `sizeLimit` pointer is null");
        }

        sizeLimit.write(NativeUtils.MAPPER_INDEXED_EVENT_MODEL.toJava(dxfgIndexedEventModel).getSizeLimit());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventModel_setSizeLimit",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventModel_setSizeLimit(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventModel dxfgIndexedEventModel,
            final int sizeLimit
    ) {
        NativeUtils.MAPPER_INDEXED_EVENT_MODEL.toJava(dxfgIndexedEventModel).setSizeLimit(sizeLimit);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesEventModel_getSizeLimit",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesEventModel_getSizeLimit(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesEventModel dxfgTimeSeriesEventModel,
            @DxfgOut final CInt32Pointer sizeLimit
    ) {
        if (sizeLimit.isNull()) {
            throw new IllegalArgumentException("The `sizeLimit` pointer is null");
        }

        sizeLimit.write(NativeUtils.MAPPER_TIME_SERIES_EVENT_MODEL.toJava(dxfgTimeSeriesEventModel).getSizeLimit());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesEventModel_setSizeLimit",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesEventModel_setSizeLimit(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesEventModel dxfgTimeSeriesEventModel,
            final int sizeLimit
    ) {
        NativeUtils.MAPPER_TIME_SERIES_EVENT_MODEL.toJava(dxfgTimeSeriesEventModel).setSizeLimit(sizeLimit);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesEventModel_getFromTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesEventModel_getFromTime(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesEventModel dxfgTimeSeriesEventModel,
            @DxfgOut final CLongPointer fromTime
    ) {
        if (fromTime.isNull()) {
            throw new IllegalArgumentException("The `fromTime` pointer is null");
        }

        fromTime.write(NativeUtils.MAPPER_TIME_SERIES_EVENT_MODEL.toJava(dxfgTimeSeriesEventModel).getFromTime());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesEventModel_setFromTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesEventModel_setFromTime(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesEventModel dxfgTimeSeriesEventModel,
            final long fromTime
    ) {
        NativeUtils.MAPPER_TIME_SERIES_EVENT_MODEL.toJava(dxfgTimeSeriesEventModel).setFromTime(fromTime);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_getBuyOrders",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_getBuyOrders(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel,
            @DxfgOut final WordPointer buyOrders
    ) {
        if (buyOrders.isNull()) {
            throw new IllegalArgumentException("The `buyOrders` pointer is null");
        }

        buyOrders.write(NativeUtils.MAPPER_OBSERVABLE_LIST_MODEL.toNative(
                NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel).getBuyOrders()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_getSellOrders",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_getSellOrders(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel,
            @DxfgOut final WordPointer sellOrders
    ) {
        if (sellOrders.isNull()) {
            throw new IllegalArgumentException("The `sellOrders` pointer is null");
        }

        sellOrders.write(NativeUtils.MAPPER_OBSERVABLE_LIST_MODEL.toNative(
                NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel).getSellOrders()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventModel_getEventsList",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventModel_getEventsList(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventModel dxfgIndexedEventModel,
            @DxfgOut final WordPointer eventsList
    ) {
        if (eventsList.isNull()) {
            throw new IllegalArgumentException("The `eventsList` pointer is null");
        }

        eventsList.write(NativeUtils.MAPPER_OBSERVABLE_LIST_MODEL.toNative(
                NativeUtils.MAPPER_INDEXED_EVENT_MODEL.toJava(dxfgIndexedEventModel).getEventsList()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesEventModel_getEventsList",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesEventModel_getEventsList(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesEventModel dxfgTimeSeriesEventModel,
            @DxfgOut final WordPointer eventsList
    ) {
        if (eventsList.isNull()) {
            throw new IllegalArgumentException("The `eventsList` pointer is null");
        }

        eventsList.write(NativeUtils.MAPPER_OBSERVABLE_LIST_MODEL.toNative(
                NativeUtils.MAPPER_TIME_SERIES_EVENT_MODEL.toJava(dxfgTimeSeriesEventModel).getEventsList()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_ObservableListModelListener_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_ObservableListModelListener_new(
            final IsolateThread ignoredThread,
            final DxfgObservableListModelListenerFunction userFunc,
            final VoidPointer userData,
            @DxfgOut final WordPointer observableListModelListener
    ) {
        if (observableListModelListener.isNull()) {
            throw new IllegalArgumentException("The `observableListModelListener` pointer is null");
        }

        final class Listener extends NativeListener implements ObservableListModelListener<IndexedEvent<?>> {
            @Override
            public void modelChanged(final Change<? extends IndexedEvent<?>> change) {
                if (!enter()) {
                    return;
                }
                try {
                    final DxfgEventTypeListPointer dxfgOrderList = NativeUtils.MAPPER_EVENTS.toNativeList(
                            change.getSource());
                    userFunc.invoke(
                            CurrentIsolate.getCurrentThread(),
                            dxfgOrderList,
                            userData
                    );
                    NativeUtils.MAPPER_EVENTS.release(dxfgOrderList);
                } finally {
                    exit();
                }
            }
        }

        observableListModelListener.write(NativeUtils.MAPPER_OBSERVABLE_LIST_MODEL_LISTENER.toNative(new Listener()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_ObservableListModel_addListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_ObservableListModel_addListener(
            final IsolateThread ignoredThread,
            final DxfgObservableListModel dxfgObservableListModel,
            final DxfgObservableListModelListener dxfgObservableListModelListener
    ) {
        NativeUtils.MAPPER_OBSERVABLE_LIST_MODEL.toJava(dxfgObservableListModel).addListener(
                NativeUtils.MAPPER_OBSERVABLE_LIST_MODEL_LISTENER.toJava(dxfgObservableListModelListener)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_ObservableListModel_removeListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_ObservableListModel_removeListener(
            final IsolateThread ignoredThread,
            final DxfgObservableListModel dxfgObservableListModel,
            final DxfgObservableListModelListener dxfgObservableListModelListener
    ) {
        NativeUtils.MAPPER_OBSERVABLE_LIST_MODEL.toJava(dxfgObservableListModel).removeListener(
                NativeUtils.MAPPER_OBSERVABLE_LIST_MODEL_LISTENER.toJava(dxfgObservableListModelListener)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModelListener_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModelListener_new(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModelListenerFunction userFunc,
            final VoidPointer userData,
            @DxfgOut final WordPointer orderBookModelListener
    ) {
        if (orderBookModelListener.isNull()) {
            throw new IllegalArgumentException("The `orderBookModelListener` pointer is null");
        }

        final class Listener extends NativeListener implements OrderBookModelListener {
            @Override
            public void modelChanged(final Change change) {
                if (!enter()) {
                    return;
                }
                try {
                    final DxfgOrderBookModel orderBookModel = NativeUtils.MAPPER_ORDER_BOOK_MODEL.toNative(
                            change.getSource());
                    userFunc.invoke(
                            CurrentIsolate.getCurrentThread(),
                            orderBookModel,
                            userData
                    );
                    NativeUtils.MAPPER_ORDER_BOOK_MODEL.release(orderBookModel);
                } finally {
                    exit();
                }
            }
        }

        orderBookModelListener.write(NativeUtils.MAPPER_ORDER_BOOK_MODEL_LISTENER.toNative(new Listener()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_addListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_addListener(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel,
            final DxfgOrderBookModelListener dxfgOrderBookModelListener
    ) {
        NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel).addListener(
                NativeUtils.MAPPER_ORDER_BOOK_MODEL_LISTENER.toJava(dxfgOrderBookModelListener)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_OrderBookModel_removeListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_OrderBookModel_removeListener(
            final IsolateThread ignoredThread,
            final DxfgOrderBookModel dxfgOrderBookModel,
            final DxfgOrderBookModelListener dxfgOrderBookModelListener
    ) {
        NativeUtils.MAPPER_ORDER_BOOK_MODEL.toJava(dxfgOrderBookModel)
                .removeListener(NativeUtils.MAPPER_ORDER_BOOK_MODEL_LISTENER.toJava(dxfgOrderBookModelListener));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_ObservableListModel_toArray",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_ObservableListModel_toArray(
            final IsolateThread ignoredThread,
            final DxfgObservableListModel dxfgObservableListModel,
            @DxfgOut final WordPointer events
    ) {
        if (events.isNull()) {
            throw new IllegalArgumentException("The `events` pointer is null");
        }

        events.write(NativeUtils.MAPPER_EVENTS.toNativeList(
                NativeUtils.MAPPER_OBSERVABLE_LIST_MODEL.toJava(dxfgObservableListModel)
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
