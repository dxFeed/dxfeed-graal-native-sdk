// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.http;

import java.io.IOException;
import java.net.HttpURLConnection;
import java.net.ProtocolException;
import java.net.URL;
import java.net.URLConnection;

/**
 * Connects a request that a {@link ConnectionAbort} can end. The JDK would follow a redirect on a new socket that the
 * abort cannot reach, so the redirects are followed here, one connection each, by the rules of the JDK: the codes
 * 300-307 except 304, 305 and 306, the same protocol, at most {@code http.maxRedirects} (20) of them; the credentials
 * of the request are dropped from the first redirect to another host or port on.
 */
public final class AbortableConnect {

    // The redirect limit of the JDK.
    private static final int MAX_REDIRECTS = Integer.getInteger("http.maxRedirects", 20);

    /**
     * Creates the connections of a request with its timeouts and headers.
     */
    @FunctionalInterface
    public interface ConnectionFactory {

        /**
         * Creates a connection that is not connected yet.
         *
         * @param url         the URL of the request or of a redirect
         * @param credentials whether the connection gets the credentials of the request
         */
        URLConnection open(String url, boolean credentials) throws IOException;
    }

    private AbortableConnect() {
    }

    /**
     * Returns the connected connection of the URL or of the last redirect.
     *
     * @throws java.io.InterruptedIOException if the request is aborted
     */
    public static URLConnection connect(final String url, final ConnectionFactory factory, final ConnectionAbort abort)
            throws IOException {
        URLConnection connection = factory.open(url, true);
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
            abort.answered(connection);

            if (target == null) {
                return connection;
            }

            abort.close();

            if (redirects >= MAX_REDIRECTS) {
                throw new ProtocolException("Server redirected too many times (" + MAX_REDIRECTS + ")");
            }

            credentials &= sameDestination(http.getURL(), target);
            connection = factory.open(target.toString(), credentials);
        }
    }

    // As the JDK: the same host and port, so the credentials of the request may go there.
    private static boolean sameDestination(final URL from, final URL to) {
        return from.getHost().equalsIgnoreCase(to.getHost())
                && (from.getPort() == -1 ? from.getDefaultPort() : from.getPort())
                == (to.getPort() == -1 ? to.getDefaultPort() : to.getPort());
    }

    /** The URL a response redirects to, or null if the JDK would not follow it. */
    @SuppressWarnings("deprecation") // new URL(URL, String): the JDK resolves the Location as well.
    private static URL redirectTarget(final HttpURLConnection http) throws IOException {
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
}