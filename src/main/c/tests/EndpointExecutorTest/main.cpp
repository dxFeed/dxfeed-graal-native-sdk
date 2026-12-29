// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// An endpoint built with dxfg_v4_DXEndpoint_Builder_withExecutor() closes without an error. Before QDS 3.357 the last
// step of closing such an endpoint threw NullPointerException (QD-1801).

#include <doctest.h>
#include <dxfg_api.h>

namespace dxfg {
namespace test {

namespace {

graal_isolatethread_t *isolateThread() {
    static graal_isolatethread_t *thread = [] {
        graal_isolate_t *isolate = nullptr;
        graal_isolatethread_t *result = nullptr;

        return graal_create_isolate(nullptr, &isolate, &result) == 0 ? result : nullptr;
    }();

    return thread;
}

// Builds an endpoint with the executor (NULL for the default one), returns NULL on a failure.
dxfg_endpoint_t *buildEndpoint(graal_isolatethread_t *thread, dxfg_executor_t *executor) {
    dxfg_endpoint_builder_t *builder = nullptr;

    if (dxfg_v4_DXEndpoint_newBuilder(thread, &builder) != DXFG_EXECUTE_SUCCESSFULLY) {
        return nullptr;
    }

    dxfg_endpoint_t *endpoint = nullptr;

    if (dxfg_v4_DXEndpoint_Builder_withExecutor(thread, builder, executor) == DXFG_EXECUTE_SUCCESSFULLY) {
        dxfg_v4_DXEndpoint_Builder_build(thread, builder, &endpoint);
    }

    dxfg_v4_JavaObjectHandler_release(thread, &builder->handler);

    return endpoint;
}

} // namespace

TEST_CASE("An endpoint with an executor closes without an error") {
    graal_isolatethread_t *thread = isolateThread();

    REQUIRE(thread != nullptr);

    // A pool runs the tasks itself: closeAndAwaitTermination() waits for them.
    dxfg_executor_t *executor = nullptr;

    REQUIRE(dxfg_v4_Executors_newFixedThreadPool(thread, 1, "EndpointExecutorTest", &executor) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(executor != nullptr);

    SUBCASE("dxfg_v4_DXEndpoint_close") {
        dxfg_endpoint_t *endpoint = buildEndpoint(thread, executor);

        REQUIRE(endpoint != nullptr);
        CHECK(dxfg_v4_DXEndpoint_close(thread, endpoint) == DXFG_EXECUTE_SUCCESSFULLY);

        dxfg_endpoint_state_t state = DXFG_ENDPOINT_STATE_NOT_CONNECTED;

        CHECK(dxfg_v4_DXEndpoint_getState(thread, endpoint, &state) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(state == DXFG_ENDPOINT_STATE_CLOSED);
        dxfg_v4_JavaObjectHandler_release(thread, &endpoint->handler);
    }

    SUBCASE("dxfg_v4_DXEndpoint_closeAndAwaitTermination") {
        dxfg_endpoint_t *endpoint = buildEndpoint(thread, executor);

        REQUIRE(endpoint != nullptr);
        CHECK(dxfg_v4_DXEndpoint_closeAndAwaitTermination(thread, endpoint) == DXFG_EXECUTE_SUCCESSFULLY);

        dxfg_endpoint_state_t state = DXFG_ENDPOINT_STATE_NOT_CONNECTED;

        CHECK(dxfg_v4_DXEndpoint_getState(thread, endpoint, &state) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(state == DXFG_ENDPOINT_STATE_CLOSED);
        dxfg_v4_JavaObjectHandler_release(thread, &endpoint->handler);
    }

    SUBCASE("dxfg_v4_system_close_all_and_await_termination closes the other endpoints too") {
        dxfg_endpoint_t *withExecutor = buildEndpoint(thread, executor);
        dxfg_endpoint_t *withDefault = buildEndpoint(thread, nullptr);

        REQUIRE(withExecutor != nullptr);
        REQUIRE(withDefault != nullptr);
        CHECK(dxfg_v4_system_close_all_and_await_termination(thread) == DXFG_EXECUTE_SUCCESSFULLY);

        dxfg_endpoint_state_t stateWithExecutor = DXFG_ENDPOINT_STATE_NOT_CONNECTED;
        dxfg_endpoint_state_t stateWithDefault = DXFG_ENDPOINT_STATE_NOT_CONNECTED;

        CHECK(dxfg_v4_DXEndpoint_getState(thread, withExecutor, &stateWithExecutor) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(stateWithExecutor == DXFG_ENDPOINT_STATE_CLOSED);
        CHECK(dxfg_v4_DXEndpoint_getState(thread, withDefault, &stateWithDefault) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(stateWithDefault == DXFG_ENDPOINT_STATE_CLOSED);
        dxfg_v4_JavaObjectHandler_release(thread, &withExecutor->handler);
        dxfg_v4_JavaObjectHandler_release(thread, &withDefault->handler);
    }

    dxfg_v4_JavaObjectHandler_release(thread, &executor->handler);
}

} // namespace test
} // namespace dxfg
