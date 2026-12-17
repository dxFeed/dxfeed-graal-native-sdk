// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The publisher of `p --native`: the events of a batch go to the QTP writer of the SDK (dxfg_v4_qtp_writer.h) as QD
// records, with no endpoint and no isolate on the path, so that the native and the Java publisher can be compared
// against the same consumer.

#ifndef DXFG_NETTEST_NATIVE_PUBLISHER_HPP
#define DXFG_NETTEST_NATIVE_PUBLISHER_HPP

#include <NetTest/Args.hpp>
#include <NetTest/EventPool.hpp>
#include <NetTest/Summary.hpp>

#include <dxfg_v4_qtp_writer.h>

#include <cstdint>
#include <string>
#include <vector>

namespace dxfg {
namespace nettest {

// One writer for one generator thread, which alone calls open(), publish() and close(). connections() and parts() may
// be called from another thread while it publishes, as the part functions of the writer may; close() records the ports
// of the parts before the writer clears them, after the other thread has stopped.
class NativePublisher {
    dxfg_v4_qtp_writer_t *writer_ = nullptr;
    EventKind kind_ = EventKind::TRADE;
    std::int32_t record_ = -1;
    // The numbers of the fields for the writer, -1 for a field that the record does not have.
    std::int32_t time_ = -1;
    std::int32_t sequence_ = -1;
    std::int32_t nanoPart_ = -1;
    std::int32_t exchange_ = -1;
    std::int32_t price_ = -1;
    std::int32_t size_ = -1;
    std::int32_t bidTime_ = -1;
    std::int32_t bidExchange_ = -1;
    std::int32_t bidPrice_ = -1;
    std::int32_t bidSize_ = -1;
    std::int32_t askTime_ = -1;
    std::int32_t askExchange_ = -1;
    std::int32_t askPrice_ = -1;
    std::int32_t askSize_ = -1;
    // The ports of the parts before the close, which leaves a network part without one.
    std::vector<std::int32_t> ports_{};

    std::int32_t field(const char *name) const;
    std::string writerError() const;
    bool write(const dxfg_event_type_t *event);

  public:
    NativePublisher() = default;
    NativePublisher(const NativePublisher &) = delete;
    NativePublisher &operator=(const NativePublisher &) = delete;

    // Closes the writer if close() has not, and releases it.
    ~NativePublisher();

    // Opens a writer on the address for the records of the event type. With the nanosecond part the scheme is built at
    // run time as QD builds it with dxscheme.nanoTime=true (its records are not conflated under pressure); without it
    // the writer takes the scheme of the SDK. Returns false and fills the error on a failure.
    bool open(const std::string &address, EventKind kind, bool nanoTime, std::string &error);

    // Writes each event of the batch as a record and ends the batch; returns false and fills the error on a failure.
    bool publish(const EventBatch &batch, std::string &error);

    // Closes the writer: the network parts get at most a second in all to send what they hold. Returns an empty string,
    // or the error of the writer. A second call does nothing.
    std::string close();

    // The parts that stream to a peer now.
    std::int64_t connections() const;

    // The state and the counters of every part, also after close() (then with their final counters).
    std::vector<PartSummary> parts() const;
};

} // namespace nettest
} // namespace dxfg

#endif // DXFG_NETTEST_NATIVE_PUBLISHER_HPP
