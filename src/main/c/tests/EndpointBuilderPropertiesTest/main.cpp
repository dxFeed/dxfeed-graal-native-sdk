// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The properties file of dxfg_v4_DXEndpoint_Builder_withProperties() is closed when the call returns, also when it
// fails (MDAPI-514). Before 3.16.0 the file stayed open until the garbage collection: on Windows it could not be
// deleted meanwhile.

#include <doctest.h>
#include <dxfg_api.h>

#include "Hub.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <system_error>

namespace dxfg {
namespace test {

namespace {

graal_isolatethread_t *isolateThread() {
    static const Isolate isolate{};

    return isolate.thread;
}

// A properties file with the given content in the temporary directory, deleted by the destructor if still there.
struct PropertiesFile {
    std::filesystem::path path;

    explicit PropertiesFile(const std::string &content) {
        // A random part keeps the runs that share the temporary directory, as on a CI agent, apart.
        static const auto run = std::random_device{}();
        static std::atomic<int> counter{0};

        path = std::filesystem::temp_directory_path() / ("dxfg-builder-properties-" + std::to_string(run) + "-" +
                                                         std::to_string(++counter) + ".properties");

        std::ofstream stream(path, std::ios::binary | std::ios::trunc);

        stream << content;
    }

    ~PropertiesFile() {
        std::error_code ignored;

        std::filesystem::remove(path, ignored);
    }

    // The path as a UTF-8 string for the SDK.
    std::string utf8() const {
        const auto text = path.u8string();

        return {text.begin(), text.end()};
    }

    // Deletes the file; on Windows it fails while the file is open.
    bool remove() const {
        std::error_code error;

        return std::filesystem::remove(path, error) && !error && !std::filesystem::exists(path);
    }
};

} // namespace

TEST_CASE("dxfg_v4_DXEndpoint_Builder_withProperties closes the file before it returns") {
    const auto thread = isolateThread();
    REQUIRE(thread != nullptr);

    const PropertiesFile file("dxfeed.aggregationPeriod=1s\n");
    dxfg_v4_endpoint_builder_t *builder = nullptr;

    REQUIRE(dxfg_v4_DXEndpoint_newBuilder(thread, &builder) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_DXEndpoint_Builder_withProperties(thread, builder, file.utf8().c_str()) ==
          DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(takeExceptionClassName(thread).empty());
    CHECK(file.remove());

    dxfg_v4_JavaObjectHandler_release(thread, &builder->handler);
}

TEST_CASE("dxfg_v4_DXEndpoint_Builder_withProperties closes the file when the file is malformed") {
    const auto thread = isolateThread();
    REQUIRE(thread != nullptr);

    // A broken Unicode escape: java.util.Properties.load() throws IllegalArgumentException.
    const PropertiesFile file("dxfeed.aggregationPeriod=\\uZZZZ\n");
    dxfg_v4_endpoint_builder_t *builder = nullptr;

    REQUIRE(dxfg_v4_DXEndpoint_newBuilder(thread, &builder) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_DXEndpoint_Builder_withProperties(thread, builder, file.utf8().c_str()) == DXFG_EXECUTE_FAIL);
    CHECK(takeExceptionClassName(thread) == "java.lang.IllegalArgumentException");
    CHECK(file.remove());

    dxfg_v4_JavaObjectHandler_release(thread, &builder->handler);
}

TEST_CASE("dxfg_v4_DXEndpoint_Builder_withProperties fails for a missing file") {
    const auto thread = isolateThread();
    REQUIRE(thread != nullptr);

    const PropertiesFile file("");
    REQUIRE(file.remove());

    dxfg_v4_endpoint_builder_t *builder = nullptr;

    REQUIRE(dxfg_v4_DXEndpoint_newBuilder(thread, &builder) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_DXEndpoint_Builder_withProperties(thread, builder, file.utf8().c_str()) == DXFG_EXECUTE_FAIL);
    CHECK(takeExceptionClassName(thread) == "java.io.FileNotFoundException");

    dxfg_v4_JavaObjectHandler_release(thread, &builder->handler);
}

TEST_CASE("dxfg_v4_DXEndpoint_Builder_withProperties leaves no open file behind a successful call") {
    const auto thread = isolateThread();
    REQUIRE(thread != nullptr);

    const PropertiesFile file("dxfeed.aggregationPeriod=1s\n");
    dxfg_endpoint_builder_t *builder = nullptr;

    REQUIRE(dxfg_v4_DXEndpoint_newBuilder(thread, &builder) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(builder != nullptr);
    CHECK(dxfg_v4_DXEndpoint_Builder_withProperties(thread, builder, file.utf8().c_str()) ==
          DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(file.remove());

    dxfg_v4_JavaObjectHandler_release(thread, &builder->handler);
}

namespace {

// Builds an endpoint of the role and returns its state right after the creation; -1 when a call fails.
int stateOfNewEndpoint(graal_isolatethread_t *thread, dxfg_v4_endpoint_role_t role) {
    dxfg_v4_endpoint_builder_t *builder = nullptr;
    dxfg_v4_endpoint_t *endpoint = nullptr;
    dxfg_v4_endpoint_state_t state = DXFG_ENDPOINT_STATE_CLOSED;
    std::int32_t code = dxfg_v4_DXEndpoint_newBuilder(thread, &builder);

    code = code != 0 ? code : dxfg_v4_DXEndpoint_Builder_withRole(thread, builder, role);
    code = code != 0 ? code : dxfg_v4_DXEndpoint_Builder_build(thread, builder, &endpoint);
    code = code != 0 ? code : dxfg_v4_DXEndpoint_getState(thread, endpoint, &state);

    if (endpoint != nullptr) {
        dxfg_v4_DXEndpoint_close(thread, endpoint);
        dxfg_v4_JavaObjectHandler_release(thread, &endpoint->handler);
    }

    if (builder != nullptr) {
        dxfg_v4_JavaObjectHandler_release(thread, &builder->handler);
    }

    return code == 0 ? static_cast<int>(state) : -1;
}

} // namespace

// MDAPI-822: since QDS 3.360 (QD-1832) the endpoints of the roles STREAM_FEED, STREAM_PUBLISHER and LOCAL_HUB take
// their defaults from the system properties, but only FEED and PUBLISHER connect on creation. The case
// sets the addresses for the rest of the process: the other cases of this file build no endpoint. Nothing listens on
// the port 1 of the loopback, so the endpoints that connect stay CONNECTING.
TEST_CASE("Only FEED and PUBLISHER endpoints connect on creation to the address of the system properties") {
    const auto thread = isolateThread();
    REQUIRE(thread != nullptr);

    REQUIRE(dxfg_v4_system_set_property(thread, "dxfeed.address", "127.0.0.1:1") == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_system_set_property(thread, "dxpublisher.address", "127.0.0.1:1") == DXFG_EXECUTE_SUCCESSFULLY);

    CHECK(stateOfNewEndpoint(thread, DXFG_ENDPOINT_ROLE_STREAM_FEED) == DXFG_ENDPOINT_STATE_NOT_CONNECTED);
    CHECK(stateOfNewEndpoint(thread, DXFG_ENDPOINT_ROLE_STREAM_PUBLISHER) == DXFG_ENDPOINT_STATE_NOT_CONNECTED);
    CHECK(stateOfNewEndpoint(thread, DXFG_ENDPOINT_ROLE_LOCAL_HUB) == DXFG_ENDPOINT_STATE_NOT_CONNECTED);

    // The properties are in effect: the roles that connect on creation do.
    CHECK(stateOfNewEndpoint(thread, DXFG_ENDPOINT_ROLE_FEED) == DXFG_ENDPOINT_STATE_CONNECTING);
    CHECK(stateOfNewEndpoint(thread, DXFG_ENDPOINT_ROLE_PUBLISHER) == DXFG_ENDPOINT_STATE_CONNECTING);
}

} // namespace test
} // namespace dxfg
