// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The tapes written through the dxfg_v4_qtp_ functions read back through the feed of the SDK (a file: address):
// each record becomes an event. It reads the tapes of the spec whose records are all of the event types below, and
// the tape of the TapeBench run of CTest (TAPE_BENCH_TAPE and TAPE_BENCH_COUNTS).

#include "GoldenSpec.hpp"
#include "TapeFiles.hpp"

#include <doctest.h>
#include <dxfg_api.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

using namespace dxfg::test;

namespace {

// The event types of the records that the readback checks, and whether they have regional records (<name>&<X>).
struct EventType {
    dxfg_event_clazz_t clazz;
    const char *name;
    bool regional;
};

const EventType EVENT_TYPES[] = {
    {DXFG_EVENT_QUOTE, "Quote", true},          {DXFG_EVENT_TRADE, "Trade", true},
    {DXFG_EVENT_TIME_AND_SALE, "TimeAndSale", true}, {DXFG_EVENT_SUMMARY, "Summary", true},
    {DXFG_EVENT_PROFILE, "Profile", false},     {DXFG_EVENT_OPTION_SALE, "OptionSale", false},
    {DXFG_EVENT_GREEKS, "Greeks", false},       {DXFG_EVENT_THEO_PRICE, "TheoPrice", false},
    {DXFG_EVENT_UNDERLYING, "Underlying", false}, {DXFG_EVENT_SERIES, "Series", false},
};

const EventType *findEventType(const std::string &record) {
    const auto amp = record.find('&');
    const std::string base = record.substr(0, amp);

    for (const auto &type : EVENT_TYPES) {
        if (base == type.name && (amp == std::string::npos || (type.regional && record.size() == amp + 2))) {
            return &type;
        }
    }

    return nullptr;
}

graal_isolatethread_t *isolateThread() {
    static graal_isolatethread_t *thread = [] {
        graal_isolate_t *isolate = nullptr;
        graal_isolatethread_t *created = nullptr;

        return graal_create_isolate(nullptr, &isolate, &created) == 0 ? created : nullptr;
    }();

    return thread;
}

dxfg_java_object_handler *handler(void *object) {
    return static_cast<dxfg_java_object_handler *>(object);
}

struct Collector {
    std::mutex mutex{};
    std::map<std::string, int64_t> counts{};
};

// The record of an event: the name of its type, with the region of the symbol (<symbol>&<X>) for a regional type.
void collectEvents(graal_isolatethread_t *, dxfg_event_type_list *events, void *userData) {
    auto *collector = static_cast<Collector *>(userData);
    std::lock_guard lock{collector->mutex};

    for (int32_t i = 0; i < events->size; ++i) {
        const auto *event = reinterpret_cast<const dxfg_market_event_t *>(events->elements[i]);
        std::string name = "?";

        for (const auto &type : EVENT_TYPES) {
            if (type.clazz == event->event_type.clazz) {
                name = type.name;

                const std::string symbol = event->event_symbol == nullptr ? "" : event->event_symbol;

                if (type.regional && symbol.size() >= 2 && symbol[symbol.size() - 2] == '&') {
                    name += symbol.substr(symbol.size() - 2);
                }
            }
        }

        collector->counts[name]++;
    }
}

// The options of the file connector for a tape of the spec: QD's reader gives TICKER_DATA and HISTORY_DATA to their
// own contracts only (AbstractQTPParser.processRecordsMessage), so the stream feed of the readback reads them as
// stream_data; so does a blob tape, which BlobQTPParser reads as HISTORY_DATA. The reader tells binary from text by the
// first bytes, and takes csv and blob by the option format.
std::string readOptions(const std::string &tapeOptions) {
    std::string options = tapeOptions;

    for (char &c : options) {
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }

    const bool otherContract = options.find("saveas=ticker_data") != std::string::npos ||
                               options.find("saveas=history_data") != std::string::npos ||
                               options.find("format=blob:") != std::string::npos;
    std::string result = otherContract ? "speed=max,readAs=stream_data" : "speed=max";

    // The format option as given (the record and the symbol of a blob keep their case).
    std::istringstream list(tapeOptions);
    std::string option;

    while (std::getline(list, option, ',')) {
        if (option.rfind("format=csv", 0) == 0 || option.rfind("format=blob:", 0) == 0) {
            result += "," + option;
        }
    }

    return result;
}

// The number of the events of the tape (a relative path: the file connector of Windows needs one), by record.
std::map<std::string, int64_t> readTape(const std::string &path, const std::string &options) {
    graal_isolatethread_t *thread = isolateThread();

    REQUIRE(thread != nullptr);

    dxfg_endpoint_builder_t *builder = nullptr;

    REQUIRE(dxfg_v4_DXEndpoint_newBuilder(thread, &builder) == 0);
    REQUIRE(builder != nullptr);
    REQUIRE(dxfg_v4_DXEndpoint_Builder_withRole(thread, builder, DXFG_ENDPOINT_ROLE_STREAM_FEED) == 0);
    REQUIRE(dxfg_v4_DXEndpoint_Builder_withProperty(thread, builder, "dxfeed.wildcard.enable", "true") == 0);

    dxfg_endpoint_t *endpoint = nullptr;

    REQUIRE(dxfg_v4_DXEndpoint_Builder_build(thread, builder, &endpoint) == 0);
    dxfg_v4_JavaObjectHandler_release(thread, handler(builder));
    REQUIRE(endpoint != nullptr);

    dxfg_feed_t *feed = nullptr;
    Collector collector{};
    dxfg_feed_event_listener_t *listener = nullptr;
    dxfg_wildcard_symbol_t wildcard{{WILDCARD}};
    std::vector<dxfg_subscription_t *> subscriptions{};

    REQUIRE(dxfg_v4_DXEndpoint_getFeed(thread, endpoint, &feed) == 0);
    REQUIRE(dxfg_v4_DXFeedEventListener_new(thread, &collectEvents, &collector, &listener) == 0);
    REQUIRE(feed != nullptr);
    REQUIRE(listener != nullptr);

    for (const auto &type : EVENT_TYPES) {
        dxfg_subscription_t *subscription = nullptr;

        REQUIRE(dxfg_v4_DXFeed_createSubscription(thread, feed, type.clazz, &subscription) == 0);
        REQUIRE(subscription != nullptr);
        REQUIRE(dxfg_v4_DXFeedSubscription_addEventListener(thread, subscription, listener) == 0);
        REQUIRE(dxfg_v4_DXFeedSubscription_addSymbol(thread, subscription, &wildcard.supper) == 0);
        subscriptions.push_back(subscription);
    }

    const auto address = "file:" + path + "[" + options + "]";

    REQUIRE(dxfg_v4_DXEndpoint_connect(thread, endpoint, address.c_str()) == 0);
    REQUIRE(dxfg_v4_DXEndpoint_awaitNotConnected(thread, endpoint) == 0);
    REQUIRE(dxfg_v4_DXEndpoint_awaitProcessed(thread, endpoint) == 0);
    // Waits for the listener calls.
    REQUIRE(dxfg_v4_DXEndpoint_closeAndAwaitTermination(thread, endpoint) == 0);

    for (auto *subscription : subscriptions) {
        dxfg_v4_JavaObjectHandler_release(thread, handler(subscription));
    }

    dxfg_v4_JavaObjectHandler_release(thread, handler(listener));
    dxfg_v4_JavaObjectHandler_release(thread, handler(feed));
    dxfg_v4_JavaObjectHandler_release(thread, handler(endpoint));

    std::lock_guard lock{collector.mutex};

    return collector.counts;
}

std::string describe(const std::map<std::string, int64_t> &counts) {
    std::ostringstream text;

    for (const auto &[name, count] : counts) {
        text << name << '=' << count << ' ';
    }

    return text.str();
}

} // namespace

TEST_CASE("The tapes of the spec read back through the feed") {
    std::string specText;
    Spec spec{};
    std::string error;

    REQUIRE_MESSAGE(readFile(TAPE_GOLDEN_SPEC, specText), "Cannot read ", TAPE_GOLDEN_SPEC);
    REQUIRE_MESSAGE(parseSpec(specText, spec, error), error);

    // The tapes read back by format: binary, text, csv and blob. Each format must be read back at least once, so that
    // a format that stops reading back (a reader that takes no tape of it) fails the test instead of thinning it out.
    constexpr const char *FORMATS[] = {"binary", "text", "csv", "blob"};
    int read[std::size(FORMATS)] = {};

    for (const auto &tape : spec.tapes) {
        CAPTURE(tape.name);

        // QD's text reader cannot read this tape back, though QD writes the same bytes: see golden-spec.txt.
        if (tape.name == "strings-backslash-text") {
            continue;
        }

        // The retention of a split tape deletes the files of its older periods with their events: the bytes of the
        // files it keeps are compared with the golden ones.
        if (tape.options.find("storageSize") != std::string::npos ||
            tape.options.find("storageTime") != std::string::npos) {
            continue;
        }

        // QD's reader takes the compression of a tape from its first bytes: the file keeps the name of the tape. The
        // directory of the tape holds the files that the writer writes for it (the time file of time=long too).
        const std::string directory = "TapeWriterGoldenTest-readback-" + tape.name;
        const std::string file = directory + "/" + tape.file;

        REQUIRE(recreateDirectory(directory));

        const auto result = writeSpecTape(spec, tape, file);

        REQUIRE_MESSAGE(result.ok, result.error);

        bool all = true;

        for (const auto &[name, count] : result.counts) {
            all = all && findEventType(name) != nullptr;
        }

        if (!all) {
            removeDirectory(directory);
            continue;
        }

        const auto events = readTape(file, readOptions(tape.options));

        CHECK_MESSAGE(events == result.counts, "Written: ", describe(result.counts), "; read: ", describe(events));

        if (events == result.counts) {
            removeDirectory(directory);
        }

        std::size_t format = 0;

        for (std::size_t i = 1; i < std::size(FORMATS); i++) {
            if (tape.options.find(std::string("format=") + FORMATS[i]) != std::string::npos) {
                format = i;
            }
        }

        read[format]++;
    }

    MESSAGE("Read back of ", spec.tapes.size(), " tapes: ", read[0], " binary, ", read[1], " text, ", read[2], " csv, ",
            read[3], " blob");

    for (std::size_t i = 0; i < std::size(FORMATS); i++) {
        CAPTURE(FORMATS[i]);
        CHECK(read[i] > 0);
    }
}

TEST_CASE("The tape of TapeBench reads back through the feed") {
    const char *tape = std::getenv("TAPE_BENCH_TAPE");
    const char *countsFile = std::getenv("TAPE_BENCH_COUNTS");

    if (tape == nullptr || countsFile == nullptr) {
        MESSAGE("Skipped: TAPE_BENCH_TAPE and TAPE_BENCH_COUNTS are not set (the TapeBench test of CTest sets them)");
        return;
    }

    std::ifstream counts(countsFile);
    std::map<std::string, int64_t> written{};
    std::string name;
    int64_t count = 0;

    REQUIRE_MESSAGE(counts.good(), "Cannot read ", countsFile);

    while (counts >> name >> count) {
        written[name] = count;
    }

    REQUIRE(!written.empty());

    const auto events = readTape(tape, "speed=max");

    CHECK_MESSAGE(events == written, "Written: ", describe(written), "; read: ", describe(events));
}
