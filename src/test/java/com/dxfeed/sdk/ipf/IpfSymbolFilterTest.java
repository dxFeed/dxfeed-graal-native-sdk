// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.ipf;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;

import com.devexperts.qd.util.QDConfig;
import com.dxfeed.sdk.common.CredentialMasker;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.attribute.FileTime;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.atomic.AtomicInteger;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

/**
 * {@link IpfSymbolFilter}: the specifications, the accepted symbols and the updates over a local file.
 */
public class IpfSymbolFilterTest {

    // Longer than a cipher holds, so the filter keeps it as a string.
    private static final String LONG_SYMBOL = "LONGSYMBOLNAME123";
    private static final String ALWAYS_TRADING =
            "BIST(name=BIST;tz=Asia/Istanbul;hd=TR;sd=TR;td=12345;de=+0000;0=00002359)";

    @Rule
    public final TemporaryFolder folder = new TemporaryFolder();

    private File file;
    private String spec;
    private long time = 1767225600000L; // 2026-01-01T00:00:00Z

    @Before
    public void setUp() throws Exception {
        file = folder.newFile("symbols.ipf");
        spec = "ipf[" + QDConfig.escape(file.getAbsolutePath());
        write("AAPL", "IBM", LONG_SYMBOL);
    }

    @Test
    public void acceptsSymbolsOfTheSource() {
        final IpfSymbolFilter filter = IpfSymbolFilter.create(spec + "]");

        assertEquals(3, filter.getNumberOfSymbols());
        assertTrue(filter.accept("AAPL"));
        assertTrue(filter.accept("IBM"));
        assertTrue(filter.accept(LONG_SYMBOL));
        assertTrue(filter.accept("AAPL{=d}"));
        assertFalse(filter.accept("MSFT"));
        assertFalse(filter.accept(LONG_SYMBOL + "4"));
        assertEquals(time, filter.getLastModified());
        assertTrue(filter.getLastLoaded() > 0);
        assertTrue(filter.getLastChecked() > 0);
        assertFalse(filter.isDynamic());
        assertEquals(0, filter.getUpdateMillis());
    }

    @Test
    public void bareAddressMayHaveOptions() {
        // With the separators of the platform: the backslashes of Windows stay as they are.
        assertEquals(3, IpfSymbolFilter.create(file.getAbsolutePath()).getNumberOfSymbols());

        final IpfSymbolFilter dynamic = IpfSymbolFilter.create(file.getAbsolutePath() + ",update=1h");

        assertEquals(3, dynamic.getNumberOfSymbols());
        assertTrue(dynamic.isDynamic());
        assertEquals(3600_000, dynamic.getUpdateMillis());
        assertEquals("ipf[a\\\\b.ipf,update=1h]", IpfSymbolFilter.toFullSpec(" a\\b.ipf,update=1h "));
        assertEquals("ipf[a\\,b.ipf]", IpfSymbolFilter.toFullSpec("ipf[a\\,b.ipf]"));
    }

    @Test
    public void updateReadsChangedSource() throws Exception {
        final IpfSymbolFilter filter = IpfSymbolFilter.create(spec + "]");
        final long checked = filter.getLastChecked();

        filter.update(); // not changed
        assertEquals(3, filter.getNumberOfSymbols());
        assertTrue(filter.getLastChecked() > checked);

        write("MSFT");
        filter.update();

        assertEquals(1, filter.getNumberOfSymbols());
        assertEquals(time, filter.getLastModified());
        assertTrue(filter.accept("MSFT"));
        assertFalse(filter.accept("AAPL"));

        write("MSFT", "IBM");
        filter.forceUpdate();
        filter.forceUpdate(); // the same symbols

        assertEquals(2, filter.getNumberOfSymbols());
        assertEquals(time, filter.getLastModified());
    }

    @Test
    public void failedUpdateKeepsTheSymbols() throws Exception {
        final IpfSymbolFilter filter = IpfSymbolFilter.create(spec + "]");
        Files.delete(file.toPath());

        assertThrows(IOException.class, filter::update);
        assertThrows(IOException.class, filter::forceUpdate);
        assertEquals(3, filter.getNumberOfSymbols());

        write("MSFT");
        filter.update();
        assertEquals(1, filter.getNumberOfSymbols());
    }

    @Test
    public void onlyDynamicFiltersOfOneSpecificationShareUpdates() throws Exception {
        final IpfSymbolFilter dynamic = IpfSymbolFilter.create(spec + ",update=1h]");
        final IpfSymbolFilter sameDynamic = IpfSymbolFilter.create(spec + ",update=1h]");
        final IpfSymbolFilter constant = IpfSymbolFilter.create(spec + "]");
        final IpfSymbolFilter sameConstant = IpfSymbolFilter.create(spec + "]");

        write("MSFT");
        dynamic.forceUpdate();
        constant.forceUpdate();

        assertEquals(1, sameDynamic.getNumberOfSymbols());
        assertEquals(3, sameConstant.getNumberOfSymbols());
    }

    @Test
    public void skippedUpdateOfScheduleIsNoFailure() throws Exception {
        final IpfSymbolFilter filter =
                IpfSymbolFilter.create(spec + ",update=1h,schedule=" + ALWAYS_TRADING + "]");
        Files.delete(file.toPath());

        filter.update();
        assertThrows(IOException.class, filter::forceUpdate);
        assertEquals(3, filter.getNumberOfSymbols());
    }

    @Test
    public void refusesBadSpecifications() {
        assertThrows(IllegalArgumentException.class, () -> IpfSymbolFilter.create(null));
        assertThrows(IllegalArgumentException.class, () -> IpfSymbolFilter.create(""));
        assertThrows(IllegalArgumentException.class, () -> IpfSymbolFilter.create("ipf[]"));
        assertThrows(RuntimeException.class, () -> IpfSymbolFilter.create(spec));
        assertThrows(RuntimeException.class, () -> IpfSymbolFilter.create(spec + ",nosuch=1]"));
        assertThrows(RuntimeException.class, () -> IpfSymbolFilter.create(spec + ",schedule=" + ALWAYS_TRADING + "]"));
        assertThrows(RuntimeException.class, () -> IpfSymbolFilter.create(file.getAbsolutePath() + ".missing"));
    }

    @Test(timeout = 10_000)
    public void badScheduleFailsEachTime() {
        // QD would register a filter that never ends its loading and hang the second call.
        for (int i = 0; i < 2; i++) {
            assertThrows(RuntimeException.class,
                    () -> IpfSymbolFilter.create(spec + ",update=1h,schedule=nosuch(]"));
            assertThrows(RuntimeException.class, () -> IpfSymbolFilter.create(spec + ",update=1h,schedule=nosuch]"));
        }
    }

    @Test(timeout = 10_000)
    public void failedCreationOfDynamicFilterLeavesNothingBehind() throws Exception {
        // An IOException: QD would repeat the old error after the file has come.
        Files.delete(file.toPath());
        assertThrows(RuntimeException.class, () -> IpfSymbolFilter.create(spec + ",update=1h]"));
        write("IBM");
        assertEquals(1, IpfSymbolFilter.create(spec + ",update=1h]").getNumberOfSymbols());

        // Another exception (the trading hours of a profile): QD would wait for the failed filter forever.
        Files.writeString(file.toPath(), "#STOCK::=TYPE,SYMBOL,TRADING_HOURS\nSTOCK,IBM,nosuch()\n##COMPLETE\n");
        final String hoursOfProfiles = spec + ",update=2h,schedule=]";
        assertThrows(RuntimeException.class, () -> IpfSymbolFilter.create(hoursOfProfiles));
        assertThrows(RuntimeException.class, () -> IpfSymbolFilter.create(hoursOfProfiles));
        write("IBM", "MSFT");
        assertEquals(2, IpfSymbolFilter.create(hoursOfProfiles).getNumberOfSymbols());

        final String badPort = "ipf[http://127.0.0.1:80800/all.ipf,update=1h]";
        assertThrows(RuntimeException.class, () -> IpfSymbolFilter.create(badPort));
        assertThrows(RuntimeException.class, () -> IpfSymbolFilter.create(badPort));
    }

    @Test(timeout = 20_000)
    public void concurrentCreationsAndUpdatesOfOneSpecification() throws Exception {
        final ExecutorService executor = Executors.newFixedThreadPool(8);

        try {
            final String bad = spec + ".missing,update=1h]";
            final List<Future<?>> tasks = new ArrayList<>();

            for (int i = 0; i < 40; i++) {
                tasks.add(executor.submit(
                        () -> assertThrows(RuntimeException.class, () -> IpfSymbolFilter.create(bad))));
                tasks.add(executor.submit(() -> {
                    final IpfSymbolFilter filter = IpfSymbolFilter.create(spec + ",update=3h]");
                    filter.forceUpdate();
                    filter.update();
                    assertEquals(3, filter.getNumberOfSymbols());

                    return null;
                }));
            }

            for (final Future<?> task : tasks) {
                task.get();
            }
        } finally {
            executor.shutdownNow();
        }
    }

    // The clock may step back between two updates; the second one must not get the check time of the first one.
    @Test(timeout = 10_000)
    public void updateWaitsForLaterTimeOfSteppingClock() {
        assertEquals(1002, timeAfterWait(1000, 1000, 1000, 1001, 1002));
        assertEquals(1002, timeAfterWait(1000, 999, 1000, 999, 1001, 1000, 1002));
        assertEquals(1003, timeAfterWait(1000, 991, 999, 1003));
        // No wait: the time is far enough, or the clock was set back.
        assertEquals(5000, timeAfterWait(1000, 5000, 5001));
        assertEquals(500, timeAfterWait(1000, 500, 1002));
    }

    // The time of the clock, with the given readings, when the wait after the check time ends.
    private static long timeAfterWait(final long checked, final long... readings) {
        final AtomicInteger next = new AtomicInteger();

        IpfSymbolFilter.awaitAfter(checked, () -> readings[next.getAndIncrement()]);

        return readings[next.get() - 1];
    }

    @Test
    public void credentialsOfTheAddressAreMasked() {
        // A port that nothing listens on.
        for (final String address : new String[]{"http://john:secret@127.0.0.1:1/all.ipf",
                "ipf[http://john:secret@127.0.0.1:1/all.ipf]",
                "http://127.0.0.1:1/all.ipf,user=john,password=secret"}) {
            final RuntimeException e = assertThrows(RuntimeException.class, () -> IpfSymbolFilter.create(address));
            final String message = CredentialMasker.maskedMessage(e);

            assertFalse(message, message.contains("secret"));
            assertTrue(message, message.contains("127.0.0.1:1/all.ipf"));
        }
    }

    // Each write moves the time of the file forward: an update compares the last modified times.
    private void write(final String... symbols) throws IOException {
        final StringBuilder text = new StringBuilder("#STOCK::=TYPE,SYMBOL\n");

        for (final String symbol : symbols) {
            text.append("STOCK,").append(symbol).append('\n');
        }

        Files.writeString(file.toPath(), text.append("##COMPLETE\n"));
        time += 10_000;
        Files.setLastModifiedTime(file.toPath(), FileTime.fromMillis(time));
    }
}