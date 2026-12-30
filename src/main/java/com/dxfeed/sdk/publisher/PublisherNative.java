// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.publisher;

import com.dxfeed.api.DXEndpoint;
import com.dxfeed.api.DXPublisher;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.events.DxfgEventClazz;
import com.dxfeed.sdk.events.DxfgEventTypeListPointer;
import com.dxfeed.sdk.events.DxfgObservableSubscriptionChangeListener;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.system.IsolateResources;
import com.dxfeed.sdk.system.QdPropertyDefaults;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_publisher.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(PublisherDirectives.class)
public final class PublisherNative {

    private PublisherNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_DXPublisher_getInstance",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXPublisher_getInstance(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer publisher
    ) {
        if (publisher.isNull()) {
            throw new IllegalArgumentException("The `publisher` pointer is null");
        }

        QdPropertyDefaults.apply();
        // DXPublisher.getInstance() is its publisher
        IsolateResources.register(DXEndpoint.getInstance(DXEndpoint.Role.PUBLISHER));

        publisher.write(NativeUtils.MAPPER_PUBLISHER.toNative(DXPublisher.getInstance()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXPublisher_publishEvents",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXPublisher_publishEvents(
            final IsolateThread ignoredThread,
            final DxfgPublisher dxfgPublisher,
            final DxfgEventTypeListPointer events
    ) {
        NativeUtils.MAPPER_PUBLISHER.toJava(dxfgPublisher)
                .publishEvents(NativeUtils.MAPPER_EVENTS.toJavaList(events));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXPublisher_getSubscription",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXPublisher_getSubscription(
            final IsolateThread ignoredThread,
            final DxfgPublisher dxfgPublisher,
            final DxfgEventClazz dxfgClazz,
            @DxfgOut final WordPointer subscription
    ) {
        if (subscription.isNull()) {
            throw new IllegalArgumentException("The `subscription` pointer is null");
        }

        subscription.write(NativeUtils.MAPPER_OBSERVABLE_SUBSCRIPTION.toNative(
                NativeUtils.MAPPER_PUBLISHER.toJava(dxfgPublisher).getSubscription(dxfgClazz.clazz)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_ObservableSubscription_isClosed",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_ObservableSubscription_isClosed(
            final IsolateThread ignoredThread,
            final DxfgObservableSubscription dxfgObservableSubscription,
            @DxfgOut final CInt32Pointer closed
    ) {
        if (closed.isNull()) {
            throw new IllegalArgumentException("The `closed` pointer is null");
        }

        closed.write(NativeUtils.MAPPER_OBSERVABLE_SUBSCRIPTION.toJava(dxfgObservableSubscription).isClosed() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_ObservableSubscription_getEventTypes",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_ObservableSubscription_getEventTypes(
            final IsolateThread ignoredThread,
            final DxfgObservableSubscription dxfgObservableSubscription,
            @DxfgOut final WordPointer eventTypes
    ) {
        if (eventTypes.isNull()) {
            throw new IllegalArgumentException("The `eventTypes` pointer is null");
        }

        eventTypes.write(NativeUtils.MAPPER_EVENT_TYPES.toNativeList(
                NativeUtils.MAPPER_OBSERVABLE_SUBSCRIPTION.toJava(dxfgObservableSubscription).getEventTypes()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_ObservableSubscription_containsEventType",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_ObservableSubscription_containsEventType(
            final IsolateThread ignoredThread,
            final DxfgObservableSubscription dxfgObservableSubscription,
            final DxfgEventClazz dxfgClazz,
            @DxfgOut final CInt32Pointer contains
    ) {
        if (contains.isNull()) {
            throw new IllegalArgumentException("The `contains` pointer is null");
        }

        contains.write(NativeUtils.MAPPER_OBSERVABLE_SUBSCRIPTION.toJava(dxfgObservableSubscription)
                .containsEventType(dxfgClazz.clazz) ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_ObservableSubscription_addChangeListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_ObservableSubscription_addChangeListener(
            final IsolateThread ignoredThread,
            final DxfgObservableSubscription dxfgObservableSubscription,
            final DxfgObservableSubscriptionChangeListener dxfgFeedEventListener
    ) {
        NativeUtils.MAPPER_OBSERVABLE_SUBSCRIPTION.toJava(dxfgObservableSubscription).addChangeListener(
                NativeUtils.MAPPER_OBSERVABLE_SUBSCRIPTION_CHANGE_LISTENER.toJava(dxfgFeedEventListener)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_ObservableSubscription_removeChangeListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_ObservableSubscription_removeChangeListener(
            final IsolateThread ignoredThread,
            final DxfgObservableSubscription dxfgObservableSubscription,
            final DxfgObservableSubscriptionChangeListener dxfgFeedEventListener
    ) {
        NativeUtils.MAPPER_OBSERVABLE_SUBSCRIPTION.toJava(dxfgObservableSubscription).removeChangeListener(
                NativeUtils.MAPPER_OBSERVABLE_SUBSCRIPTION_CHANGE_LISTENER.toJava(dxfgFeedEventListener));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
