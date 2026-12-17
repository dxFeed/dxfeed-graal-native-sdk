// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The stoppable callbacks: finalize listeners (dxfg_v4_FinalizeListener_new(), dxfg_v4_Object_finalizeWithListener()),
// promise handlers (dxfg_v4_PromiseHandler_new(), dxfg_v4_Promise_whenDoneWithHandler(),
// dxfg_v4_Promise_whenDoneAsyncWithHandler()) and filter listeners (dxfg_v4_DayFilterListener_new(),
// dxfg_v4_SessionFilterListener_new(), dxfg_v4_DayFilter_newWithListener(), dxfg_v4_SessionFilter_newWithListener()).
// An active one calls its function; after dxfg_v4_NativeListener_deactivate() or the release of its last handle it is
// never called, also for a registration made before, a call queued on an executor or an object collected later; the
// deactivation waits for a call in progress on another thread, but not for the call it is made from; a search with a
// filter whose listener is deactivated fails; invalid arguments fail with a thread exception.

#include <doctest.h>
#include <dxfg_api.h>

#include "Hub.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace dxfg {
namespace test {

namespace {

constexpr auto CALL_TIMEOUT = std::chrono::seconds(10);
constexpr auto NO_CALL_TIMEOUT = std::chrono::milliseconds(500);
// The finalizer thread of the SDK checks the collected objects about once a second.
constexpr auto FINALIZER_ROUNDS = std::chrono::milliseconds(2500);

const Isolate &isolate() {
    static const Isolate instance{};

    return instance;
}

// The calls of a function. The first call blocks until release() if `blocking`; it deactivates `self` if set.
struct Calls {
    bool blocking = false;
    dxfg_v4_java_object_handler *self = nullptr;

    std::mutex mutex{};
    std::condition_variable changed{};
    int count = 0;
    bool released = false;
    std::vector<void *> promises{};
    std::atomic<int32_t> selfDeactivateResult{1};

    void call(graal_isolatethread_t *thread, void *promise = nullptr) {
        std::unique_lock<std::mutex> lock(mutex);
        const bool first = ++count == 1;

        promises.push_back(promise);
        changed.notify_all();

        if (first && blocking) {
            changed.wait(lock, [this] { return released; });
        }

        if (first && self != nullptr) {
            lock.unlock();
            selfDeactivateResult = dxfg_v4_NativeListener_deactivate(thread, self);
        }
    }

    int get() {
        std::lock_guard<std::mutex> lock(mutex);

        return count;
    }

    bool waitFor(int expected, std::chrono::milliseconds timeout) {
        std::unique_lock<std::mutex> lock(mutex);

        return changed.wait_for(lock, timeout, [this, expected] { return count >= expected; });
    }

    void release() {
        std::lock_guard<std::mutex> lock(mutex);

        released = true;
        changed.notify_all();
    }

    static void onFinalized(graal_isolatethread_t *thread, void *userData) {
        static_cast<Calls *>(userData)->call(thread);
    }

    static void onPromiseDone(graal_isolatethread_t *thread, dxfg_promise_t *promise, void *userData) {
        static_cast<Calls *>(userData)->call(thread, promise);
    }

    static int32_t acceptDay(graal_isolatethread_t *thread, dxfg_v4_day_t * /* day */, void *userData) {
        static_cast<Calls *>(userData)->call(thread);

        return 1;
    }

    static int32_t acceptSession(graal_isolatethread_t *thread, dxfg_v4_session_t * /* session */, void *userData) {
        static_cast<Calls *>(userData)->call(thread);

        return 1;
    }
};

// Deactivates the listener on a new attached thread and checks that it waits for the blocked first call of `calls`.
void checkDeactivationWaits(dxfg_v4_java_object_handler *listener, Calls &calls) {
    REQUIRE(calls.waitFor(1, CALL_TIMEOUT));

    Attached deactivating(isolate().isolate, [listener](graal_isolatethread_t *thread) {
        return dxfg_v4_NativeListener_deactivate(thread, listener);
    });

    std::this_thread::sleep_for(NO_CALL_TIMEOUT);
    CHECK_FALSE(deactivating.returned());

    calls.release();
    CHECK(deactivating.join() == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(calls.get() == 1);
}

// Collects the garbage until the calls reach `expected` or the timeout passes.
bool collectUntil(graal_isolatethread_t *thread, Calls &calls, int expected, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;

    while (calls.get() < expected && std::chrono::steady_clock::now() < deadline) {
        REQUIRE(dxfg_v4_gc(thread) == DXFG_EXECUTE_SUCCESSFULLY);
        calls.waitFor(expected, std::chrono::milliseconds(100));
    }

    return calls.get() >= expected;
}

dxfg_v4_finalize_listener_t *newFinalizeListener(graal_isolatethread_t *thread, Calls &calls) {
    dxfg_v4_finalize_listener_t *listener = nullptr;

    REQUIRE(dxfg_v4_FinalizeListener_new(thread, &Calls::onFinalized, &calls, &listener) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(listener != nullptr);

    return listener;
}

// Watches a new object with the listener and releases the object's handle: it can be collected afterwards.
void watchGarbage(graal_isolatethread_t *thread, dxfg_v4_finalize_listener_t *listener) {
    dxfg_v4_java_object_handler *object = nullptr;

    REQUIRE(dxfg_v4_Object_new(thread, &object) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_Object_finalizeWithListener(thread, object, listener) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_JavaObjectHandler_release(thread, object) == DXFG_EXECUTE_SUCCESSFULLY);
}

dxfg_v4_promise_handler_t *newPromiseHandler(graal_isolatethread_t *thread, Calls &calls) {
    dxfg_v4_promise_handler_t *handler = nullptr;

    REQUIRE(dxfg_v4_PromiseHandler_new(thread, &Calls::onPromiseDone, &calls, &handler) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(handler != nullptr);

    return handler;
}

dxfg_v4_promise_t *newPromise(graal_isolatethread_t *thread) {
    dxfg_v4_promise_t *promise = nullptr;

    REQUIRE(dxfg_v4_Promise_new(thread, &promise) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(promise != nullptr);

    return promise;
}

dxfg_v4_executor_t *newQueueExecutor(graal_isolatethread_t *thread) {
    dxfg_v4_executor_t *executor = nullptr;

    REQUIRE(dxfg_v4_ExecutorBaseOnConcurrentLinkedQueue_new(thread, &executor) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(executor != nullptr);

    return executor;
}

dxfg_v4_day_filter_listener_t *newDayFilterListener(graal_isolatethread_t *thread, Calls &calls) {
    dxfg_v4_day_filter_listener_t *listener = nullptr;

    REQUIRE(dxfg_v4_DayFilterListener_new(thread, &Calls::acceptDay, &calls, &listener) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(listener != nullptr);

    return listener;
}

dxfg_v4_session_filter_listener_t *newSessionFilterListener(graal_isolatethread_t *thread, Calls &calls) {
    dxfg_v4_session_filter_listener_t *listener = nullptr;

    REQUIRE(dxfg_v4_SessionFilterListener_new(thread, &Calls::acceptSession, &calls, &listener) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(listener != nullptr);

    return listener;
}

dxfg_v4_day_filter_t *newDayFilter(graal_isolatethread_t *thread, dxfg_v4_day_filter_listener_t *listener) {
    dxfg_v4_day_filter_t *filter = nullptr;

    // Trading days only: the conditions reject the holiday and the weekend before the function is called.
    REQUIRE(dxfg_v4_DayFilter_newWithListener(thread, 0, DXFG_V4_FILTER_ANY, DXFG_V4_FILTER_ANY, 1, listener,
                                              &filter) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(filter != nullptr);

    return filter;
}

dxfg_v4_session_filter_t *newSessionFilter(graal_isolatethread_t *thread,
                                           dxfg_v4_session_filter_listener_t *listener) {
    dxfg_v4_session_filter_t *filter = nullptr;

    REQUIRE(dxfg_v4_SessionFilter_newWithListener(thread, DXFG_V4_FILTER_ANY, 1, listener, &filter) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(filter != nullptr);

    return filter;
}

// Sessions in New York: pre-market 04:00-09:30, regular 09:30-16:00, after-market 16:00-20:00 on the trading days
// (Monday to Friday); 2024-07-04 (Thursday) is a holiday.
struct Schedule {
    graal_isolatethread_t *thread;
    dxfg_v4_schedule_t *schedule = nullptr;
    dxfg_v4_day_t *wednesday = nullptr;

    explicit Schedule(graal_isolatethread_t *thread) : thread(thread) {
        REQUIRE(dxfg_v4_Schedule_getInstanceByDefinition(
                    thread, "(tz=America/New_York;hd=20240704;0=p04000930r09301600a16002000)", &schedule) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_Schedule_getDayByYearMonthDay(thread, schedule, 20240703, &wednesday) ==
                DXFG_EXECUTE_SUCCESSFULLY);
    }

    Schedule(const Schedule &) = delete;
    Schedule &operator=(const Schedule &) = delete;

    ~Schedule() {
        dxfg_v4_Day_release(thread, wednesday);
        dxfg_v4_JavaObjectHandler_release(thread, &schedule->handler);
    }

    // The next day after the Wednesday that the filter accepts, as yyyymmdd (0 if none); -1 if the search fails.
    int32_t findNextDay(graal_isolatethread_t *caller, dxfg_v4_day_filter_t *filter) const {
        dxfg_v4_day_t *next = nullptr;
        int32_t yearMonthDay = 0;

        if (dxfg_v4_Day_findNextDay(caller, wednesday, filter, &next) != DXFG_EXECUTE_SUCCESSFULLY) {
            return -1;
        }

        if (next != nullptr) {
            dxfg_v4_Day_getYearMonthDay(caller, next, &yearMonthDay);
            dxfg_v4_Day_release(caller, next);
        }

        return yearMonthDay;
    }

    // 1 if the Wednesday has a session that the filter accepts, 0 if not; -1 if the search fails.
    int32_t hasSession(dxfg_v4_session_filter_t *filter) const {
        dxfg_v4_session_t *session = nullptr;

        if (dxfg_v4_Day_findFirstSession(thread, wednesday, filter, &session) != DXFG_EXECUTE_SUCCESSFULLY) {
            return -1;
        }

        if (session == nullptr) {
            return 0;
        }

        dxfg_v4_Session_release(thread, session);

        return 1;
    }
};

constexpr const char *ILLEGAL_ARGUMENT = "java.lang.IllegalArgumentException";
constexpr const char *ILLEGAL_STATE = "java.lang.IllegalStateException";

} // namespace

TEST_CASE("A finalize listener calls its function for each collected object until it is deactivated or released") {
    auto *thread = isolate().thread;
    REQUIRE(thread != nullptr);

    Calls active{};
    Calls deactivated{};
    Calls released{};
    Calls lateAdded{};
    auto *activeListener = newFinalizeListener(thread, active);
    auto *deactivatedListener = newFinalizeListener(thread, deactivated);
    auto *releasedListener = newFinalizeListener(thread, released);
    auto *lateListener = newFinalizeListener(thread, lateAdded);

    // The registrations are made while the listeners are active; then two of them are stopped.
    watchGarbage(thread, activeListener);
    watchGarbage(thread, activeListener);
    watchGarbage(thread, deactivatedListener);
    watchGarbage(thread, releasedListener);
    REQUIRE(dxfg_v4_NativeListener_deactivate(thread, &deactivatedListener->handler) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_JavaObjectHandler_release(thread, &releasedListener->handler) == DXFG_EXECUTE_SUCCESSFULLY);

    // An object given to a deactivated listener: the call succeeds, the function is never called.
    REQUIRE(dxfg_v4_NativeListener_deactivate(thread, &lateListener->handler) == DXFG_EXECUTE_SUCCESSFULLY);
    watchGarbage(thread, lateListener);
    CHECK(takeExceptionClassName(thread).empty());

    CHECK(collectUntil(thread, active, 2, CALL_TIMEOUT));
    collectUntil(thread, active, 3, FINALIZER_ROUNDS);
    CHECK(active.get() == 2);
    CHECK(deactivated.get() == 0);
    CHECK(released.get() == 0);
    CHECK(lateAdded.get() == 0);

    dxfg_v4_JavaObjectHandler_release(thread, &lateListener->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &deactivatedListener->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &activeListener->handler);
}

TEST_CASE("The deactivation of a finalize listener waits for its call on the finalizer thread") {
    auto *thread = isolate().thread;
    REQUIRE(thread != nullptr);

    Calls calls{};
    calls.blocking = true;
    auto *listener = newFinalizeListener(thread, calls);

    watchGarbage(thread, listener);
    watchGarbage(thread, listener);
    REQUIRE(collectUntil(thread, calls, 1, CALL_TIMEOUT));
    checkDeactivationWaits(&listener->handler, calls);

    collectUntil(thread, calls, 2, FINALIZER_ROUNDS);
    CHECK(calls.get() == 1);
    dxfg_v4_JavaObjectHandler_release(thread, &listener->handler);
}

TEST_CASE("A finalize listener deactivated from its own function does not wait for that call") {
    auto *thread = isolate().thread;
    REQUIRE(thread != nullptr);

    Calls calls{};
    auto *listener = newFinalizeListener(thread, calls);
    calls.self = &listener->handler;

    watchGarbage(thread, listener);
    watchGarbage(thread, listener);
    REQUIRE(collectUntil(thread, calls, 1, CALL_TIMEOUT));
    collectUntil(thread, calls, 2, FINALIZER_ROUNDS);
    CHECK(calls.get() == 1);
    CHECK(calls.selfDeactivateResult == DXFG_EXECUTE_SUCCESSFULLY);
    dxfg_v4_JavaObjectHandler_release(thread, &listener->handler);
}

TEST_CASE("A promise handler is called for each promise until it is deactivated or released") {
    auto *thread = isolate().thread;
    REQUIRE(thread != nullptr);

    Calls active{};
    Calls deactivated{};
    Calls released{};
    auto *activeHandler = newPromiseHandler(thread, active);
    auto *deactivatedHandler = newPromiseHandler(thread, deactivated);
    auto *releasedHandler = newPromiseHandler(thread, released);
    auto *first = newPromise(thread);
    auto *second = newPromise(thread);

    REQUIRE(dxfg_v4_Promise_whenDoneWithHandler(thread, first, activeHandler) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_Promise_whenDoneWithHandler(thread, second, activeHandler) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_Promise_whenDoneWithHandler(thread, first, deactivatedHandler) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_Promise_whenDoneWithHandler(thread, first, releasedHandler) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_NativeListener_deactivate(thread, &deactivatedHandler->handler) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_JavaObjectHandler_release(thread, &releasedHandler->handler) == DXFG_EXECUTE_SUCCESSFULLY);

    // A deactivated handler given to a done promise: the call succeeds, the function is not called.
    REQUIRE(dxfg_v4_Promise_complete(thread, first, nullptr) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_Promise_whenDoneWithHandler(thread, first, deactivatedHandler) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(active.get() == 1);
    CHECK(deactivated.get() == 0);
    CHECK(released.get() == 0);

    // An active handler given to a done promise is called by the calling thread before the function returns.
    REQUIRE(dxfg_v4_Promise_whenDoneWithHandler(thread, first, activeHandler) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(active.get() == 2);

    REQUIRE(dxfg_v4_Promise_cancel(thread, second) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(active.get() == 3);
    CHECK(active.promises == std::vector<void *>{first, first, second});
    CHECK(takeExceptionClassName(thread).empty());

    dxfg_v4_JavaObjectHandler_release(thread, &second->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &first->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &deactivatedHandler->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &activeHandler->handler);
}

TEST_CASE("A call of a promise handler queued on an executor does nothing after the deactivation") {
    auto *thread = isolate().thread;
    REQUIRE(thread != nullptr);

    Calls active{};
    Calls deactivated{};
    auto *activeHandler = newPromiseHandler(thread, active);
    auto *deactivatedHandler = newPromiseHandler(thread, deactivated);
    auto *executor = newQueueExecutor(thread);
    auto *promise = newPromise(thread);

    REQUIRE(dxfg_v4_Promise_whenDoneAsyncWithHandler(thread, promise, activeHandler, executor) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_Promise_whenDoneAsyncWithHandler(thread, promise, deactivatedHandler, executor) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_Promise_complete(thread, promise, nullptr) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(active.get() == 0);

    // Both calls are queued now; one handler is deactivated before the executor runs them.
    REQUIRE(dxfg_v4_NativeListener_deactivate(thread, &deactivatedHandler->handler) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_ExecutorBaseOnConcurrentLinkedQueue_processAllPendingTasks(thread, executor) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(active.get() == 1);
    CHECK(deactivated.get() == 0);

    dxfg_v4_JavaObjectHandler_release(thread, &promise->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &executor->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &deactivatedHandler->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &activeHandler->handler);
}

TEST_CASE("The deactivation of a promise handler waits for its call on the completing thread") {
    auto *thread = isolate().thread;
    REQUIRE(thread != nullptr);

    Calls calls{};
    calls.blocking = true;
    auto *handler = newPromiseHandler(thread, calls);
    auto *promise = newPromise(thread);

    REQUIRE(dxfg_v4_Promise_whenDoneWithHandler(thread, promise, handler) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_Promise_whenDoneWithHandler(thread, promise, handler) == DXFG_EXECUTE_SUCCESSFULLY);

    Attached completing(isolate().isolate, [promise](graal_isolatethread_t *completingThread) {
        return dxfg_v4_Promise_complete(completingThread, promise, nullptr);
    });

    checkDeactivationWaits(&handler->handler, calls);
    CHECK(completing.join() == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(calls.get() == 1);

    dxfg_v4_JavaObjectHandler_release(thread, &promise->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &handler->handler);
}

TEST_CASE("A promise handler deactivated from its own function does not wait for that call") {
    auto *thread = isolate().thread;
    REQUIRE(thread != nullptr);

    Calls calls{};
    auto *handler = newPromiseHandler(thread, calls);
    auto *promise = newPromise(thread);
    calls.self = &handler->handler;

    REQUIRE(dxfg_v4_Promise_whenDoneWithHandler(thread, promise, handler) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_Promise_whenDoneWithHandler(thread, promise, handler) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_Promise_complete(thread, promise, nullptr) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(calls.get() == 1);
    CHECK(calls.selfDeactivateResult == DXFG_EXECUTE_SUCCESSFULLY);

    dxfg_v4_JavaObjectHandler_release(thread, &promise->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &handler->handler);
}

TEST_CASE("A filter with a listener calls its function until the listener is deactivated, then a search fails") {
    auto *thread = isolate().thread;
    REQUIRE(thread != nullptr);

    Schedule schedule(thread);
    Calls dayCalls{};
    Calls sessionCalls{};
    auto *dayListener = newDayFilterListener(thread, dayCalls);
    auto *sessionListener = newSessionFilterListener(thread, sessionCalls);
    auto *dayFilter = newDayFilter(thread, dayListener);
    auto *otherDayFilter = newDayFilter(thread, dayListener);
    auto *sessionFilter = newSessionFilter(thread, sessionListener);

    // The conditions reject the holiday (Thursday) before the function: the first day it gets is Friday.
    CHECK(schedule.findNextDay(thread, dayFilter) == 20240705);
    CHECK(dayCalls.get() == 1);
    CHECK(schedule.hasSession(sessionFilter) == 1);
    CHECK(sessionCalls.get() == 1);
    CHECK(takeExceptionClassName(thread).empty());

    // The release of a filter does not deactivate the listener: the other filter of the listener still works.
    REQUIRE(dxfg_v4_JavaObjectHandler_release(thread, &dayFilter->handler) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(schedule.findNextDay(thread, otherDayFilter) == 20240705);
    CHECK(dayCalls.get() == 2);

    // The deactivation (or the release of the last handle) stops the function: the search fails, it does not skip.
    REQUIRE(dxfg_v4_NativeListener_deactivate(thread, &dayListener->handler) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_JavaObjectHandler_release(thread, &sessionListener->handler) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(schedule.findNextDay(thread, otherDayFilter) == -1);
    CHECK(takeExceptionClassName(thread) == ILLEGAL_STATE);
    CHECK(schedule.hasSession(sessionFilter) == -1);
    CHECK(takeExceptionClassName(thread) == ILLEGAL_STATE);
    CHECK(dayCalls.get() == 2);
    CHECK(sessionCalls.get() == 1);

    // A filter made with a deactivated listener is created; a search with it fails.
    dxfg_v4_day_filter_t *lateFilter = newDayFilter(thread, dayListener);
    CHECK(schedule.findNextDay(thread, lateFilter) == -1);
    CHECK(takeExceptionClassName(thread) == ILLEGAL_STATE);
    CHECK(dayCalls.get() == 2);

    dxfg_v4_JavaObjectHandler_release(thread, &lateFilter->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &sessionFilter->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &otherDayFilter->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &dayListener->handler);
}

TEST_CASE("The deactivation of a filter listener waits for its call in a search on another thread") {
    auto *thread = isolate().thread;
    REQUIRE(thread != nullptr);

    Schedule schedule(thread);
    Calls calls{};
    calls.blocking = true;
    auto *listener = newDayFilterListener(thread, calls);
    auto *filter = newDayFilter(thread, listener);

    Attached searching(isolate().isolate, [&schedule, filter](graal_isolatethread_t *searchingThread) {
        return schedule.findNextDay(searchingThread, filter);
    });

    checkDeactivationWaits(&listener->handler, calls);
    CHECK(searching.join() == 20240705);

    dxfg_v4_JavaObjectHandler_release(thread, &filter->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &listener->handler);
}

TEST_CASE("NULL and foreign handles fail with an IllegalArgumentException") {
    auto *thread = isolate().thread;
    REQUIRE(thread != nullptr);

    Calls calls{};
    auto *finalizeListener = newFinalizeListener(thread, calls);
    auto *promiseHandler = newPromiseHandler(thread, calls);
    auto *dayListener = newDayFilterListener(thread, calls);
    auto *sessionListener = newSessionFilterListener(thread, calls);
    auto *promise = newPromise(thread);
    auto *executor = newQueueExecutor(thread);
    dxfg_v4_java_object_handler *object = nullptr;
    REQUIRE(dxfg_v4_Object_new(thread, &object) == DXFG_EXECUTE_SUCCESSFULLY);

    // A listener handle of another kind is rejected.
    auto *notFinalizeListener = reinterpret_cast<dxfg_v4_finalize_listener_t *>(promiseHandler);
    auto *notPromiseHandler = reinterpret_cast<dxfg_v4_promise_handler_t *>(finalizeListener);
    auto *notDayListener = reinterpret_cast<dxfg_v4_day_filter_listener_t *>(sessionListener);
    auto *notSessionListener = reinterpret_cast<dxfg_v4_session_filter_listener_t *>(dayListener);
    dxfg_v4_finalize_listener_t *newFinalize = nullptr;
    dxfg_v4_promise_handler_t *newHandler = nullptr;
    dxfg_v4_day_filter_listener_t *newDayListener = nullptr;
    dxfg_v4_session_filter_listener_t *newSessionListener = nullptr;
    dxfg_v4_day_filter_t *dayFilter = nullptr;
    dxfg_v4_session_filter_t *sessionFilter = nullptr;

    // Each call fails with an IllegalArgumentException and writes nothing.
    const auto failsWithIllegalArgument = [thread](int32_t result) {
        return result == DXFG_EXECUTE_FAIL && takeExceptionClassName(thread) == ILLEGAL_ARGUMENT;
    };

    CHECK(failsWithIllegalArgument(dxfg_v4_FinalizeListener_new(thread, nullptr, &calls, &newFinalize)));
    CHECK(failsWithIllegalArgument(dxfg_v4_FinalizeListener_new(thread, &Calls::onFinalized, &calls, nullptr)));
    CHECK(failsWithIllegalArgument(dxfg_v4_Object_finalizeWithListener(thread, nullptr, finalizeListener)));
    CHECK(failsWithIllegalArgument(dxfg_v4_Object_finalizeWithListener(thread, object, nullptr)));
    CHECK(failsWithIllegalArgument(dxfg_v4_Object_finalizeWithListener(thread, object, notFinalizeListener)));

    CHECK(failsWithIllegalArgument(dxfg_v4_PromiseHandler_new(thread, nullptr, &calls, &newHandler)));
    CHECK(failsWithIllegalArgument(dxfg_v4_PromiseHandler_new(thread, &Calls::onPromiseDone, &calls, nullptr)));
    CHECK(failsWithIllegalArgument(dxfg_v4_Promise_whenDoneWithHandler(thread, nullptr, promiseHandler)));
    CHECK(failsWithIllegalArgument(dxfg_v4_Promise_whenDoneWithHandler(thread, promise, nullptr)));
    CHECK(failsWithIllegalArgument(dxfg_v4_Promise_whenDoneWithHandler(thread, promise, notPromiseHandler)));
    CHECK(failsWithIllegalArgument(dxfg_v4_Promise_whenDoneAsyncWithHandler(thread, promise, promiseHandler, nullptr)));
    CHECK(failsWithIllegalArgument(dxfg_v4_Promise_whenDoneAsyncWithHandler(thread, promise, nullptr, executor)));

    CHECK(failsWithIllegalArgument(dxfg_v4_DayFilterListener_new(thread, nullptr, &calls, &newDayListener)));
    CHECK(failsWithIllegalArgument(dxfg_v4_DayFilterListener_new(thread, &Calls::acceptDay, &calls, nullptr)));
    CHECK(failsWithIllegalArgument(dxfg_v4_SessionFilterListener_new(thread, nullptr, &calls, &newSessionListener)));
    CHECK(failsWithIllegalArgument(dxfg_v4_DayFilter_newWithListener(
        thread, 0, DXFG_V4_FILTER_ANY, DXFG_V4_FILTER_ANY, DXFG_V4_FILTER_ANY, nullptr, &dayFilter)));
    CHECK(failsWithIllegalArgument(dxfg_v4_DayFilter_newWithListener(
        thread, 0, DXFG_V4_FILTER_ANY, DXFG_V4_FILTER_ANY, DXFG_V4_FILTER_ANY, notDayListener, &dayFilter)));
    CHECK(failsWithIllegalArgument(dxfg_v4_DayFilter_newWithListener(thread, 0, 2, DXFG_V4_FILTER_ANY,
                                                                      DXFG_V4_FILTER_ANY, dayListener, &dayFilter)));
    CHECK(failsWithIllegalArgument(dxfg_v4_DayFilter_newWithListener(
        thread, 0, DXFG_V4_FILTER_ANY, DXFG_V4_FILTER_ANY, DXFG_V4_FILTER_ANY, dayListener, nullptr)));
    CHECK(failsWithIllegalArgument(dxfg_v4_SessionFilter_newWithListener(thread, DXFG_V4_FILTER_ANY, DXFG_V4_FILTER_ANY,
                                                                          notSessionListener, &sessionFilter)));
    CHECK(failsWithIllegalArgument(dxfg_v4_SessionFilter_newWithListener(thread, DXFG_V4_FILTER_ANY, DXFG_V4_FILTER_ANY,
                                                                          nullptr, &sessionFilter)));

    CHECK(newFinalize == nullptr);
    CHECK(newHandler == nullptr);
    CHECK(newDayListener == nullptr);
    CHECK(newSessionListener == nullptr);
    CHECK(dayFilter == nullptr);
    CHECK(sessionFilter == nullptr);
    CHECK(calls.get() == 0);

    dxfg_v4_JavaObjectHandler_release(thread, object);
    dxfg_v4_JavaObjectHandler_release(thread, &executor->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &promise->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &sessionListener->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &dayListener->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &promiseHandler->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &finalizeListener->handler);
}

} // namespace test
} // namespace dxfg
