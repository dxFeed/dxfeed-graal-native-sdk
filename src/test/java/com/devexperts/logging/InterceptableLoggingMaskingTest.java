// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.devexperts.logging;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;

import java.util.ArrayList;
import java.util.List;
import java.util.logging.Level;
import java.util.logging.LogRecord;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;

/**
 * The listener that passes the log records on to C (dxfg_logging.h) gets the message and the formatted message with
 * the credentials masked; the exception reaches it as it is, its mapper to C masks it. The secrets are fake: every one
 * contains SECRET.
 */
public class InterceptableLoggingMaskingTest {

    private InterceptableLoggingListener listener;

    @Before
    public void saveListener() {
        synchronized (InterceptableLogging.lock) {
            listener = InterceptableLogging.listener_;
        }
    }

    @After
    public void restoreListener() {
        synchronized (InterceptableLogging.lock) {
            InterceptableLogging.listener_ = listener;
        }
    }

    @Test
    public void listenerGetsTheTextsWithTheCredentialsMasked() {
        final List<String> texts = new ArrayList<>();
        final List<Throwable> exceptions = new ArrayList<>();

        synchronized (InterceptableLogging.lock) {
            InterceptableLogging.listener_ = (level, timestamp, threadName, threadId, loggerName, message, exception,
                    formattedMessage) -> {
                texts.add(message);
                texts.add(formattedMessage);
                exceptions.add(exception);
            };
        }

        final InterceptableLogging.LoggingHandler handler = new InterceptableLogging.LoggingHandler();
        handler.setFormatter(new LogFormatter());

        final LogRecord record = new LogRecord(Level.INFO, "Connecting to 127.0.0.1:1[user=bob,token=SECRET-1]");
        final RuntimeException exception = new RuntimeException("https://bob:SECRET-2@example.com/ipf");
        record.setLoggerName("com.devexperts.qd.Test");
        record.setThrown(exception);

        handler.publish(record);

        assertEquals(2, texts.size());
        assertEquals("Connecting to 127.0.0.1:1[user=****,token=****]", texts.get(0));
        assertFalse(texts.get(1), texts.get(1).contains("SECRET"));
        assertTrue(texts.get(1), texts.get(1).contains("https://****@example.com/ipf")); // The stack trace.
        assertTrue(texts.get(1), texts.get(1).contains("\tat ")); // Its frames stay.
        assertSame(exception, exceptions.get(0));
    }
}
