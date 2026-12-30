// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.ipf;

import com.dxfeed.ipf.live.InstrumentProfileConnection;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.javac.NativeListener;
import com.dxfeed.sdk.system.IsolateResources;
import java.beans.PropertyChangeEvent;
import java.beans.PropertyChangeListener;
import java.util.concurrent.TimeUnit;
import org.graalvm.nativeimage.CurrentIsolate;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CLongPointer;
import org.graalvm.nativeimage.c.type.VoidPointer;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_ipf.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(IpfDirectives.class)
public final class InstrumentProfileConnectionNative {

    private InstrumentProfileConnectionNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileConnection_createConnection",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileConnection_createConnection(
            final IsolateThread ignoredThread,
            final CCharPointer address,
            final DxfgInstrumentProfileCollector dxfgInstrumentProfileCollector,
            @DxfgOut final WordPointer ipfConnection
    ) {
        if (ipfConnection.isNull()) {
            throw new IllegalArgumentException("The `ipfConnection` pointer is null");
        }

        ipfConnection.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE_CONNECTION.toNative(IsolateResources.register(
                InstrumentProfileConnection.createConnection(
                        NativeUtils.MAPPER_STRING.toJava(address),
                        NativeUtils.MAPPER_INSTRUMENT_PROFILE_COLLECTOR.toJava(dxfgInstrumentProfileCollector)
                )
        )));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileConnection_getAddress",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileConnection_getAddress(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileConnection connection,
            @DxfgOut final WordPointer address
    ) {
        if (address.isNull()) {
            throw new IllegalArgumentException("The `address` pointer is null");
        }

        address.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_CONNECTION.toJava(connection).getAddress()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileConnection_getUpdatePeriod",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileConnection_getUpdatePeriod(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileConnection connection,
            @DxfgOut final CLongPointer updatePeriod
    ) {
        if (updatePeriod.isNull()) {
            throw new IllegalArgumentException("The `updatePeriod` pointer is null");
        }

        updatePeriod.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE_CONNECTION.toJava(connection).getUpdatePeriod());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileConnection_setUpdatePeriod",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileConnection_setUpdatePeriod(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileConnection connection,
            final long newValue
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_CONNECTION.toJava(connection).setUpdatePeriod(newValue);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileConnection_getState",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileConnection_getState(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileConnection connection,
            @DxfgOut final CInt32Pointer state
    ) {
        if (state.isNull()) {
            throw new IllegalArgumentException("The `state` pointer is null");
        }

        state.write(DxfgInstrumentProfileConnectionState.of(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_CONNECTION.toJava(connection).getState()
        ).getCValue());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileConnection_getLastModified",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileConnection_getLastModified(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileConnection connection,
            @DxfgOut final CLongPointer lastModified
    ) {
        if (lastModified.isNull()) {
            throw new IllegalArgumentException("The `lastModified` pointer is null");
        }

        lastModified.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE_CONNECTION.toJava(connection).getLastModified());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileConnection_start",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileConnection_start(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileConnection connection
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_CONNECTION.toJava(connection).start();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileConnection_close",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileConnection_close(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileConnection connection
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_CONNECTION.toJava(connection).close();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_IpfPropertyChangeListener_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_IpfPropertyChangeListener_new(
            final IsolateThread ignoredThread,
            final DxfgStateChangeListenerFunction function,
            final VoidPointer userData,
            @DxfgOut final WordPointer ipfConnectionStateChangeListener
    ) {
        if (ipfConnectionStateChangeListener.isNull()) {
            throw new IllegalArgumentException("The `ipfConnectionStateChangeListener` pointer is null");
        }

        final class Listener extends NativeListener implements PropertyChangeListener {
            @Override
            public void propertyChange(final PropertyChangeEvent changeEvent) {
                if (!enter()) {
                    return;
                }
                try {
                    function.invoke(
                            CurrentIsolate.getCurrentThread(),
                            DxfgInstrumentProfileConnectionState.of(
                                    (InstrumentProfileConnection.State) changeEvent.getOldValue()
                            ),
                            DxfgInstrumentProfileConnectionState.of(
                                    (InstrumentProfileConnection.State) changeEvent.getNewValue()
                            ),
                            userData
                    );
                } finally {
                    exit();
                }
            }
        }

        ipfConnectionStateChangeListener.write(
                NativeUtils.MAPPER_IPF_CONNECTION_STATE_CHANGE_LISTENER.toNative(new Listener()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileConnection_addStateChangeListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileConnection_addStateChangeListener(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileConnection connection,
            final DxfgIpfConnectionStateChangeListener listener
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_CONNECTION.toJava(connection).addStateChangeListener(
                NativeUtils.MAPPER_IPF_CONNECTION_STATE_CHANGE_LISTENER.toJava(listener)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileConnection_removeStateChangeListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileConnection_removeStateChangeListener(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileConnection connection,
            final DxfgIpfConnectionStateChangeListener listener
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_CONNECTION.toJava(connection).removeStateChangeListener(
                NativeUtils.MAPPER_IPF_CONNECTION_STATE_CHANGE_LISTENER.toJava(listener)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileConnection_waitUntilCompleted",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileConnection_waitUntilCompleted(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileConnection connection,
            final long timeoutInMs,
            @DxfgOut final CInt32Pointer completed
    ) {
        if (completed.isNull()) {
            throw new IllegalArgumentException("The `completed` pointer is null");
        }

        completed.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE_CONNECTION.toJava(connection)
                .waitUntilCompleted(timeoutInMs, TimeUnit.MILLISECONDS) ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
