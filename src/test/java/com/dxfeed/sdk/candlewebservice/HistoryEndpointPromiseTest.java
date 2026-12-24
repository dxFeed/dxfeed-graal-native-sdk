// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.candlewebservice;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.junit.Assert.fail;

import com.dxfeed.event.candle.Candle;
import com.dxfeed.promise.Promise;
import com.dxfeed.promise.PromiseException;
import com.dxfeed.sdk.candlewebservice.HistoryEndpoint.Compression;
import com.dxfeed.sdk.candlewebservice.HistoryEndpoint.Format;
import com.dxfeed.sdk.candlewebservice.HistoryEndpointTest.TestServer;
import com.dxfeed.sdk.http.ConnectionAbort;
import com.dxfeed.sdk.javac.InPlaceExecutor;
import com.dxfeed.sdk.system.IsolateResources;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.lang.reflect.Field;
import java.net.ProtocolException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Set;
import java.util.concurrent.CancellationException;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.RejectedExecutionException;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;
import org.junit.After;
import org.junit.Test;

/**
 * {@link HistoryEndpoint#getTimeSeriesPromise}: the result, the cancel that closes the connection at every stage, the
 * executors and the shutdown of the isolate's resources.
 */
public class HistoryEndpointPromiseTest {

    private static final String TWO_CANDLES = "==STREAM_DATA\r\n"
            + "=Candle\tEventSymbol\tTime\tSequence\tCount\tOpen\tHigh\tLow\tClose\tVolume\r\n"
            + "Candle\tAAPL{=d}\t20260101-000000+0000\t0\t1\t10\t12\t9\t11\t100\r\n"
            + "Candle\tAAPL{=d}\t20260102-000000+0000\t0\t1\t11\t13\t10\t12\t200\r\n";

    private static final long FROM = 1767225600000L; // 2026-01-01T00:00:00Z
    private static final long TO = 1767398400000L; // 2026-01-03T00:00:00Z
    private static final long CLOSE_MILLIS = 1000;

    private final List<AutoCloseable> resources = new ArrayList<>();

    @After
    public void tearDown() throws Exception {
        for (final AutoCloseable resource : resources) {
            resource.close();
        }
    }

    @Test
    public void promiseResultEqualsSynchronousResult() throws Exception {
        final HistoryEndpoint endpoint = textEndpoint(server(TestServer.answering(TWO_CANDLES))).build();

        final List<Candle> synchronous = endpoint.getTimeSeries(Candle.class, "AAPL{=d}", FROM, TO);
        final List<Candle> promised = endpoint.getTimeSeriesPromise(Candle.class, "AAPL{=d}", FROM, TO)
                .await(5, TimeUnit.SECONDS);

        assertEquals(2, promised.size());
        assertEquals(synchronous.toString(), promised.toString());
    }

    @Test
    public void defaultPoolRunsRequestAndHandlers() throws Exception {
        // The server answers only after whenDone: a handler added to a promise that is already done runs in the thread
        // that adds it, not in the pool.
        final TestServer server = server(TestServer.answering(TWO_CANDLES).holdingAnswers());
        final HistoryEndpoint endpoint = textEndpoint(server).withExecutor(null).build();
        final AtomicReference<String> handlerThread = new AtomicReference<>();
        final CountDownLatch handled = new CountDownLatch(1);

        final Promise<List<Candle>> promise = endpoint.getTimeSeriesPromise(Candle.class, "AAPL{=d}", FROM, TO);
        promise.whenDone(done -> {
            handlerThread.set(Thread.currentThread().getName());
            handled.countDown();
        });
        server.releaseAnswers();

        assertTrue(handled.await(5, TimeUnit.SECONDS));
        assertTrue(promise.hasResult());
        assertTrue(handlerThread.get(), handlerThread.get().startsWith("HistoryEndpoint-"));
    }

    @Test
    public void cancelClosesConnectionToSilentServer() throws Exception {
        final TestServer server = server(TestServer.silent());
        final Promise<List<Candle>> promise = textEndpoint(server).withReadTimeout(0).build()
                .getTimeSeriesPromise(Candle.class, "AAPL", FROM, TO);

        server.takeQuery();
        Thread.sleep(200);
        promise.cancel();

        assertTrue(promise.isCancelled());
        assertTrue("The connection was not closed", server.clientClosedWithin(CLOSE_MILLIS));
    }

    @Test
    public void abortCanCloseHttpConnections() {
        // The surefire argLine opens the JDK as the build arguments of native-image do.
        assertTrue(ConnectionAbort.closesHttpConnections());
    }

    @Test
    public void cancelClosesHttpsConnectionInTlsHandshake() throws Exception {
        final TestServer server = server(TestServer.mute());
        final Promise<List<Candle>> promise = HistoryEndpoint.newBuilder()
                .withAddress(server.address().replace("http://", "https://")).withReadTimeout(0).build()
                .getTimeSeriesPromise(Candle.class, "AAPL", FROM, TO);

        final long deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(5);

        while (server.connections() == 0 && System.nanoTime() < deadline) {
            Thread.sleep(10);
        }

        assertEquals(1, server.connections());
        // The client sent its hello and waits for the answer of the server.
        Thread.sleep(200);
        assertFalse(promise.isDone());

        promise.cancel();

        assertTrue(promise.isCancelled());
        assertTrue("The connection was not closed", server.clientClosedWithin(CLOSE_MILLIS));
    }

    @Test
    public void promiseFollowsRedirect() throws Exception {
        final TestServer target = server(TestServer.answering(TWO_CANDLES));
        final TestServer redirect = server(TestServer.redirecting(target));

        final List<Candle> candles = textEndpoint(redirect).build()
                .getTimeSeriesPromise(Candle.class, "AAPL{=d}", FROM, TO).await(5, TimeUnit.SECONDS);

        assertEquals(2, candles.size());
        assertEquals("AAPL{=d}", redirect.takeQuery().get("symbols"));
        assertEquals("AAPL{=d}", target.takeQuery().get("symbols"));
    }

    @Test
    public void redirectToAnotherPortDropsCredentials() throws Exception {
        final TestServer target = server(TestServer.answering(TWO_CANDLES));
        final TestServer redirect = server(TestServer.redirecting(target));

        textEndpoint(redirect).withAuthToken("secret").build()
                .getTimeSeriesPromise(Candle.class, "AAPL{=d}", FROM, TO).await(5, TimeUnit.SECONDS);

        assertEquals("Bearer secret", redirect.takeAuthorization());
        // As the JDK does: the credentials do not go to another host or port.
        assertEquals("", target.takeAuthorization());
    }

    @Test
    public void cancelClosesConnectionAfterRedirect() throws Exception {
        final TestServer target = server(TestServer.silent());
        final Promise<List<Candle>> promise = textEndpoint(server(TestServer.redirecting(target))).withReadTimeout(0)
                .build().getTimeSeriesPromise(Candle.class, "AAPL", FROM, TO);

        target.takeQuery();
        Thread.sleep(200);
        promise.cancel();

        assertTrue(promise.isCancelled());
        assertTrue("The connection was not closed", target.clientClosedWithin(CLOSE_MILLIS));
    }

    @Test
    public void tooManyRedirectsFailThePromise() throws Exception {
        // A server that redirects to itself.
        final TestServer loop = server(TestServer.redirectingToItself());
        final Promise<List<Candle>> promise = textEndpoint(loop).build()
                .getTimeSeriesPromise(Candle.class, "AAPL", FROM, TO);

        try {
            promise.await(5, TimeUnit.SECONDS);
            fail("The redirects of a server that redirects to itself ended");
        } catch (final PromiseException expected) {
            assertTrue(String.valueOf(expected.getCause()), expected.getCause() instanceof ProtocolException);
        }

        assertEquals(21, loop.connections());
    }

    @Test
    public void awaitTimeoutCancelsAndClosesConnection() throws Exception {
        final TestServer server = server(TestServer.silent());
        final Promise<List<Candle>> promise = textEndpoint(server).withReadTimeout(0).build()
                .getTimeSeriesPromise(Candle.class, "AAPL", FROM, TO);

        try {
            promise.await(300, TimeUnit.MILLISECONDS);
            fail("The promise of a silent server completed");
        } catch (final CancellationException expected) {
            // The timeout cancelled the promise.
        }

        assertTrue(promise.isCancelled());
        assertTrue("The connection was not closed", server.clientClosedWithin(CLOSE_MILLIS));
    }

    @Test
    public void cancelOfStalledTextBodyReturnsAtOnceAndClosesConnection() throws Exception {
        final byte[] body = TWO_CANDLES.getBytes(StandardCharsets.UTF_8);

        checkCancelOfStalledBody(TestServer.stalling(body, 0), Compression.NONE);
        checkCancelOfStalledBody(TestServer.stalling(body, body.length / 2), Compression.NONE);
    }

    @Test
    public void cancelOfStalledZipBodyClosesConnection() throws Exception {
        final byte[] zip = zip(TWO_CANDLES);

        checkCancelOfStalledBody(TestServer.stalling(zip, zip.length / 2), Compression.ZIP);
    }

    private void checkCancelOfStalledBody(final TestServer stalling, final Compression compression)
            throws Exception {
        final TestServer server = server(stalling);
        final Promise<List<Candle>> promise = textEndpoint(server).withCompression(compression).withReadTimeout(0)
                .build().getTimeSeriesPromise(Candle.class, "AAPL{=d}", FROM, TO);

        server.takeQuery();
        Thread.sleep(200);

        final long start = System.nanoTime();
        promise.cancel();
        final long cancelMillis = TimeUnit.NANOSECONDS.toMillis(System.nanoTime() - start);

        // It does not wait for the read: well under the read of a stalled body, with room for a loaded machine.
        assertTrue("The cancel took " + cancelMillis + " ms", cancelMillis < 500);
        assertTrue("The connection was not closed", server.clientClosedWithin(CLOSE_MILLIS));
    }

    @Test
    public void cancelledRequestFreesThreadOfExecutor() throws Exception {
        final ExecutorService executor = executor(Executors.newSingleThreadExecutor());
        final TestServer silent = server(TestServer.silent());
        final Promise<List<Candle>> first = textEndpoint(silent).withReadTimeout(0).withExecutor(executor).build()
                .getTimeSeriesPromise(Candle.class, "AAPL", FROM, TO);

        silent.takeQuery();
        first.cancel();

        final List<Candle> second = textEndpoint(server(TestServer.answering(TWO_CANDLES))).withExecutor(executor)
                .build().getTimeSeriesPromise(Candle.class, "AAPL{=d}", FROM, TO).await(5, TimeUnit.SECONDS);

        assertEquals(2, second.size());
    }

    @Test
    public void requestCancelledBeforeItsTaskStartsMakesNoConnection() throws Exception {
        final ExecutorService executor = executor(Executors.newSingleThreadExecutor());
        final CountDownLatch release = new CountDownLatch(1);
        final TestServer server = server(TestServer.answering(TWO_CANDLES));

        executor.execute(() -> awaitUninterruptibly(release));

        final Promise<List<Candle>> promise = textEndpoint(server).withExecutor(executor).build()
                .getTimeSeriesPromise(Candle.class, "AAPL{=d}", FROM, TO);
        promise.cancel();
        release.countDown();
        executor.submit(() -> null).get(5, TimeUnit.SECONDS);

        assertTrue(promise.isCancelled());
        assertEquals(0, server.connections());
    }

    @Test
    public void inPlaceExecutorRunsRequestWhenTasksAreProcessed() throws Exception {
        final InPlaceExecutor executor = new InPlaceExecutor();
        final TestServer server = server(TestServer.answering(TWO_CANDLES));
        final HistoryEndpoint endpoint = textEndpoint(server).withExecutor(executor).build();

        final Promise<List<Candle>> promise = endpoint.getTimeSeriesPromise(Candle.class, "AAPL{=d}", FROM, TO);
        Thread.sleep(200);

        assertFalse(promise.isDone());
        assertEquals(0, server.connections());

        executor.processAllPendingTasks();

        assertTrue(promise.hasResult());
        assertEquals(2, promise.getResult().size());

        final Promise<List<Candle>> cancelled = endpoint.getTimeSeriesPromise(Candle.class, "AAPL{=d}", FROM, TO);
        cancelled.cancel();
        executor.processAllPendingTasks();

        assertTrue(cancelled.isCancelled());
        assertEquals(1, server.connections());
    }

    @Test
    public void rejectedTaskCompletesPromiseExceptionally() throws Exception {
        final Promise<List<Candle>> promise = textEndpoint(server(TestServer.answering(TWO_CANDLES)))
                .withExecutor(task -> {
                    throw new RejectedExecutionException("rejected by the test");
                })
                .build().getTimeSeriesPromise(Candle.class, "AAPL{=d}", FROM, TO);

        assertTrue(promise.hasException());
        assertTrue(promise.getException() instanceof RejectedExecutionException);
    }

    @Test
    public void httpErrorCompletesPromiseExceptionally() throws Exception {
        final Promise<List<Candle>> promise = textEndpoint(server(TestServer.failing(500))).build()
                .getTimeSeriesPromise(Candle.class, "AAPL{=d}", FROM, TO);

        try {
            promise.await(5, TimeUnit.SECONDS);
            fail("The request of an HTTP error succeeded");
        } catch (final PromiseException expected) {
            assertTrue(String.valueOf(expected.getCause()), expected.getCause() instanceof IOException);
        }

        assertTrue(promise.hasException());
    }

    @Test
    public void manyCancelledRequestsLeaveNothingBehind() throws Exception {
        final TestServer server = server(TestServer.answering(TWO_CANDLES));
        final HistoryEndpoint endpoint = textEndpoint(server).build();
        final List<Promise<List<Candle>>> promises = new ArrayList<>();

        for (int i = 0; i < 1000; i++) {
            final Promise<List<Candle>> promise = endpoint.getTimeSeriesPromise(Candle.class, "AAPL{=d}", FROM, TO);

            if (i % 3 != 0) {
                Thread.yield();
            }

            promise.cancel();
            promises.add(promise);
        }

        // A request may have ended before its cancel, which then does nothing.
        final List<Promise<List<Candle>>> cancelled = new ArrayList<>();

        for (final Promise<List<Candle>> promise : promises) {
            assertTrue(promise.isCancelled() || promise.hasResult());

            if (promise.isCancelled()) {
                cancelled.add(promise);
            }
        }

        // The pool is free: a new request completes.
        assertEquals(2, endpoint.getTimeSeriesPromise(Candle.class, "AAPL{=d}", FROM, TO)
                .await(10, TimeUnit.SECONDS).size());

        // The requests have ended meanwhile: a result or a failure that arrived after the cancel was dropped.
        for (final Promise<List<Candle>> promise : cancelled) {
            assertTrue(promise.isCancelled());
            assertFalse(promise.hasResult());
        }
        assertNoRegisteredRequests();
    }

    @Test
    public void closeAllCancelsRequestsInFlight() throws Exception {
        final TestServer server = server(TestServer.silent());
        final Promise<List<Candle>> promise = textEndpoint(server).withReadTimeout(0).build()
                .getTimeSeriesPromise(Candle.class, "AAPL", FROM, TO);

        server.takeQuery();
        IsolateResources.closeAllAndAwaitTermination();

        assertTrue(promise.isCancelled());
        assertTrue("The connection was not closed", server.clientClosedWithin(CLOSE_MILLIS));
        assertNoRegisteredRequests();
    }

    private TestServer server(final TestServer server) {
        resources.add(server);
        return server;
    }

    private ExecutorService executor(final ExecutorService executor) {
        resources.add(executor::shutdownNow);
        return executor;
    }

    private static HistoryEndpoint.Builder textEndpoint(final TestServer server) {
        return HistoryEndpoint.newBuilder()
                .withAddress(server.address())
                .withFormat(Format.TEXT)
                .withCompression(Compression.NONE);
    }

    private static byte[] zip(final String text) throws IOException {
        final ByteArrayOutputStream bytes = new ByteArrayOutputStream();

        try (ZipOutputStream zip = new ZipOutputStream(bytes)) {
            zip.putNextEntry(new ZipEntry("candles.txt"));
            zip.write(text.getBytes(StandardCharsets.UTF_8));
            zip.closeEntry();
        }

        return bytes.toByteArray();
    }

    private static void awaitUninterruptibly(final CountDownLatch latch) {
        try {
            latch.await();
        } catch (final InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }

    // A promise leaves the registry in a handler that runs after the promise is done, so it may take a moment.
    private static void assertNoRegisteredRequests() throws Exception {
        final Field field = IsolateResources.class.getDeclaredField("REQUESTS");
        field.setAccessible(true);
        final long deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(5);
        int size;

        do {
            synchronized (IsolateResources.class) {
                size = ((Set<?>) field.get(null)).size();
            }

            if (size == 0) {
                return;
            }

            Thread.sleep(10);
        } while (System.nanoTime() < deadline);

        assertEquals("Requests left in the registry", 0, size);
    }
}
