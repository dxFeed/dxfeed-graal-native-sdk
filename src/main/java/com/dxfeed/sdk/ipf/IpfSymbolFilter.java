// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.ipf;

import com.devexperts.qd.DataScheme;
import com.devexperts.qd.QDFactory;
import com.devexperts.qd.util.QDConfig;
import com.dxfeed.ipf.filter.IPFSymbolFilter;
import com.dxfeed.ipf.filter.IpfSymbolFilterFactory;
import com.dxfeed.schedule.Schedule;
import com.dxfeed.sdk.common.CredentialMasker;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.function.Consumer;
import java.util.function.LongSupplier;

/**
 * The filter of the symbols of an IPF source behind a {@code dxfg_v4_ipf_symbol_filter_t}.
 *
 * <p>An {@link IPFSymbolFilter} never changes its symbols: an update that finds other symbols creates a new filter and
 * makes it the updated filter of the old one. This object always works with the newest filter, whoever updated it: this
 * object, the automatic update or another user of the same dynamic filter.
 */
public final class IpfSymbolFilter {

    private static final String SPEC_START = "ipf[";
    private static final KeyedLock UPDATES = new KeyedLock();
    private static final long MAX_CLOCK_STEP_MILLIS = 10;

    private final DataScheme scheme;
    // The updates of a source with a schedule are skipped during its trading sessions, without a sign of it.
    private final boolean scheduled;
    private volatile IPFSymbolFilter filter;

    private IpfSymbolFilter(final DataScheme scheme, final boolean scheduled, final IPFSymbolFilter filter) {
        this.scheme = scheme;
        this.scheduled = scheduled;
        this.filter = filter;
    }

    /**
     * Reads the source and creates the filter with the default scheme.
     *
     * @param spec {@code ipf[<address>,<options>]}, or {@code <address>,<options>} with the backslashes of a Windows
     *             path as they are
     */
    public static IpfSymbolFilter create(final String spec) {
        if (spec == null) {
            throw new IllegalArgumentException("The filter specification is null");
        }

        final String fullSpec = toFullSpec(spec);
        final String schedule = scheduleOf(fullSpec);

        if (schedule != null && !schedule.isEmpty()) {
            // Before the read: a bad schedule would leave a feed filter of the same specification waiting for the end
            // of the read forever.
            Schedule.getInstance(schedule);
        }

        final DataScheme scheme = QDFactory.getDefaultScheme();

        return new IpfSymbolFilter(scheme, schedule != null, IpfSymbolFilterFactory.create(scheme, fullSpec));
    }

    static String toFullSpec(final String spec) {
        final String trimmed = spec.trim();

        // In QD's syntax a backslash escapes the next character, in a bare address it is a part of a Windows path.
        return trimmed.startsWith(SPEC_START) ? trimmed : SPEC_START + trimmed.replace("\\", "\\\\") + "]";
    }

    private static String scheduleOf(final String fullSpec) {
        final List<String> properties = new ArrayList<>();
        final IPFSymbolFilter.Config config = new IPFSymbolFilter.Config();

        QDConfig.parseProperties(fullSpec, properties);

        if (properties.isEmpty() || properties.get(0).isEmpty()) {
            throw new IllegalArgumentException("The filter specification has no address");
        }

        QDConfig.setProperties(config, properties.subList(1, properties.size()));

        return config.getSchedule();
    }

    /**
     * Checks the source and reads it again if it has changed; does nothing during a trading session of the schedule.
     *
     * @throws IOException if the source cannot be read; not for a source with a schedule, whose skipped update looks
     *                     the same
     */
    public void update() throws IOException {
        refresh(IPFSymbolFilter::update, !scheduled);
    }

    /**
     * Reads the source again.
     *
     * @throws IOException if the source cannot be read
     */
    public void forceUpdate() throws IOException {
        refresh(IPFSymbolFilter::forceUpdate, true);
    }

    private void refresh(final Consumer<IPFSymbolFilter> refresh, final boolean failureVisible) throws IOException {
        // The handles of a dynamic filter share it: an update by another one would hide the failure of this one.
        final String key = isDynamic() ? newest().toString() : "@" + System.identityHashCode(this);

        UPDATES.call(key, () -> {
            refreshExclusively(refresh, failureVisible);

            return null;
        });
    }

    // QD only logs a failed update. An update that has read or checked the source either makes a new filter or moves
    // the last checked time, so the lack of both is a failure.
    private void refreshExclusively(final Consumer<IPFSymbolFilter> refresh, final boolean failureVisible)
            throws IOException {
        final IPFSymbolFilter before = newest();
        final long lastChecked = before.getLastChecked();

        awaitAfter(lastChecked, System::currentTimeMillis);
        refresh.accept(before);

        if (failureVisible && newest() == before && before.getLastChecked() == lastChecked) {
            throw new IOException("Failed to update the filter " + CredentialMasker.mask(before.toString())
                    + ", it keeps its symbols; the log has the reason");
        }
    }

    // A check within the millisecond of the previous one would leave the same last checked time. The clock may also step
    // back a little, so a different time is not enough: the wait ends a whole millisecond later, or at once if the clock
    // is so far behind that it was set back.
    static void awaitAfter(final long time, final LongSupplier clock) {
        long elapsed = clock.getAsLong() - time;

        while (elapsed > -MAX_CLOCK_STEP_MILLIS && elapsed < 2) {
            Thread.onSpinWait();
            elapsed = clock.getAsLong() - time;
        }
    }

    private IPFSymbolFilter newest() {
        final IPFSymbolFilter newest = (IPFSymbolFilter) filter.getUpdatedFilter();

        filter = newest; // lets the replaced filters go

        return newest;
    }

    public int getNumberOfSymbols() {
        return newest().getNumberOfSymbols();
    }

    public long getLastModified() {
        return newest().getLastModified();
    }

    public long getLastLoaded() {
        return newest().getLastLoaded();
    }

    public long getLastChecked() {
        return newest().getLastChecked();
    }

    public long getUpdateMillis() {
        return newest().getUpdateMillis();
    }

    public boolean isDynamic() {
        return newest().isDynamic();
    }

    /** Whether the filter accepts the symbol; the attributes of the symbol ({@code AAPL{=d}}) do not matter. */
    public boolean accept(final String symbol) {
        if (symbol == null) {
            throw new IllegalArgumentException("The symbol is null");
        }

        // An IPF filter looks at the symbol only: it needs no contract and no record.
        return newest().accept(null, null, scheme.getCodec().encode(symbol), symbol);
    }
}