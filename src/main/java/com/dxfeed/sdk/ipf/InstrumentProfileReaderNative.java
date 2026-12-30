// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.ipf;

import com.devexperts.auth.AuthToken;
import com.dxfeed.ipf.InstrumentProfile;
import com.dxfeed.ipf.InstrumentProfileReader;
import com.dxfeed.promise.Promise;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.feed.DxfgPromise;
import com.dxfeed.sdk.javac.DxfgAuthToken;
import com.dxfeed.sdk.javac.DxfgInputStream;
import java.io.IOException;
import java.util.List;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CConst;
import org.graalvm.nativeimage.c.type.CLongPointer;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_ipf.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h). The reads as promises are in {@link InstrumentProfileRequests}.
 */
@CContext(IpfDirectives.class)
public final class InstrumentProfileReaderNative {

    private InstrumentProfileReaderNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_new",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_new(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer instrumentProfileReader
    ) {
        if (instrumentProfileReader.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfileReader` pointer is null");
        }

        instrumentProfileReader.write(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toNative(new InstrumentProfileReader()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_getLastModified",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_getLastModified(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileReader dxfgInstrumentProfileReader,
            @DxfgOut final CLongPointer lastModified
    ) {
        if (lastModified.isNull()) {
            throw new IllegalArgumentException("The `lastModified` pointer is null");
        }

        lastModified.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toJava(dxfgInstrumentProfileReader)
                .getLastModified());

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_wasComplete",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_wasComplete(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileReader dxfgInstrumentProfileReader,
            @DxfgOut final CInt32Pointer complete
    ) {
        if (complete.isNull()) {
            throw new IllegalArgumentException("The `complete` pointer is null");
        }

        complete.write(NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toJava(dxfgInstrumentProfileReader)
                .wasComplete()
                ? 1 : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_readFromFileAsHandles",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_readFromFileAsHandles(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileReader dxfgInstrumentProfileReader,
            final CCharPointer address,
            @DxfgOut final WordPointer instrumentProfileList
    ) throws IOException {
        if (instrumentProfileList.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfileList` pointer is null");
        }

        instrumentProfileList.write(NativeUtils.MAPPER_INSTRUMENT_PROFILES.toNativeList(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toJava(dxfgInstrumentProfileReader)
                        .readFromFile(NativeUtils.MAPPER_STRING.toJava(address))
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_readFromFileWithUserAndPasswordAsHandles",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_readFromFileWithUserAndPasswordAsHandles(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileReader dxfgInstrumentProfileReader,
            final CCharPointer address,
            final CCharPointer user,
            final CCharPointer password,
            @DxfgOut final WordPointer instrumentProfileList
    ) throws IOException {
        if (instrumentProfileList.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfileList` pointer is null");
        }

        instrumentProfileList.write(NativeUtils.MAPPER_INSTRUMENT_PROFILES.toNativeList(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toJava(dxfgInstrumentProfileReader)
                        .readFromFile(
                                NativeUtils.MAPPER_STRING.toJava(address),
                                NativeUtils.MAPPER_STRING.toJava(user),
                                NativeUtils.MAPPER_STRING.toJava(password)
                        )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_readFromFileWithTokenAsHandles",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_readFromFileWithTokenAsHandles(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileReader dxfgInstrumentProfileReader,
            final CCharPointer address,
            final DxfgAuthToken token,
            @DxfgOut final WordPointer instrumentProfileList
    ) throws IOException {
        if (instrumentProfileList.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfileList` pointer is null");
        }

        instrumentProfileList.write(NativeUtils.MAPPER_INSTRUMENT_PROFILES.toNativeList(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toJava(dxfgInstrumentProfileReader)
                        .readFromFile(
                                NativeUtils.MAPPER_STRING.toJava(address),
                                NativeUtils.MAPPER_AUTH_TOKEN.toJava(token)
                        )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_resolveSourceURL",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_resolveSourceURL(
            final IsolateThread ignoredThread,
            final CCharPointer address,
            @DxfgOut final WordPointer url
    ) {
        if (url.isNull()) {
            throw new IllegalArgumentException("The `url` pointer is null");
        }

        url.write(NativeUtils.MAPPER_STRING.toNative(
                InstrumentProfileReader.resolveSourceURL(
                        NativeUtils.MAPPER_STRING.toJava(address)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_readWithAddressAsHandles",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_readWithAddressAsHandles(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileReader dxfgInstrumentProfileReader,
            final DxfgInputStream dxfgInputStream,
            final CCharPointer address,
            @DxfgOut final WordPointer instrumentProfileList
    ) throws IOException {
        if (instrumentProfileList.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfileList` pointer is null");
        }

        instrumentProfileList.write(NativeUtils.MAPPER_INSTRUMENT_PROFILES.toNativeList(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toJava(dxfgInstrumentProfileReader).read(
                        NativeUtils.MAPPER_INPUT_STREAM.toJava(dxfgInputStream),
                        NativeUtils.MAPPER_STRING.toJava(address)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_readCompressedAsHandles",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_readCompressedAsHandles(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileReader dxfgInstrumentProfileReader,
            final DxfgInputStream dxfgInputStream,
            @DxfgOut final WordPointer instrumentProfileList
    ) throws IOException {
        if (instrumentProfileList.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfileList` pointer is null");
        }

        instrumentProfileList.write(NativeUtils.MAPPER_INSTRUMENT_PROFILES.toNativeList(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toJava(dxfgInstrumentProfileReader)
                        .readCompressed(
                                NativeUtils.MAPPER_INPUT_STREAM.toJava(dxfgInputStream)
                        )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_readAsHandles",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_readAsHandles(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileReader dxfgInstrumentProfileReader,
            final DxfgInputStream dxfgInputStream,
            @DxfgOut final WordPointer instrumentProfileList
    ) throws IOException {
        if (instrumentProfileList.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfileList` pointer is null");
        }

        instrumentProfileList.write(NativeUtils.MAPPER_INSTRUMENT_PROFILES.toNativeList(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toJava(dxfgInstrumentProfileReader).read(
                        NativeUtils.MAPPER_INPUT_STREAM.toJava(dxfgInputStream)
                )
        ));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_readFromFile",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_readFromFile(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileReader dxfgInstrumentProfileReader,
            @CConst final CCharPointer address,
            @DxfgOut final DxfgInstrumentProfile2ListPointerPointer instrumentProfiles
    ) throws IOException {
        if (instrumentProfiles.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfiles` pointer is null");
        }

        //noinspection DataFlowIssue
        instrumentProfiles.write(NativeUtils.MAPPER_INSTRUMENT_PROFILES_2.toNativeList(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toJava(dxfgInstrumentProfileReader)
                        .readFromFile(NativeUtils.MAPPER_STRING.toJava(address))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_readFromFileWithUserAndPassword",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_readFromFileWithUserAndPassword(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileReader dxfgInstrumentProfileReader,
            @CConst final CCharPointer address,
            @CConst final CCharPointer user,
            @CConst final CCharPointer password,
            @DxfgOut final DxfgInstrumentProfile2ListPointerPointer instrumentProfiles
    ) throws IOException {
        if (instrumentProfiles.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfiles` pointer is null");
        }

        //noinspection DataFlowIssue
        instrumentProfiles.write(NativeUtils.MAPPER_INSTRUMENT_PROFILES_2.toNativeList(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toJava(dxfgInstrumentProfileReader)
                        .readFromFile(NativeUtils.MAPPER_STRING.toJava(address),
                                NativeUtils.MAPPER_STRING.toJava(user),
                                NativeUtils.MAPPER_STRING.toJava(password))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_readFromFileWithToken",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_readFromFileWithToken(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileReader dxfgInstrumentProfileReader,
            @CConst final CCharPointer address,
            final DxfgAuthToken token,
            @DxfgOut final DxfgInstrumentProfile2ListPointerPointer instrumentProfiles
    ) throws IOException {
        if (instrumentProfiles.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfiles` pointer is null");
        }

        //noinspection DataFlowIssue
        instrumentProfiles.write(NativeUtils.MAPPER_INSTRUMENT_PROFILES_2.toNativeList(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toJava(dxfgInstrumentProfileReader)
                        .readFromFile(NativeUtils.MAPPER_STRING.toJava(address),
                                NativeUtils.MAPPER_AUTH_TOKEN.toJava(token))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_read",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_read(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileReader dxfgInstrumentProfileReader,
            final DxfgInputStream dxfgInputStream,
            @DxfgOut final DxfgInstrumentProfile2ListPointerPointer instrumentProfiles
    ) throws IOException {
        if (instrumentProfiles.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfiles` pointer is null");
        }

        //noinspection DataFlowIssue
        instrumentProfiles.write(NativeUtils.MAPPER_INSTRUMENT_PROFILES_2.toNativeList(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toJava(dxfgInstrumentProfileReader)
                        .read(NativeUtils.MAPPER_INPUT_STREAM.toJava(dxfgInputStream))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_readWithAddress",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_readWithAddress(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileReader dxfgInstrumentProfileReader,
            final DxfgInputStream dxfgInputStream,
            @CConst final CCharPointer address,
            @DxfgOut final DxfgInstrumentProfile2ListPointerPointer instrumentProfiles
    ) throws IOException {
        if (instrumentProfiles.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfiles` pointer is null");
        }

        //noinspection DataFlowIssue
        instrumentProfiles.write(NativeUtils.MAPPER_INSTRUMENT_PROFILES_2.toNativeList(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toJava(dxfgInstrumentProfileReader)
                        .read(NativeUtils.MAPPER_INPUT_STREAM.toJava(dxfgInputStream),
                                NativeUtils.MAPPER_STRING.toJava(address))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_readCompressed",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_readCompressed(
            final IsolateThread ignoredThread,
            final DxfgInstrumentProfileReader dxfgInstrumentProfileReader,
            final DxfgInputStream dxfgInputStream,
            @DxfgOut final DxfgInstrumentProfile2ListPointerPointer instrumentProfiles
    ) throws IOException {
        if (instrumentProfiles.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfiles` pointer is null");
        }

        //noinspection DataFlowIssue
        instrumentProfiles.write(NativeUtils.MAPPER_INSTRUMENT_PROFILES_2.toNativeList(
                NativeUtils.MAPPER_INSTRUMENT_PROFILE_READER.toJava(dxfgInstrumentProfileReader)
                        .readCompressed(NativeUtils.MAPPER_INPUT_STREAM.toJava(dxfgInputStream))));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_readFromFilePromise",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_readFromFilePromise(
            final IsolateThread ignoredThread,
            @CConst final CCharPointer address,
            final int connectTimeoutInMilliseconds,
            final int readTimeoutInMilliseconds,
            @DxfgOut final WordPointer promise
    ) {
        checkPromisePointer(promise);

        promise.write(NativeUtils.MAPPER_PROMISE.toNative(InstrumentProfileRequests.read(
                NativeUtils.MAPPER_STRING.toJava(address),
                null,
                connectTimeoutInMilliseconds,
                readTimeoutInMilliseconds)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_readFromFileWithUserAndPasswordPromise",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_readFromFileWithUserAndPasswordPromise(
            final IsolateThread ignoredThread,
            @CConst final CCharPointer address,
            @CConst final CCharPointer user,
            @CConst final CCharPointer password,
            final int connectTimeoutInMilliseconds,
            final int readTimeoutInMilliseconds,
            @DxfgOut final WordPointer promise
    ) {
        checkPromisePointer(promise);

        promise.write(NativeUtils.MAPPER_PROMISE.toNative(InstrumentProfileRequests.read(
                NativeUtils.MAPPER_STRING.toJava(address),
                AuthToken.createBasicTokenOrNull(NativeUtils.MAPPER_STRING.toJava(user),
                        NativeUtils.MAPPER_STRING.toJava(password)),
                connectTimeoutInMilliseconds,
                readTimeoutInMilliseconds)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_InstrumentProfileReader_readFromFileWithTokenPromise",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_InstrumentProfileReader_readFromFileWithTokenPromise(
            final IsolateThread ignoredThread,
            @CConst final CCharPointer address,
            final DxfgAuthToken token,
            final int connectTimeoutInMilliseconds,
            final int readTimeoutInMilliseconds,
            @DxfgOut final WordPointer promise
    ) {
        checkPromisePointer(promise);

        promise.write(NativeUtils.MAPPER_PROMISE.toNative(InstrumentProfileRequests.read(
                NativeUtils.MAPPER_STRING.toJava(address),
                NativeUtils.MAPPER_AUTH_TOKEN.toJava(token),
                connectTimeoutInMilliseconds,
                readTimeoutInMilliseconds)));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_Promise_List_InstrumentProfile_getResult",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_Promise_List_InstrumentProfile_getResult(
            final IsolateThread ignoredThread,
            final DxfgPromise promise,
            @DxfgOut final WordPointer instrumentProfileList
    ) {
        if (instrumentProfileList.isNull()) {
            throw new IllegalArgumentException("The `instrumentProfileList` pointer is null");
        }

        if (promise.isNull()) {
            throw new IllegalArgumentException("The `promise` handle is null");
        }

        // The type of the handle says what the promise holds, see dxfg_v4_promise_instrument_profiles_t.
        @SuppressWarnings("unchecked")
        final Promise<List<InstrumentProfile>> javaPromise =
                (Promise<List<InstrumentProfile>>) NativeUtils.MAPPER_PROMISE.toJava(promise);

        instrumentProfileList.write(NativeUtils.MAPPER_INSTRUMENT_PROFILES.toNativeList(javaPromise.getResult()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    private static void checkPromisePointer(final WordPointer promise) {
        if (promise.isNull()) {
            throw new IllegalArgumentException("The `promise` pointer is null");
        }
    }
}
