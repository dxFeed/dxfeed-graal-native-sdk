// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.system;

import java.util.HashSet;
import java.util.Set;

/**
 * The release version, the advanced revision and the features of the SDK, which {@code dxfg_v4_system_get_version},
 * {@code dxfg_v4_system_get_advanced_revision} and {@code dxfg_v4_system_is_feature_supported} report (see
 * dxfg_v4_system.h).
 *
 * <p>The class is initialized when the native image is built, so the version is the one of the build.
 */
public final class SdkFeatures {

    /**
     * The system property with the version of the SDK: a build argument of native-image (and of the tests) set to
     * {@code project.version}.
     */
    public static final String VERSION_PROPERTY = "dxfg.sdk.version";

    /**
     * The system property that is {@code true} when the library is built without the tape writer (the iOS builds): a
     * build argument of native-image set to {@code tape.writer.skip}. Without it the library has the writer.
     */
    public static final String TAPE_WRITER_SKIP_PROPERTY = "dxfg.sdk.tape.writer.skip";

    /** The version of the SDK release, e.g. {@code 3.13.0}. */
    public static final String VERSION = requireVersion();

    /** The revision of the experimental functions: {@code DXFG_V4_ADVANCED_REVISION} of dxfg_v4_system.h. */
    public static final int ADVANCED_REVISION = 1;

    /** {@code DXFG_V4_FEATURE_EVENT_QUEUE}: the event queue of one subscription (MDAPI-466). */
    public static final String EVENT_QUEUE = "event_queue";

    /** {@code DXFG_V4_FEATURE_SHARED_EVENT_QUEUE}: the shared event queue and its executor (MDAPI-468). */
    public static final String SHARED_EVENT_QUEUE = "shared_event_queue";

    /** {@code DXFG_V4_FEATURE_EVENT_QUEUE_READY_SIGNAL}: the ready signal of an event queue (MDAPI-485). */
    public static final String EVENT_QUEUE_READY_SIGNAL = "event_queue_ready_signal";

    /** {@code DXFG_V4_FEATURE_FEED_FILTER}: the feed filter, its builder, tracker and listener (MDAPI-492). */
    public static final String FEED_FILTER = "feed_filter";

    /**
     * {@code DXFG_V4_FEATURE_TIME_SERIES_TX_MODEL_EVENT_PEEK}: the event peek of a time series model with a C function
     * (MDAPI-490).
     */
    public static final String TIME_SERIES_TX_MODEL_EVENT_PEEK = "time_series_tx_model_event_peek";

    /**
     * {@code DXFG_V4_FEATURE_MESSAGE_CONNECTORS}: the message connectors of an endpoint, their getters and listener
     * (MDAPI-478).
     */
    public static final String MESSAGE_CONNECTORS = "message_connectors";

    /**
     * {@code DXFG_V4_FEATURE_CONNECTION_ERRORS}: the last connection error of a message connector and of an endpoint
     * (MDAPI-477).
     */
    public static final String CONNECTION_ERRORS = "connection_errors";

    /**
     * {@code DXFG_V4_FEATURE_RUNTIME_STATISTICS}: the runtime statistics of the isolate (MDAPI-529).
     */
    public static final String RUNTIME_STATISTICS = "runtime_statistics";

    /**
     * {@code DXFG_V4_FEATURE_MESSAGE_CONNECTOR_IO_STATISTICS}: the I/O statistics of a message connector (MDAPI-578).
     *
     * @since 3.18.0
     */
    public static final String MESSAGE_CONNECTOR_IO_STATISTICS = "message_connector_io_statistics";

    /**
     * {@code DXFG_V4_FEATURE_BUILD_INFO}: the build info of the library ({@code dxfg_v4_system_get_build_info}).
     *
     * @since 3.19.0
     */
    public static final String BUILD_INFO = "build_info";

    /**
     * {@code DXFG_V4_FEATURE_TAPE_WRITER}: the writer of dxfg_v4_qtp_writer.h (and of the deprecated dxfg_v4_tape.h),
     * which needs no isolate ({@code dxfg_v4_qtp_is_available} gives the same answer). The library built without it (see
     * {@link #TAPE_WRITER_SKIP_PROPERTY}) does not report it.
     *
     * @since 3.20.0
     */
    public static final String TAPE_WRITER = "tape_writer";

    /**
     * Whether the library has the tape writer linked in: {@code false} when it is built without it (see
     * {@link #TAPE_WRITER_SKIP_PROPERTY}). A constant of the build, so the Java calls of the writer are not compiled
     * into a library without it and do not reach its link.
     */
    public static final boolean TAPE_WRITER_LINKED = !Boolean.getBoolean(TAPE_WRITER_SKIP_PROPERTY);

    private static final Set<String> FEATURES = features(TAPE_WRITER_LINKED);

    private SdkFeatures() {
    }

    /**
     * Tells whether the SDK supports the feature: an unknown name, also an empty one, is not supported.
     *
     * @param name the name of the feature
     * @return {@code true} if the feature is supported
     * @throws IllegalArgumentException if the name is {@code null}
     */
    public static boolean isSupported(final String name) {
        if (name == null) {
            throw new IllegalArgumentException("The feature name is null");
        }

        return FEATURES.contains(name);
    }

    /**
     * The features of a library with or without the tape writer.
     *
     * @param tapeWriter whether the library has the tape writer
     * @return the names of the features
     */
    static Set<String> features(final boolean tapeWriter) {
        final Set<String> features = new HashSet<>(Set.of(EVENT_QUEUE, SHARED_EVENT_QUEUE, EVENT_QUEUE_READY_SIGNAL,
                FEED_FILTER, TIME_SERIES_TX_MODEL_EVENT_PEEK, MESSAGE_CONNECTORS, CONNECTION_ERRORS,
                RUNTIME_STATISTICS, MESSAGE_CONNECTOR_IO_STATISTICS, BUILD_INFO));

        if (tapeWriter) {
            features.add(TAPE_WRITER);
        }

        return Set.copyOf(features);
    }

    private static String requireVersion() {
        final String version = System.getProperty(VERSION_PROPERTY);

        if (version == null || version.isEmpty()) {
            throw new IllegalStateException("The system property " + VERSION_PROPERTY + " is not set");
        }

        return version;
    }
}
