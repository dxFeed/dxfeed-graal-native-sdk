// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.model;

import com.dxfeed.event.IndexedEvent;
import com.dxfeed.event.IndexedEventSource;
import com.dxfeed.event.TimeSeriesEvent;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.events.DxfgEventClazz;
import com.dxfeed.sdk.events.DxfgEventType;
import com.dxfeed.sdk.events.DxfgEventTypeListPointer;
import com.dxfeed.sdk.events.DxfgIndexedEventSourceList;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.feed.DxfgFeed;
import com.dxfeed.sdk.javac.DxfgExecutorHandle;
import com.dxfeed.sdk.javac.DxfgTimePeriodHandle;
import com.dxfeed.sdk.javac.NativeListener;
import com.dxfeed.sdk.model.tx.IndexedTxModel;
import com.dxfeed.sdk.model.tx.TimeSeriesTxModel;
import com.dxfeed.sdk.model.tx.TxModelListener;
import com.dxfeed.sdk.source.DxfgIndexedEventSourcePointer;
import com.dxfeed.sdk.symbol.DxfgSymbol;
import java.util.HashSet;
import java.util.List;
import java.util.function.Consumer;
import org.graalvm.nativeimage.CurrentIsolate;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CLongPointer;
import org.graalvm.nativeimage.c.type.VoidPointer;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_event_model.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(ModelDirectives.class)
public final class TxModelNative {

    /**
     * The listener for a model of the events of type {@code E}. The listeners of dxfg_v4_TxModelListener_new take the
     * events of any type (they pass them to the C code), so they fit a model of any events.
     */
    @SuppressWarnings("unchecked")
    private static <E extends IndexedEvent<?>> TxModelListener<E> forModel(
            final TxModelListener<IndexedEvent<?>> listener
    ) {
        return (TxModelListener<E>) (TxModelListener<?>) listener;
    }

    private TxModelNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_newBuilder",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_newBuilder(
            final IsolateThread ignoredThread,
            final DxfgEventClazz eventType,
            @DxfgOut final WordPointer indexedTxModelBuilder
    ) {
        if (indexedTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `indexedTxModelBuilder` pointer is null");
        }

        indexedTxModelBuilder.write(NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toNative(
                IndexedTxModel.newBuilder(eventType.eventClass())));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_getSources",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_getSources(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelHandle model,
            @DxfgOut final WordPointer sources
    ) {
        if (sources.isNull()) {
            throw new IllegalArgumentException("The `sources` pointer is null");
        }

        sources.write(NativeUtils.MAPPER_INDEXED_EVENT_SOURCES.toNativeList(
                NativeUtils.MAPPER_INDEXED_TX_MODEL.toJava(model).getSources()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_setSources",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_setSources(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelHandle model,
            final DxfgIndexedEventSourceList sources
    ) {
        NativeUtils.MAPPER_INDEXED_TX_MODEL.toJava(model)
                .setSources(new HashSet<>(NativeUtils.MAPPER_INDEXED_EVENT_SOURCES.toJavaList(sources)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_isBatchProcessing",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_isBatchProcessing(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelHandle model,
            @DxfgOut final CInt32Pointer batchProcessing
    ) {
        if (batchProcessing.isNull()) {
            throw new IllegalArgumentException("The `batchProcessing` pointer is null");
        }

        batchProcessing.write(NativeUtils.MAPPER_INDEXED_TX_MODEL.toJava(model).isBatchProcessing() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_isSnapshotProcessing",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_isSnapshotProcessing(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelHandle model,
            @DxfgOut final CInt32Pointer snapshotProcessing
    ) {
        if (snapshotProcessing.isNull()) {
            throw new IllegalArgumentException("The `snapshotProcessing` pointer is null");
        }

        snapshotProcessing.write(NativeUtils.MAPPER_INDEXED_TX_MODEL.toJava(model).isSnapshotProcessing() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_attach",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_attach(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelHandle model,
            final DxfgFeed feed
    ) {
        NativeUtils.MAPPER_INDEXED_TX_MODEL.toJava(model).attach(NativeUtils.MAPPER_FEED.toJava(feed));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_detach",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_detach(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelHandle model,
            final DxfgFeed feed
    ) {
        NativeUtils.MAPPER_INDEXED_TX_MODEL.toJava(model).detach(NativeUtils.MAPPER_FEED.toJava(feed));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_setAggregationPeriod",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_setAggregationPeriod(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelHandle model,
            final DxfgTimePeriodHandle aggregationPeriod
    ) {
        NativeUtils.MAPPER_INDEXED_TX_MODEL.toJava(model)
                .setAggregationPeriod(NativeUtils.MAPPER_TIME_PERIOD.toJava(aggregationPeriod));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_close",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_close(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelHandle model
    ) {
        NativeUtils.MAPPER_INDEXED_TX_MODEL.toJava(model).close();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_Builder_withSources",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_Builder_withSources(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelBuilderHandle builder,
            final DxfgIndexedEventSourceList sources,
            @DxfgOut final WordPointer indexedTxModelBuilder
    ) {
        if (indexedTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `indexedTxModelBuilder` pointer is null");
        }

        indexedTxModelBuilder.write(NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toJava(builder)
                        .withSources(NativeUtils.MAPPER_INDEXED_EVENT_SOURCES.toJavaList(sources))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_Builder_build",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_Builder_build(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelBuilderHandle builder,
            @DxfgOut final WordPointer indexedTxModel
    ) {
        if (indexedTxModel.isNull()) {
            throw new IllegalArgumentException("The `indexedTxModel` pointer is null");
        }

        indexedTxModel.write(NativeUtils.MAPPER_INDEXED_TX_MODEL.toNative(
                NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toJava(builder).build()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_Builder_withBatchProcessing",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_Builder_withBatchProcessing(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelBuilderHandle builder,
            final boolean isBatchProcessing,
            @DxfgOut final WordPointer indexedTxModelBuilder
    ) {
        if (indexedTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `indexedTxModelBuilder` pointer is null");
        }

        indexedTxModelBuilder.write(NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toJava(builder).withBatchProcessing(isBatchProcessing)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_Builder_withSnapshotProcessing",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_Builder_withSnapshotProcessing(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelBuilderHandle builder,
            final boolean isSnapshotProcessing,
            @DxfgOut final WordPointer indexedTxModelBuilder
    ) {
        if (indexedTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `indexedTxModelBuilder` pointer is null");
        }

        indexedTxModelBuilder.write(NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toJava(builder)
                        .withSnapshotProcessing(isSnapshotProcessing)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_Builder_withFeed",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_Builder_withFeed(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelBuilderHandle builder,
            final DxfgFeed feed,
            @DxfgOut final WordPointer indexedTxModelBuilder
    ) {
        if (indexedTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `indexedTxModelBuilder` pointer is null");
        }

        indexedTxModelBuilder.write(NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toJava(builder)
                        .withFeed(NativeUtils.MAPPER_FEED.toJava(feed))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_Builder_withAggregationPeriod",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_Builder_withAggregationPeriod(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelBuilderHandle builder,
            final DxfgTimePeriodHandle aggregationPeriod,
            @DxfgOut final WordPointer indexedTxModelBuilder
    ) {
        if (indexedTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `indexedTxModelBuilder` pointer is null");
        }

        indexedTxModelBuilder.write(NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toJava(builder)
                        .withAggregationPeriod(NativeUtils.MAPPER_TIME_PERIOD.toJava(aggregationPeriod))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_Builder_withSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_Builder_withSymbol(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelBuilderHandle builder,
            final DxfgSymbol symbol,
            @DxfgOut final WordPointer indexedTxModelBuilder
    ) {
        if (indexedTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `indexedTxModelBuilder` pointer is null");
        }

        indexedTxModelBuilder.write(NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toJava(builder)
                        .withSymbol(NativeUtils.MAPPER_SYMBOL.toJava(symbol))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_Builder_withListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_Builder_withListener(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelBuilderHandle builder,
            final DxfgTxModelListenerHandle listener,
            @DxfgOut final WordPointer indexedTxModelBuilder
    ) {
        if (indexedTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `indexedTxModelBuilder` pointer is null");
        }

        indexedTxModelBuilder.write(NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toJava(builder)
                        .withListener(forModel(NativeUtils.MAPPER_TX_MODEL_LISTENER.toJava(listener)))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedTxModel_Builder_withExecutor",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedTxModel_Builder_withExecutor(
            final IsolateThread ignoredThread,
            final DxfgIndexedTxModelBuilderHandle builder,
            final DxfgExecutorHandle executor,
            @DxfgOut final WordPointer indexedTxModelBuilder
    ) {
        if (indexedTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `indexedTxModelBuilder` pointer is null");
        }

        indexedTxModelBuilder.write(NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_INDEXED_TX_MODEL_BUILDER.toJava(builder)
                        .withExecutor(NativeUtils.MAPPER_EXECUTOR.toJava(executor))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_newBuilder",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_newBuilder(
            final IsolateThread ignoredThread,
            final DxfgEventClazz eventType,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        timeSeriesTxModelBuilder.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(
                TimeSeriesTxModel.newBuilder(eventType.eventClass())));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_getFromTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_getFromTime(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelHandle model,
            @DxfgOut final CLongPointer fromTime
    ) {
        if (fromTime.isNull()) {
            throw new IllegalArgumentException("The `fromTime` pointer is null");
        }

        fromTime.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL.toJava(model).getFromTime());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_setFromTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_setFromTime(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelHandle model,
            final long fromTime
    ) {
        NativeUtils.MAPPER_TIME_SERIES_TX_MODEL.toJava(model).setFromTime(fromTime);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_isBatchProcessing",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_isBatchProcessing(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelHandle model,
            @DxfgOut final CInt32Pointer batchProcessing
    ) {
        if (batchProcessing.isNull()) {
            throw new IllegalArgumentException("The `batchProcessing` pointer is null");
        }

        batchProcessing.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL.toJava(model).isBatchProcessing() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_isSnapshotProcessing",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_isSnapshotProcessing(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelHandle model,
            @DxfgOut final CInt32Pointer snapshotProcessing
    ) {
        if (snapshotProcessing.isNull()) {
            throw new IllegalArgumentException("The `snapshotProcessing` pointer is null");
        }

        snapshotProcessing.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL.toJava(model).isSnapshotProcessing() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_attach",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_attach(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelHandle model,
            final DxfgFeed feed
    ) {
        NativeUtils.MAPPER_TIME_SERIES_TX_MODEL.toJava(model).attach(NativeUtils.MAPPER_FEED.toJava(feed));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_detach",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_detach(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelHandle model,
            final DxfgFeed feed
    ) {
        NativeUtils.MAPPER_TIME_SERIES_TX_MODEL.toJava(model).detach(NativeUtils.MAPPER_FEED.toJava(feed));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_setAggregationPeriod",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_setAggregationPeriod(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelHandle model,
            final DxfgTimePeriodHandle aggregationPeriod
    ) {
        NativeUtils.MAPPER_TIME_SERIES_TX_MODEL.toJava(model)
                .setAggregationPeriod(NativeUtils.MAPPER_TIME_PERIOD.toJava(aggregationPeriod));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_close",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_close(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelHandle model
    ) {
        NativeUtils.MAPPER_TIME_SERIES_TX_MODEL.toJava(model).close();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_withFromTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_withFromTime(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            final long fromTime,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        timeSeriesTxModelBuilder.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder).withFromTime(fromTime)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_withSorting",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_withSorting(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            final DxfgTimeSeriesTxModelSortOrder sortOrder,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        timeSeriesTxModelBuilder.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder).withSorting(sortOrder.sortOrder)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_ignoreRemoveEvents",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_ignoreRemoveEvents(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            final boolean ignoreRemoveEvents,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        timeSeriesTxModelBuilder.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder)
                        .ignoreRemoveEvents(ignoreRemoveEvents)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_ignoreEventsFromPast",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_ignoreEventsFromPast(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            final boolean ignoreEventFromPast,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        timeSeriesTxModelBuilder.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder)
                        .ignoreEventsFromPast(ignoreEventFromPast)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_withConfirmationTick",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_withConfirmationTick(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            final boolean confirmationTick,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        timeSeriesTxModelBuilder.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder)
                        .withConfirmationTick(confirmationTick)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_withEventPeek",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_withEventPeek(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            final VoidPointer ignoredEventPeek,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        timeSeriesTxModelBuilder.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder).withEventPeek(null)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_withEventPeekFunction",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_withEventPeekFunction(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            final DxfgTimeSeriesTxModelEventPeekFunction eventPeek,
            final VoidPointer userData,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        if (builder.isNull()) {
            throw new IllegalArgumentException("The `source` handle is null");
        }

        @SuppressWarnings("unchecked")
        final TimeSeriesTxModel.Builder<TimeSeriesEvent<?>> javaBuilder =
                (TimeSeriesTxModel.Builder<TimeSeriesEvent<?>>)
                        NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder);

        // A local class rather than a lambda keeps the captured word values in plain fields, as the listeners do.
        final class NativeCall implements Consumer<TimeSeriesEvent<?>> {
            @Override
            public void accept(final TimeSeriesEvent<?> javaEvent) {
                final DxfgEventType nativeEvent = NativeUtils.MAPPER_EVENT.toNative(javaEvent);

                try {
                    eventPeek.invoke(CurrentIsolate.getCurrentThread(), nativeEvent, userData);
                } finally {
                    NativeUtils.MAPPER_EVENT.release(nativeEvent);
                }
            }
        }

        // NULL removes the peek. The model calls the peek for each event before its listener gets the list.
        final NativeEventPeek<TimeSeriesEvent<?>> javaEventPeek =
                eventPeek.isNull() ? null : new NativeEventPeek<>(new NativeCall());

        timeSeriesTxModelBuilder.write(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(javaBuilder.withEventPeek(javaEventPeek)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_build",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_build(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            @DxfgOut final WordPointer timeSeriesTxModel
    ) {
        if (timeSeriesTxModel.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModel` pointer is null");
        }

        timeSeriesTxModel.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL.toNative(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder).build()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_withBatchProcessing",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_withBatchProcessing(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            final boolean isBatchProcessing,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        timeSeriesTxModelBuilder.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder)
                        .withBatchProcessing(isBatchProcessing)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_withSnapshotProcessing",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_withSnapshotProcessing(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            final boolean isSnapshotProcessing,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        timeSeriesTxModelBuilder.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder)
                        .withSnapshotProcessing(isSnapshotProcessing)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_withFeed",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_withFeed(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            final DxfgFeed feed,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        timeSeriesTxModelBuilder.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder)
                        .withFeed(NativeUtils.MAPPER_FEED.toJava(feed))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_withAggregationPeriod",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_withAggregationPeriod(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            final DxfgTimePeriodHandle aggregationPeriod,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        timeSeriesTxModelBuilder.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder)
                        .withAggregationPeriod(NativeUtils.MAPPER_TIME_PERIOD.toJava(aggregationPeriod))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_withSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_withSymbol(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            final DxfgSymbol symbol,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        timeSeriesTxModelBuilder.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder)
                        .withSymbol(NativeUtils.MAPPER_SYMBOL.toJava(symbol))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_withListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_withListener(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            final DxfgTxModelListenerHandle listener,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        timeSeriesTxModelBuilder.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder)
                        .withListener(forModel(NativeUtils.MAPPER_TX_MODEL_LISTENER.toJava(listener)))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeSeriesTxModel_Builder_withExecutor",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeSeriesTxModel_Builder_withExecutor(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesTxModelBuilderHandle builder,
            final DxfgExecutorHandle executor,
            @DxfgOut final WordPointer timeSeriesTxModelBuilder
    ) {
        if (timeSeriesTxModelBuilder.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesTxModelBuilder` pointer is null");
        }

        timeSeriesTxModelBuilder.write(NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toNative(
                NativeUtils.MAPPER_TIME_SERIES_TX_MODEL_BUILDER.toJava(builder)
                        .withExecutor(NativeUtils.MAPPER_EXECUTOR.toJava(executor))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TxModelListener_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TxModelListener_new(
            final IsolateThread ignoredThread,
            final DxfgTxModelListenerEventsReceivedFunction eventsReceived,
            final VoidPointer userData,
            @DxfgOut final WordPointer txModelListener
    ) {
        if (txModelListener.isNull()) {
            throw new IllegalArgumentException("The `txModelListener` pointer is null");
        }

        final class NativeTxModelListener extends NativeListener implements TxModelListener<IndexedEvent<?>> {
            @Override
            public void eventsReceived(
                    final IndexedEventSource source,
                    final List<IndexedEvent<?>> events,
                    final boolean isSnapshot
            ) {
                if (!enter()) {
                    return;
                }

                try {
                    final DxfgIndexedEventSourcePointer sourceNative =
                            NativeUtils.MAPPER_INDEXED_EVENT_SOURCE.toNative(source);

                    try {
                        final DxfgEventTypeListPointer eventsNative = NativeUtils.MAPPER_EVENTS.toNativeList(events);

                        try {
                            eventsReceived.invoke(CurrentIsolate.getCurrentThread(), sourceNative, eventsNative,
                                    isSnapshot ? 1 : 0, userData);
                        } finally {
                            NativeUtils.MAPPER_EVENTS.release(eventsNative);
                        }
                    } finally {
                        NativeUtils.MAPPER_INDEXED_EVENT_SOURCE.release(sourceNative);
                    }
                } finally {
                    exit();
                }
            }
        }

        txModelListener.write(NativeUtils.MAPPER_TX_MODEL_LISTENER.toNative(new NativeTxModelListener()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
