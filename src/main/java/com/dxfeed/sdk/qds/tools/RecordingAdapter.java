// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.qds.tools;

import com.devexperts.qd.DataConsumer;
import com.devexperts.qd.DataIterator;
import com.devexperts.qd.QDFilter;
import com.devexperts.qd.QDHistory;
import com.devexperts.qd.QDStream;
import com.devexperts.qd.QDTicker;
import com.devexperts.qd.SubscriptionFilter;
import com.devexperts.qd.ng.RecordSource;
import com.devexperts.qd.qtp.DistributorAdapter;
import com.devexperts.qd.qtp.MessageAdapter;
import com.devexperts.qd.qtp.MessageType;
import com.devexperts.qd.qtp.QDEndpoint;
import com.devexperts.qd.qtp.RawDataConsumer;
import com.devexperts.qd.qtp.fieldreplacer.FieldReplacersCache;
import com.devexperts.qd.stats.QDStats;
import java.util.List;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.atomic.AtomicReference;

/**
 * The adapter of a connection of {@code Qds record}: QD's {@link DistributorAdapter} with all its subscription handling
 * (the subscription of the endpoint's collectors sent on every connection, stripes, filters, the peer's protocol
 * descriptor), whose data goes into the tape instead of into the collectors.
 *
 * <p>It is a {@link RawDataConsumer}, so a {@code RAW_DATA} message (what a tape or a {@code file:} source sends)
 * reaches {@link #processData} once, not expanded into a ticker, a stream and a history call: otherwise every record
 * would be written three times. The data is written on the reading thread of the connection, so a tape that cannot
 * keep up holds the reading, and the source waits; nothing in between drops records.
 */
final class RecordingAdapter extends DistributorAdapter implements RawDataConsumer {

    private final Factory factory;

    RecordingAdapter(final QDEndpoint endpoint, final QDTicker ticker, final QDStream stream, final QDHistory history,
            final SubscriptionFilter filter, final QDFilter stripe, final QDStats stats,
            final FieldReplacersCache fieldReplacer, final Factory factory)
    {
        super(endpoint, ticker, stream, history, filter, stripe, stats, fieldReplacer);
        this.factory = factory;
    }

    @Override
    public void processData(final DataIterator iterator, final MessageType message) {
        if (!message.isData()) {
            throw new IllegalArgumentException(message.toString());
        }

        if (!isAlive()) {
            DataConsumer.VOID.processData(iterator);
            return;
        }

        // All connectors and parsers of QD pass RecordBuffers (QD's dump relies on it too). The sink is set before the
        // connectors start, so before any data.
        factory.sink.get().write((RecordSource) iterator);
    }

    /**
     * The factory of the adapters: the configuration of {@link DistributorAdapter.Factory}, with the sink. The sink is
     * set after the connectors are created (they parse the address, and a file connector creates its adapter then),
     * before they start.
     */
    static final class Factory extends DistributorAdapter.Factory {
        // Shared by the clones that QD makes to configure each connector, like the list of the adapters.
        private final AtomicReference<TapeSink> sink = new AtomicReference<>();
        private final List<RecordingAdapter> adapters = new CopyOnWriteArrayList<>();

        Factory(final QDEndpoint endpoint) {
            super(endpoint, null);
        }

        void setSink(final TapeSink sink) {
            this.sink.set(sink);
        }

        @Override
        public MessageAdapter createAdapter(final QDStats stats) {

            final String fieldReplacer = getFieldReplacer();
            final RecordingAdapter adapter = new RecordingAdapter(endpoint, ticker, stream, history, getFilter(),
                    getStripe(), stats,
                    fieldReplacer == null ? null : FieldReplacersCache.valueOf(getScheme(), fieldReplacer), this);
            adapter.setRequestedAggregationPeriod(getRequestedAggregationPeriod());
            adapters.add(adapter);
            return adapter;
        }

        /** The adapters created so far: their peers' counters of dropped records go into the log of the stop. */
        List<RecordingAdapter> adapters() {
            return adapters;
        }
    }
}
