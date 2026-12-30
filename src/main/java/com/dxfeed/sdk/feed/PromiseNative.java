// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.feed;

import com.dxfeed.event.EventType;
import com.dxfeed.promise.Promise;
import com.dxfeed.promise.PromiseHandler;
import com.dxfeed.promise.Promises;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.events.DxfgEventClazz;
import com.dxfeed.sdk.events.DxfgEventType;
import com.dxfeed.sdk.events.DxfgEventTypeListPointer;
import com.dxfeed.sdk.exception.DxfgException;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.javac.DxfgExecutorHandle;
import com.dxfeed.sdk.javac.JavaObjectHandler;
import com.dxfeed.sdk.javac.JavacV4Native;
import com.dxfeed.sdk.javac.NativeListener;
import com.dxfeed.sdk.mappers.ExceptionFactory;
import com.dxfeed.sdk.source.DxfgIndexedEventSourcePointer;
import com.dxfeed.sdk.symbol.DxfgSymbol;
import com.dxfeed.sdk.symbol.DxfgSymbolList;
import java.util.Collection;
import java.util.concurrent.Executor;
import java.util.concurrent.TimeUnit;
import org.graalvm.nativeimage.CurrentIsolate;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.VoidPointer;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_feed.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(FeedDirectives.class)
public final class PromiseNative {

    /**
     * The result of {@code dxfg_v4_Promise_awaitWithoutException} when the timeout elapsed
     * ({@code DXFG_PROMISE_AWAIT_TIMED_OUT} in {@code dxfg_feed.h}).
     */
    private static final int PROMISE_AWAIT_TIMED_OUT = 1;

    private PromiseNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_getLastEventPromise",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_getLastEventPromise(
            final IsolateThread ignoredThread,
            final DxfgFeed feed,
            final DxfgEventClazz dxfgClazz,
            final DxfgSymbol dxfgSymbol,
            @DxfgOut final WordPointer promise
    ) {
        if (promise.isNull()) {
            throw new IllegalArgumentException("The `promise` pointer is null");
        }

        promise.write(NativeUtils.MAPPER_PROMISE.toNative(
                NativeUtils.MAPPER_FEED.toJava(feed).getLastEventPromise(
                        dxfgClazz.eventClass(),
                        NativeUtils.MAPPER_SYMBOL.toJava(dxfgSymbol)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_getLastEventsPromises",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_getLastEventsPromises(
            final IsolateThread ignoredThread,
            final DxfgFeed feed,
            final DxfgEventClazz dxfgClazz,
            final DxfgSymbolList dxfgSymbols,
            @DxfgOut final WordPointer promises
    ) {
        if (promises.isNull()) {
            throw new IllegalArgumentException("The `promises` pointer is null");
        }

        promises.write(NativeUtils.MAPPER_PROMISES.toNativeList(
                NativeUtils.MAPPER_FEED.toJava(feed).getLastEventsPromises(
                        dxfgClazz.eventClass(),
                        NativeUtils.MAPPER_SYMBOLS.toJavaList(dxfgSymbols)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_getIndexedEventsPromise",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_getIndexedEventsPromise(
            final IsolateThread ignoredThread,
            final DxfgFeed feed,
            final DxfgEventClazz dxfgClazz,
            final DxfgSymbol dxfgSymbol,
            final DxfgIndexedEventSourcePointer source,
            @DxfgOut final WordPointer promise
    ) {
        if (promise.isNull()) {
            throw new IllegalArgumentException("The `promise` pointer is null");
        }

        promise.write(NativeUtils.MAPPER_PROMISE.toNative(
                NativeUtils.MAPPER_FEED.toJava(feed).getIndexedEventsPromise(
                        dxfgClazz.eventClass(),
                        NativeUtils.MAPPER_SYMBOL.toJava(dxfgSymbol),
                        NativeUtils.MAPPER_INDEXED_EVENT_SOURCE.toJava(source)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXFeed_getTimeSeriesPromise",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXFeed_getTimeSeriesPromise(
            final IsolateThread ignoredThread,
            final DxfgFeed feed,
            final DxfgEventClazz dxfgClazz,
            final DxfgSymbol dxfgSymbol,
            final long fromTime,
            final long toTime,
            @DxfgOut final WordPointer promise
    ) {
        if (promise.isNull()) {
            throw new IllegalArgumentException("The `promise` pointer is null");
        }

        promise.write(NativeUtils.MAPPER_PROMISE.toNative(
                NativeUtils.MAPPER_FEED.toJava(feed).getTimeSeriesPromise(
                        dxfgClazz.eventClass(),
                        NativeUtils.MAPPER_SYMBOL.toJava(dxfgSymbol),
                        fromTime,
                        toTime
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_isDone",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_isDone(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            @DxfgOut final CInt32Pointer done
    ) {
        if (done.isNull()) {
            throw new IllegalArgumentException("The `done` pointer is null");
        }

        done.write(NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise).isDone() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_hasResult",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_hasResult(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            @DxfgOut final CInt32Pointer hasResult
    ) {
        if (hasResult.isNull()) {
            throw new IllegalArgumentException("The `hasResult` pointer is null");
        }

        hasResult.write(NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise).hasResult() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_hasException",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_hasException(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            @DxfgOut final CInt32Pointer hasException
    ) {
        if (hasException.isNull()) {
            throw new IllegalArgumentException("The `hasException` pointer is null");
        }

        hasException.write(NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise).hasException() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_isCancelled",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_isCancelled(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            @DxfgOut final CInt32Pointer cancelled
    ) {
        if (cancelled.isNull()) {
            throw new IllegalArgumentException("The `cancelled` pointer is null");
        }

        cancelled.write(NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise).isCancelled() ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_EventType_getResult",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_EventType_getResult(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            @DxfgOut final WordPointer event
    ) {
        if (event.isNull()) {
            throw new IllegalArgumentException("The `event` pointer is null");
        }

        event.write(NativeUtils.MAPPER_EVENT.toNative(
                (EventType<?>) NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise).getResult()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_List_EventType_getResult",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_List_EventType_getResult(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            @DxfgOut final WordPointer events
    ) {
        if (events.isNull()) {
            throw new IllegalArgumentException("The `events` pointer is null");
        }

        events.write(NativeUtils.MAPPER_EVENTS.toNativeList(
                PromiseNative.<Collection<? extends EventType<?>>>toJava(dxfgPromise).getResult()
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_getException",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_getException(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            @DxfgOut final WordPointer exception
    ) {
        if (exception.isNull()) {
            throw new IllegalArgumentException("The `exception` pointer is null");
        }

        exception.write(
                NativeUtils.MAPPER_EXCEPTION.toNative(NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise).getException()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_await",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_await(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise
    ) {
        NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise).await();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_awaitWithTimeout",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_awaitWithTimeout(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            final int timeoutInMilliseconds
    ) {
        NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise).await(timeoutInMilliseconds, TimeUnit.MILLISECONDS);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_awaitWithoutException",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_awaitWithoutException(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            final int timeoutInMilliseconds
    ) {
        final boolean completed = NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise)
                .awaitWithoutException(timeoutInMilliseconds, TimeUnit.MILLISECONDS);
        // 0 (not 1) for "completed" keeps the existing callers that compare the result with 0 working
        return completed ? ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY : PROMISE_AWAIT_TIMED_OUT;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_cancel",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_cancel(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise
    ) {
        NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise).cancel();

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_List_EventType_complete",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_List_EventType_complete(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            final DxfgEventTypeListPointer events
    ) {
        PromiseNative.<Collection<EventType<?>>>toJava(dxfgPromise)
                .complete(NativeUtils.MAPPER_EVENTS.toJavaList(events));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_EventType_complete",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_EventType_complete(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            final DxfgEventType dxfgEventType
    ) {
        PromiseNative.<EventType<?>>toJava(dxfgPromise)
                .complete(NativeUtils.MAPPER_EVENT.toJava(dxfgEventType));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_completeExceptionally",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_completeExceptionally(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            final DxfgException dxfgException
    ) {
        NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise)
                .completeExceptionally(NativeUtils.MAPPER_EXCEPTION.toJava(dxfgException));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_whenDone",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_whenDone(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            final DxfgPromiseHandlerFunction dxfgPromiseHandlerFunction,
            final VoidPointer userData
    ) {
        NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise).whenDone(
                new PromiseHandler<Object>() {
                    @Override
                    public void promiseDone(final Promise<?> promise) {
                        // Not called from a task of a closed event queue (see NativeListener.runMuted).
                        if (NativeListener.isMuted()) {
                            return;
                        }
                        dxfgPromiseHandlerFunction.invoke(
                                CurrentIsolate.getCurrentThread(),
                                dxfgPromise,
                                userData
                        );
                    }
                }
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_whenDoneAsync",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_whenDoneAsync(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            final DxfgPromiseHandlerFunction dxfgPromiseHandlerFunction,
            final VoidPointer userData,
            final DxfgExecutorHandle executor
    ) {
        NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise).whenDoneAsync(
                new PromiseHandler<Object>() {
                    @Override
                    public void promiseDone(final Promise<?> promise) {
                        // Not called from a task of a closed event queue (see NativeListener.runMuted).
                        if (NativeListener.isMuted()) {
                            return;
                        }
                        dxfgPromiseHandlerFunction.invoke(
                                CurrentIsolate.getCurrentThread(),
                                dxfgPromise,
                                userData
                        );
                    }
                },
                NativeUtils.MAPPER_EXECUTOR.toJava(executor)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_PromiseHandler_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_PromiseHandler_new(
            final IsolateThread ignoredThread,
            final DxfgPromiseHandlerFunction userFunc,
            final VoidPointer userData,
            @DxfgOut final WordPointer handler
    ) {
        if (handler.isNull()) {
            throw new IllegalArgumentException("The `handler` pointer is null");
        }

        if (userFunc.isNull()) {
            throw new IllegalArgumentException("The `user_func` function is null");
        }

        final PromiseHandlerListener listener = new PromiseHandlerListener() {
            @Override
            protected void call(final DxfgPromise promise) {
                userFunc.invoke(CurrentIsolate.getCurrentThread(), promise, userData);
            }
        };

        handler.write(JavacV4Native.newListenerHandle(listener));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_whenDoneWithHandler",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_whenDoneWithHandler(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            final JavaObjectHandler<Object> handler
    ) {
        final Promise<?> promise = promiseOf(dxfgPromise);
        final PromiseHandlerListener listener = handlerOf(handler);

        promise.whenDone(listener.handlerFor(dxfgPromise));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_whenDoneAsyncWithHandler",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_whenDoneAsyncWithHandler(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            final JavaObjectHandler<Object> handler,
            final DxfgExecutorHandle executor
    ) {
        final Promise<?> promise = promiseOf(dxfgPromise);
        final PromiseHandlerListener listener = handlerOf(handler);
        final Executor javaExecutor = NativeUtils.MAPPER_EXECUTOR.toJava(executor);

        if (javaExecutor == null) {
            throw new IllegalArgumentException("The `executor` handle is null");
        }

        promise.whenDoneAsync(listener.handlerFor(dxfgPromise), javaExecutor);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    private static Promise<?> promiseOf(final DxfgPromise dxfgPromise) {
        final Promise<?> promise = NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise);

        if (promise == null) {
            throw new IllegalArgumentException("The `promise` handle is null");
        }

        return promise;
    }

    private static PromiseHandlerListener handlerOf(final JavaObjectHandler<Object> handler) {
        return JavacV4Native.listenerOf(handler, "handler", PromiseHandlerListener.class, "dxfg_v4_PromiseHandler_new");
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_completed",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_completed(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            final JavaObjectHandler<Object> javaObjectHandler,
            @DxfgOut final WordPointer newPromise
    ) {
        if (newPromise.isNull()) {
            throw new IllegalArgumentException("The `newPromise` pointer is null");
        }

        newPromise.write(NativeUtils.MAPPER_PROMISE.toNative(
                NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise).completed(
                        NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(javaObjectHandler)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_failed",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_failed(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            final DxfgException dxfgException,
            @DxfgOut final WordPointer newPromise
    ) {
        if (newPromise.isNull()) {
            throw new IllegalArgumentException("The `newPromise` pointer is null");
        }

        newPromise.write(NativeUtils.MAPPER_PROMISE.toNative(
                NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise)
                        .completed(NativeUtils.MAPPER_EXCEPTION.toJava(dxfgException))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promises_allOf",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promises_allOf(
            final IsolateThread ignoredThread,
            final DxfgPromiseList dxfgPromiseList,
            @DxfgOut final WordPointer promise
    ) {
        if (promise.isNull()) {
            throw new IllegalArgumentException("The `promise` pointer is null");
        }

        promise.write(NativeUtils.MAPPER_PROMISE.toNative(
                Promises.allOf(NativeUtils.MAPPER_PROMISES.toJavaList(dxfgPromiseList))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_promise_list_release",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_promise_list_release(
            final IsolateThread thread,
            final DxfgPromiseList promises
    ) {
        NativeUtils.MAPPER_PROMISES.release(promises);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_new(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer promise
    ) {
        if (promise.isNull()) {
            throw new IllegalArgumentException("The `promise` pointer is null");
        }

        promise.write(NativeUtils.MAPPER_PROMISE.toNative(new Promise<>()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_complete",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_complete(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            final JavaObjectHandler<Object> result
    ) {
        // The first result wins: Promise.complete does nothing when the promise is already done.
        PromiseNative.<Object>toJava(dxfgPromise).complete(NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toJava(result));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_getResult",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_getResult(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            @DxfgOut final WordPointer result
    ) {
        if (result.isNull()) {
            throw new IllegalArgumentException("The `result` pointer is null");
        }

        final Object javaResult = toJava(dxfgPromise).getResult();

        result.write(NativeUtils.MAPPER_JAVA_OBJECT_HANDLER.toNative(javaResult));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_completeExceptionallyWithClassNameAndMessage",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_completeExceptionallyWithClassNameAndMessage(
            final IsolateThread ignoredThread,
            final DxfgPromise dxfgPromise,
            final CCharPointer className,
            final CCharPointer message
    ) {
        final Promise<?> javaPromise = toJava(dxfgPromise);

        // The first result wins: Promise.completeExceptionally does nothing when the promise is already done.
        javaPromise.completeExceptionally(ExceptionFactory.create(
                NativeUtils.MAPPER_STRING.toJava(className),
                NativeUtils.MAPPER_STRING.toJava(message)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_failedWithClassNameAndMessage",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_failedWithClassNameAndMessage(
            final IsolateThread ignoredThread,
            final CCharPointer className,
            final CCharPointer message,
            @DxfgOut final WordPointer newPromise
    ) {
        if (newPromise.isNull()) {
            throw new IllegalArgumentException("The `newPromise` pointer is null");
        }

        newPromise.write(NativeUtils.MAPPER_PROMISE.toNative(Promise.failed(ExceptionFactory.create(
                NativeUtils.MAPPER_STRING.toJava(className),
                NativeUtils.MAPPER_STRING.toJava(message)))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    // The promise of a handle; a NULL handle is an error of the caller, not a null promise.
    @SuppressWarnings("unchecked")
    private static <T> Promise<T> toJava(final DxfgPromise dxfgPromise) {
        if (dxfgPromise.isNull()) {
            throw new IllegalArgumentException("The `promise` handle is null");
        }

        return (Promise<T>) NativeUtils.MAPPER_PROMISE.toJava(dxfgPromise);
    }
}
