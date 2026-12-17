// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.qds.tools;

import com.devexperts.io.IOUtil;
import com.devexperts.qd.DataField;
import com.devexperts.qd.DataRecord;
import com.devexperts.qd.SerialFieldType;
import com.devexperts.qd.util.QDConfig;
import com.devexperts.util.InvalidFormatException;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Set;
import java.util.function.Function;

/**
 * The map of a QD record to the record of the tape writer: the writer's number of the record and, for each field of the
 * writer in its order, the field of the QD record cursor that gives its value.
 *
 * <p>The writer is opened with a scheme built from the records of the endpoint (dxfg_v4_qtp_writer_open_with_scheme),
 * so it writes the scheme of the endpoint, whatever its {@code dxscheme} properties or its {@code scheme}. The map
 * checks the records against the opened writer: the same fields in the same order, with the same serial types. A
 * difference is a bug of the tool or of the writer and fails at start, with the record and the field named.
 */
final class TapeRecordMap {

    /** A field of the cursor read with {@code getInt}. */
    static final byte INT = 0;

    /** A 64-bit field of the cursor read with {@code getLong} (its second half is a VOID field). */
    static final byte LONG = 1;

    /** A field of the cursor read with {@code getObj}: a string. */
    static final byte OBJ = 2;

    /**
     * A field of the cursor read with {@code getObj}: a serialized Java object (a SERIAL_OBJECT field of Message and
     * Configuration), which the writer takes as its bytes. Only a binary tape writes it.
     */
    static final byte BYTES = 3;

    /** The tables of an opened tape writer: the record and field functions of a writer of dxfg_v4_qtp_writer.h. */
    interface TapeScheme {
        /** The number of the record, or -1 when the writer has no record of that name. */
        int findRecord(String name);

        int fieldCount(int record);

        String fieldName(int record, int field);

        /** The identifier of the QD serial type of the field ({@link SerialFieldType#getId()}). */
        int serialType(int record, int field);
    }

    /** The records chosen for the tape and those that a pattern of the record list left out. */
    static final class Selection {
        final List<DataRecord> records;
        final List<String> leftOut;

        Selection(final List<DataRecord> records, final List<String> leftOut) {
            this.records = Collections.unmodifiableList(records);
            this.leftOut = Collections.unmodifiableList(leftOut);
        }
    }

    final DataRecord record;
    final int tapeRecord;
    // Per field of the writer, without the EventTime and EventSequence of time=field: the kind and the index in the cursor.
    final byte[] kinds;
    final int[] indexes;
    final String[] names;

    private TapeRecordMap(final DataRecord record, final int tapeRecord, final byte[] kinds, final int[] indexes,
            final String[] names)
    {
        this.record = record;
        this.tapeRecord = tapeRecord;
        this.kinds = kinds;
        this.indexes = indexes;
        this.names = names;
    }

    int fieldCount() {
        return kinds.length;
    }

    /**
     * Chooses the records for the tape.
     *
     * @param records       the records of the record list
     * @param explicitNames the names that the record list gives as they are (not through a pattern)
     * @param unsupported   why the writer cannot write a record (a serial type or a name that it does not take), or
     *                      {@code null} when it can
     * @param text          whether the tape is a text one, which does not take the records with a SERIAL_OBJECT field
     *                      (Message and Configuration)
     * @return the records to write and the names of the records that a pattern matched but the writer does not write
     *         into the tape
     * @throws IllegalArgumentException when a record named explicitly is not written into the tape, or no record is
     */
    static Selection select(final DataRecord[] records, final Set<String> explicitNames,
            final Function<DataRecord, String> unsupported, final boolean text)
    {
        final List<DataRecord> selected = new ArrayList<>();
        final List<String> leftOut = new ArrayList<>();

        for (final DataRecord record : records) {
            final DataField object = text ? objectField(record) : null;
            final String reason = object != null ? null : unsupported.apply(record);

            if (reason != null || object != null) {
                if (explicitNames.contains(record.getName())) {
                    throw new IllegalArgumentException("The tape writer does not support the record "
                            + record.getName() + (reason != null ? ": " + reason
                            : " in a text or csv tape: its field " + object.getPropertyName() + " is a serialized "
                            + "Java object (SERIAL_OBJECT), which only a binary or blob tape takes"));
                }

                leftOut.add(record.getName());
                continue;
            }

            selected.add(record);
        }

        if (selected.isEmpty()) {
            throw new IllegalArgumentException("No record to write: the record list matches "
                    + (records.length == 0 ? "no record" : "only records the tape writer does not support: "
                    + String.join(", ", leftOut)));
        }

        return new Selection(selected, leftOut);
    }

    /**
     * Maps a record to the record of the writer.
     *
     * @throws IllegalArgumentException when the fields differ from the writer's
     */
    static TapeRecordMap map(final DataRecord record, final int tapeRecord, final TapeScheme scheme) {
        final List<DataField> fields = new ArrayList<>();
        final List<Byte> kinds = new ArrayList<>();
        final List<Integer> indexes = new ArrayList<>();

        for (int i = 0; i < record.getIntFieldCount(); i++) {
            final DataField field = record.getIntField(i);
            final SerialFieldType type = field.getSerialType();

            if (type.getId() == SerialFieldType.VOID.getId()) {
                continue; // the second half of a 64-bit field: no bytes of its own
            }

            fields.add(field);
            kinds.add(type.isLong() ? LONG : INT);
            indexes.add(i);
        }

        for (int i = 0; i < record.getObjFieldCount(); i++) {
            final DataField field = record.getObjField(i);

            fields.add(field);
            kinds.add(isObject(field) ? BYTES : OBJ);
            indexes.add(i);
        }

        final int count = scheme.fieldCount(tapeRecord);

        for (int i = 0; i < Math.max(count, fields.size()); i++) {
            final String tapeName = i < count ? scheme.fieldName(tapeRecord, i) : null;
            final DataField field = i < fields.size() ? fields.get(i) : null;

            if (field == null) {
                throw schemeError(record, "has no field " + tapeName + " (field " + i + " of the tape writer)");
            }

            if (tapeName == null) {
                throw schemeError(record, "has the field " + field.getPropertyName()
                        + " that the tape writer does not have");
            }

            if (!tapeName.equals(field.getPropertyName())) {
                throw schemeError(record, "has the field " + field.getPropertyName() + " where the tape writer has "
                        + tapeName + " (field " + i + ")");
            }

            final int tapeType = scheme.serialType(tapeRecord, i);

            if (tapeType != field.getSerialType().getId()) {
                throw schemeError(record, "has the field " + field.getPropertyName() + " of the serial type "
                        + field.getSerialType() + " where the tape writer has the type " + tapeType);
            }

            if (kinds.get(i) == OBJ && field.getSerialType().getId() != SerialFieldType.UTF_CHAR_ARRAY.getId()) {
                throw schemeError(record, "has the object field " + field.getPropertyName() + " of the serial type "
                        + field.getSerialType() + ", which the tape writer takes neither as a string nor as bytes");
            }
        }

        final byte[] kindArray = new byte[kinds.size()];
        final int[] indexArray = new int[indexes.size()];
        final String[] nameArray = new String[fields.size()];

        for (int i = 0; i < kindArray.length; i++) {
            kindArray[i] = kinds.get(i);
            indexArray[i] = indexes.get(i);
            nameArray[i] = fields.get(i).getPropertyName();
        }

        return new TapeRecordMap(record, tapeRecord, kindArray, indexArray, nameArray);
    }

    /**
     * Whether the address of a tape names the text or the csv format (the option format=text or format=csv, the type
     * in any case, as QD's FileFormat takes it), which does not take the records with a SERIAL_OBJECT field. A
     * malformed address is not text here: the writer rejects it when it opens the tape.
     */
    static boolean isText(final String address) {
        final List<String> options = new ArrayList<>();

        try {
            QDConfig.parseProperties(address, options);
        } catch (final InvalidFormatException e) {
            return false;
        }

        for (final String option : options) {
            if (option.equalsIgnoreCase("format=text") || option.equalsIgnoreCase("format=csv")) {
                return true;
            }
        }

        return false;
    }

    /**
     * The bytes that QD writes after their size for the value of a SERIAL_OBJECT field ({@code IOUtil.writeObject}):
     * those of a {@code Marshalled} with the Java serialization (another marshaller fails, as it does in QD), or the
     * Java serialization of another object, such as a plain string; {@code null} for the null object.
     */
    static byte[] objectBytes(final Object value) throws IOException {
        return IOUtil.objectToBytes(value);
    }

    /** Whether a field is a serialized Java object (SERIAL_OBJECT). */
    static boolean isObject(final DataField field) {
        return field.getSerialType().hasSameRepresentationAs(SerialFieldType.SERIAL_OBJECT);
    }

    /** The first SERIAL_OBJECT field of a record, or {@code null}. */
    static DataField objectField(final DataRecord record) {
        for (int i = 0; i < record.getObjFieldCount(); i++) {
            if (isObject(record.getObjField(i))) {
                return record.getObjField(i);
            }
        }

        return null;
    }

    private static IllegalArgumentException schemeError(final DataRecord record, final String what) {
        return new IllegalArgumentException("The scheme differs from the tape writer's: the record " + record.getName()
                + " " + what);
    }
}
