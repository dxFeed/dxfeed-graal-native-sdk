// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.common;

import java.io.PrintWriter;
import java.io.StringWriter;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Masks the credentials in a text that the SDK passes on to C or to a log: an exception message, a printed stack trace,
 * a log record, an address. Every match becomes {@link #MASK}; the rest of the text stays as it is.
 *
 * <p>It masks what QD's {@code LogUtil.hideCredentials} masks, and more:
 * <ul>
 *     <li>the value of the keys {@code user}, {@code password}, {@code login}, {@code token}, {@code authToken} and
 *     {@code auth} (any case) after {@code =}, up to {@code ] ) , ; &} or the end of the line: so the properties of a
 *     QD address ({@code host:port[login=entitle:...]}) and the parameters of a URL. QD's version knows only
 *     {@code user} and {@code password};</li>
 *     <li>the userinfo of {@code scheme://userinfo@host}, as QD does;</li>
 *     <li>{@code scheme://user:password} without {@code @}, as QD puts a URL into the message of an
 *     {@code AddressSyntaxException}: the {@code user:password} part when the part after its last colon is not a port
 *     (not all digits; a {@code .}, {@code !}, {@code ?}, {@code >} or <code>}</code> right after it ends a sentence, not
 *     the port). QD's version needs the
 *     {@code @}.</li>
 * </ul>
 * A value never spans a line break, so a printed stack trace keeps its frames. Masking is best effort on free text:
 * a secret under another key (also {@code accessToken=}: a letter before the key), a password of digits only in a URL
 * without {@code @}, the part of a value after {@code ] ) , ; &}, or a secret with a line break passes.
 */
public final class CredentialMasker {

    /** What every masked part becomes. */
    public static final String MASK = "****";

    // The key (not preceded by a letter or digit, so `dxfeed.password=` and `access_token=` match too) and its value.
    private static final Pattern KEY_VALUE = Pattern.compile(
            "(?<![A-Za-z0-9])(user|password|login|token|authToken|auth)=[^\\]),;&\\r\\n]+",
            Pattern.CASE_INSENSITIVE);

    // The userinfo before `@`, with QD's delimiters, so a password with a space, a quote or `#` is masked whole; a line
    // break ends it too, so a stack trace keeps its frames. `@` may be in the userinfo: the greedy match ends at the
    // last `@` before a delimiter.
    private static final Pattern USER_INFO = Pattern.compile("://[^/?\\[\\]()\\r\\n,;&]+@");

    // After USER_INFO: an authority without `@`, i.e. `host:port` or `user:password`. Spaces and quotes end it here:
    // without `@`, the text after a URL is no part of it.
    private static final Pattern AUTHORITY_WITHOUT_AT = Pattern.compile("://([^@/?#\\[\\]()\\s,;&\"']+)");

    // What may end a sentence right after a URL: `connect to tcp://host:7400.`
    private static final String TRAILING_PUNCTUATION = ".!?>}";

    private CredentialMasker() {
    }

    /**
     * Returns the text with the credentials masked; {@code null} for {@code null}.
     */
    public static String mask(final String text) {
        if (text == null) {
            return null;
        }

        String result = text;

        if (result.indexOf('=') >= 0) {
            result = KEY_VALUE.matcher(result).replaceAll(matchResult -> {
                final String match = matchResult.group();

                return Matcher.quoteReplacement(match.substring(0, match.indexOf('=') + 1) + MASK);
            });
        }

        if (result.contains("://")) {
            result = USER_INFO.matcher(result).replaceAll(Matcher.quoteReplacement("://" + MASK + "@"));
            result = AUTHORITY_WITHOUT_AT.matcher(result).replaceAll(matchResult -> {
                final String match = matchResult.group(1);
                int end = match.length();

                while (end > 0 && TRAILING_PUNCTUATION.indexOf(match.charAt(end - 1)) >= 0) {
                    end--;
                }

                final String authority = match.substring(0, end);
                final int colon = authority.lastIndexOf(':');

                return Matcher.quoteReplacement(colon >= 0 && !isPort(authority.substring(colon + 1))
                        ? "://" + MASK + match.substring(end)
                        : matchResult.group());
            });
        }

        return result;
    }

    /**
     * Returns the message of the throwable with the credentials masked; {@code null} if it has no message.
     */
    public static String maskedMessage(final Throwable throwable) {
        return mask(throwable.getMessage());
    }

    /**
     * Returns the output of {@link Throwable#printStackTrace()} with the credentials masked: the class names and the
     * frames as they are, the messages of the throwable, its causes and its suppressed throwables masked.
     */
    public static String maskedStackTrace(final Throwable throwable) {
        final StringWriter writer = new StringWriter();

        throwable.printStackTrace(new PrintWriter(writer));

        return mask(writer.toString());
    }

    // ASCII digits only, or nothing: `scheme://host:` holds no password either.
    private static boolean isPort(final String text) {
        for (int i = 0; i < text.length(); i++) {
            final char c = text.charAt(i);

            if (c < '0' || c > '9') {
                return false;
            }
        }

        return true;
    }
}
