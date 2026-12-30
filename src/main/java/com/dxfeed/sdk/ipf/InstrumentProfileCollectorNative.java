// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.ipf;

import com.dxfeed.ipf.InstrumentProfile;
import com.dxfeed.ipf.live.InstrumentProfileCollector;
import com.dxfeed.ipf.live.InstrumentProfileUpdateListener;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.javac.DxfgExecutorHandle;
import com.dxfeed.sdk.javac.DxfgJavaObjectHandlerList;
import com.dxfeed.sdk.javac.JavaObjectHandler;
import com.dxfeed.sdk.javac.NativeListener;
import com.dxfeed.sdk.mappers.ListMapper;
import java.util.HashSet;
import java.util.Iterator;
import org.graalvm.nativeimage.CurrentIsolate;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.UnmanagedMemory;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CConst;
import org.graalvm.nativeimage.c.type.CLongPointer;
import org.graalvm.nativeimage.c.type.VoidPointer;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_ipf.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(IpfDirectives.class)
public final class InstrumentProfileCollectorNative {

    private InstrumentProfileCollectorNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_instrument_profile_list_wrapper_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_instrument_profile_list_wrapper_release(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileList dxfgInstrumentProfileList
    ) {
        // release only the struct dxfg_instrument_profile_list and keep the elements
        UnmanagedMemory.free(dxfgInstrumentProfileList.getElements());
        UnmanagedMemory.free(dxfgInstrumentProfileList);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_instrument_profile_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_instrument_profile_list_release(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileList dxfgInstrumentProfileList
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILES.release(dxfgInstrumentProfileList);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCollector_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCollector_new(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer ipfCollector
    ) {
        if (ipfCollector.isNull()) {
            throw new IllegalArgumentException("The `ipfCollector` pointer is null");
        }

        ipfCollector.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE_COLLECTOR.toNative(new InstrumentProfileCollector()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCollector_getLastUpdateTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCollector_getLastUpdateTime(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCollector collector,
            @DxfgOut final CLongPointer lastUpdateTime
    ) {
        if (lastUpdateTime.isNull()) {
            throw new IllegalArgumentException("The `lastUpdateTime` pointer is null");
        }

        lastUpdateTime.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE_COLLECTOR.toJava(collector).getLastUpdateTime());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCollector_updateInstrumentProfileHandle",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCollector_updateInstrumentProfileHandle(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCollector collector,
            final DxfgInstrumentProfile dxfgInstrumentProfile
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_COLLECTOR.toJava(collector).updateInstrumentProfile(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(dxfgInstrumentProfile)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCollector_updateInstrumentProfileHandles",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCollector_updateInstrumentProfileHandles(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCollector collector,
            final DxfgInstrumentProfileList dxfgInstrumentProfiles,
            final JavaObjectHandler<Object> generation
    ) {
        // The collector applies the profiles one by one: a NULL element found by it leaves the earlier ones applied.
        ListMapper.requireNoNullElements(dxfgInstrumentProfiles, "dxfgInstrumentProfiles");

        NativeUtils.MAPPER_INSTRUMENT_PROFILE_COLLECTOR.toJava(collector).updateInstrumentProfiles(
                NativeUtils.MAPPER_INSTRUMENT_PROFILES.toJavaList(dxfgInstrumentProfiles),
                NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(generation)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCollector_removeGenerations",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCollector_removeGenerations(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCollector collector,
            final DxfgJavaObjectHandlerList generations
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_COLLECTOR.toJava(collector).removeGenerations(
                new HashSet<>(NativeUtils.MAPPER_JAVA_OBJECT_HANDLERS.toJavaList(generations))
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCollector_view",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCollector_view(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCollector collector,
            @DxfgOut final WordPointer iterableIp
    ) {
        if (iterableIp.isNull()) {
            throw new IllegalArgumentException("The `iterableIp` pointer is null");
        }

        iterableIp.write(NativeUtils.MAPPER_ITERABLE_INSTRUMENT_PROFILE.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_COLLECTOR.toJava(collector).view().iterator()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCollector_getExecutor",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCollector_getExecutor(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCollector collector,
            @DxfgOut final WordPointer executor
    ) {
        if (executor.isNull()) {
            throw new IllegalArgumentException("The `executor` pointer is null");
        }

        executor.write(NativeUtils.MAPPER_EXECUTOR.toNative(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_COLLECTOR.toJava(collector).getExecutor()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCollector_setExecutor",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCollector_setExecutor(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCollector collector,
            final DxfgExecutorHandle executor
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_COLLECTOR.toJava(collector).setExecutor(
                NativeUtils.MAPPER_EXECUTOR.toJava(executor)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCollector_addUpdateListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCollector_addUpdateListener(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCollector collector,
            final DxfgInstrumentProfileUpdateListener dxfgListener
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_COLLECTOR.toJava(collector).addUpdateListener(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_UPDATE_LISTENER.toJava(dxfgListener)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCollector_removeUpdateListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCollector_removeUpdateListener(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCollector collector,
            final DxfgInstrumentProfileUpdateListener dxfgInstrumentProfileUpdateListener
    ) {
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_COLLECTOR.toJava(collector).removeUpdateListener(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_UPDATE_LISTENER.toJava(dxfgInstrumentProfileUpdateListener)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Iterable_InstrumentProfile_hasNext",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Iterable_InstrumentProfile_hasNext(
            final IsolateThread ignoredThread,
            final DxfgIterableInstrumentProfile dxfgIterableInstrumentProfile,
            @DxfgOut final CInt32Pointer hasNext
    ) {
        if (hasNext.isNull()) {
            throw new IllegalArgumentException("The `hasNext` pointer is null");
        }

        hasNext.write(
                NativeUtils.MAPPER_ITERABLE_INSTRUMENT_PROFILE.toJava(dxfgIterableInstrumentProfile).hasNext() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Iterable_InstrumentProfile_nextHandle",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Iterable_InstrumentProfile_nextHandle(
            final IsolateThread ignoredThread,
            final DxfgIterableInstrumentProfile dxfgIterableInstrumentProfile,
            @DxfgOut final WordPointer instrumentProfile
    ) {
        if (instrumentProfile.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfile` pointer is null");
        }

        instrumentProfile.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE.toNative(
                NativeUtils.MAPPER_ITERABLE_INSTRUMENT_PROFILE.toJava(dxfgIterableInstrumentProfile).next()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileUpdateListener_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileUpdateListener_new(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileUpdateListenerFunction dxfgFunction,
            final VoidPointer userData,
            @DxfgOut final WordPointer ipfUpdateListener
    ) {
        if (ipfUpdateListener.isNull()) {
            throw new IllegalArgumentException("The `ipfUpdateListener` pointer is null");
        }

        final class Listener extends NativeListener implements InstrumentProfileUpdateListener {
            @Override
            public void instrumentProfilesUpdated(final Iterator<InstrumentProfile> instruments) {
                if (!enter()) {
                    return;
                }
                try {
                    final DxfgIterableInstrumentProfile iterator
                            = NativeUtils.MAPPER_ITERABLE_INSTRUMENT_PROFILE.toNative(instruments);
                    dxfgFunction.invoke(
                            CurrentIsolate.getCurrentThread(),
                            iterator,
                            userData
                    );
                    NativeUtils.MAPPER_ITERABLE_INSTRUMENT_PROFILE.release(iterator);
                } finally {
                    exit();
                }
            }
        }

        ipfUpdateListener.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE_UPDATE_LISTENER.toNative(new Listener()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCollector_updateInstrumentProfile",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCollector_updateInstrumentProfile(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCollector collector,
            final DxfgInstrumentProfile2Pointer instrumentProfile
    ) {
        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_COLLECTOR.toJava(collector)
                .updateInstrumentProfile(NativeUtils.MAPPER_INSTRUMENT_PROFILE_2.toJava(instrumentProfile));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileCollector_updateInstrumentProfiles",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileCollector_updateInstrumentProfiles(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileCollector collector,
            @CConst final DxfgInstrumentProfile2ListPointer instrumentProfiles,
            final JavaObjectHandler<Object> generation
    ) {
        // The collector applies the profiles one by one: a NULL element found by it leaves the earlier ones applied.
        ListMapper.requireNoNullElements(instrumentProfiles, "instrumentProfiles");

        //noinspection DataFlowIssue
        NativeUtils.MAPPER_INSTRUMENT_PROFILE_COLLECTOR.toJava(collector).updateInstrumentProfiles(
                NativeUtils.MAPPER_INSTRUMENT_PROFILES_2.toJavaList(instrumentProfiles),
                NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(generation)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Iterable_InstrumentProfile_next",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Iterable_InstrumentProfile_next(
            final IsolateThread ignoredThread,
            final DxfgIterableInstrumentProfile dxfgIterableInstrumentProfile,
            @DxfgOut final DxfgInstrumentProfile2PointerPointer instrumentProfile
    ) {
        if (instrumentProfile.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfile` pointer is null");
        }

        instrumentProfile.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE_2.toNative(
                NativeUtils.MAPPER_ITERABLE_INSTRUMENT_PROFILE.toJava(dxfgIterableInstrumentProfile).next()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
