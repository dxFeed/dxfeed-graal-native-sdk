// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.qds.tools;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.junit.Assert.fail;

import com.devexperts.io.ByteArrayInput;
import com.devexperts.io.ByteArrayOutput;
import com.devexperts.io.Marshalled;
import com.devexperts.qd.DataField;
import com.devexperts.qd.DataObjField;
import com.devexperts.qd.DataRecord;
import com.devexperts.qd.DataScheme;
import com.devexperts.qd.QDFactory;
import com.devexperts.qd.SerialFieldType;
import com.devexperts.qd.tools.Tools;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import org.junit.Test;

/**
 * The map of the QD records to the tables of the tape writer, against tables made from the default scheme as the
 * build makes them (src/build/GenerateTapeScheme.java): the order and kinds of the fields, and the errors of a scheme
 * that differs and of a record that the writer does not have.
 */
public class TapeRecordMapTest {

    private static final DataScheme SCHEME = QDFactory.getDefaultScheme();

    /** The tables of the writer as GenerateTapeScheme makes them, with optional changes. */
    private static final class FakeScheme implements TapeRecordMap.TapeScheme {
        final List<String> recordNames = new ArrayList<>();
        final List<List<String>> names = new ArrayList<>();
        final List<List<Integer>> types = new ArrayList<>();

        FakeScheme() {
            for (int r = 0; r < SCHEME.getRecordCount(); r++) {
                final DataRecord record = SCHEME.getRecord(r);
                final List<String> fieldNames = new ArrayList<>();
                final List<Integer> fieldTypes = new ArrayList<>();

                for (int i = 0; i < record.getIntFieldCount() + record.getObjFieldCount(); i++) {
                    final boolean object = i >= record.getIntFieldCount();
                    final DataField field = object
                            ? record.getObjField(i - record.getIntFieldCount()) : record.getIntField(i);
                    final SerialFieldType type = field.getSerialType();

                    if (type.getId() == SerialFieldType.VOID.getId()) {
                        continue;
                    }

                    fieldNames.add(field.getPropertyName());
                    fieldTypes.add(type.getId());
                }

                recordNames.add(record.getName());
                names.add(fieldNames);
                types.add(fieldTypes);
            }
        }

        int index(final String record) {
            return recordNames.indexOf(record);
        }

        /** Takes a record out of the tables, as a writer of another scheme would not have it. */
        FakeScheme without(final String record) {
            final int index = index(record);
            recordNames.remove(index);
            names.remove(index);
            types.remove(index);
            return this;
        }

        @Override
        public int findRecord(final String name) {
            return recordNames.indexOf(name);
        }

        @Override
        public int fieldCount(final int record) {
            return names.get(record).size();
        }

        @Override
        public String fieldName(final int record, final int field) {
            return names.get(record).get(field);
        }

        @Override
        public int serialType(final int record, final int field) {
            return types.get(record).get(field);
        }
    }

    @Test
    public void quoteMapsDecimalsAsLongsInTheWriterOrder() {
        final FakeScheme tables = new FakeScheme();
        final DataRecord quote = SCHEME.findRecordByName("Quote");
        final TapeRecordMap map = TapeRecordMap.map(quote, tables.index("Quote"), tables);

        assertEquals(tables.names.get(tables.index("Quote")), List.of(map.names));

        for (int i = 0; i < map.fieldCount(); i++) {
            final DataField field = map.kinds[i] == TapeRecordMap.OBJ
                    ? quote.getObjField(map.indexes[i]) : quote.getIntField(map.indexes[i]);
            assertEquals(map.names[i], field.getPropertyName());
            assertEquals(field.getSerialType().isLong(), map.kinds[i] == TapeRecordMap.LONG);
        }

        final int bidPrice = List.of(map.names).indexOf("BidPrice");
        assertTrue("Quote has BidPrice", bidPrice >= 0);
        assertEquals(TapeRecordMap.LONG, map.kinds[bidPrice]);
        assertEquals(SerialFieldType.WIDE_DECIMAL.getId(),
                quote.getIntField(map.indexes[bidPrice]).getSerialType().getId());
    }

    @Test
    public void recordWithStringFieldsMapsThemAsObjects() {
        final FakeScheme tables = new FakeScheme();
        final DataRecord profile = SCHEME.findRecordByName("Profile");
        final TapeRecordMap map = TapeRecordMap.map(profile, tables.index("Profile"), tables);
        int objects = 0;

        for (int i = 0; i < map.fieldCount(); i++) {
            if (map.kinds[i] == TapeRecordMap.OBJ) {
                objects++;
                assertEquals(SerialFieldType.UTF_CHAR_ARRAY.getId(),
                        profile.getObjField(map.indexes[i]).getSerialType().getId());
            }
        }

        assertEquals(profile.getObjFieldCount(), objects);
        assertTrue("Profile has string fields", objects > 0);
    }

    @Test
    public void historyRecordMapsItsTimeFields() {
        final FakeScheme tables = new FakeScheme();
        final DataRecord candle = SCHEME.findRecordByName("Candle");
        final TapeRecordMap map = TapeRecordMap.map(candle, tables.index("Candle"), tables);

        assertTrue(candle.hasTime());
        assertEquals("Time", map.names[0]);
        assertEquals("Sequence", map.names[1]);
        assertArrayEquals(new int[] {0, 1}, new int[] {map.indexes[0], map.indexes[1]});
    }

    @Test
    public void extraFieldOfTheWriterFails() {
        final FakeScheme tables = new FakeScheme();
        final int trade = tables.index("Trade");
        tables.names.get(trade).add("Extra");
        tables.types.get(trade).add(SerialFieldType.COMPACT_INT.getId());

        assertSchemeError(tables, "Trade", "has no field Extra");
    }

    @Test
    public void extraFieldOfTheSchemeFails() {
        final FakeScheme tables = new FakeScheme();
        final int trade = tables.index("Trade");
        final int last = tables.names.get(trade).size() - 1;
        final String name = tables.names.get(trade).remove(last);
        tables.types.get(trade).remove(last);

        assertSchemeError(tables, "Trade", "has the field " + name + " that the tape writer does not have");
    }

    @Test
    public void otherSerialTypeFails() {
        final FakeScheme tables = new FakeScheme();
        final int quote = tables.index("Quote");
        final int bidPrice = tables.names.get(quote).indexOf("BidPrice");
        tables.types.get(quote).set(bidPrice, SerialFieldType.DECIMAL.getId());

        assertSchemeError(tables, "Quote", "BidPrice of the serial type");
    }

    @Test
    public void objectFieldsMapAsBytes() {
        final FakeScheme tables = new FakeScheme();
        final TapeRecordMap message =
                TapeRecordMap.map(SCHEME.findRecordByName("Message"), tables.index("Message"), tables);
        final TapeRecordMap configuration =
                TapeRecordMap.map(SCHEME.findRecordByName("Configuration"), tables.index("Configuration"), tables);

        assertArrayEquals(new String[] {"Message"}, message.names);
        assertArrayEquals(new byte[] {TapeRecordMap.BYTES}, message.kinds);
        assertArrayEquals(new String[] {"Version", "Configuration"}, configuration.names);
        assertArrayEquals(new byte[] {TapeRecordMap.INT, TapeRecordMap.BYTES}, configuration.kinds);
    }

    @Test
    public void explicitRecordThatTheWriterDoesNotHaveFails() {
        final FakeScheme tables = new FakeScheme().without("Trade");
        final DataRecord[] records = Tools.parseRecords("Quote,Trade", SCHEME);

        try {
            TapeRecordMap.select(records, Set.of("Quote", "Trade"), tables, false);
            fail("Trade is named explicitly");
        } catch (final IllegalArgumentException e) {
            assertTrue(e.getMessage(), e.getMessage().contains("does not support the record Trade (it is not"));
        }
    }

    @Test
    public void explicitObjectRecordOfATextTapeFails() {
        final FakeScheme tables = new FakeScheme();
        final DataRecord[] records = Tools.parseRecords("Quote,Message", SCHEME);

        try {
            TapeRecordMap.select(records, Set.of("Quote", "Message"), tables, true);
            fail("Message is named explicitly");
        } catch (final IllegalArgumentException e) {
            assertTrue(e.getMessage(), e.getMessage().contains("does not support the record Message in a text tape"));
        }
    }

    @Test
    public void explicitObjectRecordOfABinaryTapeIsWritten() {
        final FakeScheme tables = new FakeScheme();
        final DataRecord[] records = Tools.parseRecords("Quote,Message", SCHEME);
        final TapeRecordMap.Selection selection =
                TapeRecordMap.select(records, Set.of("Quote", "Message"), tables, false);

        assertEquals(2, selection.maps.size());
        assertTrue(selection.leftOut.isEmpty());
    }

    @Test
    public void patternOfATextTapeLeavesOutTheObjectRecords() {
        final FakeScheme tables = new FakeScheme();
        final DataRecord[] records = Tools.parseRecords("*", SCHEME);
        final TapeRecordMap.Selection selection = TapeRecordMap.select(records, Set.of("*"), tables, true);
        final Map<String, Boolean> kept = new HashMap<>();

        selection.maps.forEach(map -> kept.put(map.record.getName(), true));

        assertEquals(List.of("Message", "Configuration"), selection.leftOut);
        assertFalse(kept.containsKey("Message"));
        assertTrue(kept.containsKey("Quote"));
        assertEquals(records.length, selection.maps.size() + selection.leftOut.size());
    }

    @Test
    public void patternOfABinaryTapeTakesEveryRecord() {
        final FakeScheme tables = new FakeScheme();
        final DataRecord[] records = Tools.parseRecords("*", SCHEME);
        final TapeRecordMap.Selection selection = TapeRecordMap.select(records, Set.of("*"), tables, false);

        assertTrue(selection.leftOut.toString(), selection.leftOut.isEmpty());
        assertEquals(records.length, selection.maps.size());
    }

    @Test
    public void onlyUnsupportedRecordsFail() {
        final FakeScheme tables = new FakeScheme();
        final DataRecord[] records = Tools.parseRecords("Message", SCHEME);

        try {
            TapeRecordMap.select(records, Collections.emptySet(), tables, true);
            fail("no record to write");
        } catch (final IllegalArgumentException e) {
            assertTrue(e.getMessage(), e.getMessage().contains("No record to write"));
        }
    }

    @Test
    public void textFormatIsToldByTheOptions() {
        assertTrue(TapeRecordMap.isText("tape.txt[format=text]"));
        assertTrue(TapeRecordMap.isText("tape.txt[time=none,format=text]"));
        assertTrue(TapeRecordMap.isText("tape.txt[compression=zip[level=1]][format=text]"));
        assertFalse(TapeRecordMap.isText("tape.txt"));
        assertFalse(TapeRecordMap.isText("tape.qds[format=binary,time=text]"));
        assertFalse(TapeRecordMap.isText("tape.qds[format=text"));
    }

    @Test
    public void objectBytesAreWhatQdWritesForTheField() throws IOException {
        final DataObjField field = (DataObjField) TapeRecordMap.objectField(SCHEME.findRecordByName("Message"));
        final Object[] values = {"hi", Marshalled.forObject("hi"), Marshalled.forBytes(new byte[] {0, 1, 2}),
                Marshalled.forBytes(new byte[0]), 1234, Marshalled.forObject(null), null,
                "x".repeat(20000)}; // the last one is long enough for QD to compress its serialization

        for (final Object value : values) {
            // QD writes the size of the bytes (-1 for the null object) and the bytes.
            final ByteArrayOutput out = new ByteArrayOutput();
            field.writeObj(out, value);
            final ByteArrayInput in = new ByteArrayInput(out.toByteArray());
            final long size = in.readCompactLong();
            final byte[] bytes = TapeRecordMap.objectBytes(value);

            if (size < 0) {
                assertEquals("the null object for " + value, null, bytes);
            } else {
                final byte[] expected = new byte[(int) size];
                in.readFully(expected);
                assertArrayEquals("the bytes of " + value, expected, bytes);
                assertEquals("the end of " + value, 0, in.available());
            }
        }

        // A plain string from a publisher gives the bytes of its Marshalled from the wire (the golden tapes have them).
        assertArrayEquals(new byte[] {(byte) 0xAC, (byte) 0xED, 0, 5, 0x74, 0, 2, 'h', 'i'},
                TapeRecordMap.objectBytes("hi"));
    }

    private static void assertSchemeError(final FakeScheme tables, final String record, final String part) {
        try {
            TapeRecordMap.map(SCHEME.findRecordByName(record), tables.index(record), tables);
            fail("the scheme differs");
        } catch (final IllegalArgumentException e) {
            assertTrue(e.getMessage(), e.getMessage().contains("the record " + record));
            assertTrue(e.getMessage(), e.getMessage().contains(part));
        }
    }
}
