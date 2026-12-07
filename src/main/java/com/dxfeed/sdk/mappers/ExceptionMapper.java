// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.mappers;

import com.dxfeed.sdk.common.CredentialMasker;
import com.dxfeed.sdk.exception.DxfgException;
import com.dxfeed.sdk.exception.DxfgStackTraceElement;
import com.dxfeed.sdk.exception.DxfgStackTraceElementList;
import com.dxfeed.sdk.exception.DxfgStackTraceElementPointer;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.util.ArrayList;
import java.util.Collections;
import org.graalvm.nativeimage.UnmanagedMemory;
import org.graalvm.nativeimage.c.struct.SizeOf;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.word.WordFactory;

public class ExceptionMapper extends Mapper<Throwable, DxfgException> {

    protected final Mapper<String, CCharPointer> stringMapper;
    protected final ListMapper<StackTraceElement, DxfgStackTraceElement, DxfgStackTraceElementPointer,
            DxfgStackTraceElementList> stackTraceElementListMapper;

    public ExceptionMapper(final Mapper<String, CCharPointer> stringMapper,
            final ListMapper<StackTraceElement, DxfgStackTraceElement, DxfgStackTraceElementPointer,
                    DxfgStackTraceElementList> stackTraceElementListMapper) {
        this.stringMapper = stringMapper;
        this.stackTraceElementListMapper = stackTraceElementListMapper;
    }

    @Override
    public DxfgException toNative(final Throwable javaObject) {
        if (javaObject == null) {
            return WordFactory.nullPointer();
        }

        final DxfgException nativeObject = UnmanagedMemory.calloc(SizeOf.get(DxfgException.class));

        fillNative(javaObject, nativeObject,
                false); // //There is no need to clean since the memory has just been allocated and zeroed.

        return nativeObject;
    }

    @Override
    public final void fillNative(final Throwable javaObject, final DxfgException nativeObject, boolean clean) {
        if (clean) {
            cleanNative(nativeObject);
        }

        // The texts are masked: QD puts the address, credentials included, into the message of an exception, and the
        // wrappers and applications print and log these texts. The class names and the frames carry no data.
        nativeObject.setClassName(this.stringMapper.toNative(javaObject.getClass().getCanonicalName()));
        nativeObject.setMessage(this.stringMapper.toNative(CredentialMasker.maskedMessage(javaObject)));
        final StackTraceElement[] stackTrace = javaObject.getStackTrace();
        final ArrayList<StackTraceElement> stackTraceElements = new ArrayList<>(stackTrace.length);
        Collections.addAll(stackTraceElements, stackTrace);
        nativeObject.setStackTrace(this.stackTraceElementListMapper.toNativeList(stackTraceElements));
        nativeObject.setCause(toNative(javaObject.getCause()));
        nativeObject.setPrintStackTrace(this.stringMapper.toNative(printStackTrace(javaObject)));
    }

    /**
     * Returns the text of {@code dxfg_exception_t.print_stack_trace}: the output of {@link Throwable#printStackTrace()}
     * without its first line (the class name and the message), the credentials masked.
     */
    static String printStackTrace(final Throwable javaObject) {
        final StringWriter sw = new StringWriter();
        javaObject.printStackTrace(new PrintWriter(sw));

        return CredentialMasker.mask(sw.toString().replaceFirst("^.*" + System.lineSeparator(), ""));
    }

    @Override
    public final void cleanNative(final DxfgException nativeObject) {
        this.stringMapper.release(nativeObject.getClassName());
        this.stringMapper.release(nativeObject.getMessage());
        this.stackTraceElementListMapper.release(nativeObject.getStackTrace());
        release(nativeObject.getCause());
        this.stringMapper.release(nativeObject.getPrintStackTrace());
    }

    @Override
    protected Throwable doToJava(final DxfgException nativeObject) {
        throw new IllegalStateException();
    }

    @Override
    public void fillJava(final DxfgException nativeObject, final Throwable javaObject) {
        throw new IllegalStateException("The Java object does not support setters.");
    }
}
