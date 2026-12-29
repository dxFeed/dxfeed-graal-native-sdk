// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.http;

import com.devexperts.logging.Logging;
import java.io.Closeable;
import java.io.FilterInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.net.HttpURLConnection;
import java.net.InetAddress;
import java.net.Socket;
import java.net.SocketException;
import java.net.URLConnection;
import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLSocketFactory;

/**
 * The abort of the HTTP connection of an {@link AbortableRequest}: it closes the socket of the connection from the
 * cancelling thread, which ends a connect, a TLS handshake or a read of the response that blocks the thread of the
 * request.
 *
 * <p>A thread blocked in a socket read is not interrupted by {@link Thread#interrupt()}, and
 * {@link java.net.HttpURLConnection#disconnect()} waits for the lock of that read once the body is open, so the socket
 * is closed directly. (A virtual thread would end its read on an interrupt, but its socket I/O starts the pollers of
 * the JDK, platform threads that never end and so hold {@code graal_tear_down_isolate()} for good.)
 * <ul>
 *     <li>HTTPS: the connection gets an SSL socket factory of its own that wraps the one of the connection. It makes no
 *     unconnected sockets, so the JDK connects a plain socket and layers TLS over it with the factory, which keeps the
 *     plain socket: closing it does not wait for the locks of TLS. A factory of its own also keeps the connection out
 *     of the keep-alive connections of other requests, and the request asks the server to close it. The socket of a
 *     proxy tunnel is not made by the factory: an abort during the tunnel set-up ends by the timeouts. After an abort
 *     the JDK may connect once more to send the request again; the factory refuses that socket, so the retry costs
 *     a connect at most.
 *     <li>HTTP: the JDK keeps the socket in its {@code sun.net.www.http.HttpClient}, the field {@code http} of the
 *     connection, read by reflection; {@code failedOnce} of the connection and {@code setDoNotRetry(true)} of the
 *     client stop the JDK from sending the request again on a new socket, then {@code closeServer()} closes the socket.
 *     The JDK hands a client over to the keep-alive connections at the last byte of the body, before the request closes
 *     its stream, and another request may take it at once: the abort would then close the connection of that request.
 *     So the request asks the server to close the connection, and the client is kept out of the keep-alive connections
 *     whatever the server or a proxy answers: by {@code disableKeepAlive} before the request (the JDK hands over the
 *     client of an answer without a body right after its headers) and by {@code keepingAlive} after the headers (the
 *     JDK may have sent the request again with another client). This needs
 *     {@code --add-opens java.base/sun.net.www.protocol.http=ALL-UNNAMED} and
 *     {@code --add-opens java.base/sun.net.www.http=ALL-UNNAMED} (the build arguments of native-image and the
 *     surefire argLine in pom.xml); without them the abort of an HTTP request ends by its timeouts only.
 * </ul>
 * Other connections (of a file, for example) have no socket to close: the request checks the abort between its reads.
 *
 * <p>The thread of the request calls {@link #prepare} before the connect, {@link #connected} after it,
 * {@link #answered} after the headers of the answer and {@link #close} at the end, for each connection of the request
 * (the JDK follows no redirects on its own, see {@link AbortableConnect}); any thread calls {@link #abort}. Each side
 * writes its field before it reads the field of the other side, so either the request sees the abort or the abort sees
 * the socket. A connection that the JDK opens anew on its own, to answer an authentication challenge for example, is
 * not seen while it connects: an abort then ends by the timeouts.
 */
public final class ConnectionAbort {

    private static final Logging log = Logging.getLogging(ConnectionAbort.class);

    private static final Field HTTP_CLIENT;
    private static final Field FAILED_ONCE;
    private static final Field DISABLE_KEEP_ALIVE;
    private static final Field KEEPING_ALIVE;
    private static final Method SET_DO_NOT_RETRY;
    private static final Method CLOSE_SERVER;

    static {
        Field httpClient = null;
        Field failedOnce = null;
        Field disableKeepAlive = null;
        Field keepingAlive = null;
        Method setDoNotRetry = null;
        Method closeServer = null;

        try {
            final Class<?> connectionClass = Class.forName("sun.net.www.protocol.http.HttpURLConnection");
            httpClient = connectionClass.getDeclaredField("http");
            httpClient.setAccessible(true);
            failedOnce = connectionClass.getDeclaredField("failedOnce");
            failedOnce.setAccessible(true);

            final Class<?> clientClass = Class.forName("sun.net.www.http.HttpClient");
            disableKeepAlive = clientClass.getDeclaredField("disableKeepAlive");
            disableKeepAlive.setAccessible(true);
            keepingAlive = clientClass.getDeclaredField("keepingAlive");
            keepingAlive.setAccessible(true);
            setDoNotRetry = clientClass.getMethod("setDoNotRetry", boolean.class);
            closeServer = clientClass.getMethod("closeServer");
        } catch (final ReflectiveOperationException | RuntimeException e) {
            log.warn("The cancel of a request over HTTP cannot close its connection, it ends by the timeouts "
                    + "of the request: " + e);
            httpClient = null;
        }

        HTTP_CLIENT = httpClient;
        FAILED_ONCE = failedOnce;
        DISABLE_KEEP_ALIVE = disableKeepAlive;
        KEEPING_ALIVE = keepingAlive;
        SET_DO_NOT_RETRY = setDoNotRetry;
        CLOSE_SERVER = closeServer;
    }

    private volatile boolean aborted;
    // An HTTP connection, set once it is connected.
    private volatile URLConnection connection;
    // The plain socket under the TLS socket of an HTTPS connection.
    private volatile Socket tlsTransport;

    /** Whether the abort can close the connection of an HTTP request (the JDK is open to the reflection). */
    public static boolean closesHttpConnections() {
        return HTTP_CLIENT != null;
    }

    /** Whether {@link #abort} was called. */
    public boolean isAborted() {
        return aborted;
    }

    /**
     * Prepares a connection that is not connected yet: an HTTP request asks the server to close the connection, and an
     * HTTPS connection gets the SSL socket factory that keeps its plain socket.
     *
     * @throws InterruptedIOException if the request is aborted
     */
    void prepare(final URLConnection connection) throws InterruptedIOException {
        if (connection instanceof HttpURLConnection http) {
            // No other request reuses the connection: the JDK keeps an HTTPS connection alive per SSL socket factory,
            // and connected() and answered() keep an HTTP one out of the keep-alive connections.
            http.setRequestProperty("Connection", "close");
        }

        if (connection instanceof HttpsURLConnection https) {
            https.setSSLSocketFactory(new TransportKeepingFactory(https.getSSLSocketFactory()));
        }

        checkAborted();
    }

    /**
     * Called after the connect, before the request is sent. An abort during the connect may have found no socket to
     * close, so the connection is closed here, as well as the stream that the connect of a file opens.
     *
     * @throws InterruptedIOException if the request is aborted
     */
    void connected(final URLConnection connection) throws InterruptedIOException {
        setClientField(connection, DISABLE_KEEP_ALIVE, true);
        this.connection = connection;

        if (aborted) {
            if (connection instanceof HttpURLConnection) {
                closeHttp(connection);
            } else {
                closeStream(connection);
            }

            throw cancelled();
        }
    }

    /**
     * Called after the headers of the answer, before the body is read. The JDK may have replaced the client since
     * {@link #connected}, when it could not write the request to a kept connection that the server had closed
     * meanwhile.
     *
     * @throws InterruptedIOException if the request is aborted
     */
    void answered(final URLConnection connection) throws InterruptedIOException {
        setClientField(connection, KEEPING_ALIVE, false);
        checkAborted();
    }

    /**
     * Returns the body of the answer. Its reads check the abort, which ends the read of a source without a socket to
     * close (a file).
     */
    public InputStream getInputStream(final URLConnection connection) throws IOException {
        return new Body(connection, connection.getInputStream());
    }

    /**
     * Closes the connection at the end of the request or before a redirect: the body of an HTTP error is not read, so
     * it would keep the connection open. Called by the thread of the request.
     */
    void close() {
        if (connection instanceof HttpURLConnection http) {
            // Before the disconnect: see Body.close().
            closeHttp(http);
            http.disconnect();
        }

        closeQuietly(tlsTransport);
    }

    /**
     * Checks the abort between the steps of a request.
     *
     * @throws InterruptedIOException if the request is aborted
     */
    public void checkAborted() throws InterruptedIOException {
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

    // Whether it is a connection of the JDK over HTTP (not HTTPS) that is open to the reflection.
    private static boolean isHttp(final URLConnection connection) {
        return HTTP_CLIENT != null && HTTP_CLIENT.getDeclaringClass().isInstance(connection);
    }

    private static void setClientField(final URLConnection connection, final Field field, final boolean value) {
        if (!isHttp(connection)) {
            return;
        }

        try {
            final Object client = HTTP_CLIENT.get(connection);

            // null: an answer without a body, the JDK is done with the client.
            if (client != null) {
                field.setBoolean(client, value);
            }
        } catch (final ReflectiveOperationException | RuntimeException e) {
            log.warn("Cannot keep the connection of a request out of the keep-alive connections: " + e);
        }
    }

    private static void closeHttp(final URLConnection connection) {
        if (!isHttp(connection)) {
            return;
        }

        try {
            FAILED_ONCE.setBoolean(connection, true);

            final Object client = HTTP_CLIENT.get(connection);

            if (client != null) {
                SET_DO_NOT_RETRY.invoke(client, true);
                CLOSE_SERVER.invoke(client);
            }
        } catch (final ReflectiveOperationException | RuntimeException e) {
            log.warn("Cannot close the connection of a cancelled request: " + e);
        }
    }

    private static void closeStream(final URLConnection connection) {
        try {
            closeQuietly(connection.getInputStream());
        } catch (final IOException ignored) {
            // No stream to close.
        }
    }

    private static void closeQuietly(final Closeable closeable) {
        if (closeable == null) {
            return;
        }

        try {
            closeable.close();
        } catch (final IOException ignored) {
            // It is closed anyway.
        }
    }

    private static InterruptedIOException cancelled() {
        return new InterruptedIOException("The request is cancelled");
    }

    /** The body of an answer or of a file. */
    private final class Body extends FilterInputStream {

        private final URLConnection connection;

        Body(final URLConnection connection, final InputStream in) {
            super(in);
            this.connection = connection;
        }

        @Override
        public int read() throws IOException {
            checkAborted();

            return super.read();
        }

        @Override
        public int read(final byte[] bytes, final int offset, final int length) throws IOException {
            checkAborted();

            return super.read(bytes, offset, length);
        }

        @Override
        public void close() throws IOException {
            if (isHttp(connection)) {
                // The JDK leaves the rest of a body that is not read to its end to a thread of its own, which waits for
                // it for some seconds, so the socket is closed first.
                closeHttp(connection);
                closeQuietly(in);
            } else {
                super.close();
            }
        }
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
