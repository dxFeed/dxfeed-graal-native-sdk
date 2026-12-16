// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.qds.tools;

import com.devexperts.qd.DataField;
import com.devexperts.qd.DataRecord;
import com.dxfeed.sdk.system.SdkFeatures;
import java.util.List;
import org.graalvm.nativeimage.StackValue;
import org.graalvm.nativeimage.c.function.CFunction;
import org.graalvm.nativeimage.c.function.CFunction.Transition;
import org.graalvm.nativeimage.c.type.CCharPointer;
import org.graalvm.nativeimage.c.type.CCharPointerPointer;
import org.graalvm.nativeimage.c.type.CIntPointer;
import org.graalvm.nativeimage.c.type.CTypeConversion;
import org.graalvm.nativeimage.c.type.WordPointer;
import org.graalvm.word.PointerBase;
import org.graalvm.word.WordFactory;

/**
 * The calls of the tape writer of dxfg_v4_qtp_writer.h from Java: the C++ writer linked into the library.
 *
 * <p>The calls are the SDK's own {@code @CFunction} declarations, without a {@code @CContext} and a {@code @CLibrary},
 * as in {@code ReadySignalNative}: native-image uses its built-in directives and adds no C query, and the linker
 * resolves the symbols from the static library of the writer. Every call is behind
 * {@link SdkFeatures#TAPE_WRITER_LINKED}, a constant of the build, so a library built without the writer (iOS) does not
 * reference its symbols. The class is native only: the JUnit tests never load it.
 */
final class TapeWriterNative {

    /** {@code DXFG_V4_TAPE_ERROR_NONE}. */
    static final int ERROR_NONE = 0;

    /** The size of {@code dxfg_v4_qtp_record_t} on the 64-bit platforms of the library. */
    static final int RECORD_SIZE = 56;

    /** The size of {@code dxfg_v4_qtp_value_t} on the 64-bit platforms of the library. */
    static final int VALUE_SIZE = 16;

    // The offsets of the members of dxfg_v4_qtp_record_t (asserted by dxfg_v4_qtp_writer.h).
    static final int RECORD_STRUCT_SIZE = 0;
    static final int RECORD_RECORD = 4;
    static final int RECORD_SYMBOL = 8;
    static final int RECORD_SYMBOL_LENGTH = 16;
    static final int RECORD_EVENT_FLAGS = 20;
    static final int RECORD_TIME_MILLIS = 24;
    static final int RECORD_INSTRUMENT_ID = 32;
    static final int RECORD_FLAGS = 40;
    static final int RECORD_VALUE_COUNT = 44;
    static final int RECORD_VALUES = 48;

    // The offsets of the members of dxfg_v4_qtp_value_t.
    static final int VALUE_VALUE = 0;
    static final int VALUE_STRING = 8;

    private static final int ERROR_BUFFER_SIZE = 1024;

    private TapeWriterNative() {
    }

    /**
     * Tells whether the library has the writer.
     *
     * @return {@code null} when it has, else the reason it has not
     */
    static String unavailableReason() {
        if (!SdkFeatures.TAPE_WRITER_LINKED) {
            return "this library is built without the tape writer (as the iOS builds are)";
        }

        final CIntPointer available = StackValue.get(CIntPointer.class);
        available.write(0);

        if (Calls.dxfg_v4_qtp_is_available(available) != 0 || available.read() == 0) {
            return "the tape writer of this library reports that it is not available";
        }

        return null;
    }

    /**
     * Tells whether the writer writes a record: adds it to a scheme of its own, as {@link #open} adds it.
     *
     * @return {@code null} when it does, else the message of the writer (a serial type or a name that it does not take)
     */
    static String unsupported(final DataRecord record) {
        if (!SdkFeatures.TAPE_WRITER_LINKED) {
            return unavailableReason();
        }

        final WordPointer scheme = StackValue.get(WordPointer.class);

        if (Calls.dxfg_v4_qtp_scheme_new(scheme) != 0) {
            throw new OutOfMemoryError("No memory for a scheme of the tape writer");
        }

        try {
            return addRecord(scheme.read(), record);
        } finally {
            Calls.dxfg_v4_qtp_scheme_release(scheme.read());
        }
    }

    /**
     * Opens a writer with a scheme of the records: the writer writes them as the scheme of the endpoint has them, and
     * numbers them in this order.
     *
     * @param address the address of the tape
     * @param records the records, each one that {@link #unsupported} takes
     * @return the writer
     * @throws IllegalArgumentException with the message of the writer when it cannot be opened
     */
    static PointerBase open(final String address, final List<DataRecord> records) {
        if (!SdkFeatures.TAPE_WRITER_LINKED) {
            throw new IllegalArgumentException(unavailableReason());
        }

        final WordPointer scheme = StackValue.get(WordPointer.class);

        if (Calls.dxfg_v4_qtp_scheme_new(scheme) != 0) {
            throw new OutOfMemoryError("No memory for a scheme of the tape writer");
        }

        try {
            for (final DataRecord record : records) {
                final String error = addRecord(scheme.read(), record);

                if (error != null) {
                    throw new IllegalStateException("The tape writer does not take the record " + record.getName()
                            + ": " + error);
                }
            }

            final WordPointer writer = StackValue.get(WordPointer.class);
            final CCharPointer error = StackValue.get(ERROR_BUFFER_SIZE);
            error.write(0, (byte) 0);

            try (CTypeConversion.CCharPointerHolder holder = CTypeConversion.toCString(address)) {
                if (Calls.dxfg_v4_qtp_writer_open_with_scheme(holder.get(), scheme.read(), error, ERROR_BUFFER_SIZE,
                        writer) != 0)
                {
                    throw new IllegalArgumentException(CTypeConversion.toJavaString(error));
                }
            }

            return writer.read();
        } finally {
            // The writer has a copy of the scheme.
            Calls.dxfg_v4_qtp_scheme_release(scheme.read());
        }
    }

    /**
     * Adds a record to a scheme: every int field as QD has it, the VOID ones included, then the object fields.
     *
     * @return {@code null} on success, else the message of the writer
     */
    private static String addRecord(final PointerBase scheme, final DataRecord record) {
        final CCharPointer error = StackValue.get(ERROR_BUFFER_SIZE);
        final CIntPointer number = StackValue.get(CIntPointer.class);
        error.write(0, (byte) 0);

        try (CTypeConversion.CCharPointerHolder name = CTypeConversion.toCString(record.getName())) {
            if (Calls.dxfg_v4_qtp_scheme_add_record(scheme, name.get(), record.getId(), record.hasTime() ? 1 : 0, error,
                    ERROR_BUFFER_SIZE, number) != 0)
            {
                return CTypeConversion.toJavaString(error);
            }
        }

        final int intCount = record.getIntFieldCount();

        for (int i = 0; i < intCount + record.getObjFieldCount(); i++) {
            final DataField field = i < intCount ? record.getIntField(i) : record.getObjField(i - intCount);

            try (CTypeConversion.CCharPointerHolder name = CTypeConversion.toCString(field.getPropertyName())) {
                if (Calls.dxfg_v4_qtp_scheme_add_field(scheme, number.read(), name.get(),
                        field.getSerialType().getId(), error, ERROR_BUFFER_SIZE) != 0)
                {
                    return CTypeConversion.toJavaString(error);
                }
            }
        }

        return null;
    }

    /**
     * The scheme tables of an opened writer, its fields numbered without the EventTime and EventSequence of
     * {@code time=field}.
     */
    static TapeRecordMap.TapeScheme scheme(final PointerBase writer) {
        return new TapeRecordMap.TapeScheme() {
            @Override
            public int findRecord(final String name) {
                if (!SdkFeatures.TAPE_WRITER_LINKED) {
                    return -1;
                }

                final CIntPointer record = StackValue.get(CIntPointer.class);

                try (CTypeConversion.CCharPointerHolder holder = CTypeConversion.toCString(name)) {
                    return Calls.dxfg_v4_qtp_writer_find_record(writer, holder.get(), record) == 0
                            ? record.read() : -1;
                }
            }

            @Override
            public int fieldCount(final int record) {
                if (!SdkFeatures.TAPE_WRITER_LINKED) {
                    return 0;
                }

                final CIntPointer count = StackValue.get(CIntPointer.class);

                if (Calls.dxfg_v4_qtp_writer_get_field_count(writer, record, count) != 0) {
                    throw new IllegalStateException("The tape writer has no record " + record);
                }

                return count.read() - virtualFields(record);
            }

            @Override
            public String fieldName(final int record, final int field) {
                if (!SdkFeatures.TAPE_WRITER_LINKED) {
                    return null;
                }

                final CCharPointerPointer name = StackValue.get(CCharPointerPointer.class);

                if (Calls.dxfg_v4_qtp_writer_get_field_name(writer, record, virtualFields(record) + field, name) != 0) {
                    throw new IllegalStateException("The tape writer has no field " + field + " in the record "
                            + record);
                }

                return CTypeConversion.toJavaString(name.read());
            }

            @Override
            public int serialType(final int record, final int field) {
                if (!SdkFeatures.TAPE_WRITER_LINKED) {
                    return 0;
                }

                final CIntPointer type = StackValue.get(CIntPointer.class);

                if (Calls.dxfg_v4_qtp_writer_get_field_serial_type(writer, record, virtualFields(record) + field,
                        type) != 0)
                {
                    throw new IllegalStateException("The tape writer has no field " + field + " in the record "
                            + record);
                }

                return type.read();
            }

            // EventTime and EventSequence, the fields 0 and 1 of every record with time=field, else none.
            private int virtualFields(final int record) {
                return findField(writer, record, "EventSequence") == 1 ? 2 : 0;
            }
        };
    }
    /**
     * Finds the number of a field for this writer.
     *
     * @return the number, or -1 when there is no such field
     */
    static int findField(final PointerBase writer, final int record, final String name) {
        if (!SdkFeatures.TAPE_WRITER_LINKED) {
            return -1;
        }

        final CIntPointer field = StackValue.get(CIntPointer.class);

        try (CTypeConversion.CCharPointerHolder holder = CTypeConversion.toCString(name)) {
            return Calls.dxfg_v4_qtp_writer_find_field(writer, record, holder.get(), field) == 0 ? field.read() : -1;
        }
    }

    /**
     * Writes a batch of records and ends the batch.
     *
     * @return {@code null} on success, else the error of the writer
     */
    static String writeBatch(final PointerBase writer, final PointerBase records, final int count) {
        if (!SdkFeatures.TAPE_WRITER_LINKED) {
            return unavailableReason();
        }

        final CIntPointer failedCount = StackValue.get(CIntPointer.class);

        if (Calls.dxfg_v4_qtp_writer_write_batch(writer, records, count, WordFactory.nullPointer(), failedCount)
                == 0) {
            return null;
        }

        return error(writer, "the batch of " + count + " records failed (" + failedCount.read() + " not written)");
    }

    /**
     * Closes a writer: writes the rest of the tape.
     *
     * @return {@code null} on success, else the error of the writer
     */
    static String close(final PointerBase writer) {
        if (!SdkFeatures.TAPE_WRITER_LINKED) {
            return null;
        }

        // DXFG_V4_TAPE_RECORD_DISCARDED (1) cannot happen: the sink never leaves a record open.
        return Calls.dxfg_v4_qtp_writer_close(writer) < 0 ? error(writer, "the close failed") : null;
    }

    static void release(final PointerBase writer) {
        if (SdkFeatures.TAPE_WRITER_LINKED) {
            Calls.dxfg_v4_qtp_writer_release(writer);
        }
    }

    private static String error(final PointerBase writer, final String fallback) {
        final CCharPointer message = StackValue.get(ERROR_BUFFER_SIZE);
        final CIntPointer code = StackValue.get(CIntPointer.class);
        message.write(0, (byte) 0);
        code.write(ERROR_NONE);

        if (Calls.dxfg_v4_qtp_writer_get_error(writer, message, ERROR_BUFFER_SIZE, code) != 0) {
            return fallback;
        }

        final String text = CTypeConversion.toJavaString(message);

        return text.isEmpty() ? fallback : text;
    }

    /**
     * The functions of dxfg_v4_qtp_writer.h. A normal transition: {@code write_batch} and {@code close} may wait for the
     * file thread of the writer, and the isolate goes on (GC, safepoints) meanwhile.
     */
    static final class Calls {
        private Calls() {
        }

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_is_available(CIntPointer available);

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_scheme_new(WordPointer scheme);

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_scheme_add_record(PointerBase scheme, CCharPointer name, int qdId, int hasTime,
                CCharPointer error, int errorSize, CIntPointer record);

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_scheme_add_field(PointerBase scheme, int record, CCharPointer name,
                int serialType, CCharPointer error, int errorSize);

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_scheme_release(PointerBase scheme);

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_writer_open_with_scheme(CCharPointer address, PointerBase scheme,
                CCharPointer error, int errorSize, WordPointer writer);

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_writer_find_record(PointerBase writer, CCharPointer name, CIntPointer record);

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_writer_get_field_count(PointerBase writer, int record, CIntPointer count);

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_writer_get_field_name(PointerBase writer, int record, int field,
                CCharPointerPointer name);

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_writer_get_field_serial_type(PointerBase writer, int record, int field,
                CIntPointer serialType);

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_writer_close(PointerBase writer);

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_writer_release(PointerBase writer);

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_writer_get_error(PointerBase writer, CCharPointer message, int messageSize,
                CIntPointer code);

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_writer_find_field(PointerBase writer, int record, CCharPointer name,
                CIntPointer field);

        @CFunction(transition = Transition.TO_NATIVE)
        static native int dxfg_v4_qtp_writer_write_batch(PointerBase writer, PointerBase records, int count,
                CIntPointer errors, CIntPointer failedCount);
    }
}
