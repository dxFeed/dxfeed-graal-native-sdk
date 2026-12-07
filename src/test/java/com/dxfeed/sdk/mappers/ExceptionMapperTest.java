// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.mappers;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import java.io.IOException;
import org.junit.Test;

/**
 * The text of {@code dxfg_exception_t.print_stack_trace} that {@link ExceptionMapper} builds: without the first line,
 * the credentials of every message masked. The masking of {@code message} is {@code CredentialMasker.maskedMessage},
 * covered by its own test; the native structure itself is filled in the library only (the C test
 * {@code CredentialMaskingTest}).
 */
public class ExceptionMapperTest {

    @Test
    public void printStackTraceHasNoFirstLineAndNoCredentials() {
        final RuntimeException exception = new RuntimeException("connect to 127.0.0.1:1[password=SECRET-1",
                new IOException("read https://bob:SECRET-2@example.com/ipf"));

        final String text = ExceptionMapper.printStackTrace(exception);

        assertFalse(text, text.contains("SECRET"));
        assertFalse(text, text.contains("connect to")); // The first line is the class name and the message.
        assertTrue(text, text.startsWith("\tat "));
        assertTrue(text, text.contains("Caused by: java.io.IOException: read https://****@example.com/ipf"));
    }
}
