// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.schedule;

import com.dxfeed.schedule.Day;
import com.dxfeed.schedule.DayFilter;
import com.dxfeed.schedule.Schedule;
import com.dxfeed.schedule.Session;
import com.dxfeed.schedule.SessionFilter;
import com.dxfeed.schedule.SessionType;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.ipf.DxfgInstrumentProfile;
import com.dxfeed.sdk.ipf.DxfgInstrumentProfile2Pointer;
import com.dxfeed.sdk.javac.DxfgCStringListPointerPointer;
import com.dxfeed.sdk.javac.JavaObjectHandler;
import com.dxfeed.sdk.javac.JavacV4Native;
import java.io.IOException;
import org.graalvm.nativeimage.CurrentIsolate;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.UnmanagedMemory;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CCharPointerPointer;
import org.graalvm.nativeimage.c.type.CConst;
import org.graalvm.nativeimage.c.type.CLongPointer;
import org.graalvm.nativeimage.c.type.CTypeConversion;
import org.graalvm.nativeimage.c.type.VoidPointer;
import org.graalvm.nativeimage.c.type.WordPointer;
import org.graalvm.word.Pointer;

/**
 * The entry points of dxfg_v4_schedule.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h). The functions without an old one, {@link #dxfg_v4_Schedule_verifySchedule} and
 * {@link #dxfg_v4_Schedule_verifyDefaults}, call {@link Schedule} themselves.
 */
@CContext(ScheduleDirectives.class)
public final class ScheduleNative {

    private ScheduleNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_SessionFilter_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_SessionFilter_new(
            final IsolateThread ignoredThread,
            final DxfgSessionFilterFunction dxfgSessionFilterFunction,
            @DxfgOut final WordPointer sessionFilter
    ) {
        if (sessionFilter.isNull()) {
            throw new IllegalArgumentException("The `sessionFilter` pointer is null");
        }

        sessionFilter.write(NativeUtils.MAPPER_SESSION_FILTER.toNative(
                new SessionFilter(null, null) {
                    @Override
                    public boolean accept(final Session session) {
                        return dxfgSessionFilterFunction.invoke(
                                CurrentIsolate.getCurrentThread(),
                                NativeUtils.MAPPER_SESSION.toNative(session)
                        ) == 1;
                    }
                }
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_SessionFilter_getInstance",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_SessionFilter_getInstance(
            final IsolateThread ignoredThread,
            final DxfgSessionFilterPrepare dxfgSessionFilterPrepare,
            @DxfgOut final WordPointer sessionFilter
    ) {
        if (sessionFilter.isNull()) {
            throw new IllegalArgumentException("The `sessionFilter` pointer is null");
        }

        sessionFilter.write(NativeUtils.MAPPER_SESSION_FILTER.toNative(dxfgSessionFilterPrepare.sessionFilter));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DayFilter_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DayFilter_new(
            final IsolateThread ignoredThread,
            final DxfgDayFilterFunction dxfgDayFilterFunction,
            @DxfgOut final WordPointer dayFilter
    ) {
        if (dayFilter.isNull()) {
            throw new IllegalArgumentException("The `dayFilter` pointer is null");
        }

        dayFilter.write(NativeUtils.MAPPER_DAY_FILTER.toNative(
                new DayFilter(0, null, null, null) {
                    @Override
                    public boolean accept(final Day day) {
                        return dxfgDayFilterFunction.invoke(
                                CurrentIsolate.getCurrentThread(),
                                NativeUtils.MAPPER_DAY.toNative(day)
                        ) == 1;
                    }
                }
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DayFilter_getInstance",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DayFilter_getInstance(
            final IsolateThread ignoredThread,
            final DxfgDayFilterPrepare dxfgDayFilterPrepare,
            @DxfgOut final WordPointer dayFilter
    ) {
        if (dayFilter.isNull()) {
            throw new IllegalArgumentException("The `dayFilter` pointer is null");
        }

        dayFilter.write(NativeUtils.MAPPER_DAY_FILTER.toNative(dxfgDayFilterPrepare.dayFilter));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DayFilter_newWithUserData",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DayFilter_newWithUserData(
            final IsolateThread ignoredThread,
            final int dayOfWeekMask,
            final int holiday,
            final int shortDay,
            final int trading,
            final DxfgDayFilterUserDataFunction filter,
            final VoidPointer userData,
            @DxfgOut final WordPointer dayFilter
    ) {
        if (dayFilter.isNull()) {
            throw new IllegalArgumentException("The `dayFilter` pointer is null");
        }

        if (filter.isNull()) {
            throw new IllegalArgumentException("The `filter` function is null");
        }

        // A plain closure, not a NativeListener: deactivateAll does not stop it (see dxfg_v4_schedule.h).
        final DayFilter javaFilter = new DayFilter(
                dayOfWeekMask,
                NullableBoolean.fromC(holiday, "holiday"),
                NullableBoolean.fromC(shortDay, "shortDay"),
                NullableBoolean.fromC(trading, "trading")
        ) {
            @Override
            public boolean accept(final Day day) {
                // The conditions of the constructor first: the function is not called for a day they reject.
                if (!super.accept(day)) {
                    return false;
                }

                final DxfgDay nativeDay = NativeUtils.MAPPER_DAY.toNative(day);

                try {
                    return filter.invoke(CurrentIsolate.getCurrentThread(), nativeDay, userData) == 1;
                } finally {
                    NativeUtils.MAPPER_DAY.release(nativeDay);
                }
            }
        };

        dayFilter.write(NativeUtils.MAPPER_DAY_FILTER.toNative(javaFilter));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_SessionFilter_newWithUserData",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_SessionFilter_newWithUserData(
            final IsolateThread ignoredThread,
            final int type,
            final int trading,
            final DxfgSessionFilterUserDataFunction filter,
            final VoidPointer userData,
            @DxfgOut final WordPointer sessionFilter
    ) {
        if (sessionFilter.isNull()) {
            throw new IllegalArgumentException("The `sessionFilter` pointer is null");
        }

        if (filter.isNull()) {
            throw new IllegalArgumentException("The `filter` function is null");
        }

        // A plain closure, not a NativeListener: deactivateAll does not stop it (see dxfg_v4_schedule.h).
        final SessionFilter javaFilter = new SessionFilter(
                sessionTypeFromC(type),
                NullableBoolean.fromC(trading, "trading")
        ) {
            @Override
            public boolean accept(final Session session) {
                // The conditions of the constructor first: the function is not called for a session they reject.
                if (!super.accept(session)) {
                    return false;
                }

                final DxfgSession nativeSession = NativeUtils.MAPPER_SESSION.toNative(session);

                try {
                    return filter.invoke(CurrentIsolate.getCurrentThread(), nativeSession, userData) == 1;
                } finally {
                    NativeUtils.MAPPER_SESSION.release(nativeSession);
                }
            }
        };

        sessionFilter.write(NativeUtils.MAPPER_SESSION_FILTER.toNative(javaFilter));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DayFilterListener_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DayFilterListener_new(
            final IsolateThread ignoredThread,
            final DxfgDayFilterUserDataFunction filter,
            final VoidPointer userData,
            @DxfgOut final WordPointer listener
    ) {
        if (listener.isNull()) {
            throw new IllegalArgumentException("The `listener` pointer is null");
        }

        if (filter.isNull()) {
            throw new IllegalArgumentException("The `filter` function is null");
        }

        final DayFilterListener dayFilterListener = new DayFilterListener() {
            @Override
            protected boolean call(final Day day) {
                final DxfgDay nativeDay = NativeUtils.MAPPER_DAY.toNative(day);

                try {
                    return filter.invoke(CurrentIsolate.getCurrentThread(), nativeDay, userData) == 1;
                } finally {
                    NativeUtils.MAPPER_DAY.release(nativeDay);
                }
            }
        };

        listener.write(JavacV4Native.newListenerHandle(dayFilterListener));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_SessionFilterListener_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_SessionFilterListener_new(
            final IsolateThread ignoredThread,
            final DxfgSessionFilterUserDataFunction filter,
            final VoidPointer userData,
            @DxfgOut final WordPointer listener
    ) {
        if (listener.isNull()) {
            throw new IllegalArgumentException("The `listener` pointer is null");
        }

        if (filter.isNull()) {
            throw new IllegalArgumentException("The `filter` function is null");
        }

        final SessionFilterListener sessionFilterListener = new SessionFilterListener() {
            @Override
            protected boolean call(final Session session) {
                final DxfgSession nativeSession = NativeUtils.MAPPER_SESSION.toNative(session);

                try {
                    return filter.invoke(CurrentIsolate.getCurrentThread(), nativeSession, userData) == 1;
                } finally {
                    NativeUtils.MAPPER_SESSION.release(nativeSession);
                }
            }
        };

        listener.write(JavacV4Native.newListenerHandle(sessionFilterListener));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DayFilter_newWithListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DayFilter_newWithListener(
            final IsolateThread ignoredThread,
            final int dayOfWeekMask,
            final int holiday,
            final int shortDay,
            final int trading,
            final JavaObjectHandler<Object> listener,
            @DxfgOut final WordPointer dayFilter
    ) {
        if (dayFilter.isNull()) {
            throw new IllegalArgumentException("The `dayFilter` pointer is null");
        }

        final DayFilterListener filterListener = JavacV4Native.listenerOf(listener, "listener",
                DayFilterListener.class, "dxfg_v4_DayFilterListener_new");

        // The filter holds the listener: deactivating the listener stops the filter, the release of the filter does
        // not deactivate the listener.
        final DayFilter javaFilter = new DayFilter(
                dayOfWeekMask,
                NullableBoolean.fromC(holiday, "holiday"),
                NullableBoolean.fromC(shortDay, "shortDay"),
                NullableBoolean.fromC(trading, "trading")
        ) {
            @Override
            public boolean accept(final Day day) {
                // The conditions of the constructor first: the function is not called for a day they reject.
                return super.accept(day) && filterListener.test(day);
            }
        };

        dayFilter.write(NativeUtils.MAPPER_DAY_FILTER.toNative(javaFilter));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_SessionFilter_newWithListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_SessionFilter_newWithListener(
            final IsolateThread ignoredThread,
            final int type,
            final int trading,
            final JavaObjectHandler<Object> listener,
            @DxfgOut final WordPointer sessionFilter
    ) {
        if (sessionFilter.isNull()) {
            throw new IllegalArgumentException("The `sessionFilter` pointer is null");
        }

        final SessionFilterListener filterListener = JavacV4Native.listenerOf(listener, "listener",
                SessionFilterListener.class, "dxfg_v4_SessionFilterListener_new");

        // The filter holds the listener: deactivating the listener stops the filter, the release of the filter does
        // not deactivate the listener.
        final SessionFilter javaFilter = new SessionFilter(
                sessionTypeFromC(type),
                NullableBoolean.fromC(trading, "trading")
        ) {
            @Override
            public boolean accept(final Session session) {
                // The conditions of the constructor first: the function is not called for a session they reject.
                return super.accept(session) && filterListener.test(session);
            }
        };

        sessionFilter.write(NativeUtils.MAPPER_SESSION_FILTER.toNative(javaFilter));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    // -1 is null (any type), the other values are the values of dxfg_session_type_t.
    private static SessionType sessionTypeFromC(final int type) {
        if (type == NullableBoolean.ANY) {
            return null;
        }

        for (final SessionType sessionType : SessionType.values()) {
            final DxfgSessionType nativeType = DxfgSessionType.of(sessionType);

            if (nativeType != null && nativeType.getCValue() == type) {
                return sessionType;
            }
        }

        throw new IllegalArgumentException(
                "The `type` value " + type + " is not -1 (any) or a value of dxfg_session_type_t");
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getInstanceByProfileHandle",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getInstanceByProfileHandle(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile dxfgInstrumentProfile,
            @DxfgOut final WordPointer schedule
    ) {
        if (schedule.isNull()) {
            throw new IllegalArgumentException("The `schedule` pointer is null");
        }

        //noinspection DataFlowIssue

        schedule.write(NativeUtils.MAPPER_SCHEDULE.toNative(
                Schedule.getInstance(NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(dxfgInstrumentProfile))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getInstanceByDefinition",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getInstanceByDefinition(
            final IsolateThread ignoredThread,
            final CCharPointer scheduleDefinition,
            @DxfgOut final WordPointer schedule
    ) {
        if (schedule.isNull()) {
            throw new IllegalArgumentException("The `schedule` pointer is null");
        }

        schedule.write(NativeUtils.MAPPER_SCHEDULE.toNative(
                Schedule.getInstance(NativeUtils.MAPPER_STRING.toJava(scheduleDefinition))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getInstanceByProfileHandleWithVenue",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getInstanceByProfileHandleWithVenue(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile dxfgInstrumentProfile,
            final CCharPointer venue,
            @DxfgOut final WordPointer schedule
    ) {
        if (schedule.isNull()) {
            throw new IllegalArgumentException("The `schedule` pointer is null");
        }

        schedule.write(NativeUtils.MAPPER_SCHEDULE.toNative(
                Schedule.getInstance(
                        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(dxfgInstrumentProfile),
                        NativeUtils.MAPPER_STRING.toJava(venue)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getTradingVenuesByProfileHandle",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getTradingVenuesByProfileHandle(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile dxfgInstrumentProfile,
            @DxfgOut final WordPointer venues
    ) {
        if (venues.isNull()) {
            throw new IllegalArgumentException("The `venues` pointer is null");
        }

        venues.write(NativeUtils.MAPPER_STRINGS.toNativeList(
                Schedule.getTradingVenues(
                        NativeUtils.MAPPER_INSTRUMENT_PROFILE.toJava(dxfgInstrumentProfile))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_downloadDefaults",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_downloadDefaults(
            final IsolateThread ignoredThread,
            final CCharPointer scheduleDefinition
    ) {
        Schedule.downloadDefaults(NativeUtils.MAPPER_STRING.toJava(scheduleDefinition));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_setDefaults",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_setDefaults(
            final IsolateThread ignoredThread,
            final CCharPointer data,
            final int size
    ) throws IOException {
        final byte[] bytes = new byte[size];
        for (int i = 0; i < bytes.length; i++) {
            bytes[i] = ((Pointer) data).readByte(i);
        }
        Schedule.setDefaults(bytes);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_verifySchedule",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_verifySchedule(
            final IsolateThread ignoredThread,
            @CConst final CCharPointer scheduleDefinition,
            @DxfgOut final DxfgCStringListPointerPointer problems
    ) {
        if (scheduleDefinition.isNull()) {
            throw new IllegalArgumentException("The `scheduleDefinition` pointer is null");
        }

        if (problems.isNull()) {
            throw new IllegalArgumentException("The `problems` pointer is null");
        }

        problems.write(NativeUtils.MAPPER_STRINGS.toNativeList(
                Schedule.verifySchedule(NativeUtils.MAPPER_STRING.toJava(scheduleDefinition))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_verifyDefaults",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_verifyDefaults(
            final IsolateThread ignoredThread,
            @CConst final CCharPointer data,
            final int size,
            @DxfgOut final DxfgCStringListPointerPointer problems
    ) throws IOException {
        if (data.isNull()) {
            throw new IllegalArgumentException("The `data` pointer is null");
        }

        if (size < 0) {
            throw new IllegalArgumentException("The `size` is negative: " + size);
        }

        if (problems.isNull()) {
            throw new IllegalArgumentException("The `problems` pointer is null");
        }

        final byte[] bytes = new byte[size];
        CTypeConversion.asByteBuffer(data, size).get(bytes);
        problems.write(NativeUtils.MAPPER_STRINGS.toNativeList(Schedule.verifyDefaults(bytes)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getSessionByTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getSessionByTime(
            final IsolateThread ignoredThread,
            final DxfgScheduleHandle dxfgSchedule,
            final long time,
            @DxfgOut final WordPointer session
    ) {
        if (session.isNull()) {
            throw new IllegalArgumentException("The `session` pointer is null");
        }

        session.write(NativeUtils.MAPPER_SESSION.toNative(
                NativeUtils.MAPPER_SCHEDULE.toJava(dxfgSchedule).getSessionByTime(time)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getDayByTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getDayByTime(
            final IsolateThread ignoredThread,
            final DxfgScheduleHandle dxfgSchedule,
            final long time,
            @DxfgOut final WordPointer day
    ) {
        if (day.isNull()) {
            throw new IllegalArgumentException("The `day` pointer is null");
        }

        day.write(NativeUtils.MAPPER_DAY.toNative(
                NativeUtils.MAPPER_SCHEDULE.toJava(dxfgSchedule).getDayByTime(time)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getDayById",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getDayById(
            final IsolateThread ignoredThread,
            final DxfgScheduleHandle dxfgSchedule,
            final int dayId,
            @DxfgOut final WordPointer day
    ) {
        if (day.isNull()) {
            throw new IllegalArgumentException("The `day` pointer is null");
        }

        day.write(NativeUtils.MAPPER_DAY.toNative(
                NativeUtils.MAPPER_SCHEDULE.toJava(dxfgSchedule).getDayById(dayId)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getDayByYearMonthDay",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getDayByYearMonthDay(
            final IsolateThread ignoredThread,
            final DxfgScheduleHandle dxfgSchedule,
            final int yearMonthDay,
            @DxfgOut final WordPointer day
    ) {
        if (day.isNull()) {
            throw new IllegalArgumentException("The `day` pointer is null");
        }

        day.write(NativeUtils.MAPPER_DAY.toNative(
                NativeUtils.MAPPER_SCHEDULE.toJava(dxfgSchedule).getDayByYearMonthDay(yearMonthDay)
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getNearestSessionByTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getNearestSessionByTime(
            final IsolateThread ignoredThread,
            final DxfgScheduleHandle dxfgSchedule,
            final long time,
            final DxfgSessionFilter dxfgSessionFilter,
            @DxfgOut final WordPointer session
    ) {
        if (session.isNull()) {
            throw new IllegalArgumentException("The `session` pointer is null");
        }

        session.write(NativeUtils.MAPPER_SESSION.toNative(
                NativeUtils.MAPPER_SCHEDULE.toJava(dxfgSchedule).getNearestSessionByTime(
                        time,
                        NativeUtils.MAPPER_SESSION_FILTER.toJava(dxfgSessionFilter)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_findNearestSessionByTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_findNearestSessionByTime(
            final IsolateThread ignoredThread,
            final DxfgScheduleHandle dxfgSchedule,
            final long time,
            final DxfgSessionFilter dxfgSessionFilter,
            @DxfgOut final WordPointer session
    ) {
        if (session.isNull()) {
            throw new IllegalArgumentException("The `session` pointer is null");
        }

        session.write(NativeUtils.MAPPER_SESSION.toNative(
                NativeUtils.MAPPER_SCHEDULE.toJava(dxfgSchedule).findNearestSessionByTime(
                        time,
                        NativeUtils.MAPPER_SESSION_FILTER.toJava(dxfgSessionFilter)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getName",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getName(
            final IsolateThread ignoredThread,
            final DxfgScheduleHandle dxfgSchedule,
            @DxfgOut final WordPointer name
    ) {
        if (name.isNull()) {
            throw new IllegalArgumentException("The `name` pointer is null");
        }

        name.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_SCHEDULE.toJava(dxfgSchedule).getName()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getTimeZone",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getTimeZone(
            final IsolateThread ignoredThread,
            final DxfgScheduleHandle dxfgSchedule,
            @DxfgOut final WordPointer timeZoneDisplayName
    ) {
        if (timeZoneDisplayName.isNull()) {
            throw new IllegalArgumentException("The `timeZoneDisplayName` pointer is null");
        }

        timeZoneDisplayName.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_SCHEDULE.toJava(dxfgSchedule).getTimeZone().getDisplayName()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getTimeZone_getID",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getTimeZone_getID(
            final IsolateThread ignoredThread,
            final DxfgScheduleHandle dxfgSchedule,
            @DxfgOut final WordPointer timeZoneId
    ) {
        if (timeZoneId.isNull()) {
            throw new IllegalArgumentException("The `timeZoneId` pointer is null");
        }

        timeZoneId.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_SCHEDULE.toJava(dxfgSchedule).getTimeZone().getID()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getDefinition",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getDefinition(
            final IsolateThread ignoredThread,
            final DxfgScheduleHandle dxfgSchedule,
            @DxfgOut final CCharPointerPointer definition
    ) {
        if (definition.isNull()) {
            throw new IllegalArgumentException("The `definition` pointer is null");
        }

        definition.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_SCHEDULE.toJava(dxfgSchedule).getDefinition()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_getDay",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_getDay(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession,
            @DxfgOut final WordPointer day
    ) {
        if (day.isNull()) {
            throw new IllegalArgumentException("The `day` pointer is null");
        }

        day.write(NativeUtils.MAPPER_DAY.toNative(NativeUtils.MAPPER_SESSION.toJava(dxfgSession).getDay()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_getType",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_getType(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession,
            @DxfgOut final CInt32Pointer type
    ) {
        if (type.isNull()) {
            throw new IllegalArgumentException("The `type` pointer is null");
        }

        type.write(DxfgSessionType.of(NativeUtils.MAPPER_SESSION.toJava(dxfgSession).getType()).getCValue());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_isTrading",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_isTrading(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession,
            @DxfgOut final CInt32Pointer trading
    ) {
        if (trading.isNull()) {
            throw new IllegalArgumentException("The `trading` pointer is null");
        }

        trading.write(NativeUtils.MAPPER_SESSION.toJava(dxfgSession).isTrading() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_isEmpty",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_isEmpty(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession,
            @DxfgOut final CInt32Pointer empty
    ) {
        if (empty.isNull()) {
            throw new IllegalArgumentException("The `empty` pointer is null");
        }

        empty.write(NativeUtils.MAPPER_SESSION.toJava(dxfgSession).isEmpty() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_getStartTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_getStartTime(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession,
            @DxfgOut final CLongPointer startTime
    ) {
        if (startTime.isNull()) {
            throw new IllegalArgumentException("The `startTime` pointer is null");
        }

        startTime.write(NativeUtils.MAPPER_SESSION.toJava(dxfgSession).getStartTime());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_getEndTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_getEndTime(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession,
            @DxfgOut final CLongPointer endTime
    ) {
        if (endTime.isNull()) {
            throw new IllegalArgumentException("The `endTime` pointer is null");
        }

        endTime.write(NativeUtils.MAPPER_SESSION.toJava(dxfgSession).getEndTime());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_containsTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_containsTime(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession,
            final long time,
            @DxfgOut final CInt32Pointer contains
    ) {
        if (contains.isNull()) {
            throw new IllegalArgumentException("The `contains` pointer is null");
        }

        contains.write(NativeUtils.MAPPER_SESSION.toJava(dxfgSession).containsTime(time) ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_getPrevSession",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_getPrevSession(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession,
            final DxfgSessionFilter dxfgSessionFilter,
            @DxfgOut final WordPointer prevSession
    ) {
        if (prevSession.isNull()) {
            throw new IllegalArgumentException("The `prevSession` pointer is null");
        }

        prevSession.write(NativeUtils.MAPPER_SESSION.toNative(
                NativeUtils.MAPPER_SESSION.toJava(dxfgSession)
                        .getPrevSession(NativeUtils.MAPPER_SESSION_FILTER.toJava(dxfgSessionFilter))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_getNextSession",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_getNextSession(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession,
            final DxfgSessionFilter dxfgSessionFilter,
            @DxfgOut final WordPointer nextSession
    ) {
        if (nextSession.isNull()) {
            throw new IllegalArgumentException("The `nextSession` pointer is null");
        }

        nextSession.write(NativeUtils.MAPPER_SESSION.toNative(
                NativeUtils.MAPPER_SESSION.toJava(dxfgSession)
                        .getNextSession(NativeUtils.MAPPER_SESSION_FILTER.toJava(dxfgSessionFilter))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_findPrevSession",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_findPrevSession(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession,
            final DxfgSessionFilter dxfgSessionFilter,
            @DxfgOut final WordPointer prevSession
    ) {
        if (prevSession.isNull()) {
            throw new IllegalArgumentException("The `prevSession` pointer is null");
        }

        prevSession.write(NativeUtils.MAPPER_SESSION.toNative(
                NativeUtils.MAPPER_SESSION.toJava(dxfgSession)
                        .findPrevSession(NativeUtils.MAPPER_SESSION_FILTER.toJava(dxfgSessionFilter))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_findNextSession",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_findNextSession(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession,
            final DxfgSessionFilter dxfgSessionFilter,
            @DxfgOut final WordPointer nextSession
    ) {
        if (nextSession.isNull()) {
            throw new IllegalArgumentException("The `nextSession` pointer is null");
        }

        nextSession.write(NativeUtils.MAPPER_SESSION.toNative(
                NativeUtils.MAPPER_SESSION.toJava(dxfgSession)
                        .findNextSession(NativeUtils.MAPPER_SESSION_FILTER.toJava(dxfgSessionFilter))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_hashCode",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_hashCode(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession,
            @DxfgOut final CInt32Pointer hashCode
    ) {
        if (hashCode.isNull()) {
            throw new IllegalArgumentException("The `hashCode` pointer is null");
        }

        hashCode.write(NativeUtils.MAPPER_SESSION.toJava(dxfgSession).hashCode());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_equals",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_equals(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession,
            final DxfgSession dxfgOtherSession,
            @DxfgOut final CInt32Pointer equal
    ) {
        if (equal.isNull()) {
            throw new IllegalArgumentException("The `equal` pointer is null");
        }

        equal.write(NativeUtils.MAPPER_SESSION.toJava(dxfgSession)
                .equals(NativeUtils.MAPPER_SESSION.toJava(dxfgOtherSession)) ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_toString",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_toString(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession,
            @DxfgOut final WordPointer string
    ) {
        if (string.isNull()) {
            throw new IllegalArgumentException("The `string` pointer is null");
        }

        string.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_SESSION.toJava(dxfgSession).toString()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getSchedule",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getSchedule(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final WordPointer schedule
    ) {
        if (schedule.isNull()) {
            throw new IllegalArgumentException("The `schedule` pointer is null");
        }

        schedule.write(NativeUtils.MAPPER_SCHEDULE.toNative(
                NativeUtils.MAPPER_DAY.toJava(dxfgDay).getSchedule()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getDayId",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getDayId(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final CInt32Pointer dayId
    ) {
        if (dayId.isNull()) {
            throw new IllegalArgumentException("The `dayId` pointer is null");
        }

        dayId.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).getDayId());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getYearMonthDay",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getYearMonthDay(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final CInt32Pointer yearMonthDay
    ) {
        if (yearMonthDay.isNull()) {
            throw new IllegalArgumentException("The `yearMonthDay` pointer is null");
        }

        yearMonthDay.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).getYearMonthDay());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getYear",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getYear(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final CInt32Pointer year
    ) {
        if (year.isNull()) {
            throw new IllegalArgumentException("The `year` pointer is null");
        }

        year.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).getYear());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getMonthOfYear",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getMonthOfYear(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final CInt32Pointer monthOfYear
    ) {
        if (monthOfYear.isNull()) {
            throw new IllegalArgumentException("The `monthOfYear` pointer is null");
        }

        monthOfYear.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).getMonthOfYear());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getDayOfMonth",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getDayOfMonth(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final CInt32Pointer dayOfMonth
    ) {
        if (dayOfMonth.isNull()) {
            throw new IllegalArgumentException("The `dayOfMonth` pointer is null");
        }

        dayOfMonth.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).getDayOfMonth());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getDayOfWeek",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getDayOfWeek(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final CInt32Pointer dayOfWeek
    ) {
        if (dayOfWeek.isNull()) {
            throw new IllegalArgumentException("The `dayOfWeek` pointer is null");
        }

        dayOfWeek.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).getDayOfWeek());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_isHoliday",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_isHoliday(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final CInt32Pointer holiday
    ) {
        if (holiday.isNull()) {
            throw new IllegalArgumentException("The `holiday` pointer is null");
        }

        holiday.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).isHoliday() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_isShortDay",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_isShortDay(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final CInt32Pointer shortDay
    ) {
        if (shortDay.isNull()) {
            throw new IllegalArgumentException("The `shortDay` pointer is null");
        }

        shortDay.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).isShortDay() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_isTrading",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_isTrading(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final CInt32Pointer trading
    ) {
        if (trading.isNull()) {
            throw new IllegalArgumentException("The `trading` pointer is null");
        }

        trading.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).isTrading() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getStartTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getStartTime(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final CLongPointer startTime
    ) {
        if (startTime.isNull()) {
            throw new IllegalArgumentException("The `startTime` pointer is null");
        }

        startTime.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).getStartTime());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getEndTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getEndTime(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final CLongPointer endTime
    ) {
        if (endTime.isNull()) {
            throw new IllegalArgumentException("The `endTime` pointer is null");
        }

        endTime.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).getEndTime());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_containsTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_containsTime(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            final long time,
            @DxfgOut final CInt32Pointer contains
    ) {
        if (contains.isNull()) {
            throw new IllegalArgumentException("The `contains` pointer is null");
        }

        contains.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).containsTime(time) ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getResetTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getResetTime(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final CLongPointer resetTime
    ) {
        if (resetTime.isNull()) {
            throw new IllegalArgumentException("The `resetTime` pointer is null");
        }

        resetTime.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).getResetTime());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getSessions",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getSessions(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final WordPointer sessions
    ) {
        if (sessions.isNull()) {
            throw new IllegalArgumentException("The `sessions` pointer is null");
        }

        sessions.write(NativeUtils.MAPPER_SESSIONS.toNativeList(
                NativeUtils.MAPPER_DAY.toJava(dxfgDay).getSessions()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getSessionByTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getSessionByTime(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            final long time,
            @DxfgOut final WordPointer session
    ) {
        if (session.isNull()) {
            throw new IllegalArgumentException("The `session` pointer is null");
        }

        session.write(NativeUtils.MAPPER_SESSION.toNative(
                NativeUtils.MAPPER_DAY.toJava(dxfgDay).getSessionByTime(time)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getFirstSession",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getFirstSession(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            final DxfgSessionFilter dxfgSessionFilter,
            @DxfgOut final WordPointer session
    ) {
        if (session.isNull()) {
            throw new IllegalArgumentException("The `session` pointer is null");
        }

        session.write(NativeUtils.MAPPER_SESSION.toNative(
                NativeUtils.MAPPER_DAY.toJava(dxfgDay)
                        .getFirstSession(NativeUtils.MAPPER_SESSION_FILTER.toJava(dxfgSessionFilter))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getLastSession",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getLastSession(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            final DxfgSessionFilter dxfgSessionFilter,
            @DxfgOut final WordPointer session
    ) {
        if (session.isNull()) {
            throw new IllegalArgumentException("The `session` pointer is null");
        }

        session.write(NativeUtils.MAPPER_SESSION.toNative(
                NativeUtils.MAPPER_DAY.toJava(dxfgDay)
                        .getLastSession(NativeUtils.MAPPER_SESSION_FILTER.toJava(dxfgSessionFilter))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_findFirstSession",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_findFirstSession(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            final DxfgSessionFilter dxfgSessionFilter,
            @DxfgOut final WordPointer session
    ) {
        if (session.isNull()) {
            throw new IllegalArgumentException("The `session` pointer is null");
        }

        session.write(NativeUtils.MAPPER_SESSION.toNative(
                NativeUtils.MAPPER_DAY.toJava(dxfgDay)
                        .findFirstSession(NativeUtils.MAPPER_SESSION_FILTER.toJava(dxfgSessionFilter))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_findLastSession",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_findLastSession(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            final DxfgSessionFilter dxfgSessionFilter,
            @DxfgOut final WordPointer session
    ) {
        if (session.isNull()) {
            throw new IllegalArgumentException("The `session` pointer is null");
        }

        session.write(NativeUtils.MAPPER_SESSION.toNative(
                NativeUtils.MAPPER_DAY.toJava(dxfgDay)
                        .findLastSession(NativeUtils.MAPPER_SESSION_FILTER.toJava(dxfgSessionFilter))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getPrevDay",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getPrevDay(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            final DxfgDayFilter dxfgDayFilter,
            @DxfgOut final WordPointer prevDay
    ) {
        if (prevDay.isNull()) {
            throw new IllegalArgumentException("The `prevDay` pointer is null");
        }

        prevDay.write(NativeUtils.MAPPER_DAY.toNative(
                NativeUtils.MAPPER_DAY.toJava(dxfgDay)
                        .getPrevDay(NativeUtils.MAPPER_DAY_FILTER.toJava(dxfgDayFilter))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_getNextDay",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_getNextDay(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            final DxfgDayFilter dxfgDayFilter,
            @DxfgOut final WordPointer nextDay
    ) {
        if (nextDay.isNull()) {
            throw new IllegalArgumentException("The `nextDay` pointer is null");
        }

        nextDay.write(NativeUtils.MAPPER_DAY.toNative(
                NativeUtils.MAPPER_DAY.toJava(dxfgDay)
                        .getNextDay(NativeUtils.MAPPER_DAY_FILTER.toJava(dxfgDayFilter))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_findPrevDay",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_findPrevDay(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            final DxfgDayFilter dxfgDayFilter,
            @DxfgOut final WordPointer prevDay
    ) {
        if (prevDay.isNull()) {
            throw new IllegalArgumentException("The `prevDay` pointer is null");
        }

        prevDay.write(NativeUtils.MAPPER_DAY.toNative(
                NativeUtils.MAPPER_DAY.toJava(dxfgDay)
                        .findPrevDay(NativeUtils.MAPPER_DAY_FILTER.toJava(dxfgDayFilter))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_findNextDay",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_findNextDay(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            final DxfgDayFilter dxfgDayFilter,
            @DxfgOut final WordPointer nextDay
    ) {
        if (nextDay.isNull()) {
            throw new IllegalArgumentException("The `nextDay` pointer is null");
        }

        nextDay.write(NativeUtils.MAPPER_DAY.toNative(
                NativeUtils.MAPPER_DAY.toJava(dxfgDay)
                        .findNextDay(NativeUtils.MAPPER_DAY_FILTER.toJava(dxfgDayFilter))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_hashCode",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_hashCode(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final CInt32Pointer hashCode
    ) {
        if (hashCode.isNull()) {
            throw new IllegalArgumentException("The `hashCode` pointer is null");
        }

        hashCode.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).hashCode());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_equals",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_equals(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            final DxfgDay dxfgOtherDay,
            @DxfgOut final CInt32Pointer equal
    ) {
        if (equal.isNull()) {
            throw new IllegalArgumentException("The `equal` pointer is null");
        }

        equal.write(NativeUtils.MAPPER_DAY.toJava(dxfgDay).equals(NativeUtils.MAPPER_DAY.toJava(dxfgOtherDay))
                        ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_toString",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_toString(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay,
            @DxfgOut final WordPointer string
    ) {
        if (string.isNull()) {
            throw new IllegalArgumentException("The `string` pointer is null");
        }

        string.write(NativeUtils.MAPPER_STRING.toNative(NativeUtils.MAPPER_DAY.toJava(dxfgDay).toString()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Day_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Day_release(
            final IsolateThread ignoredThread,
            final DxfgDay dxfgDay
    ) {
        NativeUtils.MAPPER_DAY.release(dxfgDay);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Session_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Session_release(
            final IsolateThread ignoredThread,
            final DxfgSession dxfgSession
    ) {
        NativeUtils.MAPPER_SESSION.release(dxfgSession);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_session_list_wrapper_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_session_list_wrapper_release(
            final IsolateThread ignoredThread,
            final DxfgSessionList dxfgSessions
    ) {
        // release only the struct dxfg_session_list and keep the elements
        UnmanagedMemory.free(dxfgSessions.getElements());
        UnmanagedMemory.free(dxfgSessions);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getInstance",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getInstance(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile2Pointer instrumentProfile,
            @DxfgOut final DxfgScheduleHandlePointer schedule
    ) {
        if (schedule.isNull()) {
            throw new IllegalArgumentException("The `schedule` pointer is null");
        }

        //noinspection DataFlowIssue
        schedule.write(NativeUtils.MAPPER_SCHEDULE.toNative(
                Schedule.getInstance(NativeUtils.MAPPER_INSTRUMENT_PROFILE_2.toJava(instrumentProfile))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getInstanceWithVenue",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getInstanceWithVenue(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile2Pointer instrumentProfile,
            @CConst final CCharPointer venue,
            @DxfgOut final DxfgScheduleHandlePointer schedule
    ) {
        if (schedule.isNull()) {
            throw new IllegalArgumentException("The `schedule` pointer is null");
        }

        //noinspection DataFlowIssue
        schedule.write(NativeUtils.MAPPER_SCHEDULE.toNative(
                Schedule.getInstance(NativeUtils.MAPPER_INSTRUMENT_PROFILE_2.toJava(instrumentProfile),
                        NativeUtils.MAPPER_STRING.toJava(venue))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Schedule_getTradingVenues",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Schedule_getTradingVenues(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfile2Pointer instrumentProfile,
            @DxfgOut final DxfgCStringListPointerPointer venues
    ) {
        if (venues.isNull()) {
            throw new IllegalArgumentException("The `venues` pointer is null");
        }

        //noinspection DataFlowIssue
        var javaVenues = Schedule.getTradingVenues(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_2.toJava(instrumentProfile));

        venues.write(NativeUtils.MAPPER_STRINGS.toNativeList(javaVenues));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_session_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_session_list_release(
            final IsolateThread thread,
            final DxfgSessionList sessions
    ) {
        NativeUtils.MAPPER_SESSIONS.release(sessions);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
