// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.endpoint;

import com.dxfeed.api.DXEndpoint;
import com.dxfeed.sdk.NativeUtils;
import com.dxfeed.sdk.common.CInt32Pointer;
import com.dxfeed.sdk.common.DxfgOut;
import com.dxfeed.sdk.exception.ExceptionHandlerReturnMinusOne;
import com.dxfeed.sdk.javac.DxfgExecutorHandle;
import com.dxfeed.sdk.system.IsolateResources;
import com.dxfeed.sdk.system.QdPropertyDefaults;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Properties;
import org.graalvm.nativeimage.IsolateThread;
import org.graalvm.nativeimage.c.CContext;
import org.graalvm.nativeimage.c.function.CEntryPoint;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.WordPointer;

/**
 * The entry points of dxfg_v4_endpoint.h. Each one returns a status and its result through an out parameter (see
 * dxfg_v4_api.h).
 */
@CContext(EndpointDirectives.class)
public final class EndpointBuilderNative {

    private EndpointBuilderNative() {
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_newBuilder",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_newBuilder(
            final IsolateThread ignoredThread,
            @DxfgOut final WordPointer builder
    ) {
        if (builder.isNull()) {
            throw new IllegalArgumentException("The `builder` pointer is null");
        }

        builder.write(NativeUtils.MAPPER_ENDPOINT_BUILDER.toNative(DXEndpoint.newBuilder()));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_Builder_withRole",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_Builder_withRole(
            final IsolateThread ignoredThread,
            final DxfgEndpointBuilder builder,
            final DxfgEndpointRole role
    ) {
        NativeUtils.MAPPER_ENDPOINT_BUILDER.toJava(builder).withRole(role.qdRole);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_Builder_withName",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_Builder_withName(
            final IsolateThread ignoredThread,
            final DxfgEndpointBuilder builder,
            final CCharPointer name
    ) {
        NativeUtils.MAPPER_ENDPOINT_BUILDER.toJava(builder).withName(NativeUtils.MAPPER_STRING.toJava(name));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_Builder_withProperty",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_Builder_withProperty(
            final IsolateThread ignoredThread,
            final DxfgEndpointBuilder builder,
            final CCharPointer key,
            final CCharPointer value
    ) {
        NativeUtils.MAPPER_ENDPOINT_BUILDER.toJava(builder).withProperty(
                NativeUtils.MAPPER_STRING.toJava(key),
                NativeUtils.MAPPER_STRING.toJava(value)
        );

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_Builder_withProperties",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_Builder_withProperties(
            final IsolateThread ignoredThread,
            final DxfgEndpointBuilder builder,
            final CCharPointer pathToFile
    ) throws IOException {
        final Properties properties = new Properties();

        try (final InputStream stream = new FileInputStream(NativeUtils.MAPPER_STRING.toJava(pathToFile))) {
            properties.load(stream);
        }

        NativeUtils.MAPPER_ENDPOINT_BUILDER.toJava(builder).withProperties(properties);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_Builder_withExecutor",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_Builder_withExecutor(
            final IsolateThread ignoredThread,
            final DxfgEndpointBuilder builder,
            final DxfgExecutorHandle executor
    ) {
        NativeUtils.MAPPER_ENDPOINT_BUILDER.toJava(builder).withExecutor(NativeUtils.MAPPER_EXECUTOR.toJava(executor));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_Builder_supportsProperty",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_Builder_supportsProperty(
            final IsolateThread ignoredThread,
            final DxfgEndpointBuilder builder,
            final CCharPointer key,
            @DxfgOut final CInt32Pointer supported
    ) {
        if (supported.isNull()) {
            throw new IllegalArgumentException("The `supported` pointer is null");
        }

        supported.write(NativeUtils.MAPPER_ENDPOINT_BUILDER.toJava(builder)
                .supportsProperty(NativeUtils.MAPPER_STRING.toJava(key))
                ? 1
                : 0);

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }

    @CEntryPoint(
            name = "dxfg_v4_DXEndpoint_Builder_build",
            exceptionHandler = ExceptionHandlerReturnMinusOne.class
    )
    public static int dxfg_v4_DXEndpoint_Builder_build(
            final IsolateThread ignoredThread,
            final DxfgEndpointBuilder builder,
            @DxfgOut final WordPointer endpoint
    ) {
        if (endpoint.isNull()) {
            throw new IllegalArgumentException("The `endpoint` pointer is null");
        }

        QdPropertyDefaults.apply();

        endpoint.write(NativeUtils.MAPPER_ENDPOINT.toNative(
                IsolateResources.register(NativeUtils.MAPPER_ENDPOINT_BUILDER.toJava(builder).build())));

        return ExceptionHandlerReturnMinusOne.EXECUTE_SUCCESSFULLY;
    }
}
