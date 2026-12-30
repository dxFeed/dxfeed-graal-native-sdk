// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.system;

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
     * which needs no isolate ({@code dxfg_v4_qtp_is_available} gives the same answer). Every build of the library has
     * it, the iOS ones included (where a network part fails to open).
     *
     * @since 3.20.0
     */
    public static final String TAPE_WRITER = "tape_writer";

    /**
     * {@code DXFG_V4_FEATURE_MESSAGE_CONNECTOR_CONTROL}: the start, stop, restart and reconnect of a message connector
     * and its reconnect delay ({@code dxfg_v4_MessageConnector_start} and the others of dxfg_v4_message_connector.h).
     *
     * @since 3.21.0
     */
    public static final String MESSAGE_CONNECTOR_CONTROL = "message_connector_control";

    /**
     * {@code DXFG_V4_FEATURE_ORCS_REQUEST_TIMEOUTS}: the timeouts of the requests to the price level service
     * ({@code dxfg_v4_PriceLevelService_setRequestSendingTimeout} and
     * {@code dxfg_v4_PriceLevelService_setRequestRunningTimeout} of dxfg_v4_orcs.h) and the close of the service as the
     * way to cancel them.
     *
     * @since 3.21.0
     */
    public static final String ORCS_REQUEST_TIMEOUTS = "orcs_request_timeouts";

    /**
     * {@code DXFG_V4_FEATURE_IPF_SYMBOL_FILTER}: the filter of the symbols of an instrument profile source
     * ({@code dxfg_v4_IPFSymbolFilter_create} and the others of dxfg_v4_ipf.h).
     *
     * @since 3.21.0
     */
    public static final String IPF_SYMBOL_FILTER = "ipf_symbol_filter";

    /**
     * {@code DXFG_V4_FEATURE_IPF_READ_PROMISE}: the read of instrument profiles as a promise with timeouts and a cancel
     * ({@code dxfg_v4_InstrumentProfileReader_readFromFilePromise} and its variants of dxfg_v4_ipf.h).
     *
     * @since 3.21.0
     */
    public static final String IPF_READ_PROMISE = "ipf_read_promise";

    /**
     * {@code DXFG_V4_FEATURE_SCHEDULE_VERIFICATION}: the verification of schedule definitions and defaults
     * ({@code dxfg_v4_Schedule_verifySchedule} and {@code dxfg_v4_Schedule_verifyDefaults} of dxfg_v4_schedule.h).
     *
     * @since 4.0.0
     */
    public static final String SCHEDULE_VERIFICATION = "schedule_verification";

    private static final Set<String> FEATURES = Set.of(EVENT_QUEUE, SHARED_EVENT_QUEUE, EVENT_QUEUE_READY_SIGNAL,
            FEED_FILTER, TIME_SERIES_TX_MODEL_EVENT_PEEK, MESSAGE_CONNECTORS, CONNECTION_ERRORS, RUNTIME_STATISTICS,
            MESSAGE_CONNECTOR_IO_STATISTICS, BUILD_INFO, TAPE_WRITER, MESSAGE_CONNECTOR_CONTROL,
            ORCS_REQUEST_TIMEOUTS, IPF_SYMBOL_FILTER, IPF_READ_PROMISE, SCHEDULE_VERIFICATION);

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

    private static String requireVersion() {
        final String version = System.getProperty(VERSION_PROPERTY);

        if (version == null || version.isEmpty()) {
            throw new IllegalStateException("The system property " + VERSION_PROPERTY + " is not set");
        }

        return version;
    }
}
