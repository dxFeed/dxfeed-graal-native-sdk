// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// TapeBench: the rate of the tape writer of the SDK (dxfg_v4_qtp_) on option records written a record at a time
// (--api record) or a batch at a time (--api batch, dxfg_v4_qtp_writer_write_batch()), with the file write. It reports
// the records per second, the CPU time per record of the calling thread and of the process (with the file thread of the
// writer), and the stalls of the calling thread (--help lists the options). --address writes to any address of the
// writer instead, network parts included.

#include <TapeBench/OptionsGenerator.hpp>
#include <dxfg_v4_qtp_writer.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    include <windows.h>
#else
#    include <pthread.h>
#    include <sched.h>
#    include <time.h>
#endif

using namespace dxfg::tape_bench;

namespace {

struct Options {
    int64_t records = 20000000;
    int32_t symbols = 1200000;
    uint64_t seed = 1;
    int32_t batch = 1000;
    int32_t tickMillis = 1;
    int32_t perTick = 1000;
    std::string time = "message";
    std::string api = "record";
    int64_t pool = 1000000;
    std::string file = "TapeBench.qds";
    // The whole address of the writer instead of the tape of --file (--address); empty without it.
    std::string address{};
    int32_t waitSeconds = 30;
    // The records per second at most, 0 for as fast as the calls go (--rate).
    int64_t rate = 0;
    std::string counts{};
    int32_t cpu = -1;
    std::string decimals = "raw";
};

void usage() {
    std::printf(
        "Usage: TapeBench [options]\n"
        "  --records <n>    records to write (default 20000000)\n"
        "  --symbols <n>    option symbols (default 1200000)\n"
        "  --seed <n>       seed of the generator (default 1)\n"
        "  --batch <n>      records per batch, dxfg_v4_qtp_writer_end_batch() after each (default 1000)\n"
        "  --api <api>      record: the calls of each record; batch: dxfg_v4_qtp_writer_write_batch() for each batch\n"
        "                   (default record)\n"
        "  --tick-ms <n>    milliseconds of event time per tick (default 1)\n"
        "  --per-tick <n>   records per tick (default 1000)\n"
        "  --time <mode>    message, field or none (default message)\n"
        "  --pool <n>       records generated before the run and written in a cycle (default 1000000)\n"
        "  --file <path>    the tape, with the options of the address in brackets after it, e.g.\n"
        "                   TapeBench.txt[format=text] (default TapeBench.qds)\n"
        "  --address <a>    the whole address of the writer instead of --file, as it is, e.g.\n"
        "                   (127.0.0.1:7001)(127.0.0.1:7002)(tape:out.qds); --time only tells whether its tapes have\n"
        "                   time=field (the fields then start at 2). The run starts when every network part\n"
        "                   streams to its peer, and the counters of every part are printed at the end\n"
        "  --wait <s>       --address: the most seconds to wait for the network parts to stream (default 30)\n"
        "  --rate <n>       records per second at most: the calling thread sleeps after a batch that is ahead of\n"
        "                   the schedule (default 0, as fast as the calls go); the stalls are not counted with it\n"
        "  --counts <path>  writes the number of the records of each record type into the file\n"
        "  --cpu <n>        pins the calling thread to the CPU n after the open (the file thread is not pinned)\n"
        "  --decimals <how> raw: the decimal fields by dxfg_v4_qtp_writer_set_long() with their raw WideDecimal;\n"
        "                   double: by dxfg_v4_qtp_writer_set_double() from doubles, as a wrapper with the prices\n"
        "                   of events sets them (with --api record only; default raw)\n");
}

// The path of the tape: the file without the options in brackets after its name, as in "TapeBench.txt[format=text]".
std::string tapePath(const std::string &file) {
    const size_t name = file.find_last_of("/\\");
    const size_t options = file.find('[', name == std::string::npos ? 0 : name + 1);

    return options == std::string::npos || file.back() != ']' ? file : file.substr(0, options);
}

bool parse(int argc, char **argv, Options &options) {
    for (int i = 1; i < argc; i++) {
        const std::string name = argv[i];

        if (name == "--help" || name == "-h") {
            usage();
            std::exit(0);
        }

        if (i + 1 >= argc) {
            std::fprintf(stderr, "No value of %s\n", name.c_str());
            return false;
        }

        const std::string value = argv[++i];

        if (name == "--records") {
            options.records = std::stoll(value);
        } else if (name == "--symbols") {
            options.symbols = std::stoi(value);
        } else if (name == "--seed") {
            options.seed = std::stoull(value);
        } else if (name == "--batch") {
            options.batch = std::stoi(value);
        } else if (name == "--tick-ms") {
            options.tickMillis = std::stoi(value);
        } else if (name == "--per-tick") {
            options.perTick = std::stoi(value);
        } else if (name == "--time") {
            options.time = value;
        } else if (name == "--api") {
            options.api = value;
        } else if (name == "--pool") {
            options.pool = std::stoll(value);
        } else if (name == "--file") {
            options.file = value;
        } else if (name == "--address") {
            options.address = value;
        } else if (name == "--wait") {
            options.waitSeconds = std::stoi(value);
        } else if (name == "--rate") {
            options.rate = std::stoll(value);
        } else if (name == "--counts") {
            options.counts = value;
        } else if (name == "--cpu") {
            options.cpu = std::stoi(value);
        } else if (name == "--decimals") {
            options.decimals = value;
        } else {
            std::fprintf(stderr, "Unknown option %s\n", name.c_str());
            return false;
        }
    }

    if (options.records <= 0 || options.symbols <= 0 || options.batch <= 0 || options.tickMillis < 0 ||
        options.perTick <= 0 || options.pool <= 0 || options.waitSeconds < 0 || options.rate < 0 ||
        (options.time != "message" && options.time != "field" && options.time != "none") ||
        (options.api != "record" && options.api != "batch") ||
        (options.decimals != "raw" && (options.decimals != "double" || options.api != "record"))) {
        std::fprintf(stderr, "Wrong options (--help)\n");
        return false;
    }

    return true;
}

#ifdef _WIN32
// A FILETIME span (in 100 ns) in nanoseconds.
int64_t fileTimeNanos(const FILETIME &time) {
    return static_cast<int64_t>((static_cast<uint64_t>(time.dwHighDateTime) << 32 | time.dwLowDateTime) * 100);
}
#endif

// The CPU time of the calling thread and of the process, in nanoseconds.
int64_t threadCpuNanos() {
#ifdef _WIN32
    FILETIME creation, exit, kernel, user;

    GetThreadTimes(GetCurrentThread(), &creation, &exit, &kernel, &user);

    return fileTimeNanos(kernel) + fileTimeNanos(user);
#else
    timespec ts{};

    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);

    return static_cast<int64_t>(ts.tv_sec) * 1000000000 + ts.tv_nsec;
#endif
}

// The CPU cycles of the calling thread, or -1 where they are not counted. On Windows the CPU time of a thread
// is charged by the clock tick, so a thread that wakes from a sleep at each tick (--rate) gets too much of it;
// the cycles count only what runs.
int64_t threadCycles() {
#ifdef _WIN32
    ULONG64 cycles = 0;

    return QueryThreadCycleTime(GetCurrentThread(), &cycles) ? static_cast<int64_t>(cycles) : -1;
#else
    return -1;
#endif
}

int64_t processCpuNanos() {
#ifdef _WIN32
    FILETIME creation, exit, kernel, user;

    GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user);

    return fileTimeNanos(kernel) + fileTimeNanos(user);
#else
    timespec ts{};

    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);

    return static_cast<int64_t>(ts.tv_sec) * 1000000000 + ts.tv_nsec;
#endif
}

bool pinCallingThread(int32_t cpu) {
#ifdef _WIN32
    return SetThreadAffinityMask(GetCurrentThread(), DWORD_PTR{1} << cpu) != 0;
#elif defined(__linux__)
    cpu_set_t set;

    CPU_ZERO(&set);
    CPU_SET(cpu, &set);

    return pthread_setaffinity_np(pthread_self(), sizeof(set), &set) == 0;
#else
    (void)cpu;
    return false;
#endif
}

// How a field is set: by dxfg_v4_qtp_writer_set_int, _set_long, _set_string or _set_double (--decimals double).
enum class Setter : uint8_t { INT, LONG, STRING, DOUBLE };

// The double of a raw WideDecimal of the generator (the rank 0 is NaN or an infinity, by the sign), whose
// dxfg_v4_qtp_writer_set_double() writes the same number.
double wideToDouble(int64_t wide) {
    const int64_t significand = wide >= 0 ? wide >> 8 : ~(~wide >> 8);
    const int32_t scale = static_cast<int32_t>(wide & 0xFF) - 128;

    if (scale == -128) {
        return significand == 0  ? std::numeric_limits<double>::quiet_NaN()
               : significand > 0 ? std::numeric_limits<double>::infinity()
                                 : -std::numeric_limits<double>::infinity();
    }

    double power = 1;

    for (int32_t i = 0; i < (scale < 0 ? -scale : scale); i++) {
        power *= 10;
    }

    return scale >= 0 ? static_cast<double>(significand) / power : static_cast<double>(significand) * power;
}

// The bits of a double in a value of the pool.
int64_t doubleBits(double value) {
    int64_t bits = 0;

    std::memcpy(&bits, &value, sizeof(bits));

    return bits;
}

double bitsDouble(int64_t bits) {
    double value = 0;

    std::memcpy(&value, &bits, sizeof(value));

    return value;
}

// A record of the pool: its kind, flags, the offset of the values of its fields and of its symbol. The symbol is copied
// next to the other records of the pool, as a packet of a feed carries it: a lookup in the table of all the symbols at
// random would cost the bench a cache miss or two per record, which is not the writer's.
struct PoolRecord {
    int32_t kind;
    int32_t flags;
    uint32_t values;
    uint32_t symbol;
    int32_t symbolSize;
};

struct WriterDeleter {
    void operator()(dxfg_v4_qtp_writer_t *writer) const {
        dxfg_v4_qtp_writer_release(writer);
    }
};

std::string writerError(dxfg_v4_qtp_writer_t *writer) {
    char message[512] = {};
    int32_t code = 0;

    dxfg_v4_qtp_writer_get_error(writer, message, sizeof(message), &code);

    return std::to_string(code) + ": " + message;
}

bool isNetworkPart(const dxfg_v4_qtp_part_status_t &status) {
    return status.kind == DXFG_V4_QTP_PART_CONNECT || status.kind == DXFG_V4_QTP_PART_LISTEN;
}

// Waits until every network part of the writer streams to its peer, then a second more for the subscriptions of the
// peers to arrive; returns false after the timeout.
const char *stateName(int32_t state) {
    switch (state) {
    case DXFG_V4_QTP_PART_STATE_NO_CONNECTION:
        return "no connection";
    case DXFG_V4_QTP_PART_STATE_HANDSHAKE:
        return "handshake";
    case DXFG_V4_QTP_PART_STATE_STREAMING:
        return "streaming";
    case DXFG_V4_QTP_PART_STATE_PEER_REJECTS:
        return "the peer rejects";
    case DXFG_V4_QTP_PART_STATE_OPEN:
        return "open";
    default:
        return "unknown";
    }
}

// A part whose peer rejects the protocol does not stream however long it waits, so the wait ends at once.
bool awaitStreaming(dxfg_v4_qtp_writer_t *writer, int32_t timeoutSeconds) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSeconds);
    int32_t count = 0;

    if (dxfg_v4_qtp_writer_get_part_count(writer, &count) != 0) {
        return false;
    }

    for (;;) {
        bool streaming = true;

        for (int32_t part = 0; part < count; part++) {
            dxfg_v4_qtp_part_status_t status{};

            if (dxfg_v4_qtp_writer_get_part_status(writer, part, &status) != 0 ||
                status.state == DXFG_V4_QTP_PART_STATE_PEER_REJECTS) {
                return false;
            }

            streaming = streaming && (!isNetworkPart(status) || status.state == DXFG_V4_QTP_PART_STATE_STREAMING);
        }

        if (streaming) {
            std::this_thread::sleep_for(std::chrono::seconds(1));

            return true;
        }

        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

// The state and the counters of every network part: what was sent, what was not, and the last network error.
void printParts(dxfg_v4_qtp_writer_t *writer) {
    int32_t count = 0;

    dxfg_v4_qtp_writer_get_part_count(writer, &count);

    for (int32_t part = 0; part < count; part++) {
        dxfg_v4_qtp_part_status_t status{};

        if (dxfg_v4_qtp_writer_get_part_status(writer, part, &status) != 0 || !isNetworkPart(status)) {
            continue;
        }

        // A closed part has no port any more: the address names it.
        if (status.port != 0) {
            std::printf("  part %d (port %d):", part, status.port);
        } else {
            std::printf("  part %d:", part);
        }

        std::printf(" %s, sent %lld, filtered %lld, conflated %lld, dropped %lld under pressure and "
                    "%lld without a connection, %lld reconnects",
                    stateName(status.state), static_cast<long long>(status.sent),
                    static_cast<long long>(status.filtered), static_cast<long long>(status.conflated),
                    static_cast<long long>(status.dropped_pressure),
                    static_cast<long long>(status.dropped_no_connection), static_cast<long long>(status.reconnects));

        char message[512] = {};

        if (dxfg_v4_qtp_writer_get_part_error(writer, part, message, static_cast<int32_t>(sizeof(message))) == 0 &&
            message[0] != '\0') {
            std::printf(", error: %s", message);
        }

        std::printf("\n");
    }
}

} // namespace

int main(int argc, char **argv) {
    Options options{};

    if (!parse(argc, argv, options)) {
        return 2;
    }

    const char *qdVersion = "?";

    dxfg_v4_qtp_get_qd_version(&qdVersion);

    const bool ownAddress = !options.address.empty();
    const std::string address =
        ownAddress ? options.address : "tape:" + options.file + "[time=" + options.time + "]";
    dxfg_v4_qtp_writer_t *raw = nullptr;
    char error[512] = {};

    if (dxfg_v4_qtp_writer_open(address.c_str(), error, sizeof(error), &raw) != 0) {
        std::fprintf(stderr, "Cannot open %s: %s\n", address.c_str(), error);
        return 1;
    }

    std::unique_ptr<dxfg_v4_qtp_writer_t, WriterDeleter> writer(raw);
    const int32_t shift = options.time == "field" ? 2 : 0;

    // The pool of records, generated before the run, with the serial types of the writer (dxscheme.bat of --file).
    const auto poolSize = std::min(options.pool, options.records);
    auto generator = std::make_unique<OptionsGenerator>(options.seed, options.symbols, raw, shift);

    if (!generator->error.empty()) {
        std::fprintf(stderr, "%s\n", generator->error.c_str());
        return 1;
    }

    const bool decimalsAsDoubles = options.decimals == "double";
    std::vector<PoolRecord> pool(static_cast<size_t>(poolSize));
    std::vector<int64_t> values{};
    std::string poolSymbols{};

    for (int64_t i = 0; i < poolSize; i++) {
        generator->next(i, options.tickMillis, options.perTick);

        const auto &kind = generator->kinds[static_cast<size_t>(generator->kind)];
        const auto &symbol = generator->symbols[static_cast<size_t>(generator->symbol)];

        pool[static_cast<size_t>(i)] = {generator->kind, generator->flags, static_cast<uint32_t>(values.size()),
                                        static_cast<uint32_t>(poolSymbols.size()),
                                        static_cast<int32_t>(symbol.size())};
        values.insert(values.end(), generator->values.begin(), generator->values.begin() + kind.fieldCount);
        poolSymbols += symbol;

        // --decimals double: the doubles of the decimal fields, made before the run as a wrapper has them in events.
        for (int32_t f = 0; decimalsAsDoubles && f < kind.fieldCount; f++) {
            if (kind.types[static_cast<size_t>(f)] == WIDE_DECIMAL) {
                int64_t &value = values[values.size() - static_cast<size_t>(kind.fieldCount - f)];

                value = doubleBits(wideToDouble(value));
            }
        }
    }

    const auto &kinds = generator->kinds;
    std::vector<std::array<Setter, OptionsGenerator::MAX_FIELDS>> setters(kinds.size());

    for (size_t k = 0; k < kinds.size(); k++) {
        for (int32_t f = 0; f < kinds[k].fieldCount; f++) {
            const int32_t type = kinds[k].types[static_cast<size_t>(f)];

            setters[k][static_cast<size_t>(f)] = type == UTF_CHAR_ARRAY                       ? Setter::STRING
                                                 : type == WIDE_DECIMAL && decimalsAsDoubles ? Setter::DOUBLE
                                                 : isLong(type)                               ? Setter::LONG
                                                                                              : Setter::INT;
        }
    }

    if (options.cpu >= 0 && !pinCallingThread(options.cpu)) {
        std::fprintf(stderr, "Cannot pin the calling thread to the CPU %d\n", options.cpu);
        return 1;
    }

    // A record written before its peer streams would be counted as dropped instead of sent.
    if (ownAddress && !awaitStreaming(raw, options.waitSeconds)) {
        std::fprintf(stderr, "The network parts of %s do not stream within %d s\n", address.c_str(),
                     options.waitSeconds);
        printParts(raw);
        return 1;
    }

    // The run: the calls of each record, or a batch call for each batch, the stalls measured on chunks of 1024 records
    // (with --api batch, at the first end of a batch after 1024 records).
    constexpr int64_t CHUNK = 1024;
    using Clock = std::chrono::steady_clock;
    int64_t stalls1 = 0;
    int64_t stalls10 = 0;
    int64_t stalls100 = 0;
    int64_t maxChunkNanos = 0;
    int32_t failed = 0;
    const int64_t cpu0 = threadCpuNanos();
    const int64_t cycles0 = threadCycles();
    const int64_t processCpu0 = processCpuNanos();
    const auto start = Clock::now();
    auto chunkStart = start;
    // The record of the pool and the time of the record, counted instead of divided.
    int64_t poolIndex = 0;
    int64_t timeMillis = BASE_MILLIS;
    int32_t tickRecords = 0;
    int32_t batchRecords = 0;
    const bool batchApi = options.api == "batch";
    // --api batch: the records of a batch and the values of their fields, filled from the pool for each batch as a
    // wrapper fills them from its events. EventTime and EventSequence of time=field stay 0: they take the time.
    const int32_t slotStride = shift + OptionsGenerator::MAX_FIELDS;
    std::vector<dxfg_v4_qtp_record_t> batch(batchApi ? static_cast<size_t>(options.batch) : 0);
    std::vector<dxfg_v4_qtp_value_t> slots(batch.size() * static_cast<size_t>(slotStride),
                                            dxfg_v4_qtp_value_t{0, nullptr});
    int64_t lastChunk = 0;
    // --rate: after the record count, the calling thread sleeps until the time of the schedule that the count reaches.
    const auto pace = [&](int64_t count) {
        if (options.rate > 0) {
            std::this_thread::sleep_until(start + std::chrono::nanoseconds(count * 1000000000 / options.rate));
        }
    };
    const bool countStalls = options.rate == 0;

    for (int64_t i = 0; batchApi && i < options.records;) {
        const auto count = static_cast<int32_t>(std::min<int64_t>(options.batch, options.records - i));

        for (int32_t r = 0; r < count; r++) {
            const PoolRecord &record = pool[static_cast<size_t>(poolIndex)];
            const auto kindIndex = static_cast<size_t>(record.kind);
            const auto &kind = kinds[kindIndex];
            const int64_t *fieldValues = values.data() + record.values;
            dxfg_v4_qtp_value_t *recordSlots = slots.data() + static_cast<size_t>(r) * slotStride + shift;
            dxfg_v4_qtp_record_t &out = batch[static_cast<size_t>(r)];

            poolIndex = poolIndex + 1 == poolSize ? 0 : poolIndex + 1;

            for (int32_t f = 0; f < kind.fieldCount; f++) {
                const int64_t value = fieldValues[f];
                dxfg_v4_qtp_value_t &slot = recordSlots[f];

                switch (setters[kindIndex][static_cast<size_t>(f)]) {
                case Setter::INT:
                    slot.value = static_cast<int32_t>(value);
                    slot.string = nullptr;
                    break;
                case Setter::LONG:
                case Setter::DOUBLE: // Not with --api batch: parse() refuses --decimals double.
                    slot.value = value;
                    slot.string = nullptr;
                    break;
                case Setter::STRING:
                    slot.string = value >= 0 ? OptionsGenerator::string(value) : nullptr;
                    slot.value = value >= 0 ? static_cast<int64_t>(std::strlen(slot.string)) : 0;
                    break;
                }
            }

            out.struct_size = sizeof(dxfg_v4_qtp_record_t);
            out.record = kind.record;
            out.symbol = poolSymbols.data() + record.symbol;
            out.symbol_length = record.symbolSize;
            out.event_flags = record.flags;
            out.time_millis = timeMillis;
            out.value_count = shift + kind.fieldCount;
            out.values = recordSlots - shift;

            if (++tickRecords == options.perTick) {
                tickRecords = 0;
                timeMillis += options.tickMillis;
            }
        }

        int32_t failedRecords = 0;

        failed |= dxfg_v4_qtp_writer_write_batch(raw, batch.data(), count, nullptr, &failedRecords);
        i += count;
        pace(i);

        if (countStalls && i - lastChunk >= CHUNK) {
            const auto now = Clock::now();
            const int64_t nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(now - chunkStart).count();

            stalls1 += nanos > 1000000;
            stalls10 += nanos > 10000000;
            stalls100 += nanos > 100000000;
            maxChunkNanos = std::max(maxChunkNanos, nanos);
            chunkStart = now;
            lastChunk = i;
        }

        if (failed != 0) {
            std::fprintf(stderr, "%d records of the batch before the record %lld failed: %s\n", failedRecords,
                         static_cast<long long>(i), writerError(raw).c_str());
            return 1;
        }
    }

    for (int64_t i = 0; !batchApi && i < options.records; i++) {
        const PoolRecord &record = pool[static_cast<size_t>(poolIndex)];
        const auto kindIndex = static_cast<size_t>(record.kind);
        const auto &kind = kinds[kindIndex];
        const int64_t *fieldValues = values.data() + record.values;

        poolIndex = poolIndex + 1 == poolSize ? 0 : poolIndex + 1;

        failed |= dxfg_v4_qtp_writer_begin_record(raw, kind.record, poolSymbols.data() + record.symbol,
                                                   record.symbolSize, record.flags, timeMillis);

        if (++tickRecords == options.perTick) {
            tickRecords = 0;
            timeMillis += options.tickMillis;
        }

        for (int32_t f = 0; f < kind.fieldCount; f++) {
            const int64_t value = fieldValues[f];

            switch (setters[kindIndex][static_cast<size_t>(f)]) {
            case Setter::INT:
                failed |= dxfg_v4_qtp_writer_set_int(raw, f + shift, static_cast<int32_t>(value));
                break;
            case Setter::LONG:
                failed |= dxfg_v4_qtp_writer_set_long(raw, f + shift, value);
                break;
            case Setter::DOUBLE:
                failed |= dxfg_v4_qtp_writer_set_double(raw, f + shift, bitsDouble(value));
                break;
            case Setter::STRING:
                if (value >= 0) {
                    const char *text = OptionsGenerator::string(value);

                    failed |= dxfg_v4_qtp_writer_set_string(raw, f + shift, text,
                                                             static_cast<int32_t>(std::strlen(text)));
                }
                break;
            }
        }

        failed |= dxfg_v4_qtp_writer_end_record(raw);

        if (++batchRecords == options.batch) {
            batchRecords = 0;
            failed |= dxfg_v4_qtp_writer_end_batch(raw);
            pace(i + 1);
        }

        if ((i + 1) % CHUNK == 0) {
            if (countStalls) {
                const auto now = Clock::now();
                const int64_t nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(now - chunkStart).count();

                stalls1 += nanos > 1000000;
                stalls10 += nanos > 10000000;
                stalls100 += nanos > 100000000;
                maxChunkNanos = std::max(maxChunkNanos, nanos);
                chunkStart = now;
            }

            if (failed != 0) {
                std::fprintf(stderr, "The record %lld failed: %s\n", static_cast<long long>(i),
                             writerError(raw).c_str());
                return 1;
            }
        }
    }

    const auto callsEnd = Clock::now();
    const int64_t cpu1 = threadCpuNanos();
    const int64_t cycles1 = threadCycles();

    if (failed != 0 || dxfg_v4_qtp_writer_close(raw) != 0) {
        std::fprintf(stderr, "The writer failed: %s\n", writerError(raw).c_str());
        return 1;
    }

    const auto end = Clock::now();
    const int64_t processCpu1 = processCpuNanos();
    const double callSeconds = std::chrono::duration<double>(callsEnd - start).count();
    const double seconds = std::chrono::duration<double>(end - start).count();
    const auto records = static_cast<double>(options.records);
    std::ifstream tape;

    if (!ownAddress) {
        tape.open(tapePath(options.file), std::ios::binary | std::ios::ate);
    }

    const auto bytes = ownAddress ? 0.0 : static_cast<double>(tape.tellg());

    // The records of each record type.
    std::vector<int64_t> perKind(kinds.size());

    for (int64_t i = 0; i < options.records; i++) {
        perKind[static_cast<size_t>(pool[static_cast<size_t>(i % poolSize)].kind)]++;
    }

    std::printf("TapeBench: %s, api %s, decimals %s, %lld records, %d symbols, seed %llu, batch %d, %d ms x %d "
                "records, time=%s, pool %lld, %u hardware threads%s\n",
                qdVersion, options.api.c_str(), options.decimals.c_str(), static_cast<long long>(options.records),
                options.symbols,
                static_cast<unsigned long long>(options.seed), options.batch, options.tickMillis, options.perTick,
                options.time.c_str(), static_cast<long long>(poolSize), std::thread::hardware_concurrency(),
                options.cpu >= 0 ? (", calling thread on CPU " + std::to_string(options.cpu)).c_str() : "");
    std::printf("  rate: %.2fM records/s with the close (%.3f s), %.2fM records/s of the calls (%.3f s)\n",
                records / seconds / 1e6, seconds, records / callSeconds / 1e6, callSeconds);
    // The rest of the process: the file thread (it formats a text tape) and the close.
    std::printf("  wall: %.1f ns/record; CPU: %.1f ns/record of the calling thread, %.1f ns/record of the process, "
                "%.1f ns/record of the rest (the file thread and the close)\n",
                seconds * 1e9 / records, static_cast<double>(cpu1 - cpu0) / records,
                static_cast<double>(processCpu1 - processCpu0) / records,
                static_cast<double>((processCpu1 - processCpu0) - (cpu1 - cpu0)) / records);
    if (cycles0 >= 0 && cycles1 >= 0) {
        std::printf("  cycles: %.0f/record of the calling thread\n", static_cast<double>(cycles1 - cycles0) / records);
    }
    if (ownAddress) {
        std::printf("  address: %s\n", address.c_str());
        printParts(raw);
    } else {
        std::printf("  file: %.0f bytes, %.1f bytes/record, %.1f MiB/s\n", bytes, bytes / records,
                    bytes / seconds / 1048576.0);
    }
    if (options.rate > 0) {
        std::printf("  paced at %lld records/s: the stalls are not counted\n", static_cast<long long>(options.rate));
    } else {
        std::printf("  stalls (chunks of %lld records): %lld over 1 ms, %lld over 10 ms, %lld over 100 ms, "
                    "max %.3f ms\n",
                    static_cast<long long>(CHUNK), static_cast<long long>(stalls1), static_cast<long long>(stalls10),
                    static_cast<long long>(stalls100), static_cast<double>(maxChunkNanos) / 1e6);
    }

    std::map<std::string, int64_t> mix{};

    for (size_t k = 0; k < kinds.size(); k++) {
        mix[kinds[k].name.substr(0, kinds[k].name.find('&'))] += perKind[k];
    }

    std::printf("  mix:");

    for (const auto &[name, count] : mix) {
        std::printf(" %s %.1f%%", name.c_str(), 100.0 * static_cast<double>(count) / records);
    }

    std::printf("\n");

    if (!options.counts.empty()) {
        std::ofstream counts(options.counts);

        for (size_t k = 0; k < kinds.size(); k++) {
            if (perKind[k] != 0) {
                counts << kinds[k].name << ' ' << perKind[k] << '\n';
            }
        }

        if (!counts) {
            std::fprintf(stderr, "Cannot write %s\n", options.counts.c_str());
            return 1;
        }
    }

    return 0;
}
