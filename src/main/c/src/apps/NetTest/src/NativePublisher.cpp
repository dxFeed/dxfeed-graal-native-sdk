// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <NetTest/NativePublisher.hpp>

#include <cstring>
#include <memory>

namespace dxfg {
namespace nettest {

namespace {

// A field of a record of QD: its name and the identifier of its serial type (dxfg_v4_qtp_scheme_add_field()).
struct FieldSpec {
    const char *name;
    std::int32_t serialType;
};

constexpr std::int32_t VOID_TYPE = 0;
constexpr std::int32_t UTF_CHAR = 2;
constexpr std::int32_t COMPACT_INT = 8;
constexpr std::int32_t SHORT_STRING = 40;
constexpr std::int32_t TIME_SECONDS = 56;
constexpr std::int32_t SEQUENCE = 72;
constexpr std::int32_t DATE = 88;
constexpr std::int32_t LONG = 104;
constexpr std::int32_t WIDE_DECIMAL = 120;

// The records as QD builds them with dxscheme.nanoTime=true, which enables the fields Sequence and TimeNanoPart of
// every record: every int field in its order, with the VOID second half of each 64-bit one
// (dxfg_v4_qtp_scheme_add_field()).
constexpr FieldSpec QUOTE_FIELDS[] = {
    {"Sequence", SEQUENCE},         {"TimeNanoPart", COMPACT_INT},  {"BidTime", TIME_SECONDS},
    {"BidExchangeCode", UTF_CHAR},  {"BidPrice", WIDE_DECIMAL},     {"BidPrice$VoidTail", VOID_TYPE},
    {"BidSize", WIDE_DECIMAL},      {"BidSize$VoidTail", VOID_TYPE}, {"AskTime", TIME_SECONDS},
    {"AskExchangeCode", UTF_CHAR},  {"AskPrice", WIDE_DECIMAL},     {"AskPrice$VoidTail", VOID_TYPE},
    {"AskSize", WIDE_DECIMAL},      {"AskSize$VoidTail", VOID_TYPE},
};

// The VOID halves keep the names of QD's scheme, which follow the older names of the fields.
constexpr FieldSpec TRADE_FIELDS[] = {
    {"Time", TIME_SECONDS},             {"Sequence", SEQUENCE},          {"TimeNanoPart", COMPACT_INT},
    {"ExchangeCode", UTF_CHAR},         {"TradeId", LONG},               {"TradeId$VoidTail", VOID_TYPE},
    {"Price", WIDE_DECIMAL},            {"LastPrice$VoidTail", VOID_TYPE}, {"Size", WIDE_DECIMAL},
    {"LastSize$VoidTail", VOID_TYPE},   {"Tick", COMPACT_INT},           {"Change", WIDE_DECIMAL},
    {"LastChange$VoidTail", VOID_TYPE}, {"DayId", DATE},                 {"DayVolume", WIDE_DECIMAL},
    {"Volume$VoidTail", VOID_TYPE},     {"DayTurnover", WIDE_DECIMAL},   {"DayTurnover$VoidTail", VOID_TYPE},
    {"Flags", COMPACT_INT},
};

constexpr FieldSpec TIME_AND_SALE_FIELDS[] = {
    {"Time", TIME_SECONDS},          {"Sequence", SEQUENCE},          {"TimeNanoPart", COMPACT_INT},
    {"ExchangeCode", UTF_CHAR},      {"TradeId", LONG},               {"TradeId$VoidTail", VOID_TYPE},
    {"Price", WIDE_DECIMAL},         {"Price$VoidTail", VOID_TYPE},   {"Size", WIDE_DECIMAL},
    {"Size$VoidTail", VOID_TYPE},    {"BidPrice", WIDE_DECIMAL},      {"BidPrice$VoidTail", VOID_TYPE},
    {"AskPrice", WIDE_DECIMAL},      {"AskPrice$VoidTail", VOID_TYPE}, {"SaleConditions", SHORT_STRING},
    {"Flags", COMPACT_INT},
};

struct RecordSpec {
    const char *name;
    std::int32_t qdId;
    bool hasTime;
    const FieldSpec *fields;
    std::size_t fieldCount;
};

template <std::size_t N> constexpr std::size_t countOf(const FieldSpec (&)[N]) {
    return N;
}

RecordSpec recordOf(EventKind kind) {
    switch (kind) {
    case EventKind::QUOTE:
        return {"Quote", 0, false, QUOTE_FIELDS, countOf(QUOTE_FIELDS)};
    case EventKind::TIME_AND_SALE:
        return {"TimeAndSale", 68, true, TIME_AND_SALE_FIELDS, countOf(TIME_AND_SALE_FIELDS)};
    case EventKind::TRADE:
        break;
    }

    return {"Trade", 1, false, TRADE_FIELDS, countOf(TRADE_FIELDS)};
}

struct SchemeDeleter {
    void operator()(dxfg_v4_qtp_scheme_t *scheme) const {
        dxfg_v4_qtp_scheme_release(scheme);
    }
};

// The scheme of the one record of the event type with the nanosecond part; null with the error on a failure.
std::unique_ptr<dxfg_v4_qtp_scheme_t, SchemeDeleter> nanoScheme(const RecordSpec &spec, std::string &error) {
    dxfg_v4_qtp_scheme_t *raw = nullptr;

    if (dxfg_v4_qtp_scheme_new(&raw) != DXFG_EXECUTE_SUCCESSFULLY) {
        error = "cannot create the scheme of the native writer";

        return nullptr;
    }

    std::unique_ptr<dxfg_v4_qtp_scheme_t, SchemeDeleter> scheme(raw);
    char message[256] = {};
    std::int32_t record = -1;

    if (dxfg_v4_qtp_scheme_add_record(scheme.get(), spec.name, spec.qdId, spec.hasTime ? 1 : 0, message,
                                      sizeof(message), &record) != DXFG_EXECUTE_SUCCESSFULLY) {
        error = std::string("cannot add the record ") + spec.name + " to the scheme: " + message;

        return nullptr;
    }

    for (std::size_t index = 0; index < spec.fieldCount; ++index) {
        if (dxfg_v4_qtp_scheme_add_field(scheme.get(), record, spec.fields[index].name, spec.fields[index].serialType,
                                         message, sizeof(message)) != DXFG_EXECUTE_SUCCESSFULLY) {
            error = std::string("cannot add the field ") + spec.fields[index].name + " to the scheme: " + message;

            return nullptr;
        }
    }

    return scheme;
}

std::string partKindName(std::int32_t kind) {
    switch (kind) {
    case DXFG_V4_QTP_PART_TAPE:
        return "tape";
    case DXFG_V4_QTP_PART_CONNECT:
        return "connect";
    case DXFG_V4_QTP_PART_LISTEN:
        return "listen";
    default:
        return "unknown";
    }
}

std::string partStateName(std::int32_t state) {
    switch (state) {
    case DXFG_V4_QTP_PART_STATE_OPEN:
        return "open";
    case DXFG_V4_QTP_PART_STATE_NO_CONNECTION:
        return "no_connection";
    case DXFG_V4_QTP_PART_STATE_HANDSHAKE:
        return "handshake";
    case DXFG_V4_QTP_PART_STATE_STREAMING:
        return "streaming";
    case DXFG_V4_QTP_PART_STATE_PEER_REJECTS:
        return "peer_rejects";
    default:
        return "unknown";
    }
}

// The wire of QD keeps a char of the exchange code; the events keep it in 16 bits.
std::int32_t charOf(std::int16_t code) {
    return static_cast<std::int32_t>(static_cast<std::uint16_t>(code));
}

} // namespace

NativePublisher::~NativePublisher() {
    if (writer_ != nullptr) {
        close();
        dxfg_v4_qtp_writer_release(writer_);
    }
}

std::int32_t NativePublisher::field(const char *name) const {
    std::int32_t number = -1;

    if (dxfg_v4_qtp_writer_find_field(writer_, record_, name, &number) != DXFG_EXECUTE_SUCCESSFULLY) {
        return -1;
    }

    return number;
}

std::string NativePublisher::writerError() const {
    char message[512] = {};
    std::int32_t code = 0;

    dxfg_v4_qtp_writer_get_error(writer_, message, sizeof(message), &code);

    return message[0] != 0 ? std::string(message) : "the native writer failed with the code " + std::to_string(code);
}

bool NativePublisher::open(const std::string &address, EventKind kind, bool nanoTime, std::string &error) {
    std::int32_t available = 0;

    if (dxfg_v4_qtp_is_available(&available) != DXFG_EXECUTE_SUCCESSFULLY || available == 0) {
        error = "the native writer is not available in this build of the SDK";

        return false;
    }

    const auto spec = recordOf(kind);
    char message[512] = {};
    std::int32_t code = DXFG_EXECUTE_FAIL;

    if (nanoTime) {
        const auto scheme = nanoScheme(spec, error);

        if (scheme == nullptr) {
            return false;
        }

        code = dxfg_v4_qtp_writer_open_with_scheme(address.c_str(), scheme.get(), message, sizeof(message), &writer_);
    } else {
        code = dxfg_v4_qtp_writer_open(address.c_str(), message, sizeof(message), &writer_);
    }

    if (code != DXFG_EXECUTE_SUCCESSFULLY) {
        writer_ = nullptr;
        error = "cannot open the native writer on '" + address + "': " + message;

        return false;
    }

    kind_ = kind;

    if (dxfg_v4_qtp_writer_find_record(writer_, spec.name, &record_) != DXFG_EXECUTE_SUCCESSFULLY) {
        error = std::string("the native writer has no record ") + spec.name;

        return false;
    }

    if (kind == EventKind::QUOTE) {
        sequence_ = field("Sequence");
        nanoPart_ = field("TimeNanoPart");
        bidTime_ = field("BidTime");
        bidExchange_ = field("BidExchangeCode");
        bidPrice_ = field("BidPrice");
        bidSize_ = field("BidSize");
        askTime_ = field("AskTime");
        askExchange_ = field("AskExchangeCode");
        askPrice_ = field("AskPrice");
        askSize_ = field("AskSize");
    } else {
        time_ = field("Time");
        sequence_ = field("Sequence");
        nanoPart_ = field("TimeNanoPart");
        exchange_ = field("ExchangeCode");
        price_ = field("Price");
        size_ = field("Size");
    }

    return true;
}

bool NativePublisher::write(const dxfg_event_type_t *event) {
    // A field that the record does not have (-1) is skipped.
    const auto setInt = [this](std::int32_t number, std::int32_t value) {
        return number < 0 || dxfg_v4_qtp_writer_set_int(writer_, number, value) == DXFG_EXECUTE_SUCCESSFULLY;
    };
    const auto setDouble = [this](std::int32_t number, double value) {
        return number < 0 || dxfg_v4_qtp_writer_set_double(writer_, number, value) == DXFG_EXECUTE_SUCCESSFULLY;
    };
    // A record that did not begin is not ended: the error of the writer stays the one of the begin.
    bool begun = false;
    const auto begin = [this, &begun](const char *symbol, std::int32_t eventFlags) {
        const auto length = static_cast<std::int32_t>(std::strlen(symbol));

        begun = dxfg_v4_qtp_writer_begin_record(writer_, record_, symbol, length, eventFlags, 0) ==
                DXFG_EXECUTE_SUCCESSFULLY;

        return begun;
    };
    bool ok = false;

    switch (kind_) {
    case EventKind::TRADE: {
        const auto &trade = reinterpret_cast<const dxfg_trade_t *>(event)->trade_base;

        ok = begin(trade.market_event.event_symbol, 0) &&
             setInt(time_, static_cast<std::int32_t>(trade.time_sequence >> 32)) &&
             setInt(sequence_, static_cast<std::int32_t>(trade.time_sequence)) &&
             setInt(nanoPart_, trade.time_nano_part) && setInt(exchange_, charOf(trade.exchange_code)) &&
             setDouble(price_, trade.price) && setDouble(size_, trade.size);
        break;
    }
    case EventKind::TIME_AND_SALE: {
        const auto &sale = *reinterpret_cast<const dxfg_time_and_sale_t *>(event);

        ok = begin(sale.market_event.event_symbol, sale.event_flags) &&
             setInt(time_, static_cast<std::int32_t>(sale.index >> 32)) &&
             setInt(sequence_, static_cast<std::int32_t>(sale.index)) && setInt(nanoPart_, sale.time_nano_part) &&
             setInt(exchange_, charOf(sale.exchange_code)) && setDouble(price_, sale.price) &&
             setDouble(size_, sale.size);
        break;
    }
    case EventKind::QUOTE: {
        const auto &quote = *reinterpret_cast<const dxfg_quote_t *>(event);

        // The wire keeps the bid and ask times in seconds, as QD does.
        ok = begin(quote.market_event.event_symbol, 0) && setInt(sequence_, quote.time_millis_sequence) &&
             setInt(nanoPart_, quote.time_nano_part) &&
             setInt(bidTime_, static_cast<std::int32_t>(quote.bid_time / 1000)) &&
             setInt(bidExchange_, charOf(quote.bid_exchange_code)) && setDouble(bidPrice_, quote.bid_price) &&
             setDouble(bidSize_, quote.bid_size) &&
             setInt(askTime_, static_cast<std::int32_t>(quote.ask_time / 1000)) &&
             setInt(askExchange_, charOf(quote.ask_exchange_code)) && setDouble(askPrice_, quote.ask_price) &&
             setDouble(askSize_, quote.ask_size);
        break;
    }
    }

    return begun && dxfg_v4_qtp_writer_end_record(writer_) == DXFG_EXECUTE_SUCCESSFULLY && ok;
}

bool NativePublisher::publish(const EventBatch &batch, std::string &error) {
    for (std::size_t index = 0; index < batch.size(); ++index) {
        if (!write(batch.event(index))) {
            error = writerError();

            return false;
        }
    }

    if (dxfg_v4_qtp_writer_end_batch(writer_) != DXFG_EXECUTE_SUCCESSFULLY) {
        error = writerError();

        return false;
    }

    return true;
}

std::string NativePublisher::close() {
    if (writer_ == nullptr) {
        return {};
    }

    if (ports_.empty()) {
        for (const auto &part : parts()) {
            ports_.push_back(part.port);
        }
    }

    return dxfg_v4_qtp_writer_close(writer_) != DXFG_EXECUTE_FAIL ? std::string() : writerError();
}

std::int64_t NativePublisher::connections() const {
    std::int64_t streaming = 0;

    for (const auto &part : parts()) {
        streaming += part.state == "streaming" ? 1 : 0;
    }

    return streaming;
}

std::vector<PartSummary> NativePublisher::parts() const {
    std::vector<PartSummary> summaries;
    std::int32_t count = 0;

    if (writer_ == nullptr || dxfg_v4_qtp_writer_get_part_count(writer_, &count) != DXFG_EXECUTE_SUCCESSFULLY) {
        return summaries;
    }

    for (std::int32_t part = 0; part < count; ++part) {
        dxfg_v4_qtp_part_status_t status{};

        if (dxfg_v4_qtp_writer_get_part_status(writer_, part, &status) != DXFG_EXECUTE_SUCCESSFULLY) {
            continue;
        }

        PartSummary summary;
        char message[512] = {};

        summary.kind = partKindName(status.kind);
        summary.state = partStateName(status.state);
        summary.port = status.port != 0 || static_cast<std::size_t>(part) >= ports_.size()
                           ? status.port
                           : ports_[static_cast<std::size_t>(part)];
        summary.sent = status.sent;
        summary.conflated = status.conflated;
        summary.droppedNoConnection = status.dropped_no_connection;
        summary.droppedPressure = status.dropped_pressure;
        summary.filtered = status.filtered;
        summary.reconnects = status.reconnects;
        summary.conflationTableSize = status.conflation_table_size;

        if (dxfg_v4_qtp_writer_get_part_error(writer_, part, message, sizeof(message)) == DXFG_EXECUTE_SUCCESSFULLY) {
            summary.error = message;
        }

        summaries.push_back(std::move(summary));
    }

    return summaries;
}

} // namespace nettest
} // namespace dxfg
