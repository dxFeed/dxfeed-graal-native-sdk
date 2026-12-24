// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.orcs;

import com.devexperts.logging.Logging;
import com.devexperts.rmi.RMIEndpoint;
import com.devexperts.rmi.RMIException;
import com.devexperts.rmi.RMIExceptionType;
import com.devexperts.rmi.RMIOperation;
import com.devexperts.rmi.RMIRequest;
import com.devexperts.rmi.RuntimeRMIException;
import com.dxfeed.event.candle.CandleSymbol;
import com.dxfeed.event.market.Order;
import com.dxfeed.event.market.OrderSource;
import com.dxfeed.event.market.Quote;
import com.dxfeed.orcs.api.AuthOrderSource;
import com.dxfeed.orcs.api.PriceLevelService;
import java.io.Closeable;
import java.io.IOException;
import java.lang.reflect.UndeclaredThrowableException;
import java.util.List;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;

/**
 * The PriceLevelServiceHolder class serves as a client-side wrapper to access the PriceLevelService.
 * It establishes and manages a remote connection to the corresponding service using RMIEndpoint.
 * The class provides functionality to retrieve market orders and quotes within a specified time frame.
 *
 * <p>The requests are sent as {@link RMIRequest}, not through the proxy of the service, because the holder has to
 * cancel them on {@link #close()}: the close of the endpoint fails the requests that the server has got, but a request
 * that waits for the connection would wait forever (the close also stops the thread that checks the timeouts).
 */
public class PriceLevelServiceHolder implements Closeable {

    private static final Logging LOG = Logging.getLogging(PriceLevelServiceHolder.class);

    private static final String DEFAULT_CALLER = "dxfg";

    // The lists come as raw types: an operation is described by the erased types of the method.
    @SuppressWarnings("rawtypes")
    private static final RMIOperation<List> GET_ORDERS = RMIOperation.valueOf(PriceLevelService.class, List.class,
            "getOrders", CandleSymbol.class, int.class, long.class, long.class, String.class);

    @SuppressWarnings("rawtypes")
    private static final RMIOperation<List> GET_QUOTES = RMIOperation.valueOf(PriceLevelService.class, List.class,
            "getQuotes", CandleSymbol.class, long.class, long.class, String.class);

    private static final RMIOperation<AuthOrderSource> GET_AUTH_ORDER_SOURCE =
            RMIOperation.valueOf(PriceLevelService.class, AuthOrderSource.class, "getAuthOrderSource");

    // Separates the stack trace of the server from the one of the client, as the proxy of an RMI service does.
    private static final StackTraceElement REMOTE_CALL =
            new StackTraceElement("com.devexperts.rmi", "<REMOTE-METHOD-INVOCATION>", null, -1);

    private final RMIEndpoint endpoint;
    private final Set<RMIRequest<?>> requests = ConcurrentHashMap.newKeySet();
    private volatile boolean closed;

    public PriceLevelServiceHolder(String address) {
        endpoint = RMIEndpoint.createEndpoint(RMIEndpoint.Side.CLIENT);
        endpoint.connect(address);
    }

    @SuppressWarnings("unchecked")
    public List<Order> getOrders(CandleSymbol candleSymbol, OrderSource source, long from, long to, String caller) {
        return call(GET_ORDERS, candleSymbol, source.id(), from, to, caller);
    }

    public List<Order> getOrders(CandleSymbol candleSymbol, OrderSource source, long from, long to) {
        return getOrders(candleSymbol, source, from, to, DEFAULT_CALLER);
    }

    public AuthOrderSource getAuthOrderSource() {
        return call(GET_AUTH_ORDER_SOURCE);
    }

    @SuppressWarnings("unchecked")
    public List<Quote> getQuotes(CandleSymbol candleSymbol, long from, long to, String caller) {
        return call(GET_QUOTES, candleSymbol, from, to, caller);
    }

    public List<Quote> getQuotes(CandleSymbol candleSymbol, long from, long to) {
        return getQuotes(candleSymbol, from, to, DEFAULT_CALLER);
    }

    /**
     * Sets how long a request may wait to be sent to the server (the time without a connection included), 60 seconds by
     * default. It applies to the requests in progress too.
     *
     * @param timeout the timeout in milliseconds, 0 means no limit.
     * @throws IllegalArgumentException if the timeout is negative.
     */
    public void setRequestSendingTimeout(long timeout) {
        endpoint.getClient().setRequestSendingTimeout(toRmiTimeout(timeout, "sending"));
    }

    /**
     * Sets how long a request that is sent to the server may wait for its result, no limit by default. It applies to
     * the requests in progress too.
     *
     * @param timeout the timeout in milliseconds, 0 means no limit.
     * @throws IllegalArgumentException if the timeout is negative.
     */
    public void setRequestRunningTimeout(long timeout) {
        endpoint.getClient().setRequestRunningTimeout(toRmiTimeout(timeout, "running"));
    }

    /**
     * Closes the endpoint and fails the requests in progress, those that wait for the connection included.
     */
    @Override
    public void close() throws IOException {
        closed = true;
        endpoint.close();
        requests.forEach(RMIRequest::cancelOrAbort);
    }

    // With the timeout 0 RMI fails a request at once; its value for "no limit" is Long.MAX_VALUE.
    private static long toRmiTimeout(long timeout, String name) {
        if (timeout < 0) {
            throw new IllegalArgumentException("The request " + name + " timeout is negative: " + timeout);
        }

        return timeout == 0 ? Long.MAX_VALUE : timeout;
    }

    // Fails with the same exceptions as the proxy of the service.
    private <T> T call(RMIOperation<T> operation, Object... parameters) {
        // The default port, as the proxy: it takes the subject from the security settings of the endpoint.
        final RMIRequest<T> request = endpoint.getClient().getPort(null).createRequest(operation, parameters);

        request.send();
        requests.add(request);

        try {
            // Either close() sees the request in the set, or this thread sees that the holder is closed.
            if (closed) {
                request.cancelOrAbort();
            }

            return request.getBlocking();
        } catch (RMIException e) {
            if (e.getType() == RMIExceptionType.APPLICATION_ERROR) {
                throw toUnchecked(e.getCause());
            }

            LOG.error("Exception in request: " + request, e);

            throw new RuntimeRMIException(e);
        } finally {
            requests.remove(request);
        }
    }

    private static RuntimeException toUnchecked(Throwable serverError) {
        final StackTraceElement[] remote = serverError.getStackTrace();
        final StackTraceElement[] local = new Throwable().getStackTrace();
        final StackTraceElement[] all = new StackTraceElement[remote.length + 1 + local.length];

        System.arraycopy(remote, 0, all, 0, remote.length);
        all[remote.length] = REMOTE_CALL;
        System.arraycopy(local, 0, all, remote.length + 1, local.length);
        serverError.setStackTrace(all);

        if (serverError instanceof Error) {
            throw (Error) serverError;
        }

        return serverError instanceof RuntimeException
                ? (RuntimeException) serverError
                : new UndeclaredThrowableException(serverError);
    }
}
