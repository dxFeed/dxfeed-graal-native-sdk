// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The network part of the tape writer (net_part.hpp) against a QD peer that is not written by hand: the dxFeed endpoint
// of the SDK in the FEED role, in this process, over loopback. The part publishes Quotes, the feed subscribes to some
// symbols and receives them as events. Two directions are tried: the feed listens and the part connects, and the part
// listens and the feed connects.

#include <doctest.h>
#include <dxfg_api.h>

#include "decimal.hpp"
#include "encoding.hpp"
#include "net_part.hpp"
#include "net_socket.hpp"
#include "qd_constants.hpp"
#include "scheme.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace dxfg::tape;
namespace enc = dxfg::tape::encoding;

using Clock = std::chrono::steady_clock;

std::int64_t nowMillis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

bool waitUntil(const std::function<bool()> &condition, int millis = 20000) {
    const std::int64_t deadline = nowMillis() + millis;

    while (!condition()) {
        if (nowMillis() >= deadline) {
            return false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    return true;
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

// The fields of a Quote as the test writes them and the feed reads them.
struct QuoteValues {
    std::int64_t bidTimeSeconds = 0;
    char bidExchange = 'N';
    double bidPrice = 0;
    double bidSize = 0;
    std::int64_t askTimeSeconds = 0;
    char askExchange = 'Q';
    double askPrice = 0;
    double askSize = 0;
};

// A Quote of a symbol: the fields are those of the scheme, bid time, bid exchange, bid price, bid size and the same for
// the ask.
struct QuoteSource {
    std::vector<unsigned char> fields;
    EncodedRecord record;

    QuoteSource(const std::string &symbol, const QuoteValues &values) {
        std::int32_t index = -1;

        for (std::int32_t i = 0; i < scheme::RECORD_COUNT; i++) {
            if (std::strcmp(scheme::RECORDS[i].name, "Quote") == 0) {
                index = i;
            }
        }

        REQUIRE(index >= 0);
        const scheme::Record &quote = scheme::RECORDS[index];
        REQUIRE(quote.fieldCount == 8);
        REQUIRE(quote.fields[0].serialType == qd::TIME_SECONDS);
        REQUIRE(quote.fields[1].serialType == qd::UTF_CHAR);
        REQUIRE(quote.fields[2].serialType == qd::WIDE_DECIMAL);
        fields.resize(8 * enc::MAX_COMPACT_LONG);
        unsigned char *p = fields.data();
        p = enc::putCompactLong(p, values.bidTimeSeconds);
        p = enc::putUtfChar(p, static_cast<std::uint32_t>(values.bidExchange));
        p = enc::putCompactLong(p, decimal::composeWide(values.bidPrice));
        p = enc::putCompactLong(p, decimal::composeWide(values.bidSize));
        p = enc::putCompactLong(p, values.askTimeSeconds);
        p = enc::putUtfChar(p, static_cast<std::uint32_t>(values.askExchange));
        p = enc::putCompactLong(p, decimal::composeWide(values.askPrice));
        p = enc::putCompactLong(p, decimal::composeWide(values.askSize));
        fields.resize(static_cast<std::size_t>(p - fields.data()));
        record.record = index;
        record.cipher = enc::pentaCipher(symbol.data(), symbol.size());
        REQUIRE(record.cipher != 0);
        record.fields = fields.data();
        record.fieldsSize = fields.size();
    }
};

// The values of a symbol and a sequence: distinct per both, exact in binary and in decimal.
QuoteValues valuesOf(int symbolIndex, int sequence) {
    QuoteValues values;
    values.bidTimeSeconds = 1700000000 + sequence;
    values.askTimeSeconds = 1700000000 + sequence + 1;
    values.bidPrice = 100.25 + symbolIndex * 10 + sequence;
    values.bidSize = 10 + sequence;
    values.askPrice = 100.5 + symbolIndex * 10 + sequence;
    values.askSize = 20 + sequence;
    return values;
}

void writeQuote(NetPart &part, const std::string &symbol, int symbolIndex, int sequence) {
    const QuoteSource source(symbol, valuesOf(symbolIndex, sequence));
    part.push(source.record);
}

// What the feed reports: the last Quote of each symbol, and how many arrived.
struct Collector {
    std::mutex mutex;
    std::map<std::string, dxfg_quote_t> last;
    std::map<std::string, int> counts;

    void onEvents(dxfg_event_type_list *events) {
        std::lock_guard<std::mutex> lock(mutex);

        for (std::int32_t i = 0; i < events->size; ++i) {
            const auto *quote = reinterpret_cast<const dxfg_quote_t *>(events->elements[i]);

            if (quote->market_event.event_type.clazz != DXFG_EVENT_QUOTE || quote->market_event.event_symbol == nullptr) {
                continue;
            }

            const std::string symbol = quote->market_event.event_symbol;
            last[symbol] = *quote;
            last[symbol].market_event.event_symbol = nullptr;
            counts[symbol]++;
        }
    }

    int countOf(const std::string &symbol) {
        std::lock_guard<std::mutex> lock(mutex);
        const auto found = counts.find(symbol);
        return found == counts.end() ? 0 : found->second;
    }

    // Whether the last Quote of the symbol is the one of the sequence written for it.
    bool hasValues(const std::string &symbol, int symbolIndex, int sequence) {
        std::lock_guard<std::mutex> lock(mutex);
        const auto found = last.find(symbol);

        if (found == last.end()) {
            return false;
        }

        const QuoteValues expected = valuesOf(symbolIndex, sequence);
        const dxfg_quote_t &quote = found->second;
        return quote.bid_time == expected.bidTimeSeconds * 1000 && quote.ask_time == expected.askTimeSeconds * 1000 &&
               quote.bid_exchange_code == expected.bidExchange && quote.ask_exchange_code == expected.askExchange &&
               quote.bid_price == expected.bidPrice && quote.bid_size == expected.bidSize &&
               quote.ask_price == expected.askPrice && quote.ask_size == expected.askSize;
    }
};

void collectEvents(graal_isolatethread_t *, dxfg_event_type_list *events, void *userData) {
    static_cast<Collector *>(userData)->onEvents(events);
}

// A dxFeed endpoint in the FEED role, connected to an address, with a subscription of Quotes to the symbols.
class Feed {
  public:
    Feed(const std::string &address, const std::vector<std::string> &symbols) {
        graal_isolatethread_t *thread = isolateThread();
        REQUIRE(thread != nullptr);
        dxfg_endpoint_builder_t *builder = nullptr;
        REQUIRE(dxfg_v4_DXEndpoint_newBuilder(thread, &builder) == 0);
        REQUIRE(builder != nullptr);
        REQUIRE(dxfg_v4_DXEndpoint_Builder_withRole(thread, builder, DXFG_ENDPOINT_ROLE_FEED) == 0);
        REQUIRE(dxfg_v4_DXEndpoint_Builder_build(thread, builder, &endpoint_) == 0);
        dxfg_v4_JavaObjectHandler_release(thread, handler(builder));
        REQUIRE(endpoint_ != nullptr);
        REQUIRE(dxfg_v4_DXEndpoint_getFeed(thread, endpoint_, &feed_) == 0);
        REQUIRE(feed_ != nullptr);
        REQUIRE(dxfg_v4_DXFeedEventListener_new(thread, &collectEvents, &collector, &listener_) == 0);
        REQUIRE(listener_ != nullptr);
        REQUIRE(dxfg_v4_DXFeed_createSubscription(thread, feed_, DXFG_EVENT_QUOTE, &subscription_) == 0);
        REQUIRE(subscription_ != nullptr);
        REQUIRE(dxfg_v4_DXFeedSubscription_addEventListener(thread, subscription_, listener_) == 0);

        for (const std::string &name : symbols) {
            dxfg_string_symbol_t symbol{{STRING}, name.c_str()};
            REQUIRE(dxfg_v4_DXFeedSubscription_addSymbol(thread, subscription_, &symbol.supper) == 0);
        }

        REQUIRE(dxfg_v4_DXEndpoint_connect(thread, endpoint_, address.c_str()) == 0);
    }

    Feed(const Feed &) = delete;
    Feed &operator=(const Feed &) = delete;

    ~Feed() {
        graal_isolatethread_t *thread = isolateThread();
        dxfg_v4_DXEndpoint_closeAndAwaitTermination(thread, endpoint_);
        dxfg_v4_JavaObjectHandler_release(thread, handler(subscription_));
        dxfg_v4_JavaObjectHandler_release(thread, handler(listener_));
        dxfg_v4_JavaObjectHandler_release(thread, handler(feed_));
        dxfg_v4_JavaObjectHandler_release(thread, handler(endpoint_));
    }

    Collector collector;

  private:
    dxfg_endpoint_t *endpoint_ = nullptr;
    dxfg_feed_t *feed_ = nullptr;
    dxfg_feed_event_listener_t *listener_ = nullptr;
    dxfg_subscription_t *subscription_ = nullptr;
};

// A loopback port that is free now.
std::int32_t freePort() {
    NetSocket probe;
    Error error;
    REQUIRE(probe.listen("127.0.0.1:0", error));
    const std::int32_t port = probe.port();
    probe.close();
    return port;
}

NetPartTiming testTiming() {
    NetPartTiming timing;
    timing.reconnectFirstMillis = 100;
    timing.reconnectMaxMillis = 500;
    return timing;
}

const char *const SYMBOLS[] = {"AAPL", "MSFT", "IBM", "GOOG", "TSLA"};

// What the part says of itself, for the message of a failure: its state, its counters and its last error.
std::string describe(const NetPart &part) {
    const NetPartCounters counters = part.counters();
    Error error;
    const bool failed = part.lastError(error);
    std::ostringstream out;
    out << "state " << static_cast<int>(part.state()) << ", sent " << counters.sent << ", dropped without a connection "
        << counters.droppedNoConnection << ", dropped by pressure " << counters.droppedPressure << ", filtered "
        << counters.filtered << ", reconnects " << counters.reconnects << ", last error "
        << (failed ? error.message : "none");
    return out.str();
}

// Writes the Quotes of all five symbols again and again until the feed has the symbols it subscribed to (the part
// takes a handshake and the feed a subscription before anything passes), then writes a last round of known values.
void publishUntilDelivered(NetPart &part, Feed &feed, const std::vector<int> &subscribed, int &sequence) {
    const bool delivered = waitUntil([&] {
        sequence++;

        for (int i = 0; i < 5; i++) {
            writeQuote(part, SYMBOLS[i], i, sequence % 40);
        }

        part.endBatch();
        bool all = true;

        for (const int index : subscribed) {
            all = all && feed.collector.countOf(SYMBOLS[index]) > 0;
        }

        return all;
    });

    if (!delivered) {
        FAIL("The feed got no Quotes of its symbols; the part: " << describe(part));
    }
}

} // namespace

TEST_CASE("a connecting part delivers the Quotes that the feed subscribed to and nothing else") {
    const std::int32_t port = freePort();
    // The feed listens; AAPL and IBM are the symbols it subscribes to.
    Feed feed(":" + std::to_string(port), {"AAPL", "IBM"});
    NetPart part;
    NetPartConfig config;
    const std::string address = "127.0.0.1:" + std::to_string(port);
    config.address = address.c_str();
    config.timing = testTiming();
    Error error;
    REQUIRE_MESSAGE(part.open(config, error), error.message);

    int sequence = 0;
    publishUntilDelivered(part, feed, {0, 2}, sequence);
    CHECK(part.state() == NetPartState::STREAMING);

    // A last round with values that nothing else has: they arrive, with the fields as written, for the symbols that the
    // feed subscribed to.
    constexpr int LAST = 41;

    for (int i = 0; i < 5; i++) {
        writeQuote(part, SYMBOLS[i], i, LAST);
    }

    part.endBatch();
    REQUIRE(waitUntil([&] { return feed.collector.hasValues("AAPL", 0, LAST) && feed.collector.hasValues("IBM", 2, LAST); }));

    // The symbols that the feed did not subscribe to never came, and the part counted them as filtered, not dropped.
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(feed.collector.countOf("MSFT") == 0);
    CHECK(feed.collector.countOf("GOOG") == 0);
    CHECK(feed.collector.countOf("TSLA") == 0);
    const NetPartCounters counters = part.counters();
    CHECK(counters.filtered >= 3);
    CHECK(counters.droppedPressure == 0);
    CHECK(counters.sent >= 2);
    CHECK(counters.reconnects == 0);
    part.close();
}

TEST_CASE("a listening part delivers the Quotes to a feed that connects to it") {
    NetPart part;
    NetPartConfig config;
    config.address = ":0";
    config.timing = testTiming();
    Error error;
    REQUIRE_MESSAGE(part.open(config, error), error.message);
    REQUIRE(part.port() > 0);

    Feed feed("127.0.0.1:" + std::to_string(part.port()), {"MSFT", "TSLA"});
    int sequence = 0;
    publishUntilDelivered(part, feed, {1, 4}, sequence);
    constexpr int LAST = 42;

    for (int i = 0; i < 5; i++) {
        writeQuote(part, SYMBOLS[i], i, LAST);
    }

    part.endBatch();
    REQUIRE(waitUntil([&] { return feed.collector.hasValues("MSFT", 1, LAST) && feed.collector.hasValues("TSLA", 4, LAST); }));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(feed.collector.countOf("AAPL") == 0);
    CHECK(feed.collector.countOf("IBM") == 0);
    CHECK(part.counters().filtered >= 3);
    part.close();
}
