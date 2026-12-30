// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.javac;

import com.devexperts.auth.AuthToken;
import com.devexperts.util.TimeFormat;
import com.devexperts.util.TimePeriod;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.mappers.JavaObjectHandlerMapper;
import com.dxfeed.sdk.subscription.EventQueue;
import java.io.ByteArrayInputStream;
import java.util.Date;
import java.util.Objects;
import java.util.TimeZone;
import java.util.concurrent.Executor;
import java.util.concurrent.Executors;
import java.util.concurrent.ThreadFactory;
import java.util.concurrent.atomic.AtomicInteger;
import org.graalvm.nativeimage.CurrentIsolate;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.UnmanagedMemory;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.struct.SizeOf;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CConst;
import org.graalvm.nativeimage.c.type.CLongPointer;
import org.graalvm.nativeimage.c.type.CTypeConversion;
import org.graalvm.nativeimage.c.type.VoidPointer;
import org.graalvm.nativeimage.c.type.WordPointer;
import org.graalvm.word.Pointer;
import org.graalvm.word.WordFactory;

/**
 * The entry points of dxfg_v4_javac.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(JavacDirectives.class)
public final class JavacNative {

    private static final int DEEP_RECURSION_TO_THROW_EXCEPTION = 5;

    private JavacNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_Object_finalize",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Object_finalize(
            final IsolateThread ignoredThread,
            final JavaObjectHandler<Object> dxfgObjectHandler,
            final DxfgFinalizeFunction finalizeFunction,
            final VoidPointer userData
    ) {
        NativeUtils.FINALIZER.createFinalizer(
                NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(dxfgObjectHandler),
                new Runnable() {
                    @Override
                    public void run() {
                        finalizeFunction.invoke(CurrentIsolate.getCurrentThread(), userData);
                    }
                }
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_FinalizeListener_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_FinalizeListener_new(
            final IsolateThread ignoredThread,
            final DxfgFinalizeFunction userFunc,
            final VoidPointer userData,
            @DxfgOut final WordPointer listener
    ) {
        if (listener.isNull()) {
            throw new IllegalArgumentException("The `listener` pointer is null");
        }

        if (userFunc.isNull()) {
            throw new IllegalArgumentException("The `user_func` function is null");
        }

        final FinalizeListener finalizeListener = new FinalizeListener(NativeUtils.FINALIZER) {
            @Override
            protected void call() {
                userFunc.invoke(CurrentIsolate.getCurrentThread(), userData);
            }
        };

        listener.write(newListenerHandle(finalizeListener));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    /**
     * The handle of a new listener, for the {@code *_new} functions of the listeners.
     *
     * @param listener The new listener; it is deactivated if no handle is made, since no release would do it.
     * @return The handle.
     */
    public static JavaObjectHandler<Object> newListenerHandle(final NativeListener listener) {
        try {
            return NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toNative(listener);
        } catch (final RuntimeException | Error e) {
            listener.deactivate();
            throw e;
        }
    }

    @CEntryPoint(
            name = "dxfg_v4_Object_finalizeWithListener",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Object_finalizeWithListener(
            final IsolateThread ignoredThread,
            final JavaObjectHandler<Object> object,
            final JavaObjectHandler<Object> listener
    ) {
        if (object.isNull()) {
            throw new IllegalArgumentException("The `handler` handle is null");
        }

        final Object javaObject = NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(object);

        if (javaObject == null) {
            throw new IllegalArgumentException("The `handler` handle refers to no object");
        }

        listenerOf(listener, "listener", FinalizeListener.class, "dxfg_v4_FinalizeListener_new").add(javaObject);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    /**
     * The listener that a handle refers to, for the functions that attach a listener made by a {@code *_new}
     * function.
     *
     * @param listener The handle; NULL is an error.
     * @param parameter The name of the parameter, for the message of the error.
     * @param type The class of the listener.
     * @param function The name of the function that creates such listeners, for the message of the error.
     * @return The listener.
     * @throws IllegalArgumentException If the handle is NULL or refers to another object.
     */
    public static <T extends NativeListener> T listenerOf(
            final JavaObjectHandler<Object> listener,
            final String parameter,
            final Class<T> type,
            final String function
    ) {
        if (listener.isNull()) {
            throw new IllegalArgumentException("The `" + parameter + "` handle is null");
        }

        final Object object = NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(listener);

        if (!type.isInstance(object)) {
            throw new IllegalArgumentException("The `" + parameter + "` handle is not a listener created by " + function
                    + ": " + (object == null ? null : object.getClass().getName()));
        }

        return type.cast(object);
    }

    @CEntryPoint(
            name = "dxfg_v4_JavaObjectHandler_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_JavaObjectHandler_release(
            final IsolateThread ignoredThread,
            final JavaObjectHandler<Object> javaObjectHandler
    ) {
        NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.release(javaObjectHandler);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_NativeListener_deactivate",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_NativeListener_deactivate(
            final IsolateThread ignoredThread,
            final JavaObjectHandler<Object> listener
    ) {
        final Object object = NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(listener);
        if (!(object instanceof NativeListener)) {
            throw new IllegalArgumentException("The object is not a listener created by a dxfg_*Listener_new function: "
                    + (object == null ? null : object.getClass().getName()));
        }
        ((NativeListener) object).deactivate();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_NativeListener_deactivateAll",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_NativeListener_deactivateAll(
            final IsolateThread ignoredThread
    ) {
        NativeListener.deactivateAll();
        EventQueue.closeAll();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_JavaObjectHandler_clone",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_JavaObjectHandler_clone(
            final IsolateThread ignoredThread,
            final JavaObjectHandler<Object> javaObjectHandler,
            @DxfgOut final DxfgJavaObjectHandlerPointer javaObjectHandlerClone
    ) {
        if (javaObjectHandlerClone.isNull()) {
            throw new IllegalArgumentException("The `javaObjectHandlerClone` pointer is null");
        }

        var object = NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(javaObjectHandler);
        javaObjectHandlerClone.write(NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toNative(object));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_JavaObjectHandler_array_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_JavaObjectHandler_array_release(
            final IsolateThread ignoredThread,
            @CConst final JavaObjectHandler<Object> handlersArray,
            final int size
    ) {
        var mapper = (JavaObjectHandlerMapper<Object, JavaObjectHandler<Object>>) NativeUtils
                .MAPPER_JAVA_OBJECT_HANDLER;

        mapper.releaseNativeArray(handlersArray, size);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Object_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Object_new(
            final IsolateThread ignoredThread,
            @DxfgOut final DxfgJavaObjectHandlePointer object
    ) {
        if (object.isNull()) {
            throw new IllegalArgumentException("The `object` pointer is null");
        }

        object.write(
                (DxfgJavaObjectHandle) NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toNative(new Object()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Object_toString",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Object_toString(
            final IsolateThread ignoredThread,
            final JavaObjectHandler<Object> dxfgObjectHandler,
            @DxfgOut final WordPointer string
    ) {
        if (string.isNull()) {
            throw new IllegalArgumentException("The `string` pointer is null");
        }

        string.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(dxfgObjectHandler).toString()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Object_equals",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Object_equals(
            final IsolateThread ignoredThread,
            final JavaObjectHandler<Object> dxfgObjectHandler,
            final JavaObjectHandler<Object> dxfgOther,
            @DxfgOut final CInt32Pointer equal
    ) {
        if (equal.isNull()) {
            throw new IllegalArgumentException("The `equal` pointer is null");
        }

        var javaObject = NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(dxfgObjectHandler);
        var otherJavaObject = NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(dxfgOther);

        equal.write(Objects.equals(javaObject, otherJavaObject) ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Object_hashCode",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Object_hashCode(
            final IsolateThread ignoredThread,
            final JavaObjectHandler<Object> dxfgObjectHandler,
            @DxfgOut final CInt32Pointer hashCode
    ) {
        if (hashCode.isNull()) {
            throw new IllegalArgumentException("The `hashCode` pointer is null");
        }

        hashCode.write(Objects.hashCode(NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(dxfgObjectHandler)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Comparable_compareTo",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Comparable_compareTo(
            final IsolateThread thread,
            final JavaObjectHandler<Object> objectHandler,
            final JavaObjectHandler<Object> otherHandler,
            @DxfgOut final CInt32Pointer comparison
    ) {
        if (comparison.isNull()) {
            throw new IllegalArgumentException("The `comparison` pointer is null");
        }

        comparison.write(compare(
                NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(objectHandler),
                NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(otherHandler)
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    // A null object is less than any other.
    private static int compare(final Object object, final Object other) {
        if (object == other) {
            return 0;
        }

        if (object == null) {
            return -1;
        }

        if (other == null) {
            return 1;
        }

        // The objects come from C without their types: compareTo throws ClassCastException if they are not comparable.
        @SuppressWarnings("unchecked") final Comparable<Object> comparable = (Comparable<Object>) object;

        return comparable.compareTo(other);
    }

    @CEntryPoint(
            name = "dxfg_v4_java_object_handler_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_java_object_handler_list_release(
            final IsolateThread ignoredThread,
            final DxfgJavaObjectHandlerList cList
    ) {
        NativeUtils.MAPPER_JAVA_OBJECT_HANDLERS.release(cList);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_String_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_String_release(
            final IsolateThread ignoredThread,
            final CCharPointer string
    ) {
        NativeUtils.MAPPER_STRING.release(string);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_string_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_string_list_release(
            final IsolateThread ignoredThread,
            final DxfgCStringListPointer strings
    ) {
        NativeUtils.MAPPER_STRINGS.release(strings);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Executors_newFixedThreadPool",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Executors_newFixedThreadPool(
            final IsolateThread ignoredThread,
            final int nThreads,
            final CCharPointer name,
            @DxfgOut final WordPointer executor
    ) {
        if (executor.isNull()) {
            throw new IllegalArgumentException("The `executor` pointer is null");
        }

        executor.write(NativeUtils.MAPPER_EXECUTOR.toNative(
                Executors.newFixedThreadPool(
                        nThreads,
                        new PoolThreadFactory(NativeUtils.MAPPER_STRING.toJava(name))
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Executors_newScheduledThreadPool",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Executors_newScheduledThreadPool(
            final IsolateThread ignoredThread,
            final int nThreads,
            final CCharPointer name,
            @DxfgOut final WordPointer executor
    ) {
        if (executor.isNull()) {
            throw new IllegalArgumentException("The `executor` pointer is null");
        }

        executor.write(NativeUtils.MAPPER_EXECUTOR.toNative(
                Executors.newScheduledThreadPool(
                        nThreads,
                        new PoolThreadFactory(NativeUtils.MAPPER_STRING.toJava(name))
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_ExecutorBaseOnConcurrentLinkedQueue_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_ExecutorBaseOnConcurrentLinkedQueue_new(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer executor
    ) {
        if (executor.isNull()) {
            throw new IllegalArgumentException("The `executor` pointer is null");
        }

        executor.write(NativeUtils.MAPPER_EXECUTOR.toNative(new InPlaceExecutor()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_ExecutorBaseOnConcurrentLinkedQueue_processAllPendingTasks",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_ExecutorBaseOnConcurrentLinkedQueue_processAllPendingTasks(
            final IsolateThread ignoredThread,
            final DxfgExecutorHandle executor
    ) {
        final Executor javaExecutor = NativeUtils.MAPPER_EXECUTOR.toJavaOfAnyKind(executor);
        if (!(javaExecutor instanceof InPlaceExecutor)) {
            throw new IllegalArgumentException("The executor was not created by "
                    + "dxfg_v4_ExecutorBaseOnConcurrentLinkedQueue_new");
        }
        ((InPlaceExecutor) javaExecutor).processAllPendingTasks();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_ByteArrayInputStream_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_ByteArrayInputStream_new(
            final IsolateThread ignoredThread,
            final CCharPointer dxfgBytes,
            final int size,
            @DxfgOut final WordPointer inputStream
    ) {
        if (inputStream.isNull()) {
            throw new IllegalArgumentException("The `inputStream` pointer is null");
        }

        final byte[] bytes = new byte[size];
        for (int i = 0; i < bytes.length; i++) {
            bytes[i] = ((Pointer) dxfgBytes).readByte(i);
        }

        inputStream.write(NativeUtils.MAPPER_INPUT_STREAM.toNative(new ByteArrayInputStream(bytes)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    /**
     * Copies the data of the stream to a new {@code dxfg_v4_byte_list} that the caller releases with
     * {@code dxfg_v4_byte_list_release}. The list is never NULL; its elements are NULL when the stream is empty.
     *
     * @param stream The stream with the data.
     * @return The new list.
     */
    public static DxfgByteList toNativeByteList(final ByteListOutputStream stream) {
        final int size = stream.size();
        final CCharPointer elements = size == 0 ? WordFactory.nullPointer() : UnmanagedMemory.malloc(size);

        try {
            if (size > 0) {
                CTypeConversion.asByteBuffer(elements, size).put(stream.buffer(), 0, size);
            }

            final DxfgByteList list = UnmanagedMemory.calloc(SizeOf.get(DxfgByteList.class));

            list.setSize(size);
            list.setElements(elements);

            return list;
        } catch (final Throwable throwable) {
            if (elements.isNonNull()) {
                UnmanagedMemory.free(elements);
            }

            throw throwable;
        }
    }

    @CEntryPoint(
            name = "dxfg_v4_byte_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_byte_list_release(
            final IsolateThread ignoredThread,
            final DxfgByteList list
    ) {
        if (list.isNull()) {
            return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
        }

        if (list.getElements().isNonNull()) {
            UnmanagedMemory.free(list.getElements());
        }

        UnmanagedMemory.free(list);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_gc",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_gc(
            final IsolateThread ignoredThread
    ) {
        System.gc();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_throw_exception",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_throw_exception(
            final IsolateThread thread,
            @DxfgOut final WordPointer object
    ) {
        if (object.isNull()) {
            throw new IllegalArgumentException("The `object` pointer is null");
        }

        recursion(DEEP_RECURSION_TO_THROW_EXCEPTION);
        object.write(WordFactory.nullPointer());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    private static void recursion(int i) {
        if (i < 0) {
            throw new RuntimeException("recursion", new RuntimeException("cause"));
        }
        recursion(--i);
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_getTimeZone",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_getTimeZone(
            final IsolateThread ignoredThread,
            final CCharPointer ID,
            @DxfgOut final WordPointer timeZone
    ) {
        if (timeZone.isNull()) {
            throw new IllegalArgumentException("The `timeZone` pointer is null");
        }

        timeZone.write(NativeUtils.MAPPER_TIME_ZONE.toNative(
                TimeZone.getTimeZone(
                        NativeUtils.MAPPER_STRING.toJava(ID)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_getDefault",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_getDefault(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer timeZone
    ) {
        if (timeZone.isNull()) {
            throw new IllegalArgumentException("The `timeZone` pointer is null");
        }

        timeZone.write(NativeUtils.MAPPER_TIME_ZONE.toNative(
                TimeZone.getDefault()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_getID",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_getID(
            final IsolateThread ignoredThread,
            final DxfgTimeZone dxfgTimeZone,
            @DxfgOut final WordPointer id
    ) {
        if (id.isNull()) {
            throw new IllegalArgumentException("The `id` pointer is null");
        }

        id.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_TIME_ZONE.toJava(dxfgTimeZone).getID()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_getDisplayName",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_getDisplayName(
            final IsolateThread ignoredThread,
            final DxfgTimeZone dxfgTimeZone,
            @DxfgOut final WordPointer displayName
    ) {
        if (displayName.isNull()) {
            throw new IllegalArgumentException("The `displayName` pointer is null");
        }

        displayName.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_TIME_ZONE.toJava(dxfgTimeZone).getDisplayName()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_getDisplayNameWithStyle",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_getDisplayNameWithStyle(
            final IsolateThread ignoredThread,
            final DxfgTimeZone dxfgTimeZone,
            final int daylight,
            final int style,
            @DxfgOut final WordPointer displayName
    ) {
        if (displayName.isNull()) {
            throw new IllegalArgumentException("The `displayName` pointer is null");
        }

        displayName.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_TIME_ZONE.toJava(dxfgTimeZone).getDisplayName(daylight == 1, style)
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_getDSTSavings",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_getDSTSavings(
            final IsolateThread ignoredThread,
            final DxfgTimeZone dxfgTimeZone,
            @DxfgOut final CInt32Pointer dstSavings
    ) {
        if (dstSavings.isNull()) {
            throw new IllegalArgumentException("The `dstSavings` pointer is null");
        }

        dstSavings.write(NativeUtils.MAPPER_TIME_ZONE.toJava(dxfgTimeZone).getDSTSavings());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_useDaylightTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_useDaylightTime(
            final IsolateThread ignoredThread,
            final DxfgTimeZone dxfgTimeZone,
            @DxfgOut final CInt32Pointer useDaylightTime
    ) {
        if (useDaylightTime.isNull()) {
            throw new IllegalArgumentException("The `useDaylightTime` pointer is null");
        }

        useDaylightTime.write(NativeUtils.MAPPER_TIME_ZONE.toJava(dxfgTimeZone).useDaylightTime() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_observesDaylightTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_observesDaylightTime(
            final IsolateThread ignoredThread,
            final DxfgTimeZone dxfgTimeZone,
            @DxfgOut final CInt32Pointer observesDaylightTime
    ) {
        if (observesDaylightTime.isNull()) {
            throw new IllegalArgumentException("The `observesDaylightTime` pointer is null");
        }

        observesDaylightTime.write(NativeUtils.MAPPER_TIME_ZONE.toJava(dxfgTimeZone).observesDaylightTime() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_getOffset",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_getOffset(
            final IsolateThread ignoredThread,
            final DxfgTimeZone dxfgTimeZone,
            final long date,
            @DxfgOut final CInt32Pointer offset
    ) {
        if (offset.isNull()) {
            throw new IllegalArgumentException("The `offset` pointer is null");
        }

        offset.write(NativeUtils.MAPPER_TIME_ZONE.toJava(dxfgTimeZone).getOffset(date));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_getOffsetByCalendarFields",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_getOffsetByCalendarFields(
            final IsolateThread ignoredThread,
            final DxfgTimeZone dxfgTimeZone,
            final int era,
            final int year,
            final int month,
            final int day,
            final int dayOfWeek,
            final int milliseconds,
            @DxfgOut final CInt32Pointer offset
    ) {
        if (offset.isNull()) {
            throw new IllegalArgumentException("The `offset` pointer is null");
        }

        offset.write(NativeUtils.MAPPER_TIME_ZONE.toJava(dxfgTimeZone)
                .getOffset(era, year, month, day, dayOfWeek, milliseconds));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_getRawOffset",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_getRawOffset(
            final IsolateThread ignoredThread,
            final DxfgTimeZone dxfgTimeZone,
            @DxfgOut final CInt32Pointer rawOffset
    ) {
        if (rawOffset.isNull()) {
            throw new IllegalArgumentException("The `rawOffset` pointer is null");
        }

        rawOffset.write(NativeUtils.MAPPER_TIME_ZONE.toJava(dxfgTimeZone).getRawOffset());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_hasSameRules",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_hasSameRules(
            final IsolateThread ignoredThread,
            final DxfgTimeZone dxfgTimeZone,
            final DxfgTimeZone other,
            @DxfgOut final CInt32Pointer hasSameRules
    ) {
        if (hasSameRules.isNull()) {
            throw new IllegalArgumentException("The `hasSameRules` pointer is null");
        }

        hasSameRules.write(NativeUtils.MAPPER_TIME_ZONE.toJava(dxfgTimeZone)
                .hasSameRules(NativeUtils.MAPPER_TIME_ZONE.toJava(other)) ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_inDaylightTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_inDaylightTime(
            final IsolateThread ignoredThread,
            final DxfgTimeZone dxfgTimeZone,
            final long date,
            @DxfgOut final CInt32Pointer inDaylightTime
    ) {
        if (inDaylightTime.isNull()) {
            throw new IllegalArgumentException("The `inDaylightTime` pointer is null");
        }

        inDaylightTime.write(NativeUtils.MAPPER_TIME_ZONE.toJava(dxfgTimeZone).inDaylightTime(new Date(date)) ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_setID",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_setID(
            final IsolateThread thread,
            final DxfgTimeZone dxfgTimeZone,
            final CCharPointer ID
    ) {
        NativeUtils.MAPPER_TIME_ZONE.toJava(dxfgTimeZone).setID(NativeUtils.MAPPER_STRING.toJava(ID));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeZone_setRawOffset",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeZone_setRawOffset(
            final IsolateThread thread,
            final DxfgTimeZone dxfgTimeZone,
            final int offsetMillis
    ) {
        NativeUtils.MAPPER_TIME_ZONE.toJava(dxfgTimeZone).setRawOffset(offsetMillis);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimePeriod_ZERO",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimePeriod_ZERO(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer timePeriod
    ) {
        if (timePeriod.isNull()) {
            throw new IllegalArgumentException("The `timePeriod` pointer is null");
        }

        timePeriod.write(NativeUtils.MAPPER_TIME_PERIOD.toNative(TimePeriod.ZERO));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimePeriod_UNLIMITED",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimePeriod_UNLIMITED(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer timePeriod
    ) {
        if (timePeriod.isNull()) {
            throw new IllegalArgumentException("The `timePeriod` pointer is null");
        }

        timePeriod.write(NativeUtils.MAPPER_TIME_PERIOD.toNative(TimePeriod.UNLIMITED));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimePeriod_valueOf",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimePeriod_valueOf(
            final IsolateThread ignoredThread,
            final long value,
            @DxfgOut final WordPointer timePeriod
    ) {
        if (timePeriod.isNull()) {
            throw new IllegalArgumentException("The `timePeriod` pointer is null");
        }

        timePeriod.write(NativeUtils.MAPPER_TIME_PERIOD.toNative(TimePeriod.valueOf(value)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimePeriod_valueOfString",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimePeriod_valueOfString(
            final IsolateThread ignoredThread,
            final CCharPointer value,
            @DxfgOut final WordPointer timePeriod
    ) {
        if (timePeriod.isNull()) {
            throw new IllegalArgumentException("The `timePeriod` pointer is null");
        }

        timePeriod.write(NativeUtils.MAPPER_TIME_PERIOD.toNative(
                TimePeriod.valueOf(NativeUtils.MAPPER_STRING.toJava(value))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimePeriod_getTime",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimePeriod_getTime(
            final IsolateThread ignoredThread,
            final DxfgTimePeriodHandle timePeriod,
            @DxfgOut final CLongPointer time
    ) {
        if (time.isNull()) {
            throw new IllegalArgumentException("The `time` pointer is null");
        }

        time.write(NativeUtils.MAPPER_TIME_PERIOD.toJava(timePeriod).getTime());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimePeriod_getSeconds",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimePeriod_getSeconds(
            final IsolateThread ignoredThread,
            final DxfgTimePeriodHandle timePeriod,
            @DxfgOut final CInt32Pointer seconds
    ) {
        if (seconds.isNull()) {
            throw new IllegalArgumentException("The `seconds` pointer is null");
        }

        seconds.write(NativeUtils.MAPPER_TIME_PERIOD.toJava(timePeriod).getSeconds());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimePeriod_getNanos",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimePeriod_getNanos(
            final IsolateThread ignoredThread,
            final DxfgTimePeriodHandle timePeriod,
            @DxfgOut final CLongPointer nanos
    ) {
        if (nanos.isNull()) {
            throw new IllegalArgumentException("The `nanos` pointer is null");
        }

        nanos.write(NativeUtils.MAPPER_TIME_PERIOD.toJava(timePeriod).getNanos());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeFormat_DEFAULT",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeFormat_DEFAULT(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer timeFormat
    ) {
        if (timeFormat.isNull()) {
            throw new IllegalArgumentException("The `timeFormat` pointer is null");
        }

        timeFormat.write(NativeUtils.MAPPER_TIME_FORMAT.toNative(TimeFormat.DEFAULT));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeFormat_GMT",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeFormat_GMT(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer timeFormat
    ) {
        if (timeFormat.isNull()) {
            throw new IllegalArgumentException("The `timeFormat` pointer is null");
        }

        timeFormat.write(NativeUtils.MAPPER_TIME_FORMAT.toNative(TimeFormat.GMT));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeFormat_getInstance",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeFormat_getInstance(
            final IsolateThread ignoredThread,
            final DxfgTimeZone dxfgTimeZone,
            @DxfgOut final WordPointer timeFormat
    ) {
        if (timeFormat.isNull()) {
            throw new IllegalArgumentException("The `timeFormat` pointer is null");
        }

        timeFormat.write(NativeUtils.MAPPER_TIME_FORMAT.toNative(
                TimeFormat.getInstance(NativeUtils.MAPPER_TIME_ZONE.toJava(dxfgTimeZone))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeFormat_withTimeZone",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeFormat_withTimeZone(
            final IsolateThread ignoredThread,
            final DxfgTimeFormat dxfgTimeFormat,
            @DxfgOut final WordPointer formatWithTimeZone
    ) {
        if (formatWithTimeZone.isNull()) {
            throw new IllegalArgumentException("The `formatWithTimeZone` pointer is null");
        }

        formatWithTimeZone.write(NativeUtils.MAPPER_TIME_FORMAT.toNative(
                NativeUtils.MAPPER_TIME_FORMAT.toJava(dxfgTimeFormat).withTimeZone()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeFormat_withMillis",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeFormat_withMillis(
            final IsolateThread ignoredThread,
            final DxfgTimeFormat dxfgTimeFormat,
            @DxfgOut final WordPointer formatWithMillis
    ) {
        if (formatWithMillis.isNull()) {
            throw new IllegalArgumentException("The `formatWithMillis` pointer is null");
        }

        formatWithMillis.write(NativeUtils.MAPPER_TIME_FORMAT.toNative(
                NativeUtils.MAPPER_TIME_FORMAT.toJava(dxfgTimeFormat).withMillis()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeFormat_asFullIso",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeFormat_asFullIso(
            final IsolateThread ignoredThread,
            final DxfgTimeFormat dxfgTimeFormat,
            @DxfgOut final WordPointer fullIsoFormat
    ) {
        if (fullIsoFormat.isNull()) {
            throw new IllegalArgumentException("The `fullIsoFormat` pointer is null");
        }

        fullIsoFormat.write(NativeUtils.MAPPER_TIME_FORMAT.toNative(
                NativeUtils.MAPPER_TIME_FORMAT.toJava(dxfgTimeFormat).asFullIso()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeFormat_parse",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeFormat_parse(
            final IsolateThread ignoredThread,
            final DxfgTimeFormat dxfgTimeFormat,
            final CCharPointer value,
            @DxfgOut final CLongPointer time
    ) {
        if (time.isNull()) {
            throw new IllegalArgumentException("The `time` pointer is null");
        }

        time.write(NativeUtils.MAPPER_TIME_FORMAT.toJava(dxfgTimeFormat).parse(
                NativeUtils.MAPPER_STRING.toJava(value)
        ).getTime());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeFormat_format",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeFormat_format(
            final IsolateThread ignoredThread,
            final DxfgTimeFormat dxfgTimeFormat,
            final long time,
            @DxfgOut final WordPointer string
    ) {
        if (string.isNull()) {
            throw new IllegalArgumentException("The `string` pointer is null");
        }

        string.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_TIME_FORMAT.toJava(dxfgTimeFormat).format(time)
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_TimeFormat_getTimeZone",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_TimeFormat_getTimeZone(
            final IsolateThread ignoredThread,
            final DxfgTimeFormat dxfgTimeFormat,
            @DxfgOut final WordPointer timeZone
    ) {
        if (timeZone.isNull()) {
            throw new IllegalArgumentException("The `timeZone` pointer is null");
        }

        timeZone.write(NativeUtils.MAPPER_TIME_ZONE.toNative(
                NativeUtils.MAPPER_TIME_FORMAT.toJava(dxfgTimeFormat).getTimeZone()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthToken_valueOf",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthToken_valueOf(
            final IsolateThread ignoredThread,
            final CCharPointer value,
            @DxfgOut final WordPointer authToken
    ) {
        if (authToken.isNull()) {
            throw new IllegalArgumentException("The `authToken` pointer is null");
        }

        authToken.write(NativeUtils.MAPPER_AUTH_TOKEN.toNative(
                AuthToken.valueOf(
                        NativeUtils.MAPPER_STRING.toJava(value)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthToken_createBasicToken",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthToken_createBasicToken(
            final IsolateThread ignoredThread,
            final CCharPointer userPassword,
            @DxfgOut final WordPointer authToken
    ) {
        if (authToken.isNull()) {
            throw new IllegalArgumentException("The `authToken` pointer is null");
        }

        authToken.write(NativeUtils.MAPPER_AUTH_TOKEN.toNative(
                AuthToken.createBasicToken(
                        NativeUtils.MAPPER_STRING.toJava(userPassword)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthToken_createBasicTokenWithUserAndPassword",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthToken_createBasicTokenWithUserAndPassword(
            final IsolateThread ignoredThread,
            final CCharPointer user,
            final CCharPointer password,
            @DxfgOut final WordPointer authToken
    ) {
        if (authToken.isNull()) {
            throw new IllegalArgumentException("The `authToken` pointer is null");
        }

        authToken.write(NativeUtils.MAPPER_AUTH_TOKEN.toNative(
                AuthToken.createBasicToken(
                        NativeUtils.MAPPER_STRING.toJava(user), NativeUtils.MAPPER_STRING.toJava(password)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthToken_createBasicTokenOrNull",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthToken_createBasicTokenOrNull(
            final IsolateThread ignoredThread,
            final CCharPointer user,
            final CCharPointer password,
            @DxfgOut final WordPointer authToken
    ) {
        if (authToken.isNull()) {
            throw new IllegalArgumentException("The `authToken` pointer is null");
        }

        authToken.write(NativeUtils.MAPPER_AUTH_TOKEN.toNative(
                AuthToken.createBasicTokenOrNull(
                        NativeUtils.MAPPER_STRING.toJava(user), NativeUtils.MAPPER_STRING.toJava(password)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthToken_createBearerToken",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthToken_createBearerToken(
            final IsolateThread ignoredThread,
            final CCharPointer token,
            @DxfgOut final WordPointer authToken
    ) {
        if (authToken.isNull()) {
            throw new IllegalArgumentException("The `authToken` pointer is null");
        }

        authToken.write(NativeUtils.MAPPER_AUTH_TOKEN.toNative(
                AuthToken.createBearerToken(NativeUtils.MAPPER_STRING.toJava(token))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthToken_createBearerTokenOrNull",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthToken_createBearerTokenOrNull(
            final IsolateThread ignoredThread,
            final CCharPointer token,
            @DxfgOut final WordPointer authToken
    ) {
        if (authToken.isNull()) {
            throw new IllegalArgumentException("The `authToken` pointer is null");
        }

        authToken.write(NativeUtils.MAPPER_AUTH_TOKEN.toNative(
                AuthToken.createBearerTokenOrNull(NativeUtils.MAPPER_STRING.toJava(token))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthToken_createCustomToken",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthToken_createCustomToken(
            final IsolateThread ignoredThread,
            final CCharPointer scheme,
            final CCharPointer value,
            @DxfgOut final WordPointer authToken
    ) {
        if (authToken.isNull()) {
            throw new IllegalArgumentException("The `authToken` pointer is null");
        }

        authToken.write(NativeUtils.MAPPER_AUTH_TOKEN.toNative(
                AuthToken.createCustomToken(
                        NativeUtils.MAPPER_STRING.toJava(scheme), NativeUtils.MAPPER_STRING.toJava(value)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthToken_getHttpAuthorization",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthToken_getHttpAuthorization(
            final IsolateThread ignoredThread,
            final DxfgAuthToken token,
            @DxfgOut final WordPointer httpAuthorization
    ) {
        if (httpAuthorization.isNull()) {
            throw new IllegalArgumentException("The `httpAuthorization` pointer is null");
        }

        httpAuthorization.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_AUTH_TOKEN.toJava(token).getHttpAuthorization()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthToken_getUser",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthToken_getUser(
            final IsolateThread ignoredThread,
            final DxfgAuthToken token,
            @DxfgOut final WordPointer user
    ) {
        if (user.isNull()) {
            throw new IllegalArgumentException("The `user` pointer is null");
        }

        user.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_AUTH_TOKEN.toJava(token).getUser()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthToken_getPassword",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthToken_getPassword(
            final IsolateThread ignoredThread,
            final DxfgAuthToken token,
            @DxfgOut final WordPointer password
    ) {
        if (password.isNull()) {
            throw new IllegalArgumentException("The `password` pointer is null");
        }

        password.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_AUTH_TOKEN.toJava(token).getPassword()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthToken_getScheme",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthToken_getScheme(
            final IsolateThread ignoredThread,
            final DxfgAuthToken token,
            @DxfgOut final WordPointer scheme
    ) {
        if (scheme.isNull()) {
            throw new IllegalArgumentException("The `scheme` pointer is null");
        }

        scheme.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_AUTH_TOKEN.toJava(token).getScheme()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_AuthToken_getValue",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_AuthToken_getValue(
            final IsolateThread ignoredThread,
            final DxfgAuthToken token,
            @DxfgOut final WordPointer value
    ) {
        if (value.isNull()) {
            throw new IllegalArgumentException("The `value` pointer is null");
        }

        value.write(NativeUtils.MAPPER_STRING.toNative(
                NativeUtils.MAPPER_AUTH_TOKEN.toJava(token).getValue()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    private static class PoolThreadFactory implements ThreadFactory {

        private final String name;
        private final AtomicInteger index = new AtomicInteger();
        // There is no security manager since JDK 24, so the threads join the group of the creating thread.
        private final ThreadGroup group = Thread.currentThread().getThreadGroup();

        PoolThreadFactory(final String name) {
            this.name = name;
        }

        @Override
        public Thread newThread(final Runnable r) {
            final Thread thread = new Thread(group, r, name + "-" + index.incrementAndGet());
            thread.setDaemon(true);
            return thread;
        }
    }
}
