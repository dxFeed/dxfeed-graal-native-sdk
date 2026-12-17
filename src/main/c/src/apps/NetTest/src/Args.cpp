// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include <NetTest/Args.hpp>

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string_view>

namespace dxfg {
namespace nettest {

namespace {

// The largest symbol set, batch and number of instances that the tool accepts. A batch shares one time, so it holds at
// most 2^22 events: the 22-bit sequence (EventPool::SEQUENCE_MASK) must not wrap inside one batch.
constexpr std::int64_t MAX_SYMBOLS = 100'000'000;
constexpr std::int64_t MAX_BATCH = 1 << 22;
constexpr std::int64_t MAX_INSTANCES = 1'000;

bool isDigits(const std::string &text) {
    if (text.empty()) {
        return false;
    }

    for (const char symbol : text) {
        if (symbol < '0' || symbol > '9') {
            return false;
        }
    }

    return true;
}

// Parses a positive decimal integer of at most `limit`; nullopt otherwise.
std::optional<std::int64_t> parsePositive(const std::string &text, std::int64_t limit) {
    if (!isDigits(text) || text.size() > 18) {
        return std::nullopt;
    }

    const auto value = std::strtoll(text.c_str(), nullptr, 10);

    if (value < 1 || value > limit) {
        return std::nullopt;
    }

    return value;
}

// The options of the specification by their names. The long names of the short options are aliases; a name that
// starts with `--` also takes its value as `--name=value`.
enum class Option {
    SYMBOLS,
    INSTANCES,
    RATE,
    STAT,
    NAME,
    COLLECTOR,
    EVENT,
    BATCH,
    REUSE,
    ROLE,
    DURATION,
    WARMUP,
    SUMMARY,
    METRICS_PORT,
    LEGACY,
    NATIVE,
    DELIVERY,
    HELP,
    WILDCARD,
};

struct OptionSpec {
    const char *name;
    Option option;
    // Takes a value (the next argument, or the text after `=`).
    bool hasValue;
    // An option of the mode p only: rejected on `c`.
    bool producerOnly;
    // An option of the mode c only: rejected on `p`.
    bool consumerOnly = false;
};

constexpr OptionSpec OPTIONS[] = {
    {"-S", Option::SYMBOLS, true, false},         {"-C", Option::INSTANCES, true, false},
    {"-r", Option::RATE, true, true},             {"--rate-limit", Option::RATE, true, true},
    {"-s", Option::STAT, true, false},            {"--stat", Option::STAT, true, false},
    {"-n", Option::NAME, true, false},            {"--name", Option::NAME, true, false},
    {"-c", Option::COLLECTOR, true, false},       {"--collector", Option::COLLECTOR, true, false},
    {"--event", Option::EVENT, true, false},      {"--batch", Option::BATCH, true, true},
    {"--reuse", Option::REUSE, false, true},      {"--role", Option::ROLE, true, false},
    {"--duration", Option::DURATION, true, false}, {"--legacy", Option::LEGACY, false, true},
    {"--warmup", Option::WARMUP, true, false},     {"--summary", Option::SUMMARY, true, false},
    {"--metrics-port", Option::METRICS_PORT, true, false},
    {"--native", Option::NATIVE, false, true},
    {"--delivery", Option::DELIVERY, true, false, true},
    {"--help", Option::HELP, false, false},       {"-h", Option::HELP, false, false},
    {"-help", Option::HELP, false, false},        {"-w", Option::WILDCARD, false, false},
    {"--wildcard", Option::WILDCARD, false, false},
};

// --help and its short forms -h and -help.
bool isHelpFlag(const std::string &argument) {
    return argument == "--help" || argument == "-h" || argument == "-help";
}

const OptionSpec *findOption(const std::string &name) {
    for (const auto &spec : OPTIONS) {
        if (name == spec.name) {
            return &spec;
        }
    }

    return nullptr;
}

// Whether --help (-h, -help) comes anywhere after the tool name outside the value of an option: then the usage is
// printed whatever the other arguments are, as the specification says. A value is skipped as the parsing skips it.
bool asksForHelp(const std::vector<std::string> &args) {
    for (std::size_t index = 1; index < args.size(); ++index) {
        if (isHelpFlag(args[index])) {
            return true;
        }

        if (const auto *spec = findOption(args[index]); spec != nullptr && spec->hasValue) {
            ++index;
        }
    }

    return false;
}

// The state of one parsing: the error is set by the first failure.
struct Parser {
    Options options{};
    std::string error{};
    bool addressSeen = false;
    bool symbolsSeen = false;

    bool fail(std::string message) {
        if (error.empty()) {
            error = std::move(message);
        }

        return false;
    }

    bool producer() const {
        return options.mode == Mode::PRODUCER;
    }

    bool parseSymbols(const std::string &flag, const std::string &value) {
        const auto at = value.find('@');
        const auto head = value.substr(0, at);

        if (head.find('{') != std::string::npos) {
            return fail("unsupported QD flag: the symbol length '{len,max}' in '" + flag + " " + value + "'");
        }

        if (head.find('/') != std::string::npos) {
            return fail("unsupported QD flag: the symbol split '/r' or '/s' in '" + flag + " " + value + "'");
        }

        const auto total = parsePositive(head, MAX_SYMBOLS);

        if (!total) {
            return fail(flag + " needs <total> or <total>@<file>, where <total> is a number from 1 to " +
                        std::to_string(MAX_SYMBOLS) + ": '" + value + "'");
        }

        options.totalSymbols = *total;
        options.symbolsFile.clear();

        if (at != std::string::npos) {
            options.symbolsFile = value.substr(at + 1);

            if (options.symbolsFile.empty()) {
                return fail(flag + " has no file name after '@': '" + value + "'");
            }
        }

        symbolsSeen = true;

        return true;
    }

    bool parseRateOption(const std::string &flag, const std::string &value) {
        if (value.find(';') != std::string::npos) {
            return fail("unsupported QD flag: the rate limiter bucket ';<time>' in '" + flag + " " + value + "'");
        }

        if (value.size() < 3 || value.compare(0, 2, "*/") != 0) {
            return fail(flag + " needs */<rate> (for example */500k): '" + value + "'");
        }

        const auto rate = parseRate(value.substr(2));

        if (!rate) {
            return fail(flag + " has a bad rate (a positive number with an optional k, M or G): '" + value + "'");
        }

        options.recordsPerSecond = *rate;

        return true;
    }

    bool parseIntegerOption(const std::string &flag, const std::string &value, std::int64_t limit,
                            std::int64_t &out) {
        const auto parsed = parsePositive(value, limit);

        if (!parsed) {
            return fail(flag + " needs a number from 1 to " + std::to_string(limit) + ": '" + value + "'");
        }

        out = *parsed;

        return true;
    }

    bool parseDurationOption(const std::string &flag, const std::string &value, std::int64_t &out) {
        const auto parsed = parseDuration(value);

        if (!parsed) {
            return fail(flag + " needs a positive time with ms, s or m (for example 10s): '" + value + "'");
        }

        out = *parsed;

        return true;
    }

    // [<host>:]<port>, the port from 0 to 65535; the host is the text before the last : and must not be empty.
    bool parseMetricsPort(const std::string &flag, const std::string &value) {
        const auto colon = value.rfind(':');
        const auto host = colon == std::string::npos ? std::string("127.0.0.1") : value.substr(0, colon);
        const auto port = colon == std::string::npos ? value : value.substr(colon + 1);

        if (host.empty() || !isDigits(port) || port.size() > 5 || std::strtol(port.c_str(), nullptr, 10) > 65535) {
            return fail(flag + " needs [<host>:]<port>, where <port> is a number from 0 to 65535: '" + value + "'");
        }

        options.metricsHost = host;
        options.metricsPort = static_cast<std::int32_t>(std::strtol(port.c_str(), nullptr, 10));

        return true;
    }

    bool parseCollector(const std::string &flag, const std::string &value) {
        if (value == "stream") {
            options.collector = Collector::STREAM;
        } else if (value == "ticker") {
            options.collector = Collector::TICKER;
        } else if (value == "history") {
            return fail(flag + " history is reserved");
        } else {
            return fail(flag + " is stream or ticker: '" + value + "'");
        }

        return true;
    }

    bool parseRole(const std::string &flag, const std::string &value) {
        const auto first = producer() ? DXFG_ENDPOINT_ROLE_PUBLISHER : DXFG_ENDPOINT_ROLE_FEED;
        const auto second = producer() ? DXFG_ENDPOINT_ROLE_STREAM_PUBLISHER : DXFG_ENDPOINT_ROLE_STREAM_FEED;

        if (value == roleName(first)) {
            options.role = first;
        } else if (value == roleName(second)) {
            options.role = second;
        } else {
            return fail(flag + " is " + roleName(first) + " or " + roleName(second) + ": '" + value + "'");
        }

        return true;
    }

    bool parseProperty(const std::string &argument) {
        const auto equals = argument.find('=');

        if (equals == std::string::npos || equals < 3) {
            return fail("-D needs <key>=<value>: '" + argument + "'");
        }

        options.properties.emplace_back(argument.substr(2, equals - 2), argument.substr(equals + 1));

        return true;
    }

    // The isolate checks the -XX: options and the values of -Xmx, -Xms, -Xmn and -Xss (a wrong one fails its creation),
    // but ignores the other -X arguments, so that a typo there would go unnoticed: they are rejected here.
    bool parseIsolateArgument(const std::string &argument) {
        const bool hasValue = argument.size() > 4;
        const bool size = hasValue && (argument.compare(0, 4, "-Xmx") == 0 || argument.compare(0, 4, "-Xms") == 0 ||
                                       argument.compare(0, 4, "-Xmn") == 0 || argument.compare(0, 4, "-Xss") == 0);
        const bool runtimeOption = hasValue && argument.compare(0, 4, "-XX:") == 0;

        if (!size && !runtimeOption) {
            return fail(argument + " is not an option of the isolate, which takes -Xmx<size>, -Xms<size>, -Xmn<size>, " +
                        "-Xss<size> and -XX:<option>");
        }

        options.isolateArguments.push_back(argument);

        return true;
    }

    // Applies one option with its value (empty for a switch).
    bool apply(const OptionSpec &spec, const std::string &flag, const std::string &value) {
        switch (spec.option) {
        case Option::SYMBOLS:
            return parseSymbols(flag, value);
        case Option::INSTANCES: {
            std::int64_t instances = 0;

            if (!parseIntegerOption(flag, value, MAX_INSTANCES, instances)) {
                return false;
            }

            options.instances = static_cast<std::int32_t>(instances);

            return true;
        }
        case Option::RATE:
            return parseRateOption(flag, value);
        case Option::STAT:
            return parseDurationOption(flag, value, options.periodMillis);
        case Option::NAME:
            if (value.empty()) {
                return fail(flag + " needs a non-empty name");
            }

            options.name = value;

            return true;
        case Option::COLLECTOR:
            return parseCollector(flag, value);
        case Option::EVENT:
            if (value == "Trade") {
                options.event = EventKind::TRADE;
            } else if (value == "TimeAndSale") {
                options.event = EventKind::TIME_AND_SALE;
            } else if (value == "Quote") {
                options.event = EventKind::QUOTE;
            } else {
                return fail(flag + " is Trade, TimeAndSale or Quote: '" + value + "'");
            }

            return true;
        case Option::BATCH: {
            std::int64_t batch = 0;

            if (!parseIntegerOption(flag, value, MAX_BATCH, batch)) {
                return false;
            }

            options.batch = static_cast<std::int32_t>(batch);

            return true;
        }
        case Option::REUSE:
            options.reuse = true;

            return true;
        case Option::ROLE:
            return parseRole(flag, value);
        case Option::DURATION: {
            std::int64_t duration = 0;

            if (!parseDurationOption(flag, value, duration)) {
                return false;
            }

            options.durationMillis = duration;

            return true;
        }
        case Option::WARMUP: {
            std::int64_t warmup = 0;

            if (!parseDurationOption(flag, value, warmup)) {
                return false;
            }

            options.warmupMillis = warmup;

            return true;
        }
        case Option::SUMMARY:
            if (value.empty() || !isWritableDirectoryOf(value)) {
                return fail(flag + " cannot write to the directory of '" + value + "'");
            }

            options.summaryFile = value;

            return true;
        case Option::METRICS_PORT:
            return parseMetricsPort(flag, value);
        case Option::LEGACY:
            options.legacy = true;

            return true;
        case Option::NATIVE:
            options.native = true;

            return true;
        case Option::DELIVERY:
            if (value == "listener") {
                options.delivery = Delivery::LISTENER;
            } else if (value == "poll") {
                options.delivery = Delivery::POLL;
            } else {
                return fail(flag + " is listener or poll: '" + value + "'");
            }

            return true;
        case Option::HELP:
            options.help = true;

            return true;
        case Option::WILDCARD:
            return fail("unsupported QD flag: " + flag + " (the wildcard subscription)");
        }

        return fail("unknown flag " + flag);
    }

    // The rules between the options, after all of them are read (a repeated option takes its last value).
    bool validate() {
        if (!addressSeen || options.address.empty()) {
            return fail("the address is missing");
        }

        if (!symbolsSeen) {
            return fail("-S is missing");
        }

        if (options.instances > 1 &&
            (options.native ? hasListeningPart(options.address) : isServerAddress(options.address))) {
            return fail("-C " + std::to_string(options.instances) + " cannot be used with the server address '" +
                        options.address + "': every instance would bind the same port");
        }

        // The native writer has no endpoint: no role and no publishing function of one.
        if (options.native && options.legacy) {
            return fail("--legacy cannot be used with --native: the native writer has no endpoint");
        }

        if (options.native && options.role.has_value()) {
            return fail("--role cannot be used with --native: the native writer has no endpoint");
        }

        const auto event = eventName(options.event);

        if (options.collector == Collector::TICKER && !isLasting(options.event)) {
            return fail("-c ticker needs --event Trade or Quote: " + event + " has no ticker contract");
        }

        // Without --role, -c selects a role that receives its contract; without -c, either role of the mode is valid.
        if (!options.collector.has_value() || !options.role.has_value()) {
            return true;
        }

        const auto role = *options.role;

        if (options.collector == Collector::TICKER) {
            // The ticker contract needs the roles that write and read it.
            if (role == DXFG_ENDPOINT_ROLE_STREAM_PUBLISHER || role == DXFG_ENDPOINT_ROLE_STREAM_FEED) {
                return fail("--role " + roleName(role) + " conflicts with -c ticker for " + event);
            }
        } else if (role == DXFG_ENDPOINT_ROLE_FEED && isLasting(options.event)) {
            // FEED receives Trade and Quote through the ticker contract, not the stream contract of -c stream.
            return fail("--role " + roleName(role) + " conflicts with -c stream for " + event);
        }

        return true;
    }

    bool run(const std::vector<std::string> &args) {
        if (args.size() < 2) {
            return fail("no mode");
        }

        if (asksForHelp(args)) {
            options.help = true;

            return true;
        }

        if (args[1] == "p") {
            options.mode = Mode::PRODUCER;
        } else if (args[1] == "c") {
            options.mode = Mode::CONSUMER;
        } else {
            return fail("unknown mode '" + args[1] + "'; the mode is p or c");
        }

        options.arguments.assign(args.begin() + 1, args.end());

        for (std::size_t index = 2; index < args.size(); ++index) {
            const auto &argument = args[index];

            if (argument.compare(0, 2, "-D") == 0) {
                if (!parseProperty(argument)) {
                    return false;
                }

                continue;
            }

            if (argument.compare(0, 2, "-X") == 0) {
                if (!parseIsolateArgument(argument)) {
                    return false;
                }

                continue;
            }

            if (argument.size() < 2 || argument[0] != '-') {
                if (addressSeen) {
                    return fail("unexpected argument '" + argument + "' after the address '" + options.address + "'");
                }

                options.address = argument;
                addressSeen = true;

                continue;
            }

            // A long option may carry its value after `=`.
            auto flag = argument;
            std::optional<std::string> inlineValue{};

            if (argument.compare(0, 2, "--") == 0) {
                if (const auto equals = argument.find('='); equals != std::string::npos) {
                    flag = argument.substr(0, equals);
                    inlineValue = argument.substr(equals + 1);
                }
            }

            const auto *spec = findOption(flag);

            if (spec == nullptr) {
                return fail("unknown flag " + flag);
            }

            if (spec->producerOnly && !producer()) {
                return fail(flag + " is an option of the mode p");
            }

            if (spec->consumerOnly && producer()) {
                return fail(flag + " is an option of the mode c");
            }

            std::string value{};

            if (spec->hasValue) {
                if (inlineValue.has_value()) {
                    value = *inlineValue;
                } else if (index + 1 < args.size()) {
                    value = args[++index];
                } else {
                    return fail("missing value of " + flag);
                }
            } else if (inlineValue.has_value()) {
                return fail(flag + " takes no value: '" + argument + "'");
            }

            if (!apply(*spec, flag, value)) {
                return false;
            }
        }

        return validate();
    }
};

} // namespace

std::optional<std::int64_t> parseDuration(const std::string &text) {
    std::int64_t multiplier = 0;
    std::size_t suffixLength = 0;

    if (text.size() > 2 && text.compare(text.size() - 2, 2, "ms") == 0) {
        multiplier = 1;
        suffixLength = 2;
    } else if (text.size() > 1 && text.back() == 's') {
        multiplier = 1'000;
        suffixLength = 1;
    } else if (text.size() > 1 && text.back() == 'm') {
        multiplier = 60'000;
        suffixLength = 1;
    } else {
        return std::nullopt;
    }

    const auto number = text.substr(0, text.size() - suffixLength);

    if (!isDigits(number) || number.size() > 15) {
        return std::nullopt;
    }

    const auto value = std::strtoll(number.c_str(), nullptr, 10);

    if (value < 1 || value > std::numeric_limits<std::int64_t>::max() / multiplier) {
        return std::nullopt;
    }

    return value * multiplier;
}

std::optional<std::int64_t> parseRate(const std::string &text) {
    if (text.empty()) {
        return std::nullopt;
    }

    double multiplier = 1;
    auto number = text;

    switch (text.back()) {
    case 'k':
        multiplier = 1e3;
        number.pop_back();
        break;
    case 'M':
        multiplier = 1e6;
        number.pop_back();
        break;
    case 'G':
        multiplier = 1e9;
        number.pop_back();
        break;
    default:
        break;
    }

    // Digits with at most one dot: no sign, no exponent, no spaces.
    if (number.empty() || number.front() == '.' || number.back() == '.') {
        return std::nullopt;
    }

    std::size_t dots = 0;

    for (const char symbol : number) {
        if (symbol == '.') {
            ++dots;
        } else if (symbol < '0' || symbol > '9') {
            return std::nullopt;
        }
    }

    if (dots > 1) {
        return std::nullopt;
    }

    const auto rate = std::strtod(number.c_str(), nullptr) * multiplier;

    if (!(rate >= 1.0) || rate > 1e12) {
        return std::nullopt;
    }

    return static_cast<std::int64_t>(std::llround(rate));
}

bool isWritableDirectoryOf(const std::string &file) {
    namespace fs = std::filesystem;

    std::error_code error;
    const fs::path path = fs::u8path(file);
    const auto directory = path.has_parent_path() ? path.parent_path() : fs::path(".");

    if (!fs::is_directory(directory, error) || fs::is_directory(path, error)) {
        return false;
    }

    // A probe file next to the summary: the only check of the permissions that works alike everywhere.
    const auto probe = fs::path(path).concat(".probe");
    const bool existed = fs::exists(probe, error);
    bool writable = false;

    {
        std::ofstream stream(probe, std::ios::binary | std::ios::app);

        writable = stream.good();
    }

    if (writable && !existed) {
        fs::remove(probe, error);
    }

    return writable;
}

bool isServerAddress(const std::string &address) {
    return !address.empty() && address.front() == ':';
}

bool hasListeningPart(const std::string &address) {
    if (isServerAddress(address)) {
        return true;
    }

    for (auto open = address.find('('); open != std::string::npos; open = address.find('(', open + 1)) {
        if (open + 1 < address.size() && address[open + 1] == ':') {
            return true;
        }
    }

    return false;
}

dxfg_v4_endpoint_role_t endpointRole(const Options &options) {
    if (options.role.has_value()) {
        return *options.role;
    }

    if (options.mode == Mode::PRODUCER) {
        return options.collector == Collector::STREAM ? DXFG_ENDPOINT_ROLE_STREAM_PUBLISHER
                                                      : DXFG_ENDPOINT_ROLE_PUBLISHER;
    }

    return options.collector == Collector::TICKER ? DXFG_ENDPOINT_ROLE_FEED : DXFG_ENDPOINT_ROLE_STREAM_FEED;
}

std::string roleName(dxfg_v4_endpoint_role_t role) {
    switch (role) {
    case DXFG_ENDPOINT_ROLE_FEED:
        return "FEED";
    case DXFG_ENDPOINT_ROLE_ON_DEMAND_FEED:
        return "ON_DEMAND_FEED";
    case DXFG_ENDPOINT_ROLE_STREAM_FEED:
        return "STREAM_FEED";
    case DXFG_ENDPOINT_ROLE_PUBLISHER:
        return "PUBLISHER";
    case DXFG_ENDPOINT_ROLE_STREAM_PUBLISHER:
        return "STREAM_PUBLISHER";
    case DXFG_ENDPOINT_ROLE_LOCAL_HUB:
        return "LOCAL_HUB";
    }

    return "UNKNOWN";
}

std::string collectorName(Collector collector) {
    return collector == Collector::STREAM ? "stream" : "ticker";
}

std::string eventName(EventKind event) {
    switch (event) {
    case EventKind::TRADE:
        return "Trade";
    case EventKind::TIME_AND_SALE:
        return "TimeAndSale";
    case EventKind::QUOTE:
        return "Quote";
    }

    return "Trade";
}

bool isLasting(EventKind event) {
    return event == EventKind::TRADE || event == EventKind::QUOTE;
}

std::string deliveryName(Delivery delivery) {
    return delivery == Delivery::POLL ? "poll" : "listener";
}

bool isConflated(const Options &options) {
    return options.mode == Mode::CONSUMER && endpointRole(options) == DXFG_ENDPOINT_ROLE_FEED &&
           isLasting(options.event);
}

ParseResult parseArguments(const std::vector<std::string> &args) {
    Parser parser;
    ParseResult result;

    result.ok = parser.run(args);
    result.error = parser.error;

    if (result.ok) {
        result.options = std::move(parser.options);
    }

    return result;
}

std::string usageText() {
    return std::string("Usage: NetTest p|c <address> -S <symbols> [options]\n"
                       "\n"
                       "  p                    publish generated events\n"
                       "  c                    receive them and report the end-to-end lag\n"
                       "  <address>            host:port to connect to, :port to listen on\n"
                       "  -S <total>           the symbols: the <total> generated symbols of QD NetTest\n"
                       "  -S <total>@<file>    the first <total> symbols of the IPF file, in file order\n"
                       "  -C <n>               the number of instances, default 1 (not above 1 with a :port address);\n"
                       "                       on c the instances share the symbols\n"
                       "  -r, --rate-limit */<rate>\n"
                       "                       p: the total rate in records per second, with k, M or G (*/1M)\n"
                       "  -s, --stat <period>  the statistics period, default 10s (ms, s or m)\n"
                       "  -n, --name <name>    the name in the statistics lines, default NetTest\n"
                       "  -c, --collector <contract>\n"
                       "                       stream or ticker: the contract that the consumer receives and the\n"
                       "                       default roles (none: PUBLISHER and STREAM_FEED)\n"
                       "  --event <type>       Trade (default), TimeAndSale or Quote\n"
                       "  --role <role>        PUBLISHER or STREAM_PUBLISHER on p, FEED or STREAM_FEED on c\n"
                       "  --batch <n>          p: the events per publishing call, default 100\n"
                       "  --reuse              p: republish the pre-built events in place instead of copying them\n"
                       "  --legacy             p: publish through the deprecated dxfg_DXPublisher_publishEvents\n"
                       "  --native             p: publish through the QTP writer of the SDK (dxfg_v4_qtp_writer),\n"
                       "                       without an endpoint; the address may have several parts:\n"
                       "                       (127.0.0.1:7001)(:7002)(tape:out.qds)\n"
                       "  --delivery <how>     c: listener (default) or poll: take the events from a listener or poll\n"
                       "                       them from an event queue of the subscription\n"
                       "  --duration <time>    end the run after the time (ms, s or m); Ctrl+C ends it at once\n"
                       "  --warmup <time>      leave the first <time> out of the e2e lag of the summary; on c it starts\n"
                       "                       at the first record, on p at the first batch\n"
                       "  --summary <file>     write the JSON summary of the run (nettest-summary/1) at the end\n"
                       "  --metrics-port [<host>:]<port>\n"
                       "                       serve /metrics in the Prometheus text format; the host defaults to\n"
                       "                       127.0.0.1, port 0 takes a free port\n"
                       "  -D<key>=<value>      set a system property before the first endpoint is created\n"
                       "                       (dxscheme.nanoTime also goes to the builder of every endpoint, default "
                       "true)\n"
                       "  -Xmx<size>, -Xms<size>, -Xmn<size>\n"
                       "                       the maximum, initial and young generation heap sizes of the isolate "
                       "(512m, 1g)\n"
                       "  -Xss<size>           the stack size of the threads that the isolate starts (1m)\n"
                       "  -XX:<option>         an option of the isolate (for example -XX:+PrintGC -XX:+PrintGCSummary)\n"
                       "  --help, -h, -help   print this text and exit\n"
                       "\n"
                       "A long option also takes its value as --option=value.\n"
                       "\n"
                       "spec_version ") +
           SPEC_VERSION + "\n";
}

bool applySystemProperties(graal_isolatethread_t *thread, const Options &options, std::string &error) {
    for (const auto &[key, value] : options.properties) {
        if (dxfg_v4_system_set_property(thread, key.c_str(), value.c_str()) != DXFG_EXECUTE_SUCCESSFULLY) {
            error = "cannot set the system property '" + key + "'";

            return false;
        }
    }

    return true;
}

std::string endpointNanoTime(const Options &options) {
    std::string value = "true";

    for (const auto &[key, given] : options.properties) {
        if (key == NANO_TIME_PROPERTY) {
            value = given;
        }
    }

    return value;
}

bool isNanoTimeOn(const Options &options) {
    const auto value = endpointNanoTime(options);

    if (value.size() != 4) {
        return false;
    }

    for (std::size_t index = 0; index < 4; ++index) {
        if (std::tolower(static_cast<unsigned char>(value[index])) != "true"[index]) {
            return false;
        }
    }

    return true;
}

std::vector<std::pair<std::string, std::string>> builderProperties(const Options &options) {
    std::vector<std::pair<std::string, std::string>> properties;
    const auto role = endpointRole(options);

    if (role != DXFG_ENDPOINT_ROLE_STREAM_PUBLISHER && role != DXFG_ENDPOINT_ROLE_STREAM_FEED) {
        return properties;
    }

    for (const auto &property : options.properties) {
        if (property.first != NANO_TIME_PROPERTY) {
            properties.push_back(property);
        }
    }

    return properties;
}

bool hasTapeAddress(const std::string &address) {
    static constexpr std::string_view TAPE = "tape:";

    if (address.compare(0, TAPE.size(), TAPE) == 0) {
        return true;
    }

    for (auto open = address.find('('); open != std::string::npos; open = address.find('(', open + 1)) {
        if (address.compare(open + 1, TAPE.size(), TAPE) == 0) {
            return true;
        }
    }

    return false;
}

std::string tapeWarning(const Options &options) {
    // The tape of the native writer keeps every record: a call waits for its file thread.
    if (options.mode != Mode::PRODUCER || options.native || endpointRole(options) != DXFG_ENDPOINT_ROLE_PUBLISHER ||
        !hasTapeAddress(options.address)) {
        return {};
    }

    return "the tape of the role PUBLISHER drops the oldest records when it falls behind the publisher; "
           "--role STREAM_PUBLISHER (or -c stream) slows the publisher down instead";
}

} // namespace nettest
} // namespace dxfg
