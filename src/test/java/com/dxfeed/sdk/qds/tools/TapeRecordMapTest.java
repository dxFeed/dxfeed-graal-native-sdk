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
import com.dxfeed.api.DXEndpoint;
import com.dxfeed.api.impl.DXEndpointImpl;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.function.Function;
import org.junit.Test;

/**
 * The choice of the records of a tape and their map to the tables of an opened tape writer, against tables made from
 * a scheme as the writer lists a scheme built from it (without the VOID fields): the order and kinds of the fields,
 * the errors of tables that differ, and the records that the writer does not take.
 */
public class TapeRecordMapTest {

    private static final DataScheme SCHEME = QDFactory.getDefaultScheme();

    /** The writer takes every record. */
    private static final Function<DataRecord, String> ALL = record -> null;

    /** The tables of a writer opened with a scheme built from a DataScheme, with optional changes. */
    private static final class FakeScheme implements TapeRecordMap.TapeScheme {
        final List<String> recordNames = new ArrayList<>();
        final List<List<String>> names = new ArrayList<>();
        final List<List<Integer>> types = new ArrayList<>();

        FakeScheme() {
            this(SCHEME);
        }

        FakeScheme(final DataScheme scheme) {
            for (int r = 0; r < scheme.getRecordCount(); r++) {
                final DataRecord record = scheme.getRecord(r);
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
    public void recordWithAVoidFirstTimeFieldMapsFromTheSecondIntField() {
        // SchemeBuilder of dxFeed: a record whose time is its second time field only has a VOID first one.
        DataRecord found = null;

        for (int r = 0; r < SCHEME.getRecordCount() && found == null; r++) {
            final DataRecord record = SCHEME.getRecord(r);

            if (record.getIntFieldCount() > 1
                    && record.getIntField(0).getSerialType().getId() == SerialFieldType.VOID.getId())
            {
                found = record;
            }
        }

        assertTrue("the default scheme has a record with a VOID first int field", found != null);
        final FakeScheme tables = new FakeScheme();
        final TapeRecordMap map = TapeRecordMap.map(found, tables.index(found.getName()), tables);

        assertEquals(1, map.indexes[0]);
        assertEquals(found.getIntField(1).getPropertyName(), map.names[0]);
    }

    @Test
    public void schemeWithOtherPropertiesMapsAgainstAWriterOfItsOwnScheme() throws InterruptedException {
        // The scheme of an endpoint with these properties, as Qds record gets it with -Ddxscheme.bat=millis.
        final DXEndpoint endpoint = DXEndpoint.newBuilder().withRole(DXEndpoint.Role.LOCAL_HUB)
                .withProperty("dxscheme.bat", "millis").withProperty("dxscheme.price", "int").build();
        final DataScheme other = ((DXEndpointImpl) endpoint).getQDEndpoint().getScheme();
        endpoint.closeAndAwaitTermination();
        final FakeScheme tables = new FakeScheme(other);
        final DataRecord quote = other.findRecordByName("Quote");
        final TapeRecordMap map = TapeRecordMap.map(quote, tables.index("Quote"), tables);
        final int bidTime = List.of(map.names).indexOf("BidTime");
        final int bidPrice = List.of(map.names).indexOf("BidPrice");

        assertEquals(TapeRecordMap.LONG, map.kinds[bidTime]);
        assertEquals(TapeRecordMap.INT, map.kinds[bidPrice]);

        for (int r = 0; r < other.getRecordCount(); r++) {
            TapeRecordMap.map(other.getRecord(r), r, tables);
        }

        // The tables of the default scheme, which the writer had before, differ from this scheme.
        try {
            TapeRecordMap.map(quote, tables.index("Quote"), new FakeScheme());
            fail("the default tables differ");
        } catch (final IllegalArgumentException e) {
            assertTrue(e.getMessage(), e.getMessage().contains("the record Quote has the field"));
        }
    }

    @Test
    public void explicitRecordThatTheWriterDoesNotTakeFails() {
        final DataRecord[] records = Tools.parseRecords("Quote,Trade", SCHEME);

        try {
            TapeRecordMap.select(records, Set.of("Quote", "Trade"),
                    record -> record.getName().equals("Trade") ? "the serial type 1 of the field Trade.X" : null,
                    false);
            fail("Trade is named explicitly");
        } catch (final IllegalArgumentException e) {
            assertTrue(e.getMessage(),
                    e.getMessage().contains("does not support the record Trade: the serial type 1 of the field"));
        }
    }

    @Test
    public void patternLeavesOutARecordThatTheWriterDoesNotTake() {
        final DataRecord[] records = Tools.parseRecords("Quote,Trade*", SCHEME);
        final TapeRecordMap.Selection selection = TapeRecordMap.select(records, Set.of("Quote"),
                record -> record.getName().equals("Trade") ? "not taken" : null, false);

        assertEquals(List.of("Trade"), selection.leftOut);
        assertEquals(records.length - 1, selection.records.size());
        assertFalse(selection.records.contains(SCHEME.findRecordByName("Trade")));
    }

    @Test
    public void explicitObjectRecordOfATextTapeFails() {
        final DataRecord[] records = Tools.parseRecords("Quote,Message", SCHEME);

        try {
            TapeRecordMap.select(records, Set.of("Quote", "Message"), ALL, true);
            fail("Message is named explicitly");
        } catch (final IllegalArgumentException e) {
            assertTrue(e.getMessage(), e.getMessage().contains("does not support the record Message in a text or csv tape"));
        }
    }

    @Test
    public void explicitObjectRecordOfABinaryTapeIsWritten() {
        final DataRecord[] records = Tools.parseRecords("Quote,Message", SCHEME);
        final TapeRecordMap.Selection selection = TapeRecordMap.select(records, Set.of("Quote", "Message"), ALL, false);

        assertEquals(2, selection.records.size());
        assertTrue(selection.leftOut.isEmpty());
    }

    @Test
    public void patternOfATextTapeLeavesOutTheObjectRecords() {
        final DataRecord[] records = Tools.parseRecords("*", SCHEME);
        final TapeRecordMap.Selection selection = TapeRecordMap.select(records, Set.of("*"), ALL, true);
        final Map<String, Boolean> kept = new HashMap<>();

        selection.records.forEach(record -> kept.put(record.getName(), true));

        assertEquals(List.of("Message", "Configuration"), selection.leftOut);
        assertFalse(kept.containsKey("Message"));
        assertTrue(kept.containsKey("Quote"));
        assertEquals(records.length, selection.records.size() + selection.leftOut.size());
    }

    @Test
    public void patternOfABinaryTapeTakesEveryRecord() {
        final DataRecord[] records = Tools.parseRecords("*", SCHEME);
        final TapeRecordMap.Selection selection = TapeRecordMap.select(records, Set.of("*"), ALL, false);

        assertTrue(selection.leftOut.toString(), selection.leftOut.isEmpty());
        assertEquals(records.length, selection.records.size());
    }

    @Test
    public void onlyUnsupportedRecordsFail() {
        final DataRecord[] records = Tools.parseRecords("Message", SCHEME);

        try {
            TapeRecordMap.select(records, Collections.emptySet(), ALL, true);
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
        assertTrue(TapeRecordMap.isText("tape.csv[format=csv]"));
        assertTrue(TapeRecordMap.isText("tape.csv[format=CSV,time=none]"));
        assertTrue(TapeRecordMap.isText("tape.txt[format=Text]"));
        assertFalse(TapeRecordMap.isText("tape.qds[format=blob:Quote:IBM]"));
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
