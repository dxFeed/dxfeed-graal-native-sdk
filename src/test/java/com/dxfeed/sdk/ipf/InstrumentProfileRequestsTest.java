// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.ipf;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;

import com.devexperts.auth.AuthToken;
import com.devexperts.io.URLInputStream;
import com.dxfeed.ipf.InstrumentProfile;
import com.dxfeed.ipf.InstrumentProfileReader;
import com.dxfeed.promise.Promise;
import com.dxfeed.promise.PromiseException;
import com.dxfeed.sdk.candlewebservice.HistoryEndpointTest.TestServer;
import com.dxfeed.sdk.system.IsolateResources;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.net.SocketTimeoutException;
import java.net.URLConnection;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;
import java.util.stream.Collectors;
import java.util.zip.GZIPOutputStream;
import org.junit.After;
import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

/**
 * {@link InstrumentProfileRequests}: the result, the timeouts, the credentials and the cancel that closes the
 * connection.
 */
public class InstrumentProfileRequestsTest {

    private static final String IPF = "#STOCK::=TYPE,SYMBOL,DESCRIPTION\r\n"
            + "STOCK,AAPL,Apple\r\n"
            + "STOCK,IBM,IBM\r\n"
            + "##COMPLETE\r\n";
    private static final int TIMEOUT = 5000;
    private static final long CLOSE_MILLIS = 1000;

    @Rule
    public final TemporaryFolder folder = new TemporaryFolder();

    private final List<TestServer> servers = new ArrayList<>();

    @After
    public void tearDown() throws Exception {
        for (final TestServer server : servers) {
            server.close();
        }
    }

    @Test
    public void readsProfilesFromServer() throws Exception {
        assertEquals(List.of("AAPL", "IBM"), symbols(read(server(TestServer.answering(IPF)), null)));
    }

    @Test
    public void gzipBehindRedirectReadsAsTheReaderDoes() throws Exception {
        final byte[] gzip = gzip(IPF);
        final TestServer redirect = server(TestServer.redirecting(server(TestServer.stalling(gzip, gzip.length))));

        final List<InstrumentProfile> expected = new InstrumentProfileReader().readFromFile(address(redirect));

        assertEquals(2, expected.size());
        assertEquals(expected, read(redirect, null).await(5, TimeUnit.SECONDS));
    }

    @Test
    public void readsLocalFile() throws Exception {
        final File file = folder.newFile("profiles.ipf");
        Files.writeString(file.toPath(), IPF);

        assertEquals(List.of("AAPL", "IBM"),
                symbols(InstrumentProfileRequests.read(file.getAbsolutePath(), null, TIMEOUT, TIMEOUT)));
    }

    @Test
    public void handlerRunsOnThreadOfItsOwnPool() throws Exception {
        // The server answers only after whenDone: a handler of a done promise runs in the thread that adds it.
        final TestServer server = server(TestServer.answering(IPF).holdingAnswers());
        final AtomicReference<String> handlerThread = new AtomicReference<>();
        final CountDownLatch handled = new CountDownLatch(1);

        read(server, null).whenDone(done -> {
            handlerThread.set(Thread.currentThread().getName());
            handled.countDown();
        });
        server.releaseAnswers();

        assertTrue(handled.await(5, TimeUnit.SECONDS));
        assertTrue(handlerThread.get(), handlerThread.get().startsWith("InstrumentProfileReader-"));
    }

    @Test
    public void sendsCredentials() throws Exception {
        final TestServer server = server(TestServer.answering(IPF));
        final String basic = AuthToken.createBasicToken("john", "secret").getHttpAuthorization();

        read(server, AuthToken.createBearerToken("abc")).await(5, TimeUnit.SECONDS);
        assertEquals("Bearer abc", server.takeAuthorization());

        read(server, AuthToken.createBasicTokenOrNull("john", "secret")).await(5, TimeUnit.SECONDS);
        assertEquals(basic, server.takeAuthorization());

        // The user info of the URL, as in the reader.
        InstrumentProfileRequests.read(address(server).replace("://", "://john:secret@"), null, TIMEOUT, TIMEOUT)
                .await(5, TimeUnit.SECONDS);
        assertEquals(basic, server.takeAuthorization());

        read(server, null).await(5, TimeUnit.SECONDS);
        assertEquals("", server.takeAuthorization());
    }

    @Test
    public void redirectToAnotherPortDropsCredentials() throws Exception {
        final TestServer target = server(TestServer.answering(IPF));
        final TestServer redirect = server(TestServer.redirecting(target));

        read(redirect, AuthToken.createBearerToken("abc")).await(5, TimeUnit.SECONDS);

        assertEquals("Bearer abc", redirect.takeAuthorization());
        assertEquals("", target.takeAuthorization());
    }

    @Test
    public void redirectToTheSameServerKeepsCredentialsOfTheUrl() throws Exception {
        final TestServer loop = server(TestServer.redirectingToItself());
        final Promise<List<InstrumentProfile>> promise = InstrumentProfileRequests.read(
                address(loop).replace("://", "://john:secret@"), null, TIMEOUT, TIMEOUT);
        final String basic = AuthToken.createBasicToken("john", "secret").getHttpAuthorization();

        assertEquals(basic, loop.takeAuthorization());
        // The Location of the server has no user.
        assertEquals(basic, loop.takeAuthorization());
        promise.cancel();
    }

    @Test
    public void readTimeoutFailsThePromiseAndLeavesGlobalTimeouts() throws Exception {
        final TestServer server = server(TestServer.silent());
        final URLConnection before = URLInputStream.openConnection(address(server));
        final Promise<List<InstrumentProfile>> promise =
                InstrumentProfileRequests.read(address(server), null, TIMEOUT, 200);

        final PromiseException e = assertThrows(PromiseException.class, () -> promise.await(5, TimeUnit.SECONDS));

        assertTrue(String.valueOf(e.getCause()), e.getCause() instanceof SocketTimeoutException);
        assertTrue("The connection was not closed", server.clientClosedWithin(CLOSE_MILLIS));

        final URLConnection after = URLInputStream.openConnection(address(server));
        assertEquals(before.getConnectTimeout(), after.getConnectTimeout());
        assertEquals(before.getReadTimeout(), after.getReadTimeout());
    }

    @Test
    public void httpErrorAndBadContentFailThePromise() throws Exception {
        final Promise<List<InstrumentProfile>> error = read(server(TestServer.failing(500)), null);
        final Promise<List<InstrumentProfile>> bad = read(server(TestServer.answering("STOCK,AAPL\r\n")), null);
        final Promise<List<InstrumentProfile>> missing = InstrumentProfileRequests.read(
                new File(folder.getRoot(), "missing.ipf").getAbsolutePath(), null, TIMEOUT, TIMEOUT);

        for (final Promise<?> promise : List.of(error, bad, missing)) {
            final PromiseException e = assertThrows(PromiseException.class, () -> promise.await(5, TimeUnit.SECONDS));
            assertTrue(String.valueOf(e.getCause()), e.getCause() instanceof IOException);
        }
    }

    @Test
    public void cancelClosesConnection() throws Exception {
        final byte[] body = IPF.getBytes(StandardCharsets.UTF_8);

        for (final TestServer server : List.of(server(TestServer.silent()),
                server(TestServer.stalling(body, body.length / 2)))) {
            final Promise<List<InstrumentProfile>> promise =
                    InstrumentProfileRequests.read(address(server), null, 0, 0);

            server.takeQuery();
            Thread.sleep(200);
            promise.cancel();

            assertTrue(promise.isCancelled());
            assertTrue("The connection was not closed", server.clientClosedWithin(CLOSE_MILLIS));
        }
    }

    @Test
    public void cancelledReadsFreeThePool() throws Exception {
        final TestServer silent = server(TestServer.silent());

        // More than the threads of the pool: a read whose cancel does not free its thread would block the last one.
        for (int i = 0; i < 40; i++) {
            final Promise<List<InstrumentProfile>> promise =
                    InstrumentProfileRequests.read(address(silent), null, 0, 0);

            silent.takeQuery();
            promise.cancel();
        }

        assertEquals(2, read(server(TestServer.answering(IPF)), null).await(5, TimeUnit.SECONDS).size());
    }

    @Test
    public void closeAllCancelsReadsInFlight() throws Exception {
        final TestServer server = server(TestServer.silent());
        final Promise<List<InstrumentProfile>> promise = InstrumentProfileRequests.read(address(server), null, 0, 0);

        server.takeQuery();
        IsolateResources.closeAllAndAwaitTermination();

        assertTrue(promise.isCancelled());
        assertTrue("The connection was not closed", server.clientClosedWithin(CLOSE_MILLIS));
        // A later read starts the pool again.
        assertFalse(read(server(TestServer.answering(IPF)), null).await(5, TimeUnit.SECONDS).isEmpty());
    }

    @Test
    public void refusesBadArguments() {
        assertThrows(IllegalArgumentException.class, () -> InstrumentProfileRequests.read(null, null, 0, 0));
        assertThrows(IllegalArgumentException.class, () -> InstrumentProfileRequests.read("a.ipf", null, -1, 0));
        assertThrows(IllegalArgumentException.class, () -> InstrumentProfileRequests.read("a.ipf", null, 0, -1));
    }

    private TestServer server(final TestServer server) {
        servers.add(server);
        return server;
    }

    // The server takes the parameters of the query.
    private static String address(final TestServer server) {
        return server.address() + "?file=all";
    }

    private static Promise<List<InstrumentProfile>> read(final TestServer server, final AuthToken token) {
        return InstrumentProfileRequests.read(address(server), token, TIMEOUT, TIMEOUT);
    }

    private static List<String> symbols(final Promise<List<InstrumentProfile>> promise) {
        return promise.await(5, TimeUnit.SECONDS).stream().map(InstrumentProfile::getSymbol)
                .collect(Collectors.toList());
    }

    private static byte[] gzip(final String text) throws IOException {
        final ByteArrayOutputStream bytes = new ByteArrayOutputStream();

        try (GZIPOutputStream out = new GZIPOutputStream(bytes)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
        }

        return bytes.toByteArray();
    }
}