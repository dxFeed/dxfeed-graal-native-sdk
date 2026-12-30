// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.feed;

import com.dxfeed.api.DXEndpoint;
import com.dxfeed.api.DXFeed;
import com.dxfeed.api.DXFeedSubscription;
import com.dxfeed.api.DXFeedTimeSeriesSubscription;
import com.dxfeed.event.EventType;
import com.dxfeed.event.LastingEvent;
import com.dxfeed.event.ListEventTypeMapper;
import com.dxfeed.event.TimeSeriesEvent;
import com.dxfeed.event.market.OrderSource;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.events.DxfgEventClazz;
import com.dxfeed.sdk.events.DxfgEventClazzList;
import com.dxfeed.sdk.events.DxfgEventType;
import com.dxfeed.sdk.events.DxfgEventTypeListPointer;
import com.dxfeed.sdk.events.DxfgEventTypeListPointerPointer;
import com.dxfeed.sdk.events.DxfgEventTypePointer;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.javac.JavaObjectHandler;
import com.dxfeed.sdk.subscription.DxfgSubscription;
import com.dxfeed.sdk.subscription.DxfgTimeSeriesSubscription;
import com.dxfeed.sdk.subscription.EventQueue;
import com.dxfeed.sdk.symbol.DxfgSymbol;
import com.dxfeed.sdk.system.IsolateResources;
import com.dxfeed.sdk.system.QdPropertyDefaults;
import java.util.ArrayList;
import java.util.List;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CConst;
import org.graalvm.nativeimage.c.type.CLongPointer;
import org.graalvm.nativeimage.c.type.WordPointer;
import org.graalvm.word.WordFactory;

/**
 * The entry points of dxfg_v4_feed.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(FeedDirectives.class)
public final class FeedNative {

    private FeedNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_getInstance",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_getInstance(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer feed
    ) {
        if (feed.isNull()) {
            throw new IllegalArgumentException("The `feed` pointer is null");
        }

        QdPropertyDefaults.apply();
        IsolateResources.register(DXEndpoint.getInstance()); // DXFeed.getInstance() is its feed

        feed.write(NativeUtils.MAPPER_FEED.toNative(DXFeed.getInstance()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_createSubscription",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_createSubscription(
            final IsolateThread ignoredThread,
            final DxfgFeed dxfgFeed,
            final DxfgEventClazz dxfgClazz,
            @DxfgOut final WordPointer subscription
    ) {
        if (subscription.isNull()) {
            throw new IllegalArgumentException("The `subscription` pointer is null");
        }

        subscription.write(NativeUtils.MAPPER_SUBSCRIPTION.toNative(
                NativeUtils.MAPPER_FEED.toJava(dxfgFeed).createSubscription(dxfgClazz.clazz)
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_createSubscriptionWithEventTypes",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_createSubscriptionWithEventTypes(
            final IsolateThread ignoredThread,
            final DxfgFeed dxfgFeed,
            final DxfgEventClazzList eventClazzList,
            @DxfgOut final WordPointer subscription
    ) {
        if (subscription.isNull()) {
            throw new IllegalArgumentException("The `subscription` pointer is null");
        }

        subscription.write(NativeUtils.MAPPER_SUBSCRIPTION.toNative(
                NativeUtils.MAPPER_FEED.toJava(dxfgFeed).createSubscription(
                        ListEventTypeMapper.<EventType<?>>toArray(
                                NativeUtils.MAPPER_EVENT_TYPES.toJavaList(eventClazzList))
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_createTimeSeriesSubscription",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_createTimeSeriesSubscription(
            final IsolateThread ignoredThread,
            final DxfgFeed feed,
            final DxfgEventClazz dxfgClazz,
            @DxfgOut final WordPointer timeSeriesSubscription
    ) {
        if (timeSeriesSubscription.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesSubscription` pointer is null");
        }

        timeSeriesSubscription.write(NativeUtils.MAPPER_TIME_SERIES_SUBSCRIPTION.toNative(
                NativeUtils.MAPPER_FEED.toJava(feed)
                        .createTimeSeriesSubscription(dxfgClazz.eventClass())
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_createTimeSeriesSubscriptionWithEventTypes",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_createTimeSeriesSubscriptionWithEventTypes(
            final IsolateThread ignoredThread,
            final DxfgFeed feed,
            final DxfgEventClazzList eventClazzList,
            @DxfgOut final WordPointer timeSeriesSubscription
    ) {
        if (timeSeriesSubscription.isNull()) {
            throw new IllegalArgumentException("The `timeSeriesSubscription` pointer is null");
        }

        timeSeriesSubscription.write(NativeUtils.MAPPER_TIME_SERIES_SUBSCRIPTION.toNative(
                NativeUtils.MAPPER_FEED.toJava(feed).createTimeSeriesSubscription(
                        ListEventTypeMapper.<TimeSeriesEvent<?>>toArray(
                                NativeUtils.MAPPER_EVENT_TYPES.toJavaList(eventClazzList))
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_attachSubscription",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_attachSubscription(
            final IsolateThread ignoredThread,
            final DxfgFeed feed,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> subscription
    ) {
        NativeUtils.MAPPER_FEED.toJava(feed).attachSubscription(NativeUtils.MAPPER_SUBSCRIPTION.toJava(subscription));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_detachSubscription",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_detachSubscription(
            final IsolateThread ignoredThread,
            final DxfgFeed feed,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> subscription
    ) {
        NativeUtils.MAPPER_FEED.toJava(feed).detachSubscription(NativeUtils.MAPPER_SUBSCRIPTION.toJava(subscription));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_detachSubscriptionAndClear",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_detachSubscriptionAndClear(
            final IsolateThread ignoredThread,
            final DxfgFeed feed,
            final DxfgSubscription<DXFeedSubscription<EventType<?>>> subscription
    ) {
        EventQueue.detachSubscriptionAndClear(NativeUtils.MAPPER_FEED.toJava(feed),
                NativeUtils.MAPPER_SUBSCRIPTION.toJava(subscription));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_getLastEventIfSubscribed",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_getLastEventIfSubscribed(
            final IsolateThread ignoredThread,
            final DxfgFeed feed,
            final DxfgEventClazz dxfgClazz,
            final DxfgSymbol dxfgSymbol,
            @DxfgOut final WordPointer event
    ) {
        if (event.isNull()) {
            throw new IllegalArgumentException("The `event` pointer is null");
        }

        event.write(NativeUtils.MAPPER_EVENT.toNative(
                NativeUtils.MAPPER_FEED.toJava(feed).getLastEventIfSubscribed(
                        dxfgClazz.eventClass(),
                        NativeUtils.MAPPER_SYMBOL.toJava(dxfgSymbol)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_getIndexedEventsIfSubscribed",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_getIndexedEventsIfSubscribed(
            final IsolateThread ignoredThread,
            final DxfgFeed feed,
            final DxfgEventClazz dxfgClazz,
            final DxfgSymbol dxfgSymbol,
            final CCharPointer source,
            @DxfgOut final WordPointer events
    ) {
        if (events.isNull()) {
            throw new IllegalArgumentException("The `events` pointer is null");
        }

        events.write(NativeUtils.MAPPER_EVENTS.toNativeList(
                NativeUtils.MAPPER_FEED.toJava(feed).getIndexedEventsIfSubscribed(
                        dxfgClazz.eventClass(),
                        NativeUtils.MAPPER_SYMBOL.toJava(dxfgSymbol),
                        OrderSource.valueOf(NativeUtils.MAPPER_STRING.toJava(source))
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_getTimeSeriesIfSubscribed",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_getTimeSeriesIfSubscribed(
            final IsolateThread ignoredThread,
            final DxfgFeed feed,
            final DxfgEventClazz dxfgClazz,
            final DxfgSymbol dxfgSymbol,
            final long fromTime,
            final long toTime,
            @DxfgOut final WordPointer events
    ) {
        if (events.isNull()) {
            throw new IllegalArgumentException("The `events` pointer is null");
        }

        events.write(NativeUtils.MAPPER_EVENTS.toNativeList(
                NativeUtils.MAPPER_FEED.toJava(feed).getTimeSeriesIfSubscribed(
                        dxfgClazz.eventClass(),
                        NativeUtils.MAPPER_SYMBOL.toJava(dxfgSymbol),
                        fromTime,
                        toTime
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_getLastEvent",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_getLastEvent(
            final IsolateThread ignoredThread,
            final DxfgFeed feed,
            @CConst final DxfgEventType nativeEvent,
            @DxfgOut final DxfgEventTypePointer lastEvent
    ) {
        if (lastEvent.isNull()) {
            throw new IllegalArgumentException("The `lastEvent` pointer is null");
        }

        // NULL on error
        lastEvent.write(WordFactory.nullPointer());

        final LastingEvent<?> javaEvent = (LastingEvent<?>) NativeUtils.MAPPER_EVENT.toJava(nativeEvent);

        if (javaEvent == null) {
            throw new IllegalArgumentException("The `event` pointer is null");
        }

        lastEvent.write(
                NativeUtils.MAPPER_EVENT.toNative(NativeUtils.MAPPER_FEED.toJava(feed).getLastEvent(javaEvent)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_getLastEvents",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_getLastEvents(
            final IsolateThread ignoredThread,
            final DxfgFeed feed,
            @CConst final DxfgEventTypeListPointer nativeEvents,
            @DxfgOut final DxfgEventTypeListPointerPointer lastEvents
    ) {
        if (lastEvents.isNull()) {
            throw new IllegalArgumentException("The `lastEvents` pointer is null");
        }

        // NULL on error
        lastEvents.write(WordFactory.nullPointer());

        if (nativeEvents.isNull()) {
            throw new IllegalArgumentException("The `events` pointer is null");
        }

        final List<LastingEvent<?>> javaEvents = new ArrayList<>(nativeEvents.getSize());

        for (final EventType<?> javaEvent : NativeUtils.MAPPER_EVENTS.toJavaList(nativeEvents)) {
            if (javaEvent == null) {
                throw new IllegalArgumentException("The `events` list contains a null event");
            }

            javaEvents.add((LastingEvent<?>) javaEvent);
        }

        lastEvents.write(
                NativeUtils.MAPPER_EVENTS.toNativeList(NativeUtils.MAPPER_FEED.toJava(feed).getLastEvents(javaEvents)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedTimeSeriesSubscription_setFromTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedTimeSeriesSubscription_setFromTime(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesSubscription dxfgTimeSeriesSubscription,
            final long fromTime
    ) {
        NativeUtils.MAPPER_TIME_SERIES_SUBSCRIPTION.toJava(dxfgTimeSeriesSubscription).setFromTime(fromTime);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeedTimeSeriesSubscription_getFromTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeedTimeSeriesSubscription_getFromTime(
            final IsolateThread ignoredThread,
            final DxfgTimeSeriesSubscription dxfgTimeSeriesSubscription,
            @DxfgOut final CLongPointer fromTime
    ) {
        if (fromTime.isNull()) {
            throw new IllegalArgumentException("The `fromTime` pointer is null");
        }

        if (dxfgTimeSeriesSubscription.isNull()) {
            throw new IllegalArgumentException("The `sub` handle is null");
        }

        // Read as an Object first: a handle of a plain subscription fails with a clear message, not a cast error.
        @SuppressWarnings("unchecked") final Object subscription = NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(
                (JavaObjectHandler<Object>) (JavaObjectHandler<?>) dxfgTimeSeriesSubscription);

        if (!(subscription instanceof DXFeedTimeSeriesSubscription)) {
            throw new IllegalArgumentException("The `sub` handle is not a time series subscription: "
                    + (subscription == null ? "null" : subscription.getClass().getName()));
        }

        fromTime.write(((DXFeedTimeSeriesSubscription<?>) subscription).getFromTime());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
