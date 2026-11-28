// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.devexperts.qd.tools;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import com.dxfeed.api.DXEndpoint;
import com.dxfeed.event.market.MarketEvent;
import com.fasterxml.jackson.databind.JsonNode;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.TimeUnit;
import org.HdrHistogram.Histogram;
import org.junit.Test;

/** The summary file and the schedule slip of NetTestApi in the test JVM. */
public class NetTestApiSummaryTest {
    /** One batch every 10 ms at 10k events per second with batches of 100. */
    private static final long BATCH_MILLIS = 10;
    /** A publishing call 5 ms longer than the time of a batch: the slip grows by half a second per second. */
    private static final long THROTTLED_CALL_MILLIS = 15;

    @Test
    public void aThrottledPublisherShowsAGrowingSlip() throws Exception {
        NetTestApiProducerSide side = new NetTestApiProducerSide(NetTestApi.parseArguments("p", ":0", "-S", "100",
            "-r", "*/10k", "--batch", "100", "-s", "1s", "--duration", "4500ms"), new NetTestApi.Stop())
        {
            @Override
            NetTestApiGeneratorThread createGenerator(int index, DXEndpoint endpoint) {
                return new NetTestApiGeneratorThread(index, this, endpoint.getPublisher()) {
                    @Override
                    void publish(List<MarketEvent> batchEvents) {
                        super.publish(batchEvents);
                        try {
                            Thread.sleep(THROTTLED_CALL_MILLIS);
                        } catch (InterruptedException e) {
                            Thread.currentThread().interrupt();
                        }
                    }
                };
            }
        };

        assertNull(side.run());

        String text = side.summary().toJson();
        JsonNode json = NetTestApiChecks.checkSummary(text);
        assertEquals("ok", json.get("status").asText());
        JsonNode slip = json.get("schedule_slip");
        long growth = slip.get("growth_ns_per_s").asLong();
        // (15 - 10) / 15 of each second: about 333 ms per second, far above any scheduling noise.
        assertTrue(text, growth > TimeUnit.MILLISECONDS.toNanos(100));
        assertTrue(text, slip.get("max_ns").asLong() >= slip.get("end_ns").asLong() - BATCH_MILLIS * 1_000_000);
        List<Long> ends = new ArrayList<>();
        boolean endsWithLastInterval = false;
        JsonNode intervals = json.get("intervals");
        for (int i = 0; i < intervals.size(); i++) {
            JsonNode interval = intervals.get(i);
            // The part before the first tick and the part after the last one may be too short for a batch.
            if (interval.get("records").asLong() == 0) {
                continue;
            }
            ends.add(interval.get("slip_end_ns").asLong());
            endsWithLastInterval = i == intervals.size() - 1;
            // The stop cuts the sleep of the last call, which may weigh in a short last interval.
            if (i < intervals.size() - 1) {
                assertTrue(text, interval.get("publish_ns_per_event").asLong() >=
                    TimeUnit.MILLISECONDS.toNanos(THROTTLED_CALL_MILLIS) / 100);
            }
        }
        assertTrue(text, ends.size() >= 2);
        for (int i = 1; i < ends.size(); i++) {
            // The slip of an interval is that of its last started batch. The records of a call cut by the stop may
            // land in a short last interval that starts no batch, so the slip there may repeat the previous one.
            if (endsWithLastInterval && i == ends.size() - 1) {
                assertTrue("the slip does not shrink: " + ends, ends.get(i) >= ends.get(i - 1));
            } else {
                assertTrue("the slip grows: " + ends, ends.get(i) > ends.get(i - 1));
            }
        }
        JsonNode call = json.get("publish_call");
        assertEquals(text, call.get("events").asLong(), call.get("calls").asLong() * 100);
    }

    @Test
    public void withoutARateThereIsNoScheduleAndNoSlip() throws Exception {
        NetTestApiProducerSide side = new NetTestApiProducerSide(NetTestApi.parseArguments("p", ":0", "-S", "10",
            "-s", "1s", "--duration", "2500ms"), new NetTestApi.Stop());

        assertNull(side.run());

        String text = side.summary().toJson();
        JsonNode json = NetTestApiChecks.checkSummary(text);
        assertTrue(text, json.get("schedule_slip").isNull());
        for (JsonNode interval : json.get("intervals")) {
            assertTrue(text, interval.get("slip_max_ns").isNull());
            assertTrue(text, interval.get("slip_end_ns").isNull());
        }
        assertTrue(text, json.get("publish_call").get("calls").asLong() > 0);
        assertTrue(text, json.get("rate").asLong() > 0);
    }

    @Test
    public void theRuntimeHasTheCpuTimeBesideItsPercent() throws Exception {
        NetTestApiProducerSide side = new NetTestApiProducerSide(NetTestApi.parseArguments("p", ":0", "-S", "10",
            "-s", "1s", "--duration", "1500ms"), new NetTestApi.Stop());

        assertNull(side.run());

        String text = side.summary().toJson();
        JsonNode runtime = NetTestApiChecks.checkSummary(text).get("runtime");
        // A producer without a rate keeps a core busy, so both are there; the percent is the CPU time over the run.
        long cpuNanos = runtime.get("cpu_ns").asLong();
        assertTrue(text, cpuNanos > 0);
        assertTrue(text, runtime.get("cpu_percent_mean").isIntegralNumber());
    }

    @Test
    public void theWarmupIntervalsAreLeftOutOfTheTotals() {
        NetTestApiProducerSide side = new NetTestApiProducerSide(NetTestApi.parseArguments("p", ":0", "-S", "10",
            "--warmup", "1s"), new NetTestApi.Stop());
        NetTestApiSummary summary = side.summary();
        summary.started();
        summary.add(interval(true, 100, 5));
        summary.add(interval(false, 300, 7));
        summary.add(interval(false, 600, 9));
        summary.ended();

        JsonNode json;
        try {
            json = NetTestApiChecks.checkSummary(summary.toJson());
        } catch (java.io.IOException e) {
            throw new AssertionError(e);
        }
        assertEquals(1_000, json.get("records").asLong());
        assertEquals(900, json.get("publish_call").get("events").asLong());
        assertEquals(2, json.get("publish_call").get("calls").asLong());
        assertEquals("warmup", json.get("intervals").get(0).get("phase").asText());
        assertEquals("measure", json.get("intervals").get(1).get("phase").asText());
    }

    @Test
    public void theSummaryKeepsThePercentilesOfAnIntervalAndDropsItsHistogram() throws Exception {
        NetTestApiConsumerSide side = new NetTestApiConsumerSide(NetTestApi.parseArguments("c", "127.0.0.1:1", "-S",
            "10", "--warmup", "1s"), new NetTestApi.Stop());
        NetTestApiSummary summary = side.summary();
        summary.started();
        Histogram warmupLags = NetTestApiStatistics.newLagHistogram();
        warmupLags.recordValueWithCount(1_000_000, 100);
        Histogram lags = NetTestApiStatistics.newLagHistogram();
        lags.recordValueWithCount(1_000, 50);
        lags.recordValueWithCount(9_000, 49);
        lags.recordValue(500_000);
        NetTestApiStatistics.Interval warmup = interval(true, 100, 5, 1_000_000, warmupLags);
        // The largest lag lost to the swap of the interval: the records are there, the maximum is not.
        NetTestApiStatistics.Interval measured = interval(false, 100, 6, Long.MIN_VALUE, lags);
        summary.add(warmup);
        summary.add(measured);
        summary.ended();

        assertNull(warmup.histogram);
        assertNull(measured.histogram);
        assertEquals(Long.valueOf(1_000), measured.lagP50);
        assertNotNull(measured.lagP99);
        String text = summary.toJson();
        JsonNode json = NetTestApiChecks.checkSummary(text);
        JsonNode interval = json.get("intervals").get(1);
        assertEquals(text, 1_000, interval.get("lag_p50_ns").asLong());
        assertEquals(text, measured.lagP99.longValue(), interval.get("lag_p99_ns").asLong());
        assertTrue(text, interval.get("lag_max_ns").isNull());
        JsonNode e2e = json.get("e2e_lag");
        assertEquals(text, 100, e2e.get("count").asLong());
        // Only the measured histogram is merged: the warm-up lags of 1 ms are not in it.
        assertTrue(text, e2e.get("p99_ns").asLong() < 1_000_000);
        assertTrue(text, e2e.get("max_ns").isNull());
    }

    @Test
    public void theIntervalOfAnEmptyHistogramHasNoPercentiles() {
        NetTestApiStatistics.Interval interval = interval(false, 0, 1, Long.MIN_VALUE,
            NetTestApiStatistics.newLagHistogram());

        assertNull(interval.lagP50);
        assertNull(interval.lagP99);
    }

    @Test
    public void theIntervalsCoverTheWholeRunAndOnlyTheFullOnesPrintABlock() {
        NetTestApiStatistics.Counter counter = new NetTestApiStatistics.Counter();
        NetTestApiStatistics statistics = new NetTestApiStatistics(NetTestApiStatistics.PRODUCER_LABEL, "NetTest",
            new NetTestApiStatistics.Counter[] {counter}, () -> 1);

        counter.add(5, 0);
        NetTestApiStatistics.Interval first = statistics.tick(false);
        counter.add(7, 0);
        NetTestApiStatistics.Interval second = statistics.tick(false);
        counter.add(3, 0);
        NetTestApiStatistics.Interval last = statistics.tick(true); // much shorter than a second

        // The part before the first tick: counted, not printed.
        assertNull(first.text);
        assertEquals(5, first.records);
        assertNotNull(second.text);
        assertEquals(7, second.records);
        assertEquals(first.endEpochMs, second.startEpochMs);
        // A last interval shorter than the minimum: counted, not printed.
        assertNull(last.text);
        assertEquals(3, last.records);
        assertEquals(second.endEpochMs, last.startEpochMs);
    }

    @Test
    public void aLastIntervalOfASecondPrintsABlockWithoutATickBeforeIt() throws Exception {
        NetTestApiStatistics.Counter counter = new NetTestApiStatistics.Counter();
        NetTestApiStatistics statistics = new NetTestApiStatistics(NetTestApiStatistics.PRODUCER_LABEL, "NetTest",
            new NetTestApiStatistics.Counter[] {counter}, () -> 1);

        counter.add(4, 0);
        Thread.sleep(TimeUnit.NANOSECONDS.toMillis(NetTestApiStatistics.LAST_BLOCK_MIN_NANOS) + 50);
        NetTestApiStatistics.Interval last = statistics.tick(true);

        // A run shorter than the period: its only interval is the last one, printed from the start of the run.
        assertNotNull(last.text);
        assertTrue(last.text, last.text.startsWith("{*NetTestProducerSide-NetTest*} data "));
        assertEquals(4, last.records);
    }

    @Test
    public void theSlipMaximumIsTheOneOfTheMeasuredIntervals() throws Exception {
        NetTestApiSummary summary = rateLimitedSummary();
        summary.started();
        summary.add(slipInterval(true, 1, 900, 900));
        summary.add(slipInterval(false, 2, 100, 50));
        summary.add(slipInterval(false, 3, 200, 150));
        summary.ended();

        String text = summary.toJson();
        JsonNode slip = NetTestApiChecks.checkSummary(text).get("schedule_slip");
        assertEquals(text, 200, slip.get("max_ns").asLong());
        // (150 - 50) ns over the 1 s between the ends of the measured intervals.
        assertEquals(text, 100, slip.get("growth_ns_per_s").asLong());
    }

    @Test
    public void withoutAMeasuredIntervalTheSlipMaximumIsTheOneOfAll() throws Exception {
        NetTestApiSummary summary = rateLimitedSummary();
        summary.started();
        summary.add(slipInterval(true, 1, 900, 900));
        summary.add(slipInterval(true, 2, 300, 300));
        summary.ended();

        String text = summary.toJson();
        JsonNode slip = NetTestApiChecks.checkSummary(text).get("schedule_slip");
        assertEquals(text, 900, slip.get("max_ns").asLong());
        assertTrue(text, slip.get("growth_ns_per_s").isNull());
    }

    @Test
    public void stringsAreEscaped() {
        NetTestApiSummary.Json json = new NetTestApiSummary.Json();
        json.begin().field("a", "q\"b\\n\n\u0001").field("n", null).key("l").value(List.of("x", 1L)).end();

        assertEquals("{\"a\":\"q\\\"b\\\\n\\n\\u0001\",\"n\":null,\"l\":[\"x\",1]}", json.toString());
    }

    // An interval of 1 s with one call of 1 ms.
    private static NetTestApiStatistics.Interval interval(boolean warmup, long records, long index) {
        return interval(warmup, records, index, Long.MIN_VALUE, null);
    }

    private static NetTestApiStatistics.Interval interval(boolean warmup, long records, long index, long maxLag,
        Histogram lags)
    {
        long[] totals = new long[NetTestApiStatistics.Counter.SIZE];
        totals[NetTestApiStatistics.Counter.RECORDS] = records;
        totals[NetTestApiStatistics.Counter.CALLS] = 1;
        totals[NetTestApiStatistics.Counter.CALL_NANOS] = 1_000_000;
        totals[NetTestApiStatistics.Counter.NANOS] = records * 1_000_000;
        long start = 1_763_380_800_000L + index * 1_000;
        return new NetTestApiStatistics.Interval("", start, start + 1_000, 1_000_000_000L, warmup, totals,
            maxLag, lags, null, null, 1);
    }

    // The summary of a producer with a rate and a warm-up, not started.
    private static NetTestApiSummary rateLimitedSummary() {
        return new NetTestApiProducerSide(NetTestApi.parseArguments("p", ":0", "-S", "10", "-r", "*/10k",
            "--warmup", "1s"), new NetTestApi.Stop()).summary();
    }

    // An interval of 1 s with 100 records in one call and the given slips.
    private static NetTestApiStatistics.Interval slipInterval(boolean warmup, long index, long slipMax, long slipEnd) {
        long[] totals = new long[NetTestApiStatistics.Counter.SIZE];
        totals[NetTestApiStatistics.Counter.RECORDS] = 100;
        totals[NetTestApiStatistics.Counter.CALLS] = 1;
        totals[NetTestApiStatistics.Counter.CALL_NANOS] = 1_000_000;
        long start = 1_763_380_800_000L + index * 1_000;
        return new NetTestApiStatistics.Interval("", start, start + 1_000, 1_000_000_000L, warmup, totals,
            Long.MIN_VALUE, null, slipMax, slipEnd, 1);
    }
}
