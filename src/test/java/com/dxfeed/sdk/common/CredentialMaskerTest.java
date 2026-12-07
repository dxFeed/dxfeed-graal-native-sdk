// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.common;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;

import com.devexperts.util.LogUtil;
import com.dxfeed.api.DXEndpoint;
import java.io.IOException;
import java.util.List;
import org.junit.Test;

/**
 * {@link CredentialMasker}: what QD's {@code LogUtil.hideCredentials} masks, the keys and the userinfo it misses, the
 * texts it leaves as they are, and the exceptions QD throws for a malformed address with credentials. The secrets are
 * fake: every one contains {@code SECRET}.
 */
public class CredentialMaskerTest {

    private static final String SECRET = "SECRET";

    @Test
    public void nullStaysNull() {
        assertNull(CredentialMasker.mask(null));
        assertNull(CredentialMasker.maskedMessage(new RuntimeException()));
    }

    @Test
    public void masksWhatQdMasks() {
        for (final String text : List.of(
                "127.0.0.1:7300[user=bob,password=SECRET-1]",
                "127.0.0.1:7300[user=SECRET-1,password=SECRET-2]",
                "https://bob:SECRET-1@example.com/ipf",
                "(host1:1[user=a,password=SECRET-1])(host2:2[password=SECRET-2])",
                "https://example.com/ipf?user=bob&password=SECRET-1")) {
            assertFalse(LogUtil.hideCredentials(text), LogUtil.hideCredentials(text).contains(SECRET)); // QD's own
            assertMasked(text);
        }

        assertEquals("127.0.0.1:7300[user=****,password=****]",
                CredentialMasker.mask("127.0.0.1:7300[user=bob,password=SECRET-1]"));
        assertEquals("https://****@example.com/ipf", CredentialMasker.mask("https://bob:SECRET-1@example.com/ipf"));
    }

    @Test
    public void masksWhatQdMisses() {
        assertEquals("127.0.0.1:7300[login=****]", CredentialMasker.mask("127.0.0.1:7300[login=entitle:SECRET-1]"));
        assertEquals("127.0.0.1:7300[token=****]", CredentialMasker.mask("127.0.0.1:7300[token=SECRET-1]"));
        assertEquals("host:1[authToken=****,auth=****]", CredentialMasker.mask("host:1[authToken=SECRET-1,auth=SECRET-2]"));
        assertEquals("host:1[Password=****]", CredentialMasker.mask("host:1[Password=SECRET-1]"));
        assertEquals("-Ddxfeed.password=****", CredentialMasker.mask("-Ddxfeed.password=SECRET-1"));
        assertEquals("https://h/x?access_token=****&a=b", CredentialMasker.mask("https://h/x?access_token=SECRET-1&a=b"));
        // The address in the message of QD's AddressSyntaxException: no `@`, and a quote after it.
        assertEquals("Invalid filter: in \"https://****\"", CredentialMasker.mask("Invalid filter: in \"https://bob:SECRET-1\""));
        assertEquals("at https://****/ipf", CredentialMasker.mask("at https://bob:SECRET-1/ipf"));
        // An `@` in the password: the userinfo ends at the last `@`.
        assertEquals("https://****@host/x", CredentialMasker.mask("https://bob:SEC@RET-1@host/x"));
        // A space, a quote or `#` in the password: masked whole, as QD does.
        for (final String password : List.of("SEC RET-1", "SEC'RET-1", "SEC\"RET-1", "SEC#RET-1")) {
            final String text = "https://bob:" + password + "@host/x";

            assertFalse(LogUtil.hideCredentials(text), LogUtil.hideCredentials(text).contains("RET-1")); // QD's own
            assertEquals("https://****@host/x", CredentialMasker.mask(text));
        }
        // Punctuation after a password without `@` stays.
        assertEquals("to https://****.", CredentialMasker.mask("to https://bob:SECRET-1."));
        // A malformed property: the value runs to the end of the line, not further.
        assertEquals("in \"127.0.0.1:1[password=****\nnext line",
                CredentialMasker.mask("in \"127.0.0.1:1[password=SECRET-1\"\nnext line"));

        for (final String text : List.of(
                "127.0.0.1:7300[login=entitle:SECRET-1]",
                "127.0.0.1:7300[token=SECRET-1]",
                "\"https://bob:SECRET-1\"")) {
            assertTrue("QD misses " + text, LogUtil.hideCredentials(text).contains(SECRET));
            assertMasked(text);
        }
    }

    @Test
    public void leavesTextsWithoutCredentials() {
        for (final String text : List.of(
                "127.0.0.1:7300",
                "(host1:7300)(host2:7301)",
                "host:7300[tls=true,trustStore=store.jks]",
                "https://example.com:8443/ipf?compression=zip",
                "https://[::1]:8443/ipf",
                "https://host:",
                "Cannot connect to tcp://host:7400.", // The end of a sentence, not a port.
                "Connected <tcp://host:7400>!",
                "Cannot connect to tcp://host:7400: refused",
                "file:///C:/data/profiles.ipf",
                "tape:data.qds[format=text,time=2026-12-07T10:00:00Z]",
                "Port number format error in \"127.0.0.1:x\"",
                "\tat com.devexperts.qd.qtp.MessageConnectors.parseAddress(MessageConnectors.java:42)",
                "Caused by: java.net.ConnectException: Connection refused",
                "username=bob")) { // `user` inside another word is no key
            assertEquals(text, CredentialMasker.mask(text));
        }
    }

    @Test
    public void masksEveryMessageOfAStackTraceAndKeepsItsLines() {
        final RuntimeException exception = new RuntimeException("outer 127.0.0.1:1[token=SECRET-1",
                new IOException("inner https://bob:SECRET-2@host/x"));
        exception.addSuppressed(new IllegalStateException("suppressed [password=SECRET-3]"));

        final String original = stackTrace(exception);
        final String masked = CredentialMasker.maskedStackTrace(exception);

        assertTrue(original.contains(SECRET));
        assertFalse(masked, masked.contains(SECRET));
        assertEquals(original.lines().count(), masked.lines().count());
        assertTrue(masked, masked.contains("Caused by: java.io.IOException: inner https://****@host/x"));
        assertTrue(masked, masked.contains("Suppressed: java.lang.IllegalStateException: suppressed [password=****]"));
        // The frames stay as they are.
        assertEquals(original.lines().filter(line -> line.contains("\tat ")).toList(),
                masked.lines().filter(line -> line.contains("\tat ")).toList());
    }

    // The exceptions QD throws at the connect of a malformed address: the address with its credentials is in the
    // message (checked with QDS 3.359).
    @Test
    public void masksTheExceptionsOfAMalformedAddress() {
        for (final String address : List.of(
                "127.0.0.1:1[password=SECRET-1",
                "127.0.0.1:1[user=bob,password=SECRET-1",
                "127.0.0.1:1[login=entitle:SECRET-1",
                "127.0.0.1:1[token=SECRET-1",
                "https://bob:SECRET-1")) {
            final DXEndpoint endpoint = DXEndpoint.create(DXEndpoint.Role.FEED);

            try {
                final Throwable exception = assertThrows(address, Throwable.class, () -> endpoint.connect(address));

                assertTrue(address + ": the leak this masks", stackTrace(exception).contains(SECRET));
                assertFalse(address, String.valueOf(CredentialMasker.maskedMessage(exception)).contains(SECRET));
                assertFalse(address, CredentialMasker.maskedStackTrace(exception).contains(SECRET));
                assertTrue(address, CredentialMasker.maskedStackTrace(exception).contains(CredentialMasker.MASK));
            } finally {
                endpoint.close();
            }
        }
    }

    private static void assertMasked(final String text) {
        final String masked = CredentialMasker.mask(text);

        assertFalse(text + " -> " + masked, masked.contains(SECRET));
        assertTrue(text + " -> " + masked, masked.contains(CredentialMasker.MASK));
    }

    private static String stackTrace(final Throwable throwable) {
        final java.io.StringWriter writer = new java.io.StringWriter();

        throwable.printStackTrace(new java.io.PrintWriter(writer));

        return writer.toString();
    }
}
