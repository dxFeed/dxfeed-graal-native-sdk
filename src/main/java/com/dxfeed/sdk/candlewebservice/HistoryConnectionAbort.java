// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.candlewebservice;

import com.devexperts.logging.Logging;
import java.io.IOException;
import java.io.InterruptedIOException;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.net.InetAddress;
import java.net.Socket;
import java.net.SocketException;
import java.net.URLConnection;
import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLSocketFactory;

/**
 * The abort of the HTTP connection of a {@link HistoryRequest}: it closes the socket of the connection from the
 * cancelling thread, which ends a connect, a TLS handshake or a read of the response that blocks the thread of the
 * request.
 *
 * <p>A thread blocked in a socket read is not interrupted by {@link Thread#interrupt()}, and
 * {@link java.net.HttpURLConnection#disconnect()} waits for the lock of that read once the body is open, so the socket
 * is closed directly. (A virtual thread would end its read on an interrupt, but its socket I/O starts the pollers of the
 * JDK, platform threads that never end and so hold {@code graal_tear_down_isolate()} for good.)
 * <ul>
 *     <li>HTTPS: the connection gets an SSL socket factory of its own that wraps the one of the connection. It makes no
 *     unconnected sockets, so the JDK connects a plain socket and layers TLS over it with the factory, which keeps the
 *     plain socket: closing it does not wait for the locks of TLS. A factory of its own also keeps the connection out
 *     of the keep-alive connections of other requests, and the request asks the server to close it. The socket of a
 *     proxy tunnel is not made by the factory: an abort during the tunnel set-up ends by the timeouts. After an abort
 *     the JDK may connect once more to send the request again; the factory refuses that socket, so the retry costs
 *     a connect at most.
 *     <li>HTTP: the JDK keeps the socket in its {@code sun.net.www.http.HttpClient}, the field {@code http} of the
 *     connection, read by reflection; {@code setDoNotRetry(true)} stops the JDK from sending the request again on a
 *     new socket, then {@code closeServer()} closes the socket. This needs
 *     {@code --add-opens java.base/sun.net.www.protocol.http=ALL-UNNAMED} and
 *     {@code --add-exports java.base/sun.net.www.http=ALL-UNNAMED} (the build arguments of native-image and the
 *     surefire argLine in pom.xml); without them the abort of an HTTP request ends by its timeouts only.
 * </ul>
 * Other connections (of a file, for example) are not aborted.
 *
 * <p>The thread of the request calls {@link #prepare} before the connect and {@link #connected} after it, for each
 * connection of the request (the JDK follows no redirects on its own, see {@code HistoryEndpoint}); any thread calls
 * {@link #abort}. Each side writes its field before it reads the field of the other side, so either the request sees
 * the abort or the abort sees the socket. A connection that the JDK opens anew on its own, to answer an authentication
 * challenge for example, is not seen while it connects: an abort then ends by the timeouts.
 */
final class HistoryConnectionAbort {

    private static final Logging log = Logging.getLogging(HistoryConnectionAbort.class);

    private static final Field HTTP_CLIENT;
    private static final Method SET_DO_NOT_RETRY;
    private static final Method CLOSE_SERVER;

    static {
        Field httpClient = null;
        Method setDoNotRetry = null;
        Method closeServer = null;

        try {
            httpClient = Class.forName("sun.net.www.protocol.http.HttpURLConnection").getDeclaredField("http");
            httpClient.setAccessible(true);

            final Class<?> clientClass = Class.forName("sun.net.www.http.HttpClient");
            setDoNotRetry = clientClass.getMethod("setDoNotRetry", boolean.class);
            closeServer = clientClass.getMethod("closeServer");
        } catch (final ReflectiveOperationException | RuntimeException e) {
            log.warn("The cancel of a history request over HTTP cannot close its connection, it ends by the timeouts "
                    + "of the endpoint: " + e);
            httpClient = null;
        }

        HTTP_CLIENT = httpClient;
        SET_DO_NOT_RETRY = setDoNotRetry;
        CLOSE_SERVER = closeServer;
    }

    private volatile boolean aborted;
    // An HTTP connection, set once it is connected.
    private volatile URLConnection connection;
    // The plain socket under the TLS socket of an HTTPS connection.
    private volatile Socket tlsTransport;

    /** Whether the abort can close the connection of an HTTP request (the JDK is open to the reflection). */
    static boolean closesHttpConnections() {
        return HTTP_CLIENT != null;
    }

    /** Whether {@link #abort} was called. */
    boolean isAborted() {
        return aborted;
    }

    /**
     * Prepares a connection that is not connected yet: an HTTPS connection gets the SSL socket factory that keeps its
     * plain socket.
     *
     * @throws InterruptedIOException if the request is aborted
     */
    void prepare(final URLConnection connection) throws InterruptedIOException {
        if (connection instanceof HttpsURLConnection https) {
            https.setSSLSocketFactory(new TransportKeepingFactory(https.getSSLSocketFactory()));
            // The JDK keeps a connection alive per SSL socket factory: no other request could reuse this one.
            https.setRequestProperty("Connection", "close");
        }

        checkAborted();
    }

    /**
     * Called after the connect: an abort during the connect may have found no socket to close, so the connection is
     * closed here.
     *
     * @throws InterruptedIOException if the request is aborted
     */
    void connected(final URLConnection connection) throws InterruptedIOException {
        this.connection = connection;

        if (aborted) {
            closeHttp(connection);
            throw cancelled();
        }
    }

    /**
     * Checks the abort between the steps of a request.
     *
     * @throws InterruptedIOException if the request is aborted
     */
    void checkAborted() throws InterruptedIOException {
        if (aborted) {
            throw cancelled();
        }
    }

    /** Aborts the request: closes the socket of its connection, if it has one. Does not block. */
    void abort() {
        aborted = true;

        closeQuietly(tlsTransport);

        final URLConnection http = connection;

        if (http != null) {
            closeHttp(http);
        }
    }

    private static void closeHttp(final URLConnection connection) {
        if (HTTP_CLIENT == null || !HTTP_CLIENT.getDeclaringClass().isInstance(connection)) {
            return;
        }

        try {
            final Object client = HTTP_CLIENT.get(connection);

            if (client != null) {
                SET_DO_NOT_RETRY.invoke(client, true);
                CLOSE_SERVER.invoke(client);
            }
        } catch (final ReflectiveOperationException | RuntimeException e) {
            log.warn("Cannot close the connection of a cancelled history request: " + e);
        }
    }

    private static void closeQuietly(final Socket socket) {
        if (socket == null) {
            return;
        }

        try {
            socket.close();
        } catch (final IOException ignored) {
            // The socket is closed anyway.
        }
    }

    private static InterruptedIOException cancelled() {
        return new InterruptedIOException("The history request is cancelled");
    }

    /**
     * Wraps the SSL socket factory of an HTTPS connection: makes no unconnected sockets, so the JDK layers TLS over a
     * plain socket with {@link #createSocket(Socket, String, int, boolean)}, which keeps that socket for the abort.
     */
    private final class TransportKeepingFactory extends SSLSocketFactory {

        private final SSLSocketFactory delegate;

        TransportKeepingFactory(final SSLSocketFactory delegate) {
            this.delegate = delegate;
        }

        @Override
        public Socket createSocket() throws IOException {
            // As javax.net.SocketFactory: the JDK then connects a plain socket and layers TLS over it.
            throw new SocketException("Unconnected sockets not implemented",
                    new UnsupportedOperationException());
        }

        @Override
        public Socket createSocket(final Socket socket, final String host, final int port, final boolean autoClose)
                throws IOException {
            tlsTransport = socket;

            if (aborted) {
                closeQuietly(socket);
                throw cancelled();
            }

            return delegate.createSocket(socket, host, port, autoClose);
        }

        @Override
        public Socket createSocket(final String host, final int port) throws IOException {
            // The JDK calls it when the layering fails, as a last resort: such a socket cannot be aborted.
            checkAborted();
            return delegate.createSocket(host, port);
        }

        @Override
        public Socket createSocket(final String host, final int port, final InetAddress localHost, final int localPort)
                throws IOException {
            checkAborted();
            return delegate.createSocket(host, port, localHost, localPort);
        }

        @Override
        public Socket createSocket(final InetAddress host, final int port) throws IOException {
            checkAborted();
            return delegate.createSocket(host, port);
        }

        @Override
        public Socket createSocket(final InetAddress address, final int port, final InetAddress localAddress,
                final int localPort) throws IOException {
            checkAborted();
            return delegate.createSocket(address, port, localAddress, localPort);
        }

        @Override
        public String[] getDefaultCipherSuites() {
            return delegate.getDefaultCipherSuites();
        }

        @Override
        public String[] getSupportedCipherSuites() {
            return delegate.getSupportedCipherSuites();
        }
    }
}
