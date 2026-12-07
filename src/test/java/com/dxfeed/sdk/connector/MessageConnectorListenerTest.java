// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.connector;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;

import com.devexperts.qd.qtp.MessageConnector;
import com.devexperts.qd.qtp.MessageConnectorState;
import com.dxfeed.api.DXEndpoint;
import java.util.List;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.function.Consumer;
import org.junit.Test;

/**
 * {@link ConnectorStateListener} on endpoints with real QD connectors on loopback: the listener is called on the
 * thread of the dispatcher, keeps working after a {@code connect} to another address, may call {@code connect} and read
 * the statistics from its call, gets the connectors of its own endpoint only, and is silent once deactivated.
 */
public class MessageConnectorListenerTest extends ConnectorTestSupport {

    // A listener that is deactivated stays silent this long while the connector keeps reconnecting.
    private static final long QUIET_MILLIS = 2000;

    // One call of the listener. A single list of these keeps the connector, its state and the thread of a call
    // together while the test reads them and the dispatcher adds more.
    private record Call(MessageConnector connector, MessageConnectorState state, String thread) {
    }

    private static final class RecordingListener extends ConnectorStateListener {
        final List<Call> calls = new CopyOnWriteArrayList<>();
        volatile Consumer<MessageConnector> action = connector -> {
        };

        @Override
        protected void callNative(final MessageConnector connector) {
            calls.add(new Call(connector, connector.getState(), Thread.currentThread().getName()));
            action.accept(connector);
        }

        boolean saw(final MessageConnector connector, final MessageConnectorState state) {
            for (Call call : calls) {
                if (call.connector() == connector && call.state() == state) {
                    return true;
                }
            }

            return false;
        }
    }

    @Test
    public void rejectsNullAndForeignEndpoints() {
        final RecordingListener listener = new RecordingListener();

        assertThrows(IllegalArgumentException.class, () -> ConnectorMonitor.addListener(null, listener));
        assertThrows(IllegalArgumentException.class, () -> ConnectorMonitor.removeListener(null, listener));
    }

    @Test
    public void listenerIsCalledOnTheDispatcherThreadAndFollowsNewConnectors() throws Exception {
        final Publisher publisher = startPublisher();
        final DXEndpoint feed = create(DXEndpoint.Role.FEED);
        final RecordingListener listener = new RecordingListener();

        ConnectorMonitor.addListener(feed, listener);
        feed.connect("127.0.0.1:" + publisher.port());

        final MessageConnector first = MessageConnectors.getConnectors(feed).getFirst();

        await("CONNECTED", () -> listener.saw(first, MessageConnectorState.CONNECTED));

        for (Call call : listener.calls) {
            assertEquals(ConnectorDispatcher.THREAD_NAME, call.thread());
        }

        // The publisher goes away: the client reports that it is not connected.
        publisher.endpoint().closeAndAwaitTermination();
        await("a state other than CONNECTED", () -> listener.saw(first, MessageConnectorState.CONNECTING) ||
                listener.saw(first, MessageConnectorState.DISCONNECTED));

        // The connector of a new address is reported without adding the listener again.
        final int otherPort = startPublisher().port();
        feed.connect("127.0.0.1:" + otherPort);

        final MessageConnector second = MessageConnectors.getConnectors(feed).getFirst();

        assertFalse(first == second);
        await("CONNECTED of the new connector", () -> listener.saw(second, MessageConnectorState.CONNECTED));
    }

    @Test
    public void listenerMayConnectAndReadStatisticsFromItsCall() throws Exception {
        final int port = startPublisher().port();

        final DXEndpoint feed = create(DXEndpoint.Role.FEED);
        final RecordingListener listener = new RecordingListener();
        final CountDownLatch reconnected = new CountDownLatch(1);
        final String target = "127.0.0.1:" + port;

        listener.action = connector -> {
            MessageConnectors.getStatistics(connector);

            if (connector.getAddress().equals("127.0.0.1:1")) {
                feed.connect(target);
            } else if (connector.getState() == MessageConnectorState.CONNECTED) {
                reconnected.countDown();
            }
        };

        ConnectorMonitor.addListener(feed, listener);
        feed.connect("127.0.0.1:1");

        assertTrue("No deadlock: the listener connected the endpoint to the publisher",
                reconnected.await(TIMEOUT_MILLIS, TimeUnit.MILLISECONDS));
    }

    @Test
    public void eachListenerGetsTheConnectorsOfItsOwnEndpoint() throws Exception {
        final int port = startPublisher().port();

        final DXEndpoint feed1 = create(DXEndpoint.Role.FEED);
        final DXEndpoint feed2 = create(DXEndpoint.Role.FEED);
        final RecordingListener listener1 = new RecordingListener();
        final RecordingListener listener2 = new RecordingListener();

        ConnectorMonitor.addListener(feed1, listener1);
        ConnectorMonitor.addListener(feed2, listener2);
        feed1.connect("127.0.0.1:" + port);
        feed2.connect("127.0.0.1:" + port);

        final MessageConnector connector1 = MessageConnectors.getConnectors(feed1).getFirst();
        final MessageConnector connector2 = MessageConnectors.getConnectors(feed2).getFirst();

        // Same default names, different endpoints.
        assertEquals(connector1.getName(), connector2.getName());
        await("CONNECTED of both", () -> listener1.saw(connector1, MessageConnectorState.CONNECTED) &&
                listener2.saw(connector2, MessageConnectorState.CONNECTED));

        for (Call call : listener1.calls) {
            assertTrue(call.connector() == connector1);
        }

        for (Call call : listener2.calls) {
            assertTrue(call.connector() == connector2);
        }
    }

    @Test
    public void listenerAddedToConnectedEndpointGetsOnlyLaterChanges() throws Exception {
        final int port = startPublisher().port();

        final DXEndpoint feed = create(DXEndpoint.Role.FEED).connect("127.0.0.1:" + port);
        final MessageConnector connector = MessageConnectors.getConnectors(feed).getFirst();

        await("the client socket", () -> connector.getState() == MessageConnectorState.CONNECTED);

        // QD calls a new QD listener for the current connectors within its add: neither the first listener, which
        // creates the monitor, nor the second one may get these calls.
        final RecordingListener first = new RecordingListener();
        final RecordingListener second = new RecordingListener();

        ConnectorMonitor.addListener(feed, first);
        ConnectorMonitor.addListener(feed, second);
        Thread.sleep(QUIET_MILLIS);

        assertEquals(0, first.calls.size());
        assertEquals(0, second.calls.size());

        feed.reconnect();
        await("the calls of a reconnect", () -> first.calls.size() > 0 && second.calls.size() > 0);
    }

    @Test
    public void removedOrDeactivatedListenerIsSilent() throws Exception {
        final DXEndpoint feed = create(DXEndpoint.Role.FEED);
        final RecordingListener removed = new RecordingListener();
        final RecordingListener deactivated = new RecordingListener();
        final RecordingListener watcher = new RecordingListener();

        ConnectorMonitor.addListener(feed, removed);
        // A second add of the same listener changes nothing: one remove below silences it.
        ConnectorMonitor.addListener(feed, removed);
        ConnectorMonitor.addListener(feed, deactivated);
        ConnectorMonitor.addListener(feed, watcher);

        // A connector to a closed port reconnects again and again: a stream of state changes.
        feed.connect("127.0.0.1:1");
        await("the first calls", () -> removed.calls.size() > 0 && deactivated.calls.size() > 0);

        ConnectorMonitor.removeListener(feed, removed);
        deactivated.deactivate();
        // A remove of a listener that is not added is no error.
        ConnectorMonitor.removeListener(feed, new RecordingListener());

        // The deactivation waits for a call in progress: no call comes after it returns.
        final int deactivatedCalls = deactivated.calls.size();
        final int watched = watcher.calls.size();

        // The remove does not wait: the change that the dispatcher delivers at that moment may still reach the removed
        // listener. The listeners are called in the order they were added and the watcher is the last one, so once it is
        // called again, that delivery has passed the removed listener.
        feed.reconnect();
        await("a call of the listener that stays", () -> watcher.calls.size() > watched);

        final int removedCalls = removed.calls.size();
        final int watchedAfterRemove = watcher.calls.size();

        feed.reconnect();
        await("a later call of the listener that stays", () -> watcher.calls.size() > watchedAfterRemove);
        Thread.sleep(QUIET_MILLIS);

        assertEquals(removedCalls, removed.calls.size());
        assertEquals(deactivatedCalls, deactivated.calls.size());
    }

    @Test
    public void listenerDeactivatesItselfFromItsCall() throws Exception {
        final DXEndpoint feed = create(DXEndpoint.Role.FEED);
        final RecordingListener listener = new RecordingListener();
        final CountDownLatch returned = new CountDownLatch(1);

        listener.action = connector -> {
            listener.deactivate();
            returned.countDown();
        };

        ConnectorMonitor.addListener(feed, listener);
        feed.connect("127.0.0.1:1");

        assertTrue("The deactivation from the call returned", returned.await(TIMEOUT_MILLIS, TimeUnit.MILLISECONDS));

        feed.reconnect();
        Thread.sleep(QUIET_MILLIS);

        assertEquals(1, listener.calls.size());
    }
}
