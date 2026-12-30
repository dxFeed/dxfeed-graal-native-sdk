// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.system;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class SdkFeaturesTest {

    @Test
    public void versionIsTheOneOfTheBuild() {
        // The build sets the property to project.version for the tests, as for native-image.
        assertEquals(System.getProperty(SdkFeatures.VERSION_PROPERTY), SdkFeatures.VERSION);
        assertFalse(SdkFeatures.VERSION.isEmpty());
    }

    @Test
    public void advancedRevisionStartsAtOne() {
        assertEquals(2, SdkFeatures.ADVANCED_REVISION);
    }

    @Test
    public void eventQueueFeaturesAreSupported() {
        assertTrue(SdkFeatures.isSupported(SdkFeatures.EVENT_QUEUE));
        assertTrue(SdkFeatures.isSupported(SdkFeatures.SHARED_EVENT_QUEUE));
        assertTrue(SdkFeatures.isSupported(SdkFeatures.EVENT_QUEUE_READY_SIGNAL));
        assertTrue(SdkFeatures.isSupported("event_queue"));
        assertTrue(SdkFeatures.isSupported("shared_event_queue"));
        assertTrue(SdkFeatures.isSupported("event_queue_ready_signal"));
    }

    @Test
    public void feedFilterFeatureIsSupported() {
        assertTrue(SdkFeatures.isSupported(SdkFeatures.FEED_FILTER));
        assertTrue(SdkFeatures.isSupported("feed_filter"));
    }

    @Test
    public void timeSeriesTxModelEventPeekIsSupported() {
        assertTrue(SdkFeatures.isSupported(SdkFeatures.TIME_SERIES_TX_MODEL_EVENT_PEEK));
        assertTrue(SdkFeatures.isSupported("time_series_tx_model_event_peek"));
    }

    @Test
    public void messageConnectorsFeatureIsSupported() {
        assertTrue(SdkFeatures.isSupported(SdkFeatures.MESSAGE_CONNECTORS));
        assertTrue(SdkFeatures.isSupported("message_connectors"));
    }

    @Test
    public void connectionErrorsFeatureIsSupported() {
        assertTrue(SdkFeatures.isSupported(SdkFeatures.CONNECTION_ERRORS));
        assertTrue(SdkFeatures.isSupported("connection_errors"));
    }

    @Test
    public void runtimeStatisticsFeatureIsSupported() {
        assertTrue(SdkFeatures.isSupported(SdkFeatures.RUNTIME_STATISTICS));
        assertTrue(SdkFeatures.isSupported("runtime_statistics"));
    }

    @Test
    public void messageConnectorIoStatisticsFeatureIsSupported() {
        assertTrue(SdkFeatures.isSupported(SdkFeatures.MESSAGE_CONNECTOR_IO_STATISTICS));
        assertTrue(SdkFeatures.isSupported("message_connector_io_statistics"));
    }

    @Test
    public void buildInfoFeatureIsSupported() {
        assertTrue(SdkFeatures.isSupported(SdkFeatures.BUILD_INFO));
        assertTrue(SdkFeatures.isSupported("build_info"));
    }

    @Test
    public void tapeWriterFeatureIsSupported() {
        assertTrue(SdkFeatures.isSupported(SdkFeatures.TAPE_WRITER));
        assertTrue(SdkFeatures.isSupported("tape_writer"));
    }

    @Test
    public void messageConnectorControlFeatureIsSupported() {
        assertTrue(SdkFeatures.isSupported(SdkFeatures.MESSAGE_CONNECTOR_CONTROL));
        assertTrue(SdkFeatures.isSupported("message_connector_control"));
    }

    @Test
    public void orcsRequestTimeoutsFeatureIsSupported() {
        assertTrue(SdkFeatures.isSupported(SdkFeatures.ORCS_REQUEST_TIMEOUTS));
        assertTrue(SdkFeatures.isSupported("orcs_request_timeouts"));
    }

    @Test
    public void ipfFeaturesAreSupported() {
        assertTrue(SdkFeatures.isSupported(SdkFeatures.IPF_SYMBOL_FILTER));
        assertTrue(SdkFeatures.isSupported("ipf_symbol_filter"));
        assertTrue(SdkFeatures.isSupported(SdkFeatures.IPF_READ_PROMISE));
        assertTrue(SdkFeatures.isSupported("ipf_read_promise"));
    }

    @Test
    public void scheduleVerificationIsSupported() {
        assertTrue(SdkFeatures.isSupported(SdkFeatures.SCHEDULE_VERIFICATION));
        assertTrue(SdkFeatures.isSupported("schedule_verification"));
    }

    @Test
    public void unknownAndEmptyNamesAreNotSupported() {
        assertFalse(SdkFeatures.isSupported("no_such_feature"));
        assertFalse(SdkFeatures.isSupported(""));
        assertFalse(SdkFeatures.isSupported("EVENT_QUEUE"));
    }

    @Test
    public void nullNameIsAnError() {
        assertThrows(IllegalArgumentException.class, () -> SdkFeatures.isSupported(null));
    }
}
