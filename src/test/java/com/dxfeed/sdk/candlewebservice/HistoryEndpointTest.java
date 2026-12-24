// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.candlewebservice;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;
import static org.junit.Assert.fail;

import com.devexperts.io.URLInputStream;
import com.dxfeed.event.candle.Candle;
import com.dxfeed.sdk.candlewebservice.HistoryEndpoint.Compression;
import com.dxfeed.sdk.candlewebservice.HistoryEndpoint.Format;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.net.URLConnection;
import java.net.URLDecoder;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.time.Instant;
import java.time.ZoneId;
import java.time.format.DateTimeFormatter;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Date;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.TimeZone;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.Callable;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;
import org.junit.After;
import org.junit.Test;

public class HistoryEndpointTest {

    private static final String TWO_CANDLES = "==STREAM_DATA\r\n"
            + "=Candle\tEventSymbol\tTime\tSequence\tCount\tOpen\tHigh\tLow\tClose\tVolume\r\n"
            + "Candle\tAAPL{=d}\t20260101-000000+0000\t0\t1\t10\t12\t9\t11\t100\r\n"
            + "Candle\tAAPL{=d}\t20260102-000000+0000\t0\t1\t11\t13\t10\t12\t200\r\n";

    private static final long FROM = 1767225600000L; // 2026-01-01T00:00:00Z
    private static final long TO = 1767398400000L; // 2026-01-03T00:00:00Z

    private TestServer server;

    @After
    public void tearDown() throws IOException {
        if (server != null) {
            server.close();
        }
    }

    @Test
    public void symbolWithAmpersandAndSpaceIsEncoded() throws Exception {
        server = TestServer.answering("");

        textEndpoint(server.address()).build().getTimeSeries(Candle.class, "A&B C", FROM, TO);

        final Map<String, String> query = server.takeQuery();
        assertEquals("A&B C", query.get("symbols"));
        assertEquals("Candle", query.get("records"));
        assertEquals("text", query.get("format"));
        assertEquals("none", query.get("compression"));
    }

    @Test
    public void specialSymbolsArriveUnchanged() throws Exception {
        server = TestServer.answering("");
        final HistoryEndpoint endpoint = textEndpoint(server.address()).build();

        for (final String symbol : Arrays.asList("AAPL{=d,price=mark}", "+", "#", "%", "a=b", "x,y")) {
            endpoint.getTimeSeries(Candle.class, symbol, FROM, TO);

            assertEquals(symbol, server.takeQuery().get("symbols"));
        }
    }

    @Test
    public void symbolsAreJoinedWithLiteralComma() throws Exception {
        final HistoryEndpoint endpoint = textEndpoint("http://127.0.0.1:1/candles").build();

        final String address = endpoint.getFullAddress(Candle.class,
                new ArrayList<>(Arrays.asList("A,B", "C D")), FROM, TO);
        final String symbols = rawQuery(address).get("symbols");
        final Set<String> decoded = new HashSet<>();

        for (final String part : symbols.split(",")) {
            decoded.add(URLDecoder.decode(part, StandardCharsets.UTF_8));
        }

        assertEquals(new HashSet<>(Arrays.asList("A,B", "C D")), decoded);
    }

    @Test
    public void yearPast9999HasNoSign() {
        final HistoryEndpoint endpoint = textEndpoint("http://127.0.0.1:1/candles").build();
        // The format the service got from SimpleDateFormat before the requests stopped sharing one.
        final SimpleDateFormat legacy = new SimpleDateFormat("yyyyMMdd-HHmmss");
        legacy.setTimeZone(TimeZone.getDefault());

        final long year10000 = 253402300800000L; // 10000-01-01T00:00:00Z

        final Map<String, String> query = rawQuery(
                endpoint.getFullAddress(Candle.class, new ArrayList<>(List.of("AAPL")), year10000, Long.MAX_VALUE));

        assertEquals(legacy.format(new Date(year10000)), query.get("start"));
        // Only the date: in a zone with summer time java.util.TimeZone stops applying it this far out (year 292278994)
        // and java.time keeps it, so the hour may differ by one. August 17 UTC stays in August in every zone.
        final String stop = query.get("stop");
        assertTrue(stop, stop.matches("29227899408\\d\\d-\\d{6}"));
    }

    @Test
    public void unsetAddressDoesNotFailInQuery() {
        final HistoryEndpoint endpoint = textEndpoint(null).build();

        final String address = endpoint.getFullAddress(Candle.class, new ArrayList<>(List.of("AAPL")), FROM, TO);

        assertTrue(address, address.startsWith("null?records=Candle&"));
    }

    @Test
    public void addressWithQueryGetsParametersAfterAmpersand() throws Exception {
        server = TestServer.answering("");

        textEndpoint(server.address() + "?x=1").build().getTimeSeries(Candle.class, "AAPL", FROM, TO);

        final Map<String, String> query = server.takeQuery();
        assertEquals("1", query.get("x"));
        assertEquals("AAPL", query.get("symbols"));
    }

    @Test
    public void datesUseServiceFormatInProcessZone() throws Exception {
        server = TestServer.answering("");

        textEndpoint(server.address()).build().getTimeSeries(Candle.class, "AAPL", FROM, TO);

        final Map<String, String> query = server.takeQuery();
        assertEquals(serviceDate(FROM), query.get("start"));
        assertEquals(serviceDate(TO), query.get("stop"));
    }

    @Test
    public void textBodyIsParsedIntoCandles() throws Exception {
        server = TestServer.answering(TWO_CANDLES);

        final List<Candle> candles = textEndpoint(server.address()).build()
                .getTimeSeries(Candle.class, "AAPL{=d}", FROM, TO);

        assertEquals(2, candles.size());
        assertEquals("AAPL{=d}", candles.get(0).getEventSymbol().toString());
        assertEquals(FROM, candles.get(0).getTime());
        assertEquals(11, candles.get(0).getClose(), 0);
        assertEquals(FROM + TimeUnit.DAYS.toMillis(1), candles.get(1).getTime());
        assertEquals(200, candles.get(1).getVolume(), 0);
    }

    @Test
    public void readTimeoutFailsRequestToSilentServer() throws Exception {
        server = TestServer.silent();
        final HistoryEndpoint endpoint = textEndpoint(server.address()).withReadTimeout(300).build();
        final long start = System.nanoTime();

        try {
            endpoint.getTimeSeries(Candle.class, "AAPL", FROM, TO);
            fail("The request to a silent server succeeded");
        } catch (final SocketTimeoutException expected) {
            // The read timeout expired.
        }

        final long elapsed = TimeUnit.NANOSECONDS.toMillis(System.nanoTime() - start);
        assertTrue("The read timeout of 300 ms took " + elapsed + " ms", elapsed < 2000);
    }

    @Test
    public void zeroReadTimeoutWaitsForSlowServer() throws Exception {
        server = TestServer.answeringAfter(TWO_CANDLES, 1000);

        final List<Candle> candles = textEndpoint(server.address()).withReadTimeout(0).build()
                .getTimeSeries(Candle.class, "AAPL{=d}", FROM, TO);

        assertEquals(2, candles.size());
    }

    @Test
    public void timeoutsAreAppliedToConnection() throws Exception {
        final URLConnection connection = textEndpoint("http://127.0.0.1:1/candles")
                .withConnectTimeout(1234).withReadTimeout(5678).build()
                .openConnection("http://127.0.0.1:1/candles");

        assertEquals(1234, connection.getConnectTimeout());
        assertEquals(5678, connection.getReadTimeout());
    }

    @Test
    public void unsetTimeoutsKeepQdValues() throws Exception {
        final URLConnection qd = URLInputStream.openConnection("http://127.0.0.1:1/candles");
        final URLConnection connection = textEndpoint("http://127.0.0.1:1/candles").build()
                .openConnection("http://127.0.0.1:1/candles");

        assertEquals(qd.getConnectTimeout(), connection.getConnectTimeout());
        assertEquals(qd.getReadTimeout(), connection.getReadTimeout());
        assertTrue(connection.getConnectTimeout() > 0);
        assertTrue(connection.getReadTimeout() > 0);
    }

    @Test(expected = IllegalArgumentException.class)
    public void negativeReadTimeoutIsRejected() {
        HistoryEndpoint.newBuilder().withReadTimeout(-1);
    }

    @Test(expected = IllegalArgumentException.class)
    public void negativeConnectTimeoutIsRejected() {
        HistoryEndpoint.newBuilder().withConnectTimeout(-1);
    }

    @Test
    public void concurrentRequestsSendTheirOwnDates() throws Exception {
        server = TestServer.answering("");
        final HistoryEndpoint endpoint = textEndpoint(server.address()).build();
        final int threads = 8;
        final ExecutorService executor = Executors.newFixedThreadPool(threads);

        try {
            final List<Future<?>> futures = new ArrayList<>();
            final Set<String> expected = new HashSet<>();

            for (int i = 0; i < threads; i++) {
                final long from = FROM + TimeUnit.HOURS.toMillis(i * 25L + 1) + i * 1000L;
                final long to = from + TimeUnit.MINUTES.toMillis(i + 1);

                expected.add(serviceDate(from) + "/" + serviceDate(to));
                futures.add(executor.submit((Callable<Object>) () ->
                        endpoint.getTimeSeries(Candle.class, "AAPL", from, to)));
            }

            for (final Future<?> future : futures) {
                future.get(10, TimeUnit.SECONDS);
            }

            final Set<String> received = new HashSet<>();

            for (int i = 0; i < threads; i++) {
                final Map<String, String> query = server.takeQuery();
                received.add(query.get("start") + "/" + query.get("stop"));
            }

            assertEquals(expected, received);
        } finally {
            executor.shutdownNow();
        }
    }

    private static HistoryEndpoint.Builder textEndpoint(final String address) {
        return HistoryEndpoint.newBuilder()
                .withAddress(address)
                .withFormat(Format.TEXT)
                .withCompression(Compression.NONE);
    }

    private static String serviceDate(final long millis) {
        return DateTimeFormatter.ofPattern("yyyyMMdd-HHmmss").withZone(ZoneId.systemDefault())
                .format(Instant.ofEpochMilli(millis));
    }

    // The query parameters of an address, still encoded.
    private static Map<String, String> rawQuery(final String address) {
        final Map<String, String> result = new HashMap<>();

        for (final String parameter : address.substring(address.indexOf('?') + 1).split("&")) {
            final int eq = parameter.indexOf('=');
            result.put(parameter.substring(0, eq), parameter.substring(eq + 1));
        }

        return result;
    }

    /**
     * An HTTP server on a loopback port: it answers every request with the same status and body (after a delay), or
     * sends only a part of the body and stalls, or never answers. It keeps the decoded query parameters of each
     * request, counts the connections and reports when the client closes a connection it stalls on. All its threads are
     * daemons.
     */
    public static final class TestServer implements AutoCloseable {

        private final ServerSocket serverSocket;
        private final int status;
        private final byte[] body; // null: never answers
        private final int sentBytes; // the bytes of the body sent before it stalls; body.length: all of them
        private final long delayMillis;
        private final boolean mute; // reads nothing and never answers
        private final String location; // the address of the Location header of the answer ("": its own), or null
        private final BlockingQueue<Map<String, String>> queries = new LinkedBlockingQueue<>();
        private final BlockingQueue<String> authorizations = new LinkedBlockingQueue<>(); // "" for none
        private final BlockingQueue<Long> clientCloses = new LinkedBlockingQueue<>();
        private final AtomicInteger connections = new AtomicInteger();
        private final List<Socket> sockets = new ArrayList<>();
        private volatile CountDownLatch answerGate = new CountDownLatch(0); // see holdingAnswers()

        public static TestServer answering(final String body) throws IOException {
            return answeringAfter(body, 0);
        }

        public static TestServer answeringAfter(final String body, final long delayMillis) throws IOException {
            final byte[] bytes = body.getBytes(StandardCharsets.UTF_8);
            return new TestServer(200, bytes, bytes.length, delayMillis, false, null);
        }

        public static TestServer failing(final int status) throws IOException {
            return new TestServer(status, new byte[0], 0, 0, false, null);
        }

        // Sends the headers of the whole body and its first `sentBytes` bytes, then sends nothing more.
        public static TestServer stalling(final byte[] body, final int sentBytes) throws IOException {
            return new TestServer(200, body, sentBytes, 0, false, null);
        }

        public static TestServer silent() throws IOException {
            return new TestServer(200, null, 0, 0, false, null);
        }

        // Accepts a connection and never reads or sends a byte: a TLS client waits for the handshake.
        public static TestServer mute() throws IOException {
            return new TestServer(200, null, 0, 0, true, null);
        }

        // Answers every request with 302 to the address of `target`, the query of the request kept.
        public static TestServer redirecting(final TestServer target) throws IOException {
            return new TestServer(302, new byte[0], 0, 0, false, target.address());
        }

        // Answers every request with 302 to its own address: a client that follows the redirects never ends.
        public static TestServer redirectingToItself() throws IOException {
            return new TestServer(302, new byte[0], 0, 0, false, "");
        }

        private TestServer(final int status, final byte[] body, final int sentBytes, final long delayMillis,
                final boolean mute, final String location) throws IOException {
            this.status = status;
            this.body = body;
            this.sentBytes = sentBytes;
            this.delayMillis = delayMillis;
            this.mute = mute;
            this.location = location;
            serverSocket = new ServerSocket(0, 50, InetAddress.getLoopbackAddress());
            startDaemon(this::acceptLoop, "HistoryEndpointTest-server");
        }

        /** Holds every answer until {@link #releaseAnswers()} (5 s at most); call it before the first request. */
        public TestServer holdingAnswers() {
            answerGate = new CountDownLatch(1);
            return this;
        }

        public void releaseAnswers() {
            answerGate.countDown();
        }

        public String address() {
            return "http://127.0.0.1:" + serverSocket.getLocalPort() + "/candles";
        }

        public Map<String, String> takeQuery() throws InterruptedException {
            final Map<String, String> query = queries.poll(5, TimeUnit.SECONDS);
            assertNotNull("No request reached the server", query);
            return query;
        }

        /** The Authorization header of the next request, "" if it has none. */
        public String takeAuthorization() throws InterruptedException {
            final String authorization = authorizations.poll(5, TimeUnit.SECONDS);
            assertNotNull("No request reached the server", authorization);
            return authorization;
        }

        public int connections() {
            return connections.get();
        }

        /** Whether the client closed a connection that the server stalls on within the time. */
        public boolean clientClosedWithin(final long millis) throws InterruptedException {
            return clientCloses.poll(millis, TimeUnit.MILLISECONDS) != null;
        }

        @Override
        public void close() throws IOException {
            serverSocket.close();

            synchronized (sockets) {
                for (final Socket socket : sockets) {
                    socket.close();
                }
            }
        }

        private void acceptLoop() {
            try {
                while (true) {
                    final Socket socket = serverSocket.accept();
                    connections.incrementAndGet();

                    synchronized (sockets) {
                        sockets.add(socket);
                    }

                    startDaemon(() -> serve(socket), "HistoryEndpointTest-connection");
                }
            } catch (final IOException e) {
                // Closed.
            }
        }

        private void serve(final Socket socket) {
            try (socket) {
                final InputStream in = socket.getInputStream();

                if (mute) {
                    awaitClientClose(in);
                    return;
                }

                final String request = readRequest(in);
                final String requestLine = request.substring(0, request.indexOf("\r\n"));
                authorizations.add(header(request, "Authorization"));
                final String target = requestLine.split(" ")[1];
                final Map<String, String> query = new HashMap<>();

                for (final String parameter : target.substring(target.indexOf('?') + 1).split("&")) {
                    final int eq = parameter.indexOf('=');
                    query.put(parameter.substring(0, eq), URLDecoder.decode(parameter.substring(eq + 1),
                            StandardCharsets.UTF_8));
                }

                queries.add(query);

                if (body == null) {
                    // Never answers: waits until the client or close() closes the connection.
                    awaitClientClose(in);
                    return;
                }

                answerGate.await(5, TimeUnit.SECONDS);
                Thread.sleep(delayMillis);

                final OutputStream out = socket.getOutputStream();
                out.write(("HTTP/1.1 " + status + " Status\r\nContent-Type: text/plain; charset=UTF-8\r\n"
                        + (location == null ? "" : "Location: " + (location.isEmpty() ? address() : location)
                        + target.substring(target.indexOf('?'))
                        + "\r\n")
                        + "Content-Length: " + body.length + "\r\nConnection: close\r\n\r\n")
                        .getBytes(StandardCharsets.US_ASCII));
                out.write(body, 0, sentBytes);
                out.flush();

                if (sentBytes < body.length) {
                    awaitClientClose(in);
                }
            } catch (final IOException | InterruptedException e) {
                // The client or close() closed the connection.
            }
        }

        // Reads until the connection is closed; a close by the client (not by close()) is reported.
        private void awaitClientClose(final InputStream in) {
            try {
                while (in.read() >= 0) {
                    // Nothing is expected.
                }
            } catch (final IOException e) {
                // A reset by the client, or close().
            }

            if (!serverSocket.isClosed()) {
                clientCloses.add(System.nanoTime());
            }
        }

        // The value of a header of a request, "" if it has none.
        private static String header(final String request, final String name) {
            for (final String line : request.split("\r\n")) {
                final int colon = line.indexOf(':');

                if (colon > 0 && line.substring(0, colon).trim().equalsIgnoreCase(name)) {
                    return line.substring(colon + 1).trim();
                }
            }

            return "";
        }

        // Reads the request up to the blank line that ends its headers and returns them.
        private static String readRequest(final InputStream in) throws IOException {
            final StringBuilder request = new StringBuilder();

            while (request.length() < 4 || !request.substring(request.length() - 4).equals("\r\n\r\n")) {
                final int b = in.read();

                if (b < 0) {
                    throw new IOException("EOF in the request");
                }

                request.append((char) b);
            }

            return request.toString();
        }

        private static void startDaemon(final Runnable runnable, final String name) {
            final Thread thread = new Thread(runnable, name);
            thread.setDaemon(true);
            thread.start();
        }
    }
}
