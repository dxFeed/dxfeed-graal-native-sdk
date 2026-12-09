// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.mappers;

import com.dxfeed.sdk.javac.CList;
import com.dxfeed.sdk.javac.CPointerPointer;
import java.util.ArrayList;
import java.util.Collection;
import java.util.Collections;
import java.util.List;
import org.graalvm.nativeimage.UnmanagedMemory;
import org.graalvm.word.PointerBase;
import org.graalvm.word.WordFactory;

public abstract class ListMapper<
        JavaObjectType,
        NativeObjectType extends PointerBase,
        NativeObjectPointerType extends CPointerPointer<NativeObjectType>,
        NativeListType extends CList<NativeObjectPointerType>
        > {

    //https://github.com/graalvm/graal-jvmci-8/blob/master/jvmci/jdk.vm.ci.code/src/jdk/vm/ci/code/TargetDescription.java
    //ConfigurationValues.getTarget().arch.getWordSize() or ConfigurationValues.getTarget().wordSize;
    protected static final int SIZE_OF_C_POINTER = 8;

    /**
     * Maps a collection to a new native list. The elements are taken once, as an array, before the list is allocated,
     * so a collection that another thread changes at the same time (a weakly consistent view such as
     * {@code DXFeedSubscription.getSymbols()}) gives a list whose size matches its elements.
     *
     * @param javaCollection the collection, or {@code null} for an empty list
     * @return the native list; release it with {@link #release}
     */
    @SuppressWarnings("unchecked")
    public NativeListType toNativeList(final Collection<? extends JavaObjectType> javaCollection) {
        final Object[] javaObjects = javaCollection == null ? new Object[0] : javaCollection.toArray();
        final NativeListType nativeList = UnmanagedMemory.calloc(getNativeListSize());

        if (javaObjects.length == 0) {
            nativeList.setSize(0);
            nativeList.setElements(WordFactory.nullPointer());
        } else {
            final NativeObjectPointerType nativeListElements = UnmanagedMemory.calloc(
                    SIZE_OF_C_POINTER * javaObjects.length);

            for (int i = 0; i < javaObjects.length; i++) {
                nativeListElements.addressOf(i).write(toNative((JavaObjectType) javaObjects[i]));
            }

            nativeList.setSize(javaObjects.length);
            nativeList.setElements(nativeListElements);
        }

        return nativeList;
    }

    /**
     * Checks a native list the caller passed before it is mapped: a list with a positive size has elements, and none of
     * them is NULL. A NULL list and a list of size 0 pass.
     *
     * @param nativeList the native list
     * @param name       the name of the parameter for the exception message
     * @throws IllegalArgumentException if the elements pointer or an element is NULL
     */
    public static void requireNoNullElements(final CList<?> nativeList, final String name) {
        if (nativeList.isNull() || nativeList.getSize() <= 0) {
            return;
        }

        final CPointerPointer<?> elements = nativeList.getElements();

        if (elements.isNull()) {
            throw new IllegalArgumentException(
                    "The `" + name + "` list of size " + nativeList.getSize() + " has a null elements pointer");
        }

        for (int i = 0; i < nativeList.getSize(); i++) {
            if (elements.addressOf(i).read().isNull()) {
                throw new IllegalArgumentException("The element " + i + " of the `" + name + "` list is null");
            }
        }
    }

    public List<JavaObjectType> toJavaList(final NativeListType nativeList) {
        if (nativeList.isNull() || nativeList.getSize() == 0) {
            return Collections.emptyList();
        }

        final List<JavaObjectType> javaList = new ArrayList<>(nativeList.getSize());

        for (int i = 0; i < nativeList.getSize(); i++) {
            javaList.add(toJava(nativeList.getElements().addressOf(i).read()));
        }

        return javaList;
    }

    public void release(final NativeListType nativeList) {
        if (nativeList.isNull()) {
            return;
        }

        if (nativeList.getElements().isNonNull()) {
            for (int i = 0; i < nativeList.getSize(); ++i) {
                final NativeObjectType nativeObject = nativeList.getElements().addressOf(i).read();

                if (nativeObject.isNonNull()) {
                    releaseNative(nativeObject);
                }
            }

            UnmanagedMemory.free(nativeList.getElements());
        }

        UnmanagedMemory.free(nativeList);
    }

    protected abstract JavaObjectType toJava(final NativeObjectType nativeObject);

    protected abstract NativeObjectType toNative(final JavaObjectType javaObject);

    protected abstract void releaseNative(final NativeObjectType nativeObject);

    protected abstract int getNativeListSize();
}
