// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.qds.tools;

import com.devexperts.qd.DataRecord;
import com.devexperts.qd.DataScheme;
import com.devexperts.qd.QDFilter;
import com.devexperts.qd.ng.RecordCursor;
import com.devexperts.qd.ng.RecordSource;
import com.devexperts.qd.util.TimeSequenceUtil;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.locks.LockSupport;
import org.graalvm.nativeimage.UnmanagedMemory;
import org.graalvm.word.Pointer;
import org.graalvm.word.PointerBase;
import org.graalvm.word.WordFactory;

/**
 * Writes the records of QD data messages into a tape through the C++ tape writer of the library: one
 * {@code dxfg_v4_qtp_writer_write_batch} per message, so a message is a batch of the tape as a {@code visitData} of
 * QD's tape writer is.
 *
 * <p>The records go into unmanaged memory owned by the sink and reused from message to message: the
 * {@code dxfg_v4_qtp_record_t} array, the {@code dxfg_v4_qtp_value_t} array and the UTF-8 bytes of the symbols and
 * strings. The buffers grow to the largest message; while one is filled it may move, so the pointers are written as
 * offsets and fixed after the last record.
 *
 * <p>One thread at a time writes: each connection has its own reading thread, and {@link #write} holds the lock of the
 * sink for a whole message. The call into the writer waits when the writer's buffers are full, which holds the reading
 * thread: that is the back pressure of the tape.
 *
 * <p>The first error of the writer stops the sink: it keeps the error, tells the listener and drops the data that comes
 * after it.
 */
final class TapeSink {

    /** Test-only (not in the user documentation): the delay of each batch in microseconds, a slow disk. */
    static final String TEST_BATCH_DELAY_PROPERTY = "dxfg.sdk.qds.record.test.batchDelayMicros";

    /** Test-only (not in the user documentation): fail the tape after this number of batches. */
    static final String TEST_FAIL_AFTER_PROPERTY = "dxfg.sdk.qds.record.test.failAfterBatches";

    private final String address;
    private final PointerBase writer;
    private final TapeRecordMap[] maps; // by the index of the record in the scheme
    private final QDFilter symbols; // null: any symbol
    private final int virtualFields; // 2 with time=field: EventTime and EventSequence come first
    private final Runnable failureListener;
    private final long batchDelayNanos;
    private final long failAfterBatches;

    private Pointer records = WordFactory.nullPointer();
    private int recordCapacity;
    private Pointer values = WordFactory.nullPointer();
    private int valueCapacity;
    private Pointer strings = WordFactory.nullPointer();
    private int stringCapacity;
    private int stringLength;
    private int[] stringSlots = new int[64];
    private int stringSlotCount;

    private long batches;
    private volatile long recordsWritten;
    private volatile String failure;
    private boolean closed;

    private TapeSink(final String address, final PointerBase writer, final TapeRecordMap[] maps,
            final QDFilter symbols, final int virtualFields, final Runnable failureListener,
            final long batchDelayNanos, final long failAfterBatches)
    {
        this.address = address;
        this.writer = writer;
        this.maps = maps;
        this.symbols = symbols;
        this.virtualFields = virtualFields;
        this.failureListener = failureListener;
        this.batchDelayNanos = batchDelayNanos;
        this.failAfterBatches = failAfterBatches;
    }

    /**
     * Opens the tape: creates its file, with a writer of a scheme of the records to write, and maps the records to the
     * records of the writer.
     *
     * @param address         the address of the tape
     * @param scheme          the scheme of the endpoint
     * @param selection       the records to write
     * @param symbols         the symbols to write, or {@code null} for any symbol
     * @param failureListener told once, on the first error of the tape
     * @return the sink
     * @throws IllegalArgumentException with the message of the writer when the tape cannot be opened, or when a record
     *                                  differs from the writer's
     */
    static TapeSink open(final String address, final DataScheme scheme, final TapeRecordMap.Selection selection,
            final QDFilter symbols, final Runnable failureListener)
    {
        final PointerBase writer = TapeWriterNative.open(address, selection.records);

        try {
            final TapeRecordMap.TapeScheme tables = TapeWriterNative.scheme(writer);
            final TapeRecordMap[] maps = new TapeRecordMap[scheme.getRecordCount()];
            TapeRecordMap first = null;

            for (final DataRecord record : selection.records) {
                final TapeRecordMap map = TapeRecordMap.map(record, tables.findRecord(record.getName()), tables);
                maps[record.getId()] = map;
                first = first == null ? map : first;
            }

            // Where the fields of a record start in the writer's numbering: after EventTime and EventSequence with
            // time=field, else at 0. Told by the number of the last field, which no option renames.
            final int virtualFields = virtualFields(writer, first);

            if (virtualFields != 0 && virtualFields != 2) {
                throw new IllegalStateException("The tape writer numbers the fields of " + first.record.getName()
                        + " from " + virtualFields);
            }

            return new TapeSink(address, writer, maps, symbols, virtualFields, failureListener,
                    Long.getLong(TEST_BATCH_DELAY_PROPERTY, 0) * 1000, Long.getLong(TEST_FAIL_AFTER_PROPERTY, 0));
        } catch (final RuntimeException | Error e) {
            TapeWriterNative.release(writer); // closes the tape too
            throw e;
        }
    }

    private static int virtualFields(final PointerBase writer, final TapeRecordMap map) {
        final int count = map.fieldCount();

        if (count == 0) {
            return TapeWriterNative.findField(writer, map.tapeRecord, "EventSequence") == 1 ? 2 : 0;
        }

        return TapeWriterNative.findField(writer, map.tapeRecord, map.names[count - 1]) - (count - 1);
    }

    String address() {
        return address;
    }

    long recordsWritten() {
        return recordsWritten;
    }

    /** The first error of the tape, or {@code null}. */
    String failure() {
        return failure;
    }

    /**
     * Writes the records of one data message as one batch; the records of other records and symbols are skipped.
     *
     * @param source the records of the message
     */
    synchronized void write(final RecordSource source) {
        if (failure != null || closed) {
            return; // the run is ending: the lifetime stops the connectors
        }

        try {
            writeBatch(source);
        } catch (final Throwable t) {
            // Not into the reading thread of QD: it would log it, close the connection and go on (a socket source
            // reconnects, a file source ends), and the run would end with 0 and a tape without these records.
            fail("the tape buffers failed: " + t);
        }
    }

    private void writeBatch(final RecordSource source) {
        int count = 0;
        int slots = 0;
        stringLength = 0;
        stringSlotCount = 0;

        for (RecordCursor cursor; (cursor = source.next()) != null; ) {
            final DataRecord record = cursor.getRecord();
            final int id = record.getId();
            final TapeRecordMap map = id >= 0 && id < maps.length ? maps[id] : null;

            if (map == null || map.record != record) {
                continue;
            }

            if (symbols != null && !symbols.accept(null, record, cursor.getCipher(), cursor.getSymbol())) {
                continue;
            }

            final int valueCount = virtualFields + map.fieldCount();
            ensureRecords(count + 1);
            ensureValues(slots + valueCount);

            final long ets = cursor.hasEventTimeSequence() ? cursor.getEventTimeSequence() : 0;
            final Pointer recordPointer = records.add(count * TapeWriterNative.RECORD_SIZE);
            final String symbol = cursor.getDecodedSymbol();
            final int symbolOffset = stringLength;
            final int symbolLength = symbol == null ? 0 : putString(symbol);

            recordPointer.writeInt(TapeWriterNative.RECORD_STRUCT_SIZE, TapeWriterNative.RECORD_SIZE);
            recordPointer.writeInt(TapeWriterNative.RECORD_RECORD, map.tapeRecord);
            recordPointer.writeWord(TapeWriterNative.RECORD_SYMBOL, WordFactory.unsigned(symbolOffset)); // fixed below
            recordPointer.writeInt(TapeWriterNative.RECORD_SYMBOL_LENGTH, symbolLength);
            recordPointer.writeInt(TapeWriterNative.RECORD_EVENT_FLAGS,
                    cursor.hasEventFlags() ? cursor.getEventFlags() : 0);
            recordPointer.writeLong(TapeWriterNative.RECORD_TIME_MILLIS,
                    ets != 0 ? TimeSequenceUtil.getTimeMillisFromTimeSequence(ets) : 0);
            recordPointer.writeLong(TapeWriterNative.RECORD_INSTRUMENT_ID, 0);
            recordPointer.writeInt(TapeWriterNative.RECORD_FLAGS, 0);
            recordPointer.writeInt(TapeWriterNative.RECORD_VALUE_COUNT, valueCount);
            recordPointer.writeWord(TapeWriterNative.RECORD_VALUES, WordFactory.unsigned(slots)); // fixed below

            if (virtualFields != 0) {
                // EventTime and EventSequence; both 0 when the cursor has no time: the writer takes time_millis.
                putNumber(slots++, TimeSequenceUtil.getTimeSecondsFromTimeSequence(ets));
                putNumber(slots++, TimeSequenceUtil.getSequenceFromTimeSequence(ets));
            }

            for (int i = 0; i < map.kinds.length; i++) {
                final int index = map.indexes[i];

                switch (map.kinds[i]) {
                case TapeRecordMap.INT:
                    putNumber(slots++, cursor.getInt(index));
                    break;
                case TapeRecordMap.LONG:
                    putNumber(slots++, cursor.getLong(index));
                    break;
                case TapeRecordMap.BYTES:
                    putBytes(slots++, cursor.getObj(index), map, i);
                    break;
                default:
                    putObject(slots++, cursor.getObj(index), map, i);
                    break;
                }
            }

            count++;
        }

        if (count == 0) {
            return; // QD writes nothing for a message without records either
        }

        fixPointers(count);

        String error = TapeWriterNative.writeBatch(writer, records, count);
        batches++;

        if (error == null) {
            recordsWritten += count;

            // A slow disk: the whole delay, whatever interrupts the thread (the connector does when it stops).
            final long delayEnd = System.nanoTime() + batchDelayNanos;
            boolean interrupted = false;

            for (long left = batchDelayNanos; left > 0; left = delayEnd - System.nanoTime()) {
                LockSupport.parkNanos(left);
                interrupted |= Thread.interrupted();
            }

            if (interrupted) {
                Thread.currentThread().interrupt();
            }

            if (failAfterBatches > 0 && batches >= failAfterBatches) {
                error = "the test hook " + TEST_FAIL_AFTER_PROPERTY + " failed the tape after " + batches
                        + " batches";
            }
        }

        if (error != null) {
            fail(error);
        }
    }

    /**
     * Closes the tape: the writer writes the rest and closes the file. Idempotent.
     *
     * @return the first error of the tape (also one of the close), or {@code null}
     */
    synchronized String close() {
        if (!closed) {
            closed = true;
            final String error = TapeWriterNative.close(writer);
            TapeWriterNative.release(writer);
            free();

            if (error != null && failure == null) {
                failure = error;
            }
        }

        return failure;
    }

    private void fail(final String error) {
        if (failure == null) {
            failure = error;
            failureListener.run();
        }
    }

    private void putNumber(final int slot, final long value) {
        final Pointer pointer = values.add(slot * TapeWriterNative.VALUE_SIZE);
        pointer.writeLong(TapeWriterNative.VALUE_VALUE, value);
        pointer.writeWord(TapeWriterNative.VALUE_STRING, WordFactory.nullPointer());
    }

    private void putObject(final int slot, final Object value, final TapeRecordMap map, final int field) {
        if (value == null) {
            putNumber(slot, 0); // the null string of QD
            return;
        }

        final String string;

        if (value instanceof String) {
            string = (String) value;
        } else if (value instanceof char[]) {
            string = new String((char[]) value);
        } else {
            throw new IllegalStateException("The field " + field + " of " + map.record.getName()
                    + " holds a " + value.getClass().getName() + ", not a string");
        }

        final int offset = stringLength;
        final int length = putString(string);
        putStringSlot(slot, offset, length);
    }

    /**
     * A SERIAL_OBJECT field: the bytes that QD writes for the object after their size, as {@code IOUtil.writeObject}
     * writes them (a {@code Marshalled} of the field gives its bytes; another marshaller fails, as it does in QD).
     */
    private void putBytes(final int slot, final Object value, final TapeRecordMap map, final int field) {
        final byte[] bytes;

        try {
            bytes = TapeRecordMap.objectBytes(value);
        } catch (final IOException e) {
            throw new IllegalStateException("The field " + map.names[field] + " of " + map.record.getName()
                    + " cannot be serialized: " + e, e);
        }

        if (bytes == null) {
            putNumber(slot, 0); // the null object of QD
            return;
        }

        final int offset = stringLength;
        ensureStrings(stringLength + bytes.length);

        for (int j = 0; j < bytes.length; j++) {
            strings.writeByte(stringLength + j, bytes[j]);
        }

        stringLength += bytes.length;
        putStringSlot(slot, offset, bytes.length);
    }

    /** A value of bytes in the strings buffer: their offset, made a pointer by fixPointers(). */
    private void putStringSlot(final int slot, final int offset, final int length) {
        final Pointer pointer = values.add(slot * TapeWriterNative.VALUE_SIZE);
        pointer.writeLong(TapeWriterNative.VALUE_VALUE, length);
        pointer.writeWord(TapeWriterNative.VALUE_STRING, WordFactory.unsigned(offset)); // fixed below

        if (stringSlotCount == stringSlots.length) {
            stringSlots = java.util.Arrays.copyOf(stringSlots, stringSlotCount * 2);
        }

        stringSlots[stringSlotCount++] = slot;
    }

    /** Appends the UTF-8 bytes of a string to the strings buffer; returns their number. */
    private int putString(final String string) {
        final int length = string.length();
        ensureStrings(stringLength + length);
        int i = 0;

        while (i < length) {
            final char c = string.charAt(i);

            if (c >= 0x80) {
                break;
            }

            strings.writeByte(stringLength + i, (byte) c);
            i++;
        }

        if (i == length) {
            stringLength += length;
            return length;
        }

        final byte[] bytes = string.getBytes(StandardCharsets.UTF_8);
        ensureStrings(stringLength + bytes.length);

        for (int j = 0; j < bytes.length; j++) {
            strings.writeByte(stringLength + j, bytes[j]);
        }

        stringLength += bytes.length;
        return bytes.length;
    }

    /** Turns the offsets in the records and values into pointers, now that the buffers no longer move. */
    private void fixPointers(final int count) {
        for (int i = 0; i < count; i++) {
            final Pointer record = records.add(i * TapeWriterNative.RECORD_SIZE);
            final long symbolOffset = record.readLong(TapeWriterNative.RECORD_SYMBOL);
            final long firstSlot = record.readLong(TapeWriterNative.RECORD_VALUES);

            record.writeWord(TapeWriterNative.RECORD_SYMBOL,
                    record.readInt(TapeWriterNative.RECORD_SYMBOL_LENGTH) == 0
                            ? WordFactory.nullPointer() : strings.add(WordFactory.unsigned(symbolOffset)));
            record.writeWord(TapeWriterNative.RECORD_VALUES,
                    values.add(WordFactory.unsigned(firstSlot * TapeWriterNative.VALUE_SIZE)));
        }

        for (int i = 0; i < stringSlotCount; i++) {
            final Pointer value = values.add(stringSlots[i] * TapeWriterNative.VALUE_SIZE);
            final long offset = value.readLong(TapeWriterNative.VALUE_STRING);

            // Never NULL, also for the empty string: NULL would be the null string of QD.
            value.writeWord(TapeWriterNative.VALUE_STRING, strings.add(WordFactory.unsigned(offset)));
        }
    }

    private void ensureRecords(final int count) {
        if (count > recordCapacity) {
            recordCapacity = grow(recordCapacity, count, 64);
            records = UnmanagedMemory.realloc(records,
                    WordFactory.unsigned((long) recordCapacity * TapeWriterNative.RECORD_SIZE));
        }
    }

    private void ensureValues(final int count) {
        if (count > valueCapacity) {
            valueCapacity = grow(valueCapacity, count, 1024);
            values = UnmanagedMemory.realloc(values,
                    WordFactory.unsigned((long) valueCapacity * TapeWriterNative.VALUE_SIZE));
        }
    }

    private void ensureStrings(final int length) {
        if (length > stringCapacity || strings.isNull()) {
            // At least 1 byte, so that the pointer of an empty string is never NULL.
            stringCapacity = grow(stringCapacity, Math.max(length, 1), 4096);
            strings = UnmanagedMemory.realloc(strings, WordFactory.unsigned(stringCapacity));
        }
    }

    private static int grow(final int capacity, final int needed, final int minimum) {
        long result = Math.max(capacity, minimum);

        while (result < needed) {
            result *= 2;
        }

        if (result > Integer.MAX_VALUE) {
            throw new IllegalStateException("A message is too large for the tape buffers: " + needed);
        }

        return (int) result;
    }

    private void free() {
        if (records.isNonNull()) {
            UnmanagedMemory.free(records);
        }

        if (values.isNonNull()) {
            UnmanagedMemory.free(values);
        }

        if (strings.isNonNull()) {
            UnmanagedMemory.free(strings);
        }

        records = WordFactory.nullPointer();
        values = WordFactory.nullPointer();
        strings = WordFactory.nullPointer();
        recordCapacity = 0;
        valueCapacity = 0;
        stringCapacity = 0;
    }
}
