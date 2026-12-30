// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.endpoint;

import com.devexperts.util.TimePeriod;
import com.devexperts.util.TimePeriodInfo;
import com.dxfeed.api.DXEndpoint;
import com.dxfeed.api.DXEndpoint.State;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.events.DxfgEventClazz;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.javac.DxfgTimePeriodHandle;
import com.dxfeed.sdk.javac.DxfgTimePeriodHandlePointer;
import com.dxfeed.sdk.javac.NativeListener;
import com.dxfeed.sdk.system.IsolateResources;
import com.dxfeed.sdk.system.QdPropertyDefaults;
import java.beans.PropertyChangeEvent;
import java.beans.PropertyChangeListener;
import java.util.stream.Collectors;
import org.graalvm.nativeimage.CurrentIsolate;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CLongPointer;
import org.graalvm.nativeimage.c.type.VoidPointer;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_endpoint.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(EndpointDirectives.class)
public final class EndpointNative {

    private EndpointNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_getInstance",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_getInstance(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer endpoint
    ) {
        if (endpoint.isNull()) {
            throw new IllegalArgumentException("The `endpoint` pointer is null");
        }

        QdPropertyDefaults.apply();

        endpoint.write(NativeUtils.MAPPER_ENDPOINT.toNative(IsolateResources.register(DXEndpoint.getInstance())));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_create",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_create(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer endpoint
    ) {
        if (endpoint.isNull()) {
            throw new IllegalArgumentException("The `endpoint` pointer is null");
        }

        QdPropertyDefaults.apply();

        endpoint.write(NativeUtils.MAPPER_ENDPOINT.toNative(IsolateResources.register(DXEndpoint.create())));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_createWithRole",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_createWithRole(
            final IsolateThread ignoredThread,
            final DxfgEndpointRole dxfgEndpointRole,
            @DxfgOut final WordPointer endpoint
    ) {
        if (endpoint.isNull()) {
            throw new IllegalArgumentException("The `endpoint` pointer is null");
        }

        QdPropertyDefaults.apply();

        endpoint.write(NativeUtils.MAPPER_ENDPOINT.toNative(
                IsolateResources.register(DXEndpoint.create(dxfgEndpointRole.qdRole))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_close",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_close(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint
    ) {
        NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).close();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_closeAndAwaitTermination",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_closeAndAwaitTermination(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint
    ) throws InterruptedException {
        IsolateResources.closeAndAwaitTermination(NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_getRole",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_getRole(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            @DxfgOut final CInt32Pointer role
    ) {
        if (role.isNull()) {
            throw new IllegalArgumentException("The `role` pointer is null");
        }

        role.write(DxfgEndpointRole.of(NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).getRole())
                .getCValue());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_user",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_user(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            final CCharPointer user
    ) {
        NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).user(NativeUtils.MAPPER_STRING.toJava(user));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_password",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_password(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            final CCharPointer password
    ) {
        NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint)
                .password(NativeUtils.MAPPER_STRING.toJava(password));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_connect",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_connect(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            final CCharPointer address
    ) {
        NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint)
                .connect(NativeUtils.MAPPER_STRING.toJava(address));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_reconnect",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_reconnect(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint
    ) {
        NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).reconnect();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_disconnect",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_disconnect(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint
    ) {
        NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).disconnect();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_disconnectAndClear",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_disconnectAndClear(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint
    ) {
        NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).disconnectAndClear();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_awaitProcessed",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_awaitProcessed(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint
    ) throws InterruptedException {
        NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).awaitProcessed();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_awaitNotConnected",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_awaitNotConnected(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint
    ) throws InterruptedException {
        NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).awaitNotConnected();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_getState",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_getState(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            @DxfgOut final CInt32Pointer state
    ) {
        if (state.isNull()) {
            throw new IllegalArgumentException("The `state` pointer is null");
        }

        state.write(DxfgEndpointState.of(NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).getState())
                .getCValue());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_addStateChangeListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_addStateChangeListener(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            final DxfgEndpointStateChangeListener listener
    ) {
        NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).addStateChangeListener(
                NativeUtils.MAPPER_ENDPOINT_STATE_CHANGE_LISTENER.toJava(listener)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_removeStateChangeListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_removeStateChangeListener(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            final DxfgEndpointStateChangeListener listener
    ) {
        NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint)
                .removeStateChangeListener(
                        NativeUtils.MAPPER_ENDPOINT_STATE_CHANGE_LISTENER.toJava(listener));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_getFeed",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_getFeed(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            @DxfgOut final WordPointer feed
    ) {
        if (feed.isNull()) {
            throw new IllegalArgumentException("The `feed` pointer is null");
        }

        feed.write(NativeUtils.MAPPER_FEED.toNative(
                NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).getFeed()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_getPublisher",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_getPublisher(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            @DxfgOut final WordPointer publisher
    ) {
        if (publisher.isNull()) {
            throw new IllegalArgumentException("The `publisher` pointer is null");
        }

        publisher.write(NativeUtils.MAPPER_PUBLISHER.toNative(
                NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).getPublisher()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_getEventTypes",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_getEventTypes(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            @DxfgOut final WordPointer eventTypes
    ) {
        if (eventTypes.isNull()) {
            throw new IllegalArgumentException("The `eventTypes` pointer is null");
        }

        eventTypes.write(NativeUtils.MAPPER_EVENT_TYPES.toNativeList(
                NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).getEventTypes().stream()
                        .filter(c -> DxfgEventClazz.of(c) != null)
                        .collect(Collectors.toSet())));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_getRequestedAggregationPeriod",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_getRequestedAggregationPeriod(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            @DxfgOut final DxfgTimePeriodHandlePointer period
    ) {
        if (period.isNull()) {
            throw new IllegalArgumentException("The `period` pointer is null");
        }

        period.write(NativeUtils.MAPPER_TIME_PERIOD.toNative(
                NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).getRequestedAggregationPeriod()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_getRequestedAggregationPeriodMillis",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_getRequestedAggregationPeriodMillis(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            @DxfgOut final CLongPointer period
    ) {
        if (period.isNull()) {
            throw new IllegalArgumentException("The `period` pointer is null");
        }

        final TimePeriod requestedPeriod =
                NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).getRequestedAggregationPeriod();

        period.write(requestedPeriod == null ? -1 : requestedPeriod.getTime());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_setRequestedAggregationPeriod",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_setRequestedAggregationPeriod(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            final DxfgTimePeriodHandle period
    ) {
        NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint)
                .setRequestedAggregationPeriod(NativeUtils.MAPPER_TIME_PERIOD.toJava(period));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_setRequestedAggregationPeriodMillis",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_setRequestedAggregationPeriodMillis(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            final long period
    ) {
        NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint)
                .setRequestedAggregationPeriod(period < 0 ? null : TimePeriod.valueOf(period));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_getAggregationPeriodInfo",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_getAggregationPeriodInfo(
            final IsolateThread ignoredThread,
            final DxfgEndpoint dxfgEndpoint,
            @DxfgOut final CLongPointer min,
            @DxfgOut final CLongPointer max
    ) {
        if (min.isNull() || max.isNull()) {
            throw new IllegalArgumentException("The `min` or `max` pointer is null");
        }

        final TimePeriodInfo info = NativeUtils.MAPPER_ENDPOINT.toJava(dxfgEndpoint).getAggregationPeriodInfo();

        min.write(info.getMin());
        max.write(info.getMax());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PropertyChangeListener_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PropertyChangeListener_new(
            final IsolateThread ignoredThread,
            final DxfgEndpointStateChangeListenerFunction userFunc,
            final VoidPointer userData,
            @DxfgOut final WordPointer listener
    ) {
        if (listener.isNull()) {
            throw new IllegalArgumentException("The `listener` pointer is null");
        }

        final class Listener extends NativeListener implements PropertyChangeListener {
            @Override
            public void propertyChange(final PropertyChangeEvent changeEvent) {
                if (!enter()) {
                    return;
                }
                try {
                    userFunc.invoke(
                            CurrentIsolate.getCurrentThread(),
                            DxfgEndpointState.of((State) changeEvent.getOldValue()),
                            DxfgEndpointState.of((State) changeEvent.getNewValue()),
                            userData
                    );
                } finally {
                    exit();
                }
            }
        }

        listener.write(NativeUtils.MAPPER_ENDPOINT_STATE_CHANGE_LISTENER.toNative(new Listener()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
