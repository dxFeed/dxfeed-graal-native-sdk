// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.candlewebservice;

import com.devexperts.io.ByteArrayInput;
import com.devexperts.io.ByteArrayOutput;
import com.devexperts.io.StreamCompression;
import com.devexperts.io.URLInputStream;
import com.devexperts.qd.DataIterator;
import com.devexperts.qd.DataRecord;
import com.devexperts.qd.QDContract;
import com.devexperts.qd.QDFactory;
import com.devexperts.qd.ng.RecordCursor;
import com.devexperts.qd.ng.RecordSource;
import com.devexperts.qd.qtp.AbstractQTPParser;
import com.devexperts.qd.qtp.BinaryQTPParser;
import com.devexperts.qd.qtp.MessageConsumerAdapter;
import com.devexperts.qd.qtp.MessageType;
import com.devexperts.qd.qtp.text.TextDelimiters;
import com.devexperts.qd.qtp.text.TextQTPParser;
import com.devexperts.services.Services;
import com.dxfeed.api.impl.EventDelegate;
import com.dxfeed.api.impl.EventDelegateFactory;
import com.dxfeed.event.EventType;
import com.dxfeed.event.TimeSeriesEvent;
import com.dxfeed.promise.Promise;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.ProtocolException;
import java.net.URL;
import java.net.URLConnection;
import java.net.URLEncoder;
import java.nio.charset.StandardCharsets;
import java.time.Instant;
import java.time.ZoneId;
import java.time.format.DateTimeFormatter;
import java.time.format.DateTimeFormatterBuilder;
import java.time.format.SignStyle;
import java.time.temporal.ChronoField;
import java.util.ArrayList;
import java.util.Collection;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.concurrent.Executor;
import java.util.concurrent.TimeUnit;
import java.util.stream.Collectors;

/**
 * Represents an endpoint for accessing historical data, supporting configurable parameters such as compression and data
 * format. This class provides functionality to retrieve and process time-series data using a flexible API.
 */
public class HistoryEndpoint {

    /**
     * The Compression enum represents different compression algorithms that can be applied to data during transmission
     * or storage.
     * <p>
     * It provides three types of compression:
     * <ul>
     *     <li><code>NONE</code>: No compression is applied.
     *     <li><code>ZIP</code>: ZIP compression is applied.
     *     <li><code>GZIP</code>: GZIP compression is applied.
     * </ul>
     * <p>
     * This enum is used to dictate the type of compression to be applied
     * in various data handling scenarios.
     */
    public enum Compression {
        NONE,
        ZIP,
        GZIP;

        /**
         * Returns a string representation of this compression type.
         *
         * @return the string representation of the compression type: "none" for NONE, "zip" for ZIP, and "gzip" for
         * GZIP.
         */
        public String toString() {
            return switch (this) {
                case NONE -> "none";
                case ZIP -> "zip";
                case GZIP -> "gzip";
            };
        }
    }

    /**
     * The Format enum represents different formats that can be used to handle data. It provides three types of
     * formats:
     * <p>
     * It provides three types of compression:
     * <ul>
     *     <li><code>TEXT</code>: Data is represented as plain text.
     *     <li><code>CSV</code>: Data is represented as comma-separated values.
     *     <li><code>BINARY</code>: Data is represented in binary format.
     * </ul>
     * <p>
     * This enum is utilized to specify the format in various data transmission and processing scenarios.
     */
    public enum Format {
        TEXT,
        CSV,
        BINARY;

        /**
         * Returns the string representation of the enum constant for this format.
         *
         * @return the string representation of the format: "text" for TEXT, "csv" for CSV, and "binary" for BINARY.
         */
        public String toString() {
            return switch (this) {
                case TEXT -> "text";
                case CSV -> "csv";
                case BINARY -> "binary";
            };
        }
    }

    /**
     * Builder is a static inner class that provides a flexible and readable way to construct instances of the
     * HistoryEndpoint class.
     * <p>
     * This class follows the builder pattern, allowing users to specify various configuration parameters for a
     * HistoryEndpoint instance through fluent method chaining. The final built object is created using the
     * {@link #build()} method.
     */
    public static class Builder {

        private String address;
        private String userName;
        private String password;
        private String authToken;
        private Compression compression = Compression.NONE;
        private Format format = Format.TEXT;
        private Integer connectTimeout;
        private Integer readTimeout;
        private Executor executor;

        /**
         * Specifies the address for the target endpoint.
         *
         * @param address the address of the endpoint to be set
         * @return the Builder instance with the updated address value
         */
        public Builder withAddress(String address) {
            this.address = address;
            return this;
        }

        /**
         * Sets the username for the target endpoint.
         *
         * @param userName the username to be set for the endpoint
         * @return the Builder instance with the updated username value
         */
        public Builder withUserName(String userName) {
            this.userName = userName;
            return this;
        }

        /**
         * Sets the password for the target endpoint.
         *
         * @param password the password to be set for the endpoint
         * @return the Builder instance with the updated password value
         */
        public Builder withPassword(String password) {
            this.password = password;
            return this;
        }

        /**
         * Sets the authentication token for the target endpoint.
         *
         * @param authToken the authentication token to be used for access
         * @return the Builder instance with the updated authentication token value
         */
        public Builder withAuthToken(String authToken) {
            this.authToken = authToken;
            return this;
        }

        /**
         * Sets the compression type to be used for data transmission or storage.
         *
         * @param compression the compression type to be applied, represented by the {@link Compression} enum
         * @return the Builder instance with the updated compression value
         */
        public Builder withCompression(Compression compression) {
            this.compression = compression;
            return this;
        }

        /**
         * Sets the format to be used for data handling.
         *
         * @param format the format type to be applied, represented by the {@link Format} enum
         * @return the Builder instance with the updated format value
         */
        public Builder withFormat(Format format) {
            this.format = format;
            return this;
        }

        /**
         * Sets the timeout for establishing the connection to the service.
         * <p>
         * When it is not set, the timeout of QD's {@code URLInputStream} applies: 30 seconds or the value of the
         * {@code com.devexperts.io.URLInputStream.connectTimeout} system property.
         *
         * @param timeoutInMilliseconds the timeout in milliseconds; 0 means no timeout
         * @return the Builder instance with the updated connect timeout
         * @throws IllegalArgumentException if the timeout is negative
         */
        public Builder withConnectTimeout(int timeoutInMilliseconds) {
            this.connectTimeout = checkTimeout(timeoutInMilliseconds, "connect");
            return this;
        }

        /**
         * Sets the timeout for each read of the response: the request fails when the service sends nothing for this
         * long. It does not limit the duration of the whole request.
         * <p>
         * When it is not set, the timeout of QD's {@code URLInputStream} applies: 60 seconds or the value of the
         * {@code com.devexperts.io.URLInputStream.readTimeout} system property.
         *
         * @param timeoutInMilliseconds the timeout in milliseconds; 0 means no timeout
         * @return the Builder instance with the updated read timeout
         * @throws IllegalArgumentException if the timeout is negative
         */
        public Builder withReadTimeout(int timeoutInMilliseconds) {
            this.readTimeout = checkTimeout(timeoutInMilliseconds, "read");
            return this;
        }

        private static Integer checkTimeout(int timeoutInMilliseconds, String kind) {
            if (timeoutInMilliseconds < 0) {
                throw new IllegalArgumentException(
                        "The " + kind + " timeout is negative: " + timeoutInMilliseconds + " ms");
            }

            return timeoutInMilliseconds;
        }

        /**
         * Sets the executor that runs the requests of {@link HistoryEndpoint#getTimeSeriesPromise}. A request holds a
         * thread of the executor until it ends; the endpoint does not own the executor and never shuts it down. A
         * request that the executor rejects completes its promise exceptionally.
         * <p>
         * When it is not set (or set to {@code null}), the requests run on the default pool of the SDK: daemon threads
         * "HistoryEndpoint-N", at most 16 of them, with a queue for further requests.
         *
         * @param executor the executor, or {@code null} for the default pool
         * @return the Builder instance with the updated executor
         */
        public Builder withExecutor(Executor executor) {
            this.executor = executor;
            return this;
        }

        /**
         * Builds and returns a configured instance of {@code HistoryEndpoint}.
         * <p>
         * This method uses the values set in the {@code Builder} instance, such as address, username, password,
         * compression, format, and authentication token, to create a new {@code HistoryEndpoint} object.
         *
         * @return a new instance of {@code HistoryEndpoint} configured with the provided settings
         */
        public HistoryEndpoint build() {
            return new HistoryEndpoint(address, userName, password, compression, format, authToken, connectTimeout,
                    readTimeout, executor);
        }
    }

    /**
     * Creates a new instance of {@link HistoryEndpoint.Builder} with default configurations. The default settings
     * include:
     * <ul>
     *     <li>{@link Compression#ZIP} as the compression type.
     *     <li>{@link Format#BINARY} as the data format.
     * </ul>
     *
     * @return a new {@link HistoryEndpoint.Builder} instance with preset default values
     */
    public static Builder newBuilder() {
        return new Builder()
                .withCompression(Compression.ZIP)
                .withFormat(Format.BINARY);
    }

    // The redirect limit of the JDK, for the redirects that connectFollowingRedirects follows.
    private static final int MAX_REDIRECTS = Integer.getInteger("http.maxRedirects", 20);

    private final String address;
    private final String userName;
    private final String password;
    private final String token;
    private final Compression compression;
    private final Format format;
    private final Integer connectTimeout;
    private final Integer readTimeout;
    private final Executor executor;
    // Immutable, so concurrent requests can share it; the zone is the one of the process. The year is printed without a
    // sign past 9999 (as "yyyy" of SimpleDateFormat did), since the pattern "yyyy" would add "+" there.
    private final DateTimeFormatter serviceDateFormat = new DateTimeFormatterBuilder()
            .appendValue(ChronoField.YEAR_OF_ERA, 4, 19, SignStyle.NORMAL)
            .appendPattern("MMdd-HHmmss")
            .toFormatter()
            .withZone(ZoneId.systemDefault());

    private HistoryEndpoint(String address, String userName, String password, Compression compression, Format format,
            String token, Integer connectTimeout, Integer readTimeout, Executor executor) {
        this.address = address;
        this.userName = userName;
        this.password = password;
        this.compression = compression;
        this.format = format;
        this.token = token;
        this.connectTimeout = connectTimeout;
        this.readTimeout = readTimeout;
        this.executor = executor;
    }

    /**
     * Retrieves a list of time series events for a specific type of event and symbol within the given time range.
     *
     * @param <E>       the subclass of {@link TimeSeriesEvent} that specifies the type of event to retrieve
     * @param eventType the class object representing the type of event to retrieve
     * @param symbol    the identifier of the symbol for which the time series data is requested
     * @param from      the start timestamp for the time series query, in milliseconds since epoch
     * @param to        the end timestamp for the time series query, in milliseconds since epoch
     * @return a list of events of the specified type and symbol within the given time range
     * @throws IOException if an error occurs while fetching or processing the data
     */
    public <E extends TimeSeriesEvent<?>> List<E> getTimeSeries(Class<? extends E> eventType, Object symbol, Long from,
            Long to) throws IOException {
        return request(eventType, getFullAddress(eventType, Collections.singleton(symbol), from, to));
    }

    /**
     * Requests the time series events as {@link #getTimeSeries} does, on the executor of the endpoint (see
     * {@link Builder#withExecutor}), and returns the promise of the list.
     * <p>
     * Cancelling the promise, also by the timeout of {@link Promise#await(long, TimeUnit)} or
     * {@link Promise#awaitWithoutException}, aborts the request: it closes the connection, frees the thread of the
     * executor and drops a result that arrives later. The cancel does not block the cancelling thread. It ends a
     * request that waits for the server or reads the response at once; a request that resolves the host name or
     * connects ends when that step ends, by the connect timeout at the latest (with no connect timeout, by the one of
     * the system). Through a proxy, the set-up of the tunnel of an HTTPS request ends by the timeouts. The redirects
     * are followed as the JDK does, each one on a connection that the cancel closes. The connect and read timeouts of
     * the endpoint apply as to {@link #getTimeSeries}: when one expires, the promise completes exceptionally.
     * <p>
     * The handlers of {@link Promise#whenDone} run on the thread of the executor when the request ends, or on the
     * cancelling thread when the promise is cancelled.
     *
     * @param <E>       the subclass of {@link TimeSeriesEvent} that specifies the type of event to retrieve
     * @param eventType the class object representing the type of event to retrieve
     * @param symbol    the identifier of the symbol for which the time series data is requested
     * @param from      the start timestamp for the time series query, in milliseconds since epoch
     * @param to        the end timestamp for the time series query, in milliseconds since epoch
     * @return the promise of the list of events of the specified type and symbol within the given time range
     */
    public <E extends TimeSeriesEvent<?>> Promise<List<E>> getTimeSeriesPromise(Class<? extends E> eventType,
            Object symbol, long from, long to) {
        final String fullAddress = getFullAddress(eventType, Collections.singleton(symbol), from, to);

        return new HistoryRequest<E>(this, eventType, fullAddress)
                .submit(executor != null ? executor : HistoryRequestPool.get());
    }

    /** Sends the request of a full address and parses the response. */
    <E extends TimeSeriesEvent<?>> List<E> request(Class<? extends E> eventType, String fullAddress)
            throws IOException {
        return request(eventType, fullAddress, null);
    }

    /**
     * Sends the request of a full address and parses the response; a non-null {@code abort} can end the request from
     * another thread (see {@link HistoryConnectionAbort}).
     */
    <E extends TimeSeriesEvent<?>> List<E> request(Class<? extends E> eventType, String fullAddress,
            HistoryConnectionAbort abort) throws IOException {
        byte[] bytes = responseToBytes(fullAddress, abort);

        if (abort != null) {
            // The parse of a cancelled request would be dropped.
            abort.checkAborted();
        }

        return getEventsFromBytes(bytes, createDelegate(eventType), createParser(format));
    }

    <E extends TimeSeriesEvent<?>> String getFullAddress(Class<? extends E> eventType, Collection<Object> symbols,
            Long from, Long to) {
        // Each symbol is encoded on its own: the comma that separates them stays a separator.
        return address + (address != null && address.indexOf('?') >= 0 ? "&" : "?") +
                "records=" + encode(eventType.getSimpleName()) +
                "&symbols=" + new HashSet<>(symbols).stream()
                        .map(symbol -> encode(symbol.toString()))
                        .collect(Collectors.joining(",")) +
                "&start=" + encode(serviceDateFormat.format(Instant.ofEpochMilli(from))) +
                "&stop=" + encode(serviceDateFormat.format(Instant.ofEpochMilli(to))) +
                "&format=" + encode(format.toString()) +
                "&compression=" + encode(compression.toString());
    }

    private static String encode(String value) {
        return URLEncoder.encode(value, StandardCharsets.UTF_8);
    }

    private AbstractQTPParser createParser(Format format) {
        switch (format) {
            case TEXT -> {
                return new TextQTPParser(QDFactory.getDefaultScheme(), MessageType.STREAM_DATA);
            }
            case CSV -> {
                TextQTPParser parser = new TextQTPParser(QDFactory.getDefaultScheme(), MessageType.STREAM_DATA);
                parser.setDelimiters(TextDelimiters.COMMA_SEPARATED);
                return parser;
            }
            case BINARY -> {
                return new BinaryQTPParser(QDFactory.getDefaultScheme());
            }
            default -> throw new IllegalArgumentException("Unexpected format " + format);
        }
    }

    private byte[] responseToBytes(String urlStr, HistoryConnectionAbort abort) throws IOException {
        URLConnection connection = openConnection(urlStr);

        if (abort != null) {
            connection = connectFollowingRedirects(connection, abort);
        }

        return zipToByteArray(connection);
    }

    /**
     * Connects a request that can be aborted. The JDK would follow a redirect on a new socket that the abort cannot
     * reach, so the redirects are followed here, one connection each, by the rules of the JDK: the codes 300-307
     * except 304, 305 and 306, the same protocol, at most {@code http.maxRedirects} (20) of them, with the timeouts of
     * this endpoint; its credentials are dropped from the first redirect to another host or port on.
     */
    private URLConnection connectFollowingRedirects(URLConnection connection, HistoryConnectionAbort abort)
            throws IOException {
        boolean credentials = true;

        for (int redirects = 0; ; redirects++) {
            final HttpURLConnection http = connection instanceof HttpURLConnection c && c.getInstanceFollowRedirects()
                    ? c : null;

            if (http != null) {
                http.setInstanceFollowRedirects(false);
            }

            abort.prepare(connection);
            connection.connect();
            abort.connected(connection);

            if (http == null) {
                return connection;
            }

            final URL target = redirectTarget(http);

            if (target == null) {
                return connection;
            }

            if (redirects >= MAX_REDIRECTS) {
                http.disconnect();
                throw new ProtocolException("Server redirected too many times (" + MAX_REDIRECTS + ")");
            }

            http.disconnect();
            credentials &= sameDestination(http.getURL(), target);
            connection = openConnection(target.toString(), credentials);
        }
    }

    // As the JDK: the same host and port, so the credentials of the request may go there.
    private static boolean sameDestination(URL from, URL to) {
        return from.getHost().equalsIgnoreCase(to.getHost())
                && (from.getPort() == -1 ? from.getDefaultPort() : from.getPort())
                == (to.getPort() == -1 ? to.getDefaultPort() : to.getPort());
    }

    /** The URL a response redirects to, or null if the JDK would not follow it. */
    @SuppressWarnings("deprecation") // new URL(URL, String): the JDK resolves the Location as well.
    private static URL redirectTarget(HttpURLConnection http) throws IOException {
        final int code = http.getResponseCode();

        if (code < 300 || code > 307 || code == HttpURLConnection.HTTP_NOT_MODIFIED
                || code == HttpURLConnection.HTTP_USE_PROXY || code == 306) {
            return null;
        }

        final String location = http.getHeaderField("Location");

        if (location == null) {
            return null;
        }

        final URL target = new URL(http.getURL(), location);

        return target.getProtocol().equalsIgnoreCase(http.getURL().getProtocol()) ? target : null;
    }

    /**
     * Creates the connection of a request (it is not connected yet) with the credentials and the timeouts of this
     * endpoint.
     */
    URLConnection openConnection(String urlStr) throws IOException {
        return openConnection(urlStr, true);
    }

    /**
     * Creates the connection of a request (it is not connected yet) with the timeouts of this endpoint, and with its
     * credentials if {@code credentials} is true.
     */
    private URLConnection openConnection(String urlStr, boolean credentials) throws IOException {
        // QD sets its own timeouts (or the ones of its system properties); the timeouts set in the builder replace them.
        URLConnection connection = URLInputStream.openConnection(URLInputStream.resolveURL(urlStr),
                credentials ? userName : null, credentials ? password : null);

        if (connectTimeout != null) {
            connection.setConnectTimeout(connectTimeout);
        }

        if (readTimeout != null) {
            connection.setReadTimeout(readTimeout);
        }

        if (credentials && token != null && !token.isEmpty()) {
            connection.setRequestProperty("Authorization", "Bearer " + token);
        }

        return connection;
    }

    private byte[] zipToByteArray(URLConnection connection) throws IOException {
        StreamCompression streamCompression = createCompression();

        try (InputStream inputStream = streamCompression.decompress(
                connection.getInputStream()); ByteArrayOutput bao = new ByteArrayOutput()) {
            int read;
            byte[] data = new byte[16384];

            while ((read = inputStream.read(data, 0, data.length)) != -1) {
                bao.write(data, 0, read);
            }

            return bao.toByteArray();
        }
    }

    private StreamCompression createCompression() {
        return switch (compression) {
            case NONE -> StreamCompression.NONE;
            case ZIP -> StreamCompression.ZIP;
            case GZIP -> StreamCompression.GZIP;
        };
    }

    @SuppressWarnings("unchecked")
    private <E extends TimeSeriesEvent<?>> List<E> getEventsFromBytes(byte[] bytes, EventDelegate<?> delegate,
            AbstractQTPParser parser) {
        parser.setInput(new ByteArrayInput(bytes));

        List<E> result = new ArrayList<>();

        parser.parse(new MessageConsumerAdapter() {
            public void processData(DataIterator iterator, MessageType message) {
                RecordSource source = (RecordSource) iterator;
                RecordCursor cursor;
                while ((cursor = source.next()) != null) {
                    EventType<?> event = delegate.createEvent(cursor);
                    if (event != null) {
                        result.add((E) event);
                    }
                }
            }
        });

        return result;
    }

    private <E extends TimeSeriesEvent<?>> EventDelegate<?> createDelegate(Class<? extends E> eventType) {
        EventDelegate<?> delegate = null;
        DataRecord dataRecord = QDFactory.getDefaultScheme().findRecordByName(eventType.getSimpleName());

        for (EventDelegateFactory factory : Services.createServices(EventDelegateFactory.class, null)) {
            Collection<EventDelegate<?>> cDelegates = factory.createDelegates(dataRecord);

            if (cDelegates == null) {
                continue;
            }

            for (EventDelegate<?> cDelegate : cDelegates) {
                if (cDelegate.getContract() == QDContract.HISTORY && cDelegate.getEventType() == eventType) {
                    delegate = cDelegate;
                }
            }
        }

        return delegate;
    }
}
