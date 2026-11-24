// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.devexperts.qd.tools;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import java.io.IOException;
import java.io.InputStream;
import java.net.BindException;
import java.net.HttpURLConnection;
import java.net.SocketException;
import java.net.URL;
import java.net.UnknownHostException;
import org.junit.Test;

/** The methods of the metrics endpoint other than GET, and the texts of a server that cannot start. */
public class NetTestApiMetricsTest {
    @Test
    public void headHasTheHeadersWithoutABodyAndOtherMethodsAreNotAllowed() throws Exception {
        NetTestApiProducerSide side = new NetTestApiProducerSide(NetTestApi.parseArguments("p", ":0", "-S", "10"),
            new NetTestApi.Stop());
        NetTestApiMetrics metrics = NetTestApiMetrics.start("127.0.0.1", 0, side);
        try {
            HttpURLConnection head = open(metrics.url(), "HEAD");
            try {
                assertEquals(200, head.getResponseCode());
                assertEquals(NetTestApiMetrics.CONTENT_TYPE, head.getContentType());
                try (InputStream in = head.getInputStream()) {
                    assertEquals(0, in.readAllBytes().length);
                }
            } finally {
                head.disconnect();
            }
            HttpURLConnection post = open(metrics.url(), "POST");
            try {
                assertEquals(405, post.getResponseCode());
            } finally {
                post.disconnect();
            }
        } finally {
            metrics.stop();
        }
    }

    @Test
    public void aPortInUseSaysCannotBind() {
        assertEquals("--metrics-port cannot bind 127.0.0.1:9100: Address already in use: bind",
            NetTestApiSide.metricsFailure("127.0.0.1", 9100, new BindException("Address already in use: bind")));
    }

    @Test
    public void aSelectorThatCannotOpenItsSocketGetsTheHintOfTheSocketFolder() {
        IOException failure = new IOException(NetTestApiSide.SELECTOR_SOCKET_FAILURE,
            new SocketException("Invalid argument: connect"));
        assertEquals("--metrics-port cannot start the HTTP server on 127.0.0.1:9100: " +
            "Unable to establish loopback connection (Java cannot create the Unix domain socket of its NIO selector; " +
            "set -Djdk.net.unixdomain.tmpdir to a folder where it may)",
            NetTestApiSide.metricsFailure("127.0.0.1", 9100, failure));
        IOException wrapped = new IOException("wrapped", failure);
        assertTrue(NetTestApiSide.metricsFailure("127.0.0.1", 9100, wrapped).contains("jdk.net.unixdomain.tmpdir"));
    }

    @Test
    public void anotherFailureNamesTheServerWithoutTheHint() {
        assertEquals("--metrics-port cannot start the HTTP server on nohost:9100: nohost",
            NetTestApiSide.metricsFailure("nohost", 9100, new UnknownHostException("nohost")));
    }

    private static HttpURLConnection open(String url, String method) throws IOException {
        HttpURLConnection connection = (HttpURLConnection) new URL(url).openConnection();
        connection.setRequestMethod(method);
        connection.setConnectTimeout(5_000);
        connection.setReadTimeout(5_000);
        return connection;
    }
}
