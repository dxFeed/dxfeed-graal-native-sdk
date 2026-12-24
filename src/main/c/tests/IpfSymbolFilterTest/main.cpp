// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The filter of the symbols of an instrument profile source (dxfg_v4_IPFSymbolFilter_*, dxfg_v4_ipf.h): the accepted
// symbols, the forms of the specification, the updates and their failures, the dynamic filters shared with a feed
// filter, and the credentials in the exceptions.

#include "HttpServer.hpp"

#include <doctest.h>
#include <dxfg_api.h>

#include "Hub.hpp"
#include "IpfFile.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>

namespace dxfg {
namespace test {

namespace {

// Longer than a cipher holds, so the filter keeps it as a string.
constexpr const char *LONG_SYMBOL = "LONGSYMBOLNAME123";

graal_isolatethread_t *isolateThread() {
    static Isolate instance;

    return instance.thread;
}

std::string uniqueName(const char *prefix) {
    return std::string("IpfSymbolFilterTest-") + prefix + "-" +
           std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".ipf";
}

// Releases a handle at the end of the scope.
template <typename Handle> struct Owned {
    graal_isolatethread_t *thread;
    Handle *handle = nullptr;

    explicit Owned(graal_isolatethread_t *thread) : thread(thread) {
    }

    Owned(const Owned &) = delete;
    Owned &operator=(const Owned &) = delete;

    ~Owned() {
        if (handle != nullptr) {
            dxfg_v4_JavaObjectHandler_release(thread, &handle->handler);
        }
    }
};

struct SymbolFilter : Owned<dxfg_v4_ipf_symbol_filter_t> {
    SymbolFilter(graal_isolatethread_t *thread, const std::string &spec) : Owned(thread) {
        REQUIRE_MESSAGE(dxfg_v4_IPFSymbolFilter_create(thread, spec.c_str(), &handle) == DXFG_EXECUTE_SUCCESSFULLY,
                        takeExceptionText(thread));
        REQUIRE(handle != nullptr);
    }

    std::int32_t accepts(const char *symbol) const {
        std::int32_t accepted = -1;

        CHECK(dxfg_v4_IPFSymbolFilter_accept(thread, handle, symbol, &accepted) == DXFG_EXECUTE_SUCCESSFULLY);

        return accepted;
    }

    template <typename Value>
    Value get(std::int32_t (*getter)(graal_isolatethread_t *, dxfg_v4_ipf_symbol_filter_t *, Value *)) const {
        Value value = -1;

        CHECK(getter(thread, handle, &value) == DXFG_EXECUTE_SUCCESSFULLY);

        return value;
    }

    std::int32_t size() const {
        return get(dxfg_v4_IPFSymbolFilter_getNumberOfSymbols);
    }
};

// The listener of the feed filter: it updates the shared filter again on the thread that calls it.
struct Updates {
    dxfg_v4_ipf_symbol_filter_t *filter = nullptr;
    int count = 0;
    std::int32_t nestedResult = DXFG_EXECUTE_FAIL;
    std::thread::id thread{};

    static void onUpdated(graal_isolatethread_t *thread, void *userData) {
        auto *updates = static_cast<Updates *>(userData);

        ++updates->count;
        updates->thread = std::this_thread::get_id();
        updates->nestedResult = dxfg_v4_IPFSymbolFilter_forceUpdate(thread, updates->filter);
    }
};

// Whether the category of the feed filter, updated to its newest filter, passes the symbol.
std::int32_t feedAccepts(graal_isolatethread_t *thread, dxfg_v4_feed_filter_tracker_t *tracker, const char *symbol) {
    Owned<dxfg_v4_feed_filter_t> current(thread);
    dxfg_v4_string_symbol_t stringSymbol{{STRING}, symbol};
    std::int32_t accepted = -1;

    REQUIRE(dxfg_v4_DXFeedFilterTracker_getCurrentFilter(thread, tracker, &current.handle) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_DXFeedFilter_accept(thread, current.handle, DXFG_EVENT_QUOTE, &stringSymbol.supper, &accepted) ==
            DXFG_EXECUTE_SUCCESSFULLY);

    return accepted;
}

} // namespace

TEST_CASE("A filter accepts the symbols of its source") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    IpfFile file(uniqueName("accept"));

    REQUIRE(file.write({"AAPL", "IBM", LONG_SYMBOL}));

    // The whole specification and only the part in the brackets, with the separators of the platform.
    for (const auto &spec :
         {"ipf[" + file.path.generic_string() + "]", std::filesystem::absolute(file.path).string()}) {
        CAPTURE(spec);

        const SymbolFilter filter(thread, spec);

        CHECK(filter.size() == 3);
        CHECK(filter.accepts("AAPL") == 1);
        CHECK(filter.accepts("IBM") == 1);
        CHECK(filter.accepts(LONG_SYMBOL) == 1);
        CHECK(filter.accepts("AAPL{=d}") == 1);
        CHECK(filter.accepts("MSFT") == 0);
        CHECK(filter.get(dxfg_v4_IPFSymbolFilter_isDynamic) == 0);
        CHECK(filter.get(dxfg_v4_IPFSymbolFilter_getUpdateMillis) == 0);
        CHECK(filter.get(dxfg_v4_IPFSymbolFilter_getLastModified) > 0);
        CHECK(filter.get(dxfg_v4_IPFSymbolFilter_getLastLoaded) > 0);
        CHECK(filter.get(dxfg_v4_IPFSymbolFilter_getLastChecked) > 0);
    }
}

TEST_CASE("An update reads a changed source") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    IpfFile file(uniqueName("update"));

    REQUIRE(file.write({"AAPL", "IBM"}));

    const SymbolFilter filter(thread, "ipf[" + file.path.generic_string() + "]");
    const auto modified = filter.get(dxfg_v4_IPFSymbolFilter_getLastModified);

    REQUIRE(file.write({"MSFT"}));
    CHECK(dxfg_v4_IPFSymbolFilter_update(thread, filter.handle) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(filter.size() == 1);
    CHECK(filter.accepts("MSFT") == 1);
    CHECK(filter.accepts("AAPL") == 0);
    CHECK(filter.get(dxfg_v4_IPFSymbolFilter_getLastModified) > modified);

    REQUIRE(file.write({"MSFT", "IBM", LONG_SYMBOL}));
    CHECK(dxfg_v4_IPFSymbolFilter_forceUpdate(thread, filter.handle) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(filter.size() == 3);
}

TEST_CASE("A failed update of an unreachable server is reported and keeps the symbols") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    std::unique_ptr<HttpServer> server(HttpServer::answering("#STOCK::=TYPE,SYMBOL\r\nSTOCK,AAPL\r\n##COMPLETE\r\n"));
    const SymbolFilter filter(thread, server->address("/all.ipf"));

    REQUIRE(filter.size() == 1);
    server.reset();

    CHECK(dxfg_v4_IPFSymbolFilter_update(thread, filter.handle) == DXFG_EXECUTE_FAIL);

    const auto exception = takeExceptionText(thread);

    CHECK_MESSAGE(exception.find("IOException") != std::string::npos, exception);
    CHECK(dxfg_v4_IPFSymbolFilter_forceUpdate(thread, filter.handle) == DXFG_EXECUTE_FAIL);
    CHECK_FALSE(takeExceptionText(thread).empty());
    CHECK(filter.size() == 1);
    CHECK(filter.accepts("AAPL") == 1);
}

TEST_CASE("A feed filter with the same dynamic specification sees a forced update") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    Hub hub(thread);

    REQUIRE(hub.ready);

    IpfFile file(uniqueName("shared"));

    REQUIRE(file.write({"IBM"}));

    // The period is long: only the forced update can change the filters.
    const auto spec = file.expression("1h");
    Owned<dxfg_v4_feed_filter_builder_t> builder(thread);
    Owned<dxfg_v4_feed_filter_t> feedFilter(thread);
    Owned<dxfg_v4_feed_filter_tracker_t> tracker(thread);

    REQUIRE(dxfg_v4_DXFeedFilter_newBuilder(thread, hub.endpoint, &builder.handle) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_DXFeedFilter_Builder_withCategory(thread, builder.handle, "ipf", spec.c_str()) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_DXFeedFilter_Builder_build(thread, builder.handle, &feedFilter.handle) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_DXFeedFilter_getTracker(thread, feedFilter.handle, &tracker.handle) == DXFG_EXECUTE_SUCCESSFULLY);

    const SymbolFilter filter(thread, spec);

    CHECK(filter.get(dxfg_v4_IPFSymbolFilter_isDynamic) == 1);
    CHECK(filter.get(dxfg_v4_IPFSymbolFilter_getUpdateMillis) == 3600000);
    CHECK(feedAccepts(thread, tracker.handle, "IBM") == 1);
    CHECK(feedAccepts(thread, tracker.handle, "MSFT") == 0);

    // A tracker follows the updates only while it has a listener.
    Updates updates;

    updates.filter = filter.handle;

    Owned<dxfg_v4_feed_filter_listener_t> listener(thread);

    REQUIRE(dxfg_v4_DXFeedFilterListener_new(thread, &Updates::onUpdated, &updates, &listener.handle) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_DXFeedFilterTracker_addListener(thread, tracker.handle, listener.handle) ==
            DXFG_EXECUTE_SUCCESSFULLY);

    REQUIRE(file.write({"MSFT"}));
    REQUIRE(dxfg_v4_IPFSymbolFilter_forceUpdate(thread, filter.handle) == DXFG_EXECUTE_SUCCESSFULLY);

    CHECK(updates.count == 1);
    CHECK(updates.thread == std::this_thread::get_id());
    CHECK(updates.nestedResult == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_DXFeedFilterTracker_removeListener(thread, tracker.handle, listener.handle) ==
          DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(filter.accepts("MSFT") == 1);
    CHECK(feedAccepts(thread, tracker.handle, "MSFT") == 1);
    CHECK(feedAccepts(thread, tracker.handle, "IBM") == 0);
}

TEST_CASE("A bad specification fails with masked credentials") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    dxfg_v4_ipf_symbol_filter_t *filter = nullptr;

    // Nothing listens on the port. The dynamic ones run twice: a failed filter must not block the next creation.
    for (const char *spec :
         {"missing-file.ipf", "ipf[missing-file.ipf", "ipf[]", "", "missing-file.ipf,update=1h,schedule=nosuch",
          "http://127.0.0.1:80800/all.ipf,update=1h", "http://127.0.0.1:80800/all.ipf,update=1h",
          "http://john:secret@127.0.0.1:1/all.ipf", "ipf[http://127.0.0.1:1/all.ipf,user=john,password=secret]"}) {
        CAPTURE(spec);
        CHECK(dxfg_v4_IPFSymbolFilter_create(thread, spec, &filter) == DXFG_EXECUTE_FAIL);

        const auto exception = takeExceptionText(thread);

        CHECK_FALSE(exception.empty());
        CHECK_MESSAGE(exception.find("secret") == std::string::npos, exception);

        if (std::string(spec).find("127.0.0.1:1/") != std::string::npos) {
            // The failure of the connection, not of the parsing of the specification.
            CHECK_MESSAGE(exception.find("127.0.0.1:1/all.ipf") != std::string::npos, exception);
            CHECK_MESSAGE(exception.find("ConnectException") != std::string::npos, exception);
        }

        CHECK(filter == nullptr);
    }
}

TEST_CASE("NULL arguments fail without a crash") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    IpfFile file(uniqueName("null"));

    REQUIRE(file.write({"IBM"}));

    const auto spec = file.path.generic_string();
    const SymbolFilter filter(thread, spec);
    dxfg_v4_ipf_symbol_filter_t *created = nullptr;
    std::int32_t accepted = -1;
    std::int64_t time = -1;

    const auto refused = [thread](std::int32_t result) {
        return result == DXFG_EXECUTE_FAIL &&
               takeExceptionText(thread).find("IllegalArgumentException") != std::string::npos;
    };

    CHECK(refused(dxfg_v4_IPFSymbolFilter_create(thread, nullptr, &created)));
    CHECK(refused(dxfg_v4_IPFSymbolFilter_create(thread, spec.c_str(), nullptr)));
    CHECK(refused(dxfg_v4_IPFSymbolFilter_update(thread, nullptr)));
    CHECK(refused(dxfg_v4_IPFSymbolFilter_forceUpdate(thread, nullptr)));
    CHECK(refused(dxfg_v4_IPFSymbolFilter_getNumberOfSymbols(thread, nullptr, &accepted)));
    CHECK(refused(dxfg_v4_IPFSymbolFilter_getNumberOfSymbols(thread, filter.handle, nullptr)));
    CHECK(refused(dxfg_v4_IPFSymbolFilter_getLastModified(thread, nullptr, &time)));
    CHECK(refused(dxfg_v4_IPFSymbolFilter_getLastModified(thread, filter.handle, nullptr)));
    CHECK(refused(dxfg_v4_IPFSymbolFilter_accept(thread, nullptr, "IBM", &accepted)));
    CHECK(refused(dxfg_v4_IPFSymbolFilter_accept(thread, filter.handle, nullptr, &accepted)));
    CHECK(refused(dxfg_v4_IPFSymbolFilter_accept(thread, filter.handle, "IBM", nullptr)));
    CHECK(created == nullptr);
    CHECK(accepted == -1);
    CHECK(time == -1);
}

} // namespace test
} // namespace dxfg