// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.indexedeventtxmodel;

import com.devexperts.util.TimePeriod;
import com.dxfeed.api.osub.IndexedEventSubscriptionSymbol;
import com.dxfeed.event.IndexedEvent;
import com.dxfeed.model.IndexedEventTxModel;
import com.dxfeed.model.IndexedEventTxModel.Builder;
import com.dxfeed.model.IndexedEventTxModel.Listener;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.events.DxfgEventClazz;
import com.dxfeed.sdk.events.DxfgEventTypeListPointer;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.feed.DxfgFeed;
import com.dxfeed.sdk.javac.DxfgExecutorHandle;
import com.dxfeed.sdk.javac.DxfgTimePeriodHandle;
import com.dxfeed.sdk.javac.NativeListener;
import com.dxfeed.sdk.source.DxfgIndexedEventSourcePointer;
import com.dxfeed.sdk.source.DxfgIndexedEventSourcePointerPointer;
import com.dxfeed.sdk.subscriptioncontroller.DxfgSubscriptionControllerHandlePointer;
import com.dxfeed.sdk.symbol.DxfgSymbol;
import com.dxfeed.sdk.symbol.DxfgSymbolPointer;
import java.util.List;
import org.graalvm.nativeimage.CurrentIsolate;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CCharPointerPointer;
import org.graalvm.nativeimage.c.type.CConst;
import org.graalvm.nativeimage.c.type.VoidPointer;

/**
 * The entry points of dxfg_v4_indexed_event_tx_model.h. Each one returns a status and its result through an out
 * parameter (see dxfg_v4_api.h).
 */
@CContext(IndexedEventTxModelDirectives.class)
public final class IndexedEventTxModelNative {

    /**
     * The listener for a model of the events of type {@code E}. The listeners of
     * dxfg_v4_IndexedEventTxModel_Listener_new take the events of any type (they pass them to the C code), so they fit
     * a model of any events.
     */
    @SuppressWarnings("unchecked")
    private static <E extends IndexedEvent<?>> Listener<E> forModel(final Listener<IndexedEvent<?>> listener) {
        return (Listener<E>) (Listener<?>) listener;
    }

    private IndexedEventTxModelNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_newBuilder",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_newBuilder(
            final IsolateThread ignoredThread,
            final DxfgEventClazz eventType,
            @DxfgOut final DxfgIndexedEventTxModelBuilderHandlePointer builder
    ) {
        if (builder.isNull()) {
            throw new IllegalArgumentException("The `builder` pointer is null");
        }

        builder.write(NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL_BUILDER.toNative(
                IndexedEventTxModel.newBuilder(eventType.eventClass())));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_getIndexedEventSubscriptionSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_getIndexedEventSubscriptionSymbol(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelHandle model,
            @DxfgOut final DxfgSymbolPointer symbol
    ) {
        if (symbol.isNull()) {
            throw new IllegalArgumentException("The `symbol` pointer is null");
        }

        //noinspection DataFlowIssue
        symbol.write(NativeUtils.MAPPER_SYMBOL.toNative(
                NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL.toJava(model).getIndexedEventSubscriptionSymbol()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_getSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_getSymbol(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelHandle model,
            @DxfgOut final CCharPointerPointer symbol
    ) {
        if (symbol.isNull()) {
            throw new IllegalArgumentException("The `symbol` pointer is null");
        }

        //noinspection DataFlowIssue
        symbol.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL.toJava(model).getSymbol()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_getSource",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_getSource(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelHandle model,
            @DxfgOut final DxfgIndexedEventSourcePointerPointer source
    ) {
        if (source.isNull()) {
            throw new IllegalArgumentException("The `source` pointer is null");
        }

        //noinspection DataFlowIssue
        source.write(NativeUtils.MAPPER_INDEXED_EVENT_SOURCE.toNative(
                NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL.toJava(model).getSource()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_getSubscriptionController",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_getSubscriptionController(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelHandle model,
            @DxfgOut final DxfgSubscriptionControllerHandlePointer subscriptionController
    ) {
        if (subscriptionController.isNull()) {
            throw new IllegalArgumentException("The `subscriptionController` pointer is null");
        }

        //noinspection DataFlowIssue
        subscriptionController.write(NativeUtils.MAPPER_SUBSCRIPTION_CONTROLLER.toNative(
                NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL.toJava(model).getSubscriptionController()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_isClosed",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_isClosed(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelHandle model,
            @DxfgOut final CInt32Pointer isClosed
    ) {
        if (isClosed.isNull()) {
            throw new IllegalArgumentException("The `isClosed` pointer is null");
        }

        //noinspection DataFlowIssue
        isClosed.write(NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL.toJava(model).isClosed() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_close",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_close(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelHandle model
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL.toJava(model).close();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_Builder_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_Builder_new(
            final IsolateThread ignoredThread,
            final DxfgEventClazz eventType,
            @DxfgOut final DxfgIndexedEventTxModelBuilderHandlePointer builder
    ) {
        if (builder.isNull()) {
            throw new IllegalArgumentException("The `builder` pointer is null");
        }

        builder.write(NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL_BUILDER.toNative(
                new Builder<>(eventType.eventClass())));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_Builder_withFeed",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_Builder_withFeed(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelBuilderHandle builder,
            final DxfgFeed feed
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL_BUILDER.toJava(builder)
                .withFeed(NativeUtils.MAPPER_FEED.toJava(feed));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_Builder_withSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_Builder_withSymbol(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelBuilderHandle builder,
            final DxfgSymbol symbol
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL_BUILDER.toJava(builder)
                .withSymbol((IndexedEventSubscriptionSymbol<?>) NativeUtils.MAPPER_SYMBOL.toJava(symbol));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_Builder_withStringSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_Builder_withStringSymbol(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelBuilderHandle builder,
            @CConst final CCharPointer symbol
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL_BUILDER.toJava(builder)
                .withSymbol(NativeUtils.MAPPER_STRING.toJava(symbol));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_Builder_withSource",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_Builder_withSource(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelBuilderHandle builder,
            final DxfgIndexedEventSourcePointer source
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL_BUILDER.toJava(builder)
                .withSource(NativeUtils.MAPPER_INDEXED_EVENT_SOURCE.toJava(source));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_Listener_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_Listener_new(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelListenerEventsReceivedFunctionPointer eventsReceived,
            final VoidPointer userData,
            @DxfgOut final DxfgIndexedEventTxModelListenerHandlePointer listener
    ) {
        if (listener.isNull()) {
            throw new IllegalArgumentException("The `listener` pointer is null");
        }

        final class NativeTxModelListener extends NativeListener implements Listener<IndexedEvent<?>> {
            @Override
            public void eventsReceived(final List<IndexedEvent<?>> events, final boolean isSnapshot) {
                if (!enter()) {
                    return;
                }
                try {
                    DxfgEventTypeListPointer eventsNative = NativeUtils.MAPPER_EVENTS.toNativeList(events);
                    int isSnapshotNative = isSnapshot ? 1 : 0;
                    eventsReceived.invoke(CurrentIsolate.getCurrentThread(), eventsNative, isSnapshotNative, userData);
                    NativeUtils.MAPPER_EVENTS.release(eventsNative);
                } finally {
                    exit();
                }
            }
        }

        listener.write(NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL_LISTENER.toNative(new NativeTxModelListener()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_Builder_withListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_Builder_withListener(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelBuilderHandle builder,
            final DxfgIndexedEventTxModelListenerHandle listener
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL_BUILDER.toJava(builder)
                .withListener(forModel(NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL_LISTENER.toJava(listener)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_Builder_withEventsBatchLimit",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_Builder_withEventsBatchLimit(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelBuilderHandle builder,
            final int eventsBatchLimit
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL_BUILDER.toJava(builder)
                .withEventsBatchLimit(eventsBatchLimit);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_Builder_withAggregationPeriod",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_Builder_withAggregationPeriod(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelBuilderHandle builder,
            final DxfgTimePeriodHandle aggregationPeriod
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL_BUILDER.toJava(builder)
                .withAggregationPeriod(NativeUtils.MAPPER_TIME_PERIOD.toJava(aggregationPeriod));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_Builder_withAggregationPeriodMillis",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_Builder_withAggregationPeriodMillis(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelBuilderHandle builder,
            final long aggregationPeriod
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL_BUILDER.toJava(builder)
                .withAggregationPeriod(TimePeriod.valueOf(aggregationPeriod));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_Builder_withExecutor",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_Builder_withExecutor(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelBuilderHandle builder,
            final DxfgExecutorHandle executor
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL_BUILDER.toJava(builder)
                .withExecutor(NativeUtils.MAPPER_EXECUTOR.toJava(executor));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IndexedEventTxModel_Builder_build",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IndexedEventTxModel_Builder_build(
            final IsolateThread ignoredThread,
            final DxfgIndexedEventTxModelBuilderHandle builder,
            @DxfgOut final DxfgIndexedEventTxModelHandlePointer model
    ) {
        if (model.isNull()) {
            throw new IllegalArgumentException("The `model` pointer is null");
        }

        //noinspection DataFlowIssue
        model.write(NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL.toNative(
                NativeUtils.MAPPER_INDEXED_EVENT_TX_MODEL_BUILDER.toJava(builder)
                        .build()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
