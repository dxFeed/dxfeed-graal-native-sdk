// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.qds.tools;

import com.devexperts.qd.DataRecord;
import com.devexperts.qd.DataScheme;
import com.devexperts.qd.QDAgent;
import com.devexperts.qd.QDCollector;
import com.devexperts.qd.QDFilter;
import com.devexperts.qd.SymbolCodec;
import com.devexperts.qd.kit.SymbolSetFilter;
import com.devexperts.qd.ng.RecordBuffer;
import com.devexperts.qd.ng.RecordMode;
import com.devexperts.qd.qtp.AgentAdapter;
import com.devexperts.qd.qtp.MessageConnector;
import com.devexperts.qd.qtp.MessageConnectors;
import com.devexperts.qd.qtp.ProtocolOption;
import com.devexperts.qd.qtp.QDEndpoint;
import com.devexperts.qd.stats.QDStats;
import com.devexperts.qd.tools.AbstractTool;
import com.devexperts.qd.tools.BadToolParametersException;
import com.devexperts.qd.tools.Option;
import com.devexperts.qd.tools.OptionCollector;
import com.devexperts.qd.tools.OptionLog;
import com.devexperts.qd.tools.OptionManagementHtml;
import com.devexperts.qd.tools.OptionManagementRmi;
import com.devexperts.qd.tools.OptionName;
import com.devexperts.qd.tools.OptionStat;
import com.devexperts.qd.tools.OptionString;
import com.devexperts.qd.tools.OptionStripe;
import com.devexperts.qd.tools.ToolSummary;
import com.devexperts.qd.tools.Tools;
import com.devexperts.util.InvalidFormatException;
import com.devexperts.util.TimeFormat;
import com.devexperts.util.TimePeriod;
import com.dxfeed.sdk.common.CredentialMasker;
import java.io.Closeable;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * The {@code record} tool of {@code Qds}: records a tape without losses. Unlike {@code connect -t}, no agent buffer
 * sits between the connection and the tape: the records are written on the reading thread of the connection by the
 * tape writer of the library, so a tape that cannot keep up slows the reading instead of dropping records.
 *
 * <p>The clone form ({@code <address> <subscription-address>}) takes the subscription from the peers that connect to
 * the subscription address, as {@code connect} does: their union is written and follows their changes, and the peers
 * get no data.
 */
@ToolSummary(
        info = "Records the data of the specified address(es) into a tape without losses. Unlike connect -t, no "
                + "buffer of the endpoint sits between the connection and the tape: the records are written as they "
                + "are read, and when the tape cannot keep up, the reading waits (the source sees a slow consumer). "
                + "The tape writer of the library writes the tape: binary, text, csv or blob, compressed (.gz, .zip or the "
                + "option compression), in one file or split into files by time (the option split and the "
                + "timestamp marker ~ in the file name). Use -c stream to record every event of a stream (the default ticker collector "
                + "subscribes with the ticker contract, which the source conflates). With a subscription address "
                + "instead of records and symbols, it records the union of the subscription of the peers that "
                + "connect there and follows its changes; the peers get no data. Ctrl+C or SIGTERM stops it: the "
                + "tape is drained and closed (exit code 0); a second one ends the process at once.",
        argString = {
                "<address> <records> <symbols> [<date-time>]",
                "<address> <subscription-address>"
        },
        arguments = {
                "<address>              -- address to connect for data (see @link{address})",
                "<subscription-address> -- address to take the subscription from: the union of the subscription of "
                        + "its peers, of the collectors of -c, for the records that the tape writer supports",
                "<records>              -- record names pattern (see @link{filters}); a pattern leaves out the "
                        + "records that the tape writer does not support in the tape (Message and Configuration in "
                        + "a text or csv tape), with a warning",
                "<symbols>              -- comma-separated list of symbols, or \"all\" for a wildcard subscription",
                "<date-time>            -- date and time for history subscription in standard format "
                        + "(see @link{time format})."
        }
)
public class Record extends AbstractTool {

    private final OptionLog logfile = OptionLog.getInstance();
    private final OptionCollector collector = new OptionCollector("ticker");
    private final OptionStripe stripe = new OptionStripe();
    private final OptionString tape = new OptionString('t', "tape", "<file>[<opts>]",
            "Tape file to write (required): its options are format (binary, text, csv or blob:<record>:<symbol>, "
                    + "the fields of one record and symbol only; text and csv take no Message and Configuration), time "
                    + "(message, none, "
                    + "field, long or text: the last two write a .time file), saveAs (a QD message type, raw_data by "
                    + "default), opt (hs or empty), compression (none, gzip or zip, optionally [level=N]; by "
                    + "default the extension .gz or .zip tells it), split (a time period: a file for each, named by "
                    + "its time in place of ~ in the file name), tmpDir (the directory of the open files), "
                    + "storageTime and storageSize (how much of a split tape to keep). See "
                    + "@link{tape} for their meaning.");
    private final OptionString stopAfter = new OptionString('\0', "stop-after", "<time-period>",
            "Stop after the specified time period (e.g. 30s, 10m), drain and close the tape.");
    private final OptionName name = new OptionName("record");
    private final OptionStat stat = new OptionStat();
    private final OptionManagementHtml html = OptionManagementHtml.getInstance();
    private final OptionManagementRmi rmi = OptionManagementRmi.getInstance();

    private QDEndpoint endpoint;
    private RecordLifetime lifetime;

    @Override
    protected Option[] getOptions() {
        return new Option[] {logfile, collector, stripe, tape, stopAfter, name, stat, html, rmi};
    }

    @Override
    protected void executeImpl(final String[] args) {
        if (args.length == 0) {
            noArguments();
        }

        if (args.length < 2 || args.length > 5) {
            wrongNumberOfArguments();
        }

        if (!tape.isSet()) {
            throw new BadToolParametersException("The tape is required: -t <file>[<opts>]");
        }

        final long stopAfterMillis = parseStopAfter();
        final String unavailable = TapeWriterNative.unavailableReason();

        if (unavailable != null) {
            throw new BadToolParametersException("Cannot record: " + unavailable);
        }

        final boolean cloneSubscription = args.length == 2;
        final String address = args[0];
        endpoint = collector.createEndpoint(name.getName());
        final DataScheme scheme = endpoint.getScheme();
        final String recordList = cloneSubscription ? null : args[1];
        final String symbolList = cloneSubscription ? null : args[2];
        final DataRecord[] records = cloneSubscription ? allRecords(scheme) : Tools.parseRecords(recordList, scheme);

        // The records are checked before the tape is created: the writer is opened with a scheme of those it takes.
        final TapeRecordMap.Selection selection;

        try {
            selection = TapeRecordMap.select(records,
                    cloneSubscription ? Collections.emptySet() : explicitNames(recordList),
                    TapeWriterNative::unsupported, TapeRecordMap.isText(tape.getValue()));
        } catch (final IllegalArgumentException e) {
            throw new BadToolParametersException(e.getMessage());
        }

        if (!selection.leftOut.isEmpty()) {
            final String leftOut = String.join(", ", selection.leftOut);

            if (cloneSubscription) {
                log.info("The tape writer does not support in this tape, and the tape leaves out: " + leftOut);
            } else {
                log.warn("The record list leaves out the records that the tape writer does not support in this tape "
                        + "(a text or csv tape takes no Message or Configuration): " + leftOut);
            }
        }

        // The addresses are parsed before the tape is created: a wrong one must not truncate an existing tape file.
        final RecordingAdapter.Factory factory = new RecordingAdapter.Factory(endpoint);
        final List<MessageConnector> connectors =
                MessageConnectors.createMessageConnectors(factory, address, endpoint.getRootStats());
        final List<MessageConnector> subscriptionConnectors;
        final QDFilter symbolFilter;

        if (cloneSubscription) {
            // The agents of the peers get no data: the data of the address goes to the tape, not to the collectors.
            subscriptionConnectors = MessageConnectors.createMessageConnectors(
                    new AgentAdapter.Factory(endpoint, null), args[1], QDStats.VOID);
            symbolFilter = null;
        } else {
            String dateTime = args.length > 3 ? args[3] : null;

            if (args.length > 4) {
                dateTime += "-" + args[4];
            }

            final String[] symbols = Tools.parseSymbols(symbolList, scheme);
            final long millis = dateTime == null ? 0 : TimeFormat.DEFAULT.parse(dateTime).getTime();
            subscriptionConnectors = Collections.emptyList();
            symbolFilter = symbolFilter(symbolList, symbols, scheme);
            subscribe(records(selection), symbols, millis);
        }

        final TapeSink sink;

        try {
            sink = TapeSink.open(tape.getValue(), scheme, selection, symbolFilter,
                    () -> {
                        if (lifetime != null) {
                            lifetime.wake();
                        }
                    });
        } catch (final IllegalArgumentException e) {
            throw new BadToolParametersException("Cannot open the tape: " + e.getMessage());
        }

        // Tools closes nothing when this method throws: until the lifetime runs, the tape is closed here.
        try {
            factory.setSink(sink);
            log.info("Recording " + CredentialMasker.mask(address) + " into " + tape.getValue());
            lifetime = new RecordLifetime(endpoint, sink, factory, subscriptionConnectors, stopAfterMillis,
                    stat.isSet() ? stat.getValue().getTime() : 0);
            endpoint.addConnectors(connectors).startConnectors();

            if (cloneSubscription) {
                log.info("Using subscription address " + CredentialMasker.mask(args[1]));
                MessageConnectors.startMessageConnectors(subscriptionConnectors);
            }

            lifetime.start(connectors);
        } catch (final RuntimeException | Error e) {
            MessageConnectors.stopMessageConnectors(subscriptionConnectors);
            sink.close();
            throw e;
        }
    }

    private long parseStopAfter() {
        if (!stopAfter.isSet()) {
            return 0;
        }

        try {
            final long millis = TimePeriod.valueOf(stopAfter.getValue()).getTime();

            if (millis <= 0) {
                throw new BadToolParametersException(stopAfter + " must be positive: " + stopAfter.getValue());
            }

            return millis;
        } catch (final InvalidFormatException e) {
            throw new BadToolParametersException(stopAfter + " must be followed by a time period, invalid: "
                    + stopAfter.getValue());
        }
    }

    /** The names that the record list gives as they are, not through a pattern. */
    private static Set<String> explicitNames(final String recordList) {
        final Set<String> names = new HashSet<>();

        for (final String name : recordList.split(",")) {
            names.add(name.trim());
        }

        return names;
    }

    /** The filter of the symbols to write, or {@code null} for a wildcard subscription (any symbol). */
    private static QDFilter symbolFilter(final String symbolList, final String[] symbols, final DataScheme scheme) {
        final SymbolCodec codec = scheme.getCodec();

        for (final String symbol : symbols) {
            if (codec.encode(symbol) == codec.getWildcardCipher()) {
                return null;
            }
        }

        return SymbolSetFilter.valueOf(symbolList, scheme);
    }

    private static DataRecord[] allRecords(final DataScheme scheme) {
        final DataRecord[] records = new DataRecord[scheme.getRecordCount()];

        for (int i = 0; i < records.length; i++) {
            records[i] = scheme.getRecord(i);
        }

        return records;
    }

    private static DataRecord[] records(final TapeRecordMap.Selection selection) {
        return selection.records.toArray(new DataRecord[0]);
    }

    /**
     * Sets the subscription on a local agent of each collector, as {@code connect} does: the collectors then hold it,
     * and the adapters send it to the source. No data is distributed into the collectors, so the agents get none.
     */
    private void subscribe(final DataRecord[] records, final String[] symbols, final long millis) {
        final RecordBuffer subscription = RecordBuffer.getInstance(RecordMode.HISTORY_SUBSCRIPTION);
        final long time = (millis / 1000) << 32;

        for (final String symbol : symbols) {
            final int cipher = endpoint.getScheme().getCodec().encode(symbol);

            for (final DataRecord record : records) {
                subscription.add(record, cipher, symbol).setTime(time);
            }
        }

        for (final QDCollector collector : endpoint.getCollectors()) {
            final QDAgent agent = collector.agentBuilder().withOptSet(ProtocolOption.SUPPORTED_SET).build();
            agent.setSubscription(subscription);
            subscription.rewind();
        }

        subscription.release();
    }

    @Override
    public Thread mustWaitForThread() {
        return lifetime == null ? null : lifetime.thread();
    }

    @Override
    public List<Closeable> closeOnExit() {
        final List<Closeable> list = new ArrayList<>();

        if (endpoint != null) {
            list.add(endpoint);
        }

        // Last: Tools turns an unchecked exception of a closeable into the exit code 1 and closes nothing after it.
        list.add(new Closeable() {
            @Override
            public void close() {
                final String failure = lifetime == null ? null : lifetime.failure();

                if (failure != null) {
                    throw new TapeFailedException(failure);
                }
            }

            @Override
            public String toString() {
                return "the result of the tape";
            }
        });

        return list;
    }

    /** The tape failed: the exit code is 1. The message is in the log already; no stack trace. */
    static final class TapeFailedException extends RuntimeException {
        private static final long serialVersionUID = 1L;

        TapeFailedException(final String message) {
            super("The tape failed: " + message, null, false, false);
        }
    }
}
