// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.ipf;

import com.devexperts.auth.AuthToken;
import com.devexperts.io.URLInputStream;
import com.dxfeed.ipf.InstrumentProfile;
import com.dxfeed.ipf.InstrumentProfileReader;
import com.dxfeed.promise.Promise;
import com.dxfeed.sdk.http.AbortableConnect;
import com.dxfeed.sdk.http.AbortableRequest;
import com.dxfeed.sdk.http.ConnectionAbort;
import com.dxfeed.sdk.http.RequestPool;
import java.io.FilterInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.URL;
import java.net.URLConnection;
import java.util.List;

/**
 * The reads of instrument profiles as promises. A read does what {@link InstrumentProfileReader#readFromFile(String,
 * AuthToken)} does, but with its own timeouts, and the cancel of its promise closes the connection. The timeouts of
 * {@link URLInputStream} are constants of the isolate, so the connection is set up here.
 */
public final class InstrumentProfileRequests {

    // The property of the requests of InstrumentProfileReader: the server sends the profiles and ends the response.
    private static final String LIVE_PROPERTY = "X-Live";
    private static final String LIVE_NO = "no";

    private InstrumentProfileRequests() {
    }

    /**
     * Starts a read on a thread of the pool {@link RequestPool#INSTRUMENT_PROFILES}.
     *
     * @param address                      a URL, a file path or {@code <host>:<port>}
     * @param token                        the credentials, or {@code null} for the ones of the URL, if any
     * @param connectTimeoutInMilliseconds the timeout of each connect, 0: none
     * @param readTimeoutInMilliseconds    the timeout of each read of the response, 0: none
     * @throws IllegalArgumentException if the address is {@code null} or a timeout is negative
     */
    public static Promise<List<InstrumentProfile>> read(final String address, final AuthToken token,
            final int connectTimeoutInMilliseconds, final int readTimeoutInMilliseconds) {
        if (address == null) {
            throw new IllegalArgumentException("The address is null");
        }

        checkTimeout(connectTimeoutInMilliseconds, "connect");
        checkTimeout(readTimeoutInMilliseconds, "read");

        return AbortableRequest.submit(
                abort -> read(address, token, connectTimeoutInMilliseconds, readTimeoutInMilliseconds, abort),
                RequestPool.INSTRUMENT_PROFILES.get());
    }

    private static List<InstrumentProfile> read(final String address, final AuthToken token,
            final int connectTimeoutInMilliseconds, final int readTimeoutInMilliseconds, final ConnectionAbort abort)
            throws IOException {
        final URL source = URLInputStream.resolveURL(InstrumentProfileReader.resolveSourceURL(address));
        // The credentials of the URL are looked up here: the URL of a redirect to the same server has none.
        final AuthToken sourceToken = token != null ? token : tokenOf(source);

        final URLConnection connection = AbortableConnect.connect(source.toString(), (url, credentials) -> {
            final URLConnection next = URLInputStream.openConnection(URLInputStream.resolveURL(url),
                    credentials ? sourceToken : null);
            next.setConnectTimeout(connectTimeoutInMilliseconds);
            next.setReadTimeout(readTimeoutInMilliseconds);
            next.setRequestProperty(LIVE_PROPERTY, LIVE_NO);

            return next;
        }, abort);

        try (InputStream in = new AbortableInputStream(connection.getInputStream(), abort)) {
            URLInputStream.checkConnectionResponseCode(connection);

            return new InstrumentProfileReader().read(in, address);
        }
    }

    private static AuthToken tokenOf(final URL url) {
        final String userInfo = url.getUserInfo();

        return userInfo == null || userInfo.isEmpty() ? null : AuthToken.createBasicToken(userInfo);
    }

    private static void checkTimeout(final int timeoutInMilliseconds, final String kind) {
        if (timeoutInMilliseconds < 0) {
            throw new IllegalArgumentException(
                    "The " + kind + " timeout is negative: " + timeoutInMilliseconds + " ms");
        }
    }

    /** Ends the read of a source without a socket to close (a file) after the abort. */
    private static final class AbortableInputStream extends FilterInputStream {

        private final ConnectionAbort abort;

        AbortableInputStream(final InputStream in, final ConnectionAbort abort) {
            super(in);
            this.abort = abort;
        }

        @Override
        public int read() throws IOException {
            abort.checkAborted();

            return super.read();
        }

        @Override
        public int read(final byte[] bytes, final int offset, final int length) throws IOException {
            abort.checkAborted();

            return super.read(bytes, offset, length);
        }
    }
}