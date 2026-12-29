// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.http;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;

import com.dxfeed.promise.Promise;
import com.dxfeed.promise.PromiseException;
import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.net.HttpURLConnection;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.URI;
import java.net.URL;
import java.net.URLConnection;
import java.nio.charset.StandardCharsets;
import java.util.List;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;
import org.junit.Test;

/**
 * {@link ConnectionAbort}: the abort of a request closes the connection of this request only, and leaves nothing open.
 */
public class ConnectionAbortTest {

    private static final int TIMEOUT = 5000;
    private static final String BODY = "body";

    @Test
    public void abortAfterTheBodyLeavesTheConnectionOfAnotherRequest() throws Exception {
        try (KeepAliveServer server = new KeepAliveServer()) {
            final CountDownLatch bodyRead = new CountDownLatch(1);
            final CountDownLatch end = new CountDownLatch(1);
            // The request has read the whole body, so the JDK is done with its connection, but has not closed the
            // stream yet: a reader parses the end of the body, for example.
            final Promise<String> cancelled = AbortableRequest.submit(abort -> {
                final URLConnection connection = AbortableConnect.connect(server.address("first"),
                        (url, credentials) -> open(url), abort);

                try (InputStream in = connection.getInputStream()) {
                    final String body = new String(in.readAllBytes(), StandardCharsets.US_ASCII);

                    bodyRead.countDown();
                    await(end);

                    return body;
                }
            }, ConnectionAbortTest::startDaemon);

            await(bodyRead);

            final CompletableFuture<String> other =
                    CompletableFuture.supplyAsync(() -> bodyUnchecked(server.address("held")),
                            ConnectionAbortTest::startDaemon);

            await(server.held);
            cancelled.cancel();
            server.release.countDown();

            assertEquals(BODY, other.get(TIMEOUT, TimeUnit.MILLISECONDS));
            assertTrue(cancelled.isCancelled());
            assertEquals("The other request took the connection of the request", 2, server.connections.get());
            end.countDown();
        }
    }

    @Test
    public void answeredKeepsTheConnectionOutOfTheKeepAliveConnections() throws Exception {
        try (KeepAliveServer server = new KeepAliveServer()) {
            final URLConnection connection = open(server.address("first"));
            // Only answered() is called: without it the JDK keeps the connection.
            ((HttpURLConnection) connection).getResponseCode();
            new ConnectionAbort().answered(connection);

            assertEquals(BODY, body(connection));
            assertEquals(BODY, body(open(server.address("second"))));
            assertEquals(2, server.connections.get());
        }
    }

    @Test
    public void answerWithoutABodyClosesItsConnection() throws Exception {
        try (KeepAliveServer server = new KeepAliveServer()) {
            final Promise<String> request = AbortableRequest.submit(abort -> body(AbortableConnect.connect(
                    server.address("empty"), (url, credentials) -> open(url), abort)),
                    ConnectionAbortTest::startDaemon);

            assertEquals("", request.await(TIMEOUT, TimeUnit.MILLISECONDS));
            // The JDK is done with such an answer at its headers, before answered().
            assertTrue("The connection is open", server.clientClosed.await(2, TimeUnit.SECONDS));
        }
    }

    @Test
    public void failedRequestClosesItsConnection() throws Exception {
        // The body of an HTTP error, and a body whose rest never comes: neither is read to its end.
        for (final String path : List.of("error", "partial")) {
            try (KeepAliveServer server = new KeepAliveServer()) {
                final Promise<String> failed = AbortableRequest.submit(abort -> {
                    final URLConnection connection = AbortableConnect.connect(server.address(path),
                            (url, credentials) -> open(url), abort);

                    try (InputStream in = abort.getInputStream(connection)) {
                        throw new IOException("A bad body " + in);
                    }
                }, ConnectionAbortTest::startDaemon);

                assertThrows(path, PromiseException.class, () -> failed.await(TIMEOUT, TimeUnit.MILLISECONDS));
                // The JDK would wait 5 s for the rest of the body.
                assertTrue(path + ": the connection is open", server.clientClosed.await(2, TimeUnit.SECONDS));
            }
        }
    }

    @Test
    public void abortBeforeTheRequestIsSentDoesNotSendItAgain() throws Exception {
        try (KeepAliveServer server = new KeepAliveServer()) {
            final ConnectionAbort abort = new ConnectionAbort();
            final URLConnection connection = open(server.address("first"));

            abort.prepare(connection);
            connection.connect();
            abort.connected(connection);
            abort.abort();

            assertThrows(IOException.class, connection::getInputStream);
            // The server accepts the connection in a thread of its own.
            assertTrue(server.clientClosed.await(TIMEOUT, TimeUnit.MILLISECONDS));
            assertEquals(1, server.connections.get());
        }
    }

    @Test
    public void abortDuringTheConnectClosesTheStreamOfAFile() throws Exception {
        final ConnectionAbort abort = new ConnectionAbort();
        final AtomicInteger closes = new AtomicInteger();
        // As the connection of a file: the connect opens the stream.
        final URLConnection file = new URLConnection(new URI("file:///profiles.ipf").toURL()) {
            private InputStream in;

            @Override
            public void connect() {
                in = new ByteArrayInputStream(new byte[0]) {
                    @Override
                    public void close() {
                        closes.incrementAndGet();
                    }
                };
                abort.abort();
            }

            @Override
            public InputStream getInputStream() {
                return in;
            }
        };

        assertThrows(InterruptedIOException.class,
                () -> AbortableConnect.connect("file:///profiles.ipf", (url, credentials) -> file, abort));
        assertEquals("The stream of the file is open", 1, closes.get());
    }

    private static URLConnection open(final String url) throws IOException {
        final URLConnection connection = URI.create(url).toURL().openConnection();
        connection.setConnectTimeout(TIMEOUT);
        connection.setReadTimeout(TIMEOUT);

        return connection;
    }

    private static String body(final URLConnection connection) throws IOException {
        try (InputStream in = connection.getInputStream()) {
            return new String(in.readAllBytes(), StandardCharsets.US_ASCII);
        }
    }

    private static String bodyUnchecked(final String url) {
        try {
            return body(open(url));
        } catch (final IOException e) {
            throw new IllegalStateException(e);
        }
    }

    private static void await(final CountDownLatch latch) {
        try {
            assertTrue("Timeout", latch.await(TIMEOUT, TimeUnit.MILLISECONDS));
        } catch (final InterruptedException e) {
            throw new IllegalStateException(e);
        }
    }

    private static void startDaemon(final Runnable runnable) {
        final Thread thread = new Thread(runnable, "ConnectionAbortTest");
        thread.setDaemon(true);
        thread.start();
    }

    /**
     * An HTTP server that keeps its connections open whatever the request asks for, and does not say so: the JDK then
     * decides on its own to use a connection again. It holds the answer to the path "held" until the release, answers the
     * path "error" with an HTTP error and the path "empty" without a body, and sends only a part of the body of the
     * path "partial".
     */
    private static final class KeepAliveServer implements AutoCloseable {

        private final CountDownLatch held = new CountDownLatch(1);
        private final CountDownLatch release = new CountDownLatch(1);
        private final CountDownLatch clientClosed = new CountDownLatch(1);
        private final AtomicInteger connections = new AtomicInteger();
        private final ServerSocket serverSocket = new ServerSocket(0, 50, InetAddress.getLoopbackAddress());

        KeepAliveServer() throws IOException {
            startDaemon(() -> {
                try {
                    while (true) {
                        final Socket socket = serverSocket.accept();
                        connections.incrementAndGet();
                        startDaemon(() -> serve(socket));
                    }
                } catch (final IOException e) {
                    // Closed.
                }
            });
        }

        String address(final String path) {
            return "http://127.0.0.1:" + serverSocket.getLocalPort() + "/" + path;
        }

        @Override
        public void close() throws IOException {
            serverSocket.close();
        }

        private void serve(final Socket socket) {
            try (socket) {
                String request = readRequest(socket.getInputStream());

                while (request != null) {
                    if (request.startsWith("GET /held ")) {
                        held.countDown();
                        await(release);
                    }

                    final String status = request.startsWith("GET /error ") ? "500 Error" : "200 OK";
                    final String body = request.startsWith("GET /empty ") ? "" : BODY;
                    final int missing = request.startsWith("GET /partial ") ? 100 : 0;

                    socket.getOutputStream().write(("HTTP/1.1 " + status + "\r\nContent-Length: "
                            + (body.length() + missing) + "\r\n\r\n" + body).getBytes(StandardCharsets.US_ASCII));
                    request = readRequest(socket.getInputStream());
                }
            } catch (final IOException e) {
                // The client closed the connection.
            } finally {
                clientClosed.countDown();
            }
        }

        // The request line and the headers, or null at the end of the connection.
        private static String readRequest(final InputStream in) throws IOException {
            final StringBuilder request = new StringBuilder();

            while (request.indexOf("\r\n\r\n") < 0) {
                final int b = in.read();

                if (b < 0) {
                    return null;
                }

                request.append((char) b);
            }

            return request.toString();
        }
    }
}
