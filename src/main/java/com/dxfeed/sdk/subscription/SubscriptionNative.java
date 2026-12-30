// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.subscription;

import com.devexperts.util.TimePeriod;
import com.devexperts.util.TimePeriodInfo;
import com.dxfeed.api.DXFeedEventListener;
import com.dxfeed.api.DXFeedSubscription;
import com.dxfeed.api.osub.ObservableSubscriptionChangeListener;
import com.dxfeed.event.EventType;
import com.dxfeed.event.ListEventTypeMapper;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.events.DxfgEventClazz;
import com.dxfeed.sdk.events.DxfgEventClazzList;
import com.dxfeed.sdk.events.DxfgEventTypeListPointer;
import com.dxfeed.sdk.events.DxfgObservableSubscriptionChangeListener;
import com.dxfeed.sdk.events.DxfgObservableSubscriptionChangeListenerFunctionConfigurationChanged;
import com.dxfeed.sdk.events.DxfgObservableSubscriptionChangeListenerFunctionSubscriptionClosed;
import com.dxfeed.sdk.events.DxfgObservableSubscriptionChangeListenerFunctionSymbolsAdded;
import com.dxfeed.sdk.events.DxfgObservableSubscriptionChangeListenerFunctionSymbolsRemoved;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.feed.DxfgFeed;
import com.dxfeed.sdk.javac.DxfgExecutorHandle;
import com.dxfeed.sdk.javac.DxfgTimePeriodHandle;
import com.dxfeed.sdk.javac.NativeListener;
import com.dxfeed.sdk.subscriptioncontroller.DxfgSubscriptionControllerHandlePointer;
import com.dxfeed.sdk.symbol.DxfgSymbol;
import com.dxfeed.sdk.symbol.DxfgSymbolList;
import java.util.List;
import java.util.Set;
import org.graalvm.nativeimage.CurrentIsolate;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CLongPointer;
import org.graalvm.nativeimage.c.type.VoidPointer;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_subscription.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(SubscriptionDirectives.class)
public final class SubscriptionNative {

    private SubscriptionNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_new(
            final IsolateThread ignoredThread,
            final DxfgEventClazz dxfgClazz,
            @DxfgOut final WordPointer subscription
    ) {
        if (subscription.isNull()) {
            throw new IllegalArgumentException("The `subscription` pointer is null");
        }

        subscription.write(NativeUtils.MAPPER_SUBSCRIPTION.toNative(new DXFeedSubscription<>(dxfgClazz.clazz)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_newWithEventTypes",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_newWithEventTypes(
            final IsolateThread ignoredThread,
            final DxfgEventClazzList eventClazzList,
            @DxfgOut final WordPointer subscription
    ) {
        if (subscription.isNull()) {
            throw new IllegalArgumentException("The `subscription` pointer is null");
        }

        subscription.write(NativeUtils.MAPPER_SUBSCRIPTION.toNative(new DXFeedSubscription<>(
                ListEventTypeMapper.<EventType<?>>toArray(NativeUtils.MAPPER_EVENT_TYPES.toJavaList(eventClazzList)))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_getSubscriptionController",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_getSubscriptionController(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            @DxfgOut final DxfgSubscriptionControllerHandlePointer subscriptionController
    ) {
        if (subscriptionController.isNull()) {
            throw new IllegalArgumentException("The `subscriptionController` pointer is null");
        }

        //noinspection DataFlowIssue
        subscriptionController.write(NativeUtils.MAPPER_SUBSCRIPTION_CONTROLLER.toNative(
                NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).getSubscriptionController()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_attach",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_attach(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgFeed feed
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).attach(NativeUtils.MAPPER_FEED.toJava(feed));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_detach",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_detach(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgFeed feed
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).detach(NativeUtils.MAPPER_FEED.toJava(feed));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_isClosed",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_isClosed(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            @DxfgOut final CInt32Pointer closed
    ) {
        if (closed.isNull()) {
            throw new IllegalArgumentException("The `closed` pointer is null");
        }

        closed.write(NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).isClosed() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_close",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_close(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).close();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_getEventTypes",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_getEventTypes(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            @DxfgOut final WordPointer eventTypes
    ) {
        if (eventTypes.isNull()) {
            throw new IllegalArgumentException("The `eventTypes` pointer is null");
        }

        eventTypes.write(NativeUtils.MAPPER_EVENT_TYPES.toNativeList(
                NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).getEventTypes()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_containsEventType",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_containsEventType(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgEventClazz dxfgClazz,
            @DxfgOut final CInt32Pointer contains
    ) {
        if (contains.isNull()) {
            throw new IllegalArgumentException("The `contains` pointer is null");
        }

        contains.write(
                NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).containsEventType(dxfgClazz.clazz) ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_clear",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_clear(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).clear();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_getSymbols",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_getSymbols(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            @DxfgOut final WordPointer symbols
    ) {
        if (symbols.isNull()) {
            throw new IllegalArgumentException("The `symbols` pointer is null");
        }

        symbols.write(NativeUtils.MAPPER_SYMBOLS.toNativeList(
                NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).getSymbols()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_getDecoratedSymbols",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_getDecoratedSymbols(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            @DxfgOut final WordPointer symbols
    ) {
        if (symbols.isNull()) {
            throw new IllegalArgumentException("The `symbols` pointer is null");
        }

        symbols.write(NativeUtils.MAPPER_SYMBOLS.toNativeList(
                NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).getDecoratedSymbols()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_setSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_setSymbol(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgSymbol dxfgSymbol
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription)
                .setSymbols(NativeUtils.MAPPER_SYMBOL.toJava(dxfgSymbol));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_setSymbols",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_setSymbols(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgSymbolList dxfgSymbolList
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription)
                .setSymbols(NativeUtils.MAPPER_SYMBOLS.toJavaList(dxfgSymbolList));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_addSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_addSymbol(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgSymbol dxfgSymbol
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription)
                .addSymbols(NativeUtils.MAPPER_SYMBOL.toJava(dxfgSymbol));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_addSymbols",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_addSymbols(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgSymbolList symbols
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription)
                .addSymbols(NativeUtils.MAPPER_SYMBOLS.toJavaList(symbols));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_removeSymbol",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_removeSymbol(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgSymbol dxfgSymbol
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription)
                .removeSymbols(NativeUtils.MAPPER_SYMBOL.toJava(dxfgSymbol));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_removeSymbols",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_removeSymbols(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgSymbolList symbols
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription)
                .removeSymbols(NativeUtils.MAPPER_SYMBOLS.toJavaList(symbols));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_getExecutor",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_getExecutor(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            @DxfgOut final WordPointer executor
    ) {
        if (executor.isNull()) {
            throw new IllegalArgumentException("The `executor` pointer is null");
        }

        executor.write(NativeUtils.MAPPER_EXECUTOR.toNative(
                NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).getExecutor()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_setExecutor",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_setExecutor(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgExecutorHandle executor
    ) {
        final DXFeedSubscription<EventType<?>> subscription = NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription);
        EventQueue.setExecutor(subscription::getExecutor, subscription::setExecutor,
                NativeUtils.MAPPER_EXECUTOR.toJava(executor));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_getAggregationPeriod",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_getAggregationPeriod(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            @DxfgOut final WordPointer period
    ) {
        if (period.isNull()) {
            throw new IllegalArgumentException("The `period` pointer is null");
        }

        //noinspection DataFlowIssue

        period.write(NativeUtils.MAPPER_TIME_PERIOD.toNative(
                NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).getAggregationPeriod()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_getAggregationPeriodMillis",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_getAggregationPeriodMillis(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            @DxfgOut final CLongPointer aggregationPeriod
    ) {
        if (aggregationPeriod.isNull()) {
            throw new IllegalArgumentException("The `aggregationPeriod` pointer is null");
        }

        //noinspection DataFlowIssue
        aggregationPeriod.write(
                NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).getAggregationPeriod().getTime());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_setAggregationPeriod",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_setAggregationPeriod(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgTimePeriodHandle timePeriod
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription)
                .setAggregationPeriod(NativeUtils.MAPPER_TIME_PERIOD.toJava(timePeriod));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_setAggregationPeriodMillis",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_setAggregationPeriodMillis(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final long timePeriod
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription)
                .setAggregationPeriod(TimePeriod.valueOf(timePeriod));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_getAggregationPeriodInfo",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_getAggregationPeriodInfo(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            @DxfgOut final CLongPointer min,
            @DxfgOut final CLongPointer max
    ) {
        if (min.isNull() || max.isNull()) {
            throw new IllegalArgumentException("The `min` or `max` pointer is null");
        }

        //noinspection DataFlowIssue
        final TimePeriodInfo info = NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).getAggregationPeriodInfo();

        min.write(info.getMin());
        max.write(info.getMax());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_getTotalDroppedEvents",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_getTotalDroppedEvents(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            @DxfgOut final CLongPointer droppedEvents
    ) {
        if (droppedEvents.isNull()) {
            throw new IllegalArgumentException("The `droppedEvents` pointer is null");
        }

        //noinspection DataFlowIssue
        droppedEvents.write(NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).getTotalDroppedEvents());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedEventListener_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedEventListener_new(
            final IsolateThread ignoredThread,
            final DxfgFeedEventListenerFunction dxfgFeedEventListenerFunction,
            final VoidPointer userData,
            @DxfgOut final WordPointer listener
    ) {
        if (listener.isNull()) {
            throw new IllegalArgumentException("The `listener` pointer is null");
        }

        final class Listener extends NativeListener implements DXFeedEventListener<EventType<?>> {
            @Override
            public void eventsReceived(final List<EventType<?>> events) {
                if (!enter()) {
                    return;
                }
                try {
                    final DxfgEventTypeListPointer nativeEvents = NativeUtils.MAPPER_EVENTS.toNativeList(events);
                    dxfgFeedEventListenerFunction.invoke(CurrentIsolate.getCurrentThread(), nativeEvents, userData);
                    NativeUtils.MAPPER_EVENTS.release(nativeEvents);
                } finally {
                    exit();
                }
            }
        }

        listener.write(NativeUtils.MAPPER_FEED_EVENT_LISTENER.toNative(new Listener()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_addEventListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_addEventListener(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgFeedEventListener dxfgFeedEventListener
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription)
                .addEventListener(NativeUtils.MAPPER_FEED_EVENT_LISTENER.toJava(dxfgFeedEventListener));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_removeEventListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_removeEventListener(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgFeedEventListener dxfgFeedEventListener
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription)
                .removeEventListener(NativeUtils.MAPPER_FEED_EVENT_LISTENER.toJava(dxfgFeedEventListener));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_addChangeListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_addChangeListener(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgObservableSubscriptionChangeListener dxfgFeedEventListener
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).addChangeListener(
                NativeUtils.MAPPER_OBSERVABLE_SUBSCRIPTION_CHANGE_LISTENER.toJava(dxfgFeedEventListener));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_removeChangeListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_removeChangeListener(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final DxfgObservableSubscriptionChangeListener dxfgFeedEventListener
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).removeChangeListener(
                NativeUtils.MAPPER_OBSERVABLE_SUBSCRIPTION_CHANGE_LISTENER.toJava(dxfgFeedEventListener));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_getEventsBatchLimit",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_getEventsBatchLimit(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            @DxfgOut final CInt32Pointer eventsBatchLimit
    ) {
        if (eventsBatchLimit.isNull()) {
            throw new IllegalArgumentException("The `eventsBatchLimit` pointer is null");
        }

        eventsBatchLimit.write(NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).getEventsBatchLimit());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedSubscription_setEventsBatchLimit",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedSubscription_setEventsBatchLimit(
            final IsolateThread ignoredThread,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> dxfgSubscription,
            final int eventsBatchLimit
    ) {
        NativeUtils.MAPPER_SUBSCRIPTION.toJava(dxfgSubscription).setEventsBatchLimit(eventsBatchLimit);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_ObservableSubscriptionChangeListener_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_ObservableSubscriptionChangeListener_new(
            final IsolateThread ignoredThread,
            final DxfgObservableSubscriptionChangeListenerFunctionSymbolsAdded functionSymbolsAdded,
            final DxfgObservableSubscriptionChangeListenerFunctionSymbolsRemoved functionSymbolsRemoved,
            final DxfgObservableSubscriptionChangeListenerFunctionSubscriptionClosed functionSubscriptionClosed,
            final VoidPointer userData,
            @DxfgOut final WordPointer listener
    ) {
        if (listener.isNull()) {
            throw new IllegalArgumentException("The `listener` pointer is null");
        }

        final class Listener extends NativeListener implements ObservableSubscriptionChangeListener {
            @Override
            public void symbolsAdded(final Set<?> symbols) {
                if (!enter()) {
                    return;
                }
                try {
                    final DxfgSymbolList dxfgSymbolList = NativeUtils.MAPPER_SYMBOLS.toNativeList(symbols);
                    functionSymbolsAdded.invoke(CurrentIsolate.getCurrentThread(), dxfgSymbolList, userData);
                    NativeUtils.MAPPER_SYMBOLS.release(dxfgSymbolList);
                } finally {
                    exit();
                }
            }

            @Override
            public void symbolsRemoved(final Set<?> symbols) {
                if (!enter()) {
                    return;
                }
                try {
                    final DxfgSymbolList dxfgSymbolList = NativeUtils.MAPPER_SYMBOLS.toNativeList(symbols);
                    functionSymbolsRemoved.invoke(CurrentIsolate.getCurrentThread(), dxfgSymbolList, userData);
                    NativeUtils.MAPPER_SYMBOLS.release(dxfgSymbolList);
                } finally {
                    exit();
                }
            }

            @Override
            public void subscriptionClosed() {
                if (!enter()) {
                    return;
                }
                try {
                    functionSubscriptionClosed.invoke(CurrentIsolate.getCurrentThread(), userData);
                } finally {
                    exit();
                }
            }
        }

        listener.write(NativeUtils.MAPPER_OBSERVABLE_SUBSCRIPTION_CHANGE_LISTENER.toNative(new Listener()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_ObservableSubscriptionChangeListener_newWithConfigurationChanged",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_ObservableSubscriptionChangeListener_newWithConfigurationChanged(
            final IsolateThread ignoredThread,
            final DxfgObservableSubscriptionChangeListenerFunctionSymbolsAdded functionSymbolsAdded,
            final DxfgObservableSubscriptionChangeListenerFunctionSymbolsRemoved functionSymbolsRemoved,
            final DxfgObservableSubscriptionChangeListenerFunctionSubscriptionClosed functionSubscriptionClosed,
            final DxfgObservableSubscriptionChangeListenerFunctionConfigurationChanged functionConfigurationChanged,
            final VoidPointer userData,
            @DxfgOut final WordPointer listener
    ) {
        if (listener.isNull()) {
            throw new IllegalArgumentException("The `listener` pointer is null");
        }

        listener.write(NativeUtils.MAPPER_OBSERVABLE_SUBSCRIPTION_CHANGE_LISTENER.toNative(
                new ChangeListener(
                        functionSymbolsAdded,
                        functionSymbolsRemoved,
                        functionSubscriptionClosed,
                        functionConfigurationChanged,
                        userData)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    /**
     * The subscription change listener of
     * {@code dxfg_v4_ObservableSubscriptionChangeListener_newWithConfigurationChanged}: each of its native functions
     * may be NULL and is not called then.
     */
    private static final class ChangeListener extends NativeListener implements ObservableSubscriptionChangeListener {
        private final DxfgObservableSubscriptionChangeListenerFunctionSymbolsAdded functionSymbolsAdded;
        private final DxfgObservableSubscriptionChangeListenerFunctionSymbolsRemoved functionSymbolsRemoved;
        private final DxfgObservableSubscriptionChangeListenerFunctionSubscriptionClosed functionSubscriptionClosed;
        private final DxfgObservableSubscriptionChangeListenerFunctionConfigurationChanged functionConfigurationChanged;
        private final VoidPointer userData;

        ChangeListener(
                final DxfgObservableSubscriptionChangeListenerFunctionSymbolsAdded functionSymbolsAdded,
                final DxfgObservableSubscriptionChangeListenerFunctionSymbolsRemoved functionSymbolsRemoved,
                final DxfgObservableSubscriptionChangeListenerFunctionSubscriptionClosed functionSubscriptionClosed,
                final DxfgObservableSubscriptionChangeListenerFunctionConfigurationChanged functionConfigurationChanged,
                final VoidPointer userData
        ) {
            this.functionSymbolsAdded = functionSymbolsAdded;
            this.functionSymbolsRemoved = functionSymbolsRemoved;
            this.functionSubscriptionClosed = functionSubscriptionClosed;
            this.functionConfigurationChanged = functionConfigurationChanged;
            this.userData = userData;
        }

        @Override
        public void symbolsAdded(final Set<?> symbols) {
            if (functionSymbolsAdded.isNull() || !enter()) {
                return;
            }
            try {
                final DxfgSymbolList dxfgSymbolList = NativeUtils.MAPPER_SYMBOLS.toNativeList(symbols);
                try {
                    functionSymbolsAdded.invoke(CurrentIsolate.getCurrentThread(), dxfgSymbolList, userData);
                } finally {
                    NativeUtils.MAPPER_SYMBOLS.release(dxfgSymbolList);
                }
            } finally {
                exit();
            }
        }

        @Override
        public void symbolsRemoved(final Set<?> symbols) {
            if (functionSymbolsRemoved.isNull() || !enter()) {
                return;
            }
            try {
                final DxfgSymbolList dxfgSymbolList = NativeUtils.MAPPER_SYMBOLS.toNativeList(symbols);
                try {
                    functionSymbolsRemoved.invoke(CurrentIsolate.getCurrentThread(), dxfgSymbolList, userData);
                } finally {
                    NativeUtils.MAPPER_SYMBOLS.release(dxfgSymbolList);
                }
            } finally {
                exit();
            }
        }

        @Override
        public void subscriptionClosed() {
            if (functionSubscriptionClosed.isNull() || !enter()) {
                return;
            }
            try {
                functionSubscriptionClosed.invoke(CurrentIsolate.getCurrentThread(), userData);
            } finally {
                exit();
            }
        }

        @Override
        public void configurationChanged() {
            if (functionConfigurationChanged.isNull() || !enter()) {
                return;
            }
            try {
                functionConfigurationChanged.invoke(CurrentIsolate.getCurrentThread(), userData);
            } finally {
                exit();
            }
        }
    }
}
