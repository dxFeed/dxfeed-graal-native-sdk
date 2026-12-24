// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.orcs;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;

import com.devexperts.rmi.RMIEndpoint;
import com.devexperts.rmi.RMIException;
import com.devexperts.rmi.RMIExceptionType;
import com.dxfeed.event.candle.CandleSymbol;
import com.dxfeed.event.market.Order;
import com.dxfeed.event.market.OrderSource;
import com.dxfeed.event.market.Quote;
import com.dxfeed.orcs.api.AuthOrderSource;
import com.dxfeed.orcs.api.PriceLevelService;
import java.io.IOException;
import java.lang.reflect.Proxy;
import java.lang.reflect.UndeclaredThrowableException;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;

/**
 * The timeouts of the ORCS requests and the close of the service as the way to cancel a request in progress, against an
 * RMI server on a loopback port whose service answers only when the test lets it.
 */
public class PriceLevelServiceHolderTest {

    private static final CandleSymbol SYMBOL = CandleSymbol.valueOf("AAPL{=d,gr=1}");
    private static final long TIMEOUT_SECONDS = 20;
    // RMI checks short timeouts once a second.
    private static final long LONGER_THAN_A_TIMEOUT_CHECK_MILLIS = 2500;

    private final CountDownLatch requestArrived = new CountDownLatch(1);
    private final CountDownLatch answer = new CountDownLatch(1);
    // The mutable collections: the serial class allow list of the SDK refuses the ones of List.of() and its siblings.
    private volatile Object result = new ArrayList<>();
    private volatile Object[] arguments;
    private RMIEndpoint server;
    private String address;

    @Before
    public void startServer() throws IOException {
        final int port = freePort();
        final PriceLevelService service = (PriceLevelService) Proxy.newProxyInstance(
                PriceLevelService.class.getClassLoader(),
                new Class<?>[]{PriceLevelService.class},
                (proxy, method, args) -> {
                    arguments = args;
                    requestArrived.countDown();
                    answer.await();

                    if (result instanceof Throwable) {
                        throw (Throwable) result;
                    }

                    return result;
                });

        server = RMIEndpoint.createEndpoint(RMIEndpoint.Side.SERVER);
        server.getServer().export(service, PriceLevelService.class);
        server.connect(":" + port + "[bindaddr=127.0.0.1]");
        address = "127.0.0.1:" + port;
    }

    @After
    public void stopServer() {
        answer.countDown();
        server.close();
    }

    @Test
    public void everyRequestReachesTheService() throws Exception {
        answer.countDown();

        try (PriceLevelServiceHolder holder = new PriceLevelServiceHolder(address)) {
            final Order order = new Order("AAPL");

            order.setPrice(12.5);
            result = new ArrayList<>(List.of(order));

            final List<Order> orders = holder.getOrders(SYMBOL, OrderSource.NTV, 1, 2, "caller");

            assertEquals(1, orders.size());
            assertEquals(12.5, orders.get(0).getPrice(), 0.0);
            assertArrayEquals(new Object[]{SYMBOL, OrderSource.NTV.id(), 1L, 2L, "caller"}, arguments);
            holder.getOrders(SYMBOL, OrderSource.NTV, 1, 2);
            assertArrayEquals(new Object[]{SYMBOL, OrderSource.NTV.id(), 1L, 2L, "dxfg"}, arguments);

            result = new ArrayList<>(List.of(new Quote("AAPL")));

            assertEquals("AAPL", holder.getQuotes(SYMBOL, 3, 4, "caller").get(0).getEventSymbol());
            assertArrayEquals(new Object[]{SYMBOL, 3L, 4L, "caller"}, arguments);
            holder.getQuotes(SYMBOL, 3, 4);
            assertArrayEquals(new Object[]{SYMBOL, 3L, 4L, "dxfg"}, arguments);

            result = AuthOrderSource.create(new HashMap<>(Map.of(OrderSource.NTV.id(), new HashSet<>(Set.of("AAPL")))));

            assertEquals(Map.of(OrderSource.NTV.id(), Set.of("AAPL")), holder.getAuthOrderSource().getByIds());
        }
    }

    @Test
    public void anErrorOfTheServiceIsThrownAsItIs() throws Exception {
        answer.countDown();
        result = new IllegalArgumentException("unsupported");

        try (PriceLevelServiceHolder holder = new PriceLevelServiceHolder(address)) {
            final IllegalArgumentException error = assertThrows(IllegalArgumentException.class,
                    () -> holder.getOrders(SYMBOL, OrderSource.NTV, 0, 1));

            assertEquals("unsupported", error.getMessage());
            assertTrue(Arrays.stream(error.getStackTrace())
                    .anyMatch(frame -> frame.getClassName().equals(PriceLevelServiceHolder.class.getName())));
        }
    }

    @Test
    public void aCheckedErrorOfTheServiceIsWrapped() throws Exception {
        answer.countDown();
        result = new IOException("broken");

        try (PriceLevelServiceHolder holder = new PriceLevelServiceHolder(address)) {
            final UndeclaredThrowableException error = assertThrows(UndeclaredThrowableException.class,
                    () -> holder.getOrders(SYMBOL, OrderSource.NTV, 0, 1));

            assertSame(UndeclaredThrowableException.class, error.getClass());
            assertNotNull(error.getCause());
        }
    }

    @Test
    public void theTimeoutZeroMeansNoLimit() throws Exception {
        try (PriceLevelServiceHolder holder = new PriceLevelServiceHolder(address)) {
            holder.setRequestSendingTimeout(0);
            holder.setRequestRunningTimeout(0);

            final CompletableFuture<List<Order>> orders = getOrders(holder);

            assertTrue(requestArrived.await(TIMEOUT_SECONDS, TimeUnit.SECONDS));
            assertStillWaits(orders, LONGER_THAN_A_TIMEOUT_CHECK_MILLIS);
            answer.countDown();
            assertTrue(orders.get(TIMEOUT_SECONDS, TimeUnit.SECONDS).isEmpty());
        }
    }

    @Test
    public void theSendingTimeoutZeroWaitsForTheConnection() throws Exception {
        try (PriceLevelServiceHolder holder = new PriceLevelServiceHolder("127.0.0.1:" + freePort())) {
            holder.setRequestSendingTimeout(0);
            assertStillWaits(getOrders(holder), LONGER_THAN_A_TIMEOUT_CHECK_MILLIS);
        }
    }

    @Test
    public void theRunningTimeoutEndsARequestToASilentService() throws Exception {
        try (PriceLevelServiceHolder holder = new PriceLevelServiceHolder(address)) {
            holder.setRequestRunningTimeout(500);

            final long start = System.nanoTime();
            final CompletableFuture<List<Order>> orders = getOrders(holder);

            assertFailsWith(RMIExceptionType.REQUEST_RUNNING_TIMEOUT, orders);
            assertTrue(TimeUnit.NANOSECONDS.toMillis(System.nanoTime() - start) >= 500);
        }
    }

    @Test
    public void theRunningTimeoutEndsARequestInProgress() throws Exception {
        try (PriceLevelServiceHolder holder = new PriceLevelServiceHolder(address)) {
            final CompletableFuture<List<Order>> orders = getOrders(holder);

            assertTrue(requestArrived.await(TIMEOUT_SECONDS, TimeUnit.SECONDS));
            holder.setRequestRunningTimeout(500);
            assertFailsWith(RMIExceptionType.REQUEST_RUNNING_TIMEOUT, orders);
        }
    }

    @Test
    public void theSendingTimeoutEndsARequestWithoutAConnection() throws Exception {
        try (PriceLevelServiceHolder holder = new PriceLevelServiceHolder("127.0.0.1:" + freePort())) {
            holder.setRequestSendingTimeout(500);
            assertFailsWith(RMIExceptionType.REQUEST_SENDING_TIMEOUT, getOrders(holder));
        }
    }

    @Test
    public void closeEndsARequestThatWaitsForTheResult() throws Exception {
        final PriceLevelServiceHolder holder = new PriceLevelServiceHolder(address);
        final CompletableFuture<List<Order>> orders = getOrders(holder);

        assertTrue(requestArrived.await(TIMEOUT_SECONDS, TimeUnit.SECONDS));
        assertStillWaits(orders);
        holder.close();
        assertFails(orders);
    }

    @Test
    public void closeEndsARequestThatWaitsForTheConnection() throws Exception {
        final PriceLevelServiceHolder holder = new PriceLevelServiceHolder("127.0.0.1:" + freePort());
        final CompletableFuture<List<Order>> orders = getOrders(holder);

        assertStillWaits(orders);
        holder.close();
        assertFails(orders);
    }

    @Test
    public void aRequestAfterCloseFails() throws Exception {
        final PriceLevelServiceHolder holder = new PriceLevelServiceHolder(address);

        holder.close();
        assertFails(getOrders(holder));
    }

    @Test
    public void aNegativeTimeoutIsRejected() throws Exception {
        try (PriceLevelServiceHolder holder = new PriceLevelServiceHolder(address)) {
            assertThrows(IllegalArgumentException.class, () -> holder.setRequestSendingTimeout(-1));
            assertThrows(IllegalArgumentException.class, () -> holder.setRequestRunningTimeout(-1));
        }
    }

    private static CompletableFuture<List<Order>> getOrders(final PriceLevelServiceHolder holder) {
        final CompletableFuture<List<Order>> result = new CompletableFuture<>();
        final Thread thread = new Thread(() -> {
            try {
                result.complete(holder.getOrders(SYMBOL, OrderSource.NTV, 0, 1));
            } catch (final Throwable e) {
                result.completeExceptionally(e);
            }
        }, "orcs-request");

        thread.setDaemon(true);
        thread.start();

        return result;
    }

    private static void assertStillWaits(final CompletableFuture<List<Order>> orders) {
        assertStillWaits(orders, 500);
    }

    private static void assertStillWaits(final CompletableFuture<List<Order>> orders, final long millis) {
        assertThrows(TimeoutException.class, () -> orders.get(millis, TimeUnit.MILLISECONDS));
    }

    private static RMIException assertFails(final CompletableFuture<List<Order>> orders) throws Exception {
        final Throwable error = orders.handle((result, e) -> e).get(TIMEOUT_SECONDS, TimeUnit.SECONDS);

        assertNotNull("The request succeeded", error);

        for (Throwable e = error; e != null; e = e.getCause()) {
            if (e instanceof RMIException) {
                return (RMIException) e;
            }
        }

        throw new AssertionError("Not an RMIException", error);
    }

    private static void assertFailsWith(final RMIExceptionType type, final CompletableFuture<List<Order>> orders)
            throws Exception {
        assertEquals(type, assertFails(orders).getType());
    }

    private static int freePort() throws IOException {
        try (ServerSocket socket = new ServerSocket(0, 1, InetAddress.getLoopbackAddress())) {
            return socket.getLocalPort();
        }
    }
}
