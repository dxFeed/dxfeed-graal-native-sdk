// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

import com.devexperts.qd.DataField;
import com.devexperts.qd.DataIntField;
import com.devexperts.qd.DataRecord;
import com.devexperts.qd.DataScheme;
import com.devexperts.qd.QDContract;
import com.devexperts.qd.QDFactory;
import com.devexperts.qd.SerialFieldType;
import com.devexperts.services.Services;
import com.dxfeed.api.impl.ConfigurableDataScheme;
import com.dxfeed.api.impl.DXFeedScheme;
import com.dxfeed.api.impl.EventDelegate;
import com.dxfeed.api.impl.EventDelegateFactory;
import com.dxfeed.api.impl.SchemeProperties;

import java.io.IOException;
import java.lang.reflect.Method;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.Properties;
import java.util.Set;
import java.util.TreeSet;

/**
 * Generates the scheme tables of the tape writer (src/main/cpp/tape/scheme.hpp) from the default dxFeed scheme of the
 * QD on the classpath: the records, their fields with the QD serial types and the version of QD that a tape names in
 * its header. A new QD regenerates them; no table is written by hand.
 *
 * <p>Besides the default scheme, it generates its variants by the {@code dxscheme.} properties of QD that the writer
 * takes (RECORDS_BAT_MILLIS for {@code dxscheme.bat=millis}), built as an endpoint with that property builds its scheme.
 * A variant must have the same records and fields in the same order, only other serial types; the build fails
 * otherwise, and when the property changes nothing.
 *
 * <p>The build fails when the scheme has a serial type that the generator does not know: the writer supports every
 * record of the scheme. A SERIAL_OBJECT field (a serialized Java object, of Message and Configuration) takes the bytes
 * of the object from the caller.
 *
 * <p>Each record is marked conflatable when the dxFeed events of the record are published to the ticker contract and it
 * has no time: a network part under pressure keeps only the latest value of each symbol of such a record, and drops
 * the records of any other one.
 *
 * <p>Usage: {@code java -cp <QD jars> GenerateTapeScheme.java <tape_scheme.cpp> <report.txt>}.
 */
public final class GenerateTapeScheme {

    // The serial types that the writer supports. A named type has the identifier of the type whose bytes it has (e.g.
    // EXCHANGE is UTF_CHAR, BID_TIME is TIME_SECONDS), so the identifiers are compared, not the names.
    // hasSameRepresentationAs() compares only the representation flags (EXCHANGE has the one of VOID).
    private static final List<SerialFieldType> SUPPORTED = List.of(SerialFieldType.UTF_CHAR,
            SerialFieldType.COMPACT_INT, SerialFieldType.UTF_CHAR_ARRAY, SerialFieldType.TIME_SECONDS,
            SerialFieldType.SEQUENCE, SerialFieldType.DATE, SerialFieldType.DECIMAL, SerialFieldType.SHORT_STRING,
            SerialFieldType.WIDE_DECIMAL, SerialFieldType.LONG, SerialFieldType.TIME_MILLIS,
            SerialFieldType.SERIAL_OBJECT);

    // The variants of the scheme by dxscheme. properties: the suffix of the table (RECORDS_<suffix>), the property and
    // its value. dxscheme.bat=millis: the Bid and Ask times (BidTime, AskTime of Quote, its regional records and
    // MarketMaker) in milliseconds, TIME_MILLIS instead of TIME_SECONDS.
    private static final String[][] VARIANTS = {{"BAT_MILLIS", "dxscheme.bat", "millis"}};

    // The prefix of the names of the event fields (com.devexperts.qd.kit.BuiltinFields.EVENT_FIELDS_PREFIX).
    private static final String EVENT_FIELDS_PREFIX = "Event";

    // The longest version of QD that the header of a tape can name (binary_encoder.cpp).
    private static final int MAX_VERSION_LENGTH = 64;

    // The factories of the dxFeed events, as DXFeedScheme and DXEndpointImpl find them.
    private static final Iterable<? extends EventDelegateFactory> EVENT_DELEGATE_FACTORIES =
            Services.createServices(EventDelegateFactory.class, null);

    private GenerateTapeScheme() {
    }

    public static void main(final String[] args) throws IOException {
        if (args.length != 2) {
            System.err.println("Usage: java GenerateTapeScheme.java <tape_scheme.cpp> <report.txt>");
            System.exit(2);
        }

        final DataScheme scheme = QDFactory.getDefaultScheme();
        final String version = QDFactory.getVersion();
        final StringBuilder fields = new StringBuilder();
        final StringBuilder records = new StringBuilder();
        final Set<String> unknownTypes = new TreeSet<>();
        final List<String> nameErrors = new ArrayList<>();
        final List<RecordRows> tables = new ArrayList<>();
        int fieldCount = 0;

        for (int r = 0; r < scheme.getRecordCount(); r++) {
            final DataRecord record = scheme.getRecord(r);
            final RecordRows rows = rows(record, unknownTypes, nameErrors);

            // The writer applies none of the conversions of BinaryRecordDesc: QD converts only a Profile.Shares
            // of the DECIMAL type (to the shares of the old format), and the scheme has WIDE_DECIMAL there.
            if (record.getName().equals("Profile")) {
                for (int i = 0; i < record.getIntFieldCount(); i++) {
                    final DataIntField field = record.getIntField(i);

                    if (field.getPropertyName().equals("Shares")
                            && field.getSerialType().getId() == SerialFieldType.DECIMAL.getId()) {
                        nameErrors.add("Profile.Shares is DECIMAL: QD writes it converted, the writer does not");
                    }
                }
            }

            // The names go into the tape as they are: the writer writes them byte by byte.
            if (!isPrintableAscii(record.getName())) {
                nameErrors.add("the name of the record " + literal(record.getName()) + " is not printable ASCII");
            }

            final int number = tables.size();
            fields.append("const Field FIELDS_").append(number).append("[] = {\n");
            rows.rows.forEach(fields::append);
            fields.append("};\n\n");
            records.append(recordLine(record, "FIELDS_" + number, rows));
            tables.add(rows);
            fieldCount += rows.rows.size();
        }

        final int recordCount = tables.size();
        final List<String> errors = new ArrayList<>(nameErrors);
        unknownTypes.forEach(type -> errors.add("the serial type " + type + " is unknown to the writer"));

        // The variants of the scheme that the writer writes, by the dxscheme. properties of QD: the same records and
        // fields in the same order (the scheme functions and the numbers of the fields do not depend on the variant),
        // only the serial types (and so the QD indices) of some fields differ. A record whose fields are those of the
        // default scheme shares its table.
        final StringBuilder variants = new StringBuilder();
        final StringBuilder variantReport = new StringBuilder();

        for (final String[] variant : VARIANTS) {
            final DataScheme variantScheme = schemeWith(variant[1], variant[2]);
            final StringBuilder variantRecords = new StringBuilder();
            final Set<String> changed = new TreeSet<>();
            int index = 0;

            final Set<String> variantUnknownTypes = new TreeSet<>();

            for (int r = 0; r < variantScheme.getRecordCount(); r++) {
                final DataRecord record = variantScheme.getRecord(r);
                final RecordRows rows = rows(record, variantUnknownTypes, errors);

                if (index >= recordCount || !rows.sameRecordAs(tables.get(index))) {
                    errors.add("the scheme with " + variant[1] + "=" + variant[2] + " differs from the default one"
                            + " in more than the serial types of the fields: the record " + record.getName());
                    break;
                }

                if (rows.rows.equals(tables.get(index).rows)) {
                    variantRecords.append(recordLine(record, "FIELDS_" + index, rows));
                } else {
                    final String table = "FIELDS_" + index + "_" + variant[0];
                    fields.append("const Field ").append(table).append("[] = {\n");
                    rows.rows.forEach(fields::append);
                    fields.append("};\n\n");
                    variantRecords.append(recordLine(record, table, rows));
                    rows.changedNames(tables.get(index)).forEach(name -> changed.add(name));
                }

                index++;
            }

            if (index != recordCount) {
                errors.add("the scheme with " + variant[1] + "=" + variant[2] + " has " + index
                        + " records that the writer supports, the default one " + recordCount);
            }

            variantUnknownTypes.forEach(type -> errors.add("the serial type " + type + " is unknown to the writer"));

            if (changed.isEmpty()) {
                errors.add("the scheme with " + variant[1] + "=" + variant[2] + " is the default one: QD ignores it");
            }

            variants.append("const Record RECORDS_").append(variant[0]).append("[] = {\n").append(variantRecords)
                    .append("};\n\n");
            variantReport.append("With ").append(variant[1]).append("=").append(variant[2])
                    .append(" (RECORDS_").append(variant[0]).append(") the serial types differ in the fields ")
                    .append(String.join(", ", changed)).append(".\n");
        }

        // The writer composes the header of a tape in a fixed buffer (binary_encoder.cpp).
        if (!isPrintableAscii(version) || version.length() > MAX_VERSION_LENGTH) {
            errors.add("the version of QD " + literal(version) + " is not printable ASCII of at most "
                    + MAX_VERSION_LENGTH + " chars");
        }

        if (!errors.isEmpty()) {
            errors.forEach(error -> System.err.println("ERROR: " + error));
            System.exit(1);
        }

        final String source = "// Generated by src/build/GenerateTapeScheme.java from the default dxFeed scheme of "
                + version + ". Do not edit.\n\n"
                + "#include \"scheme.hpp\"\n\n"
                + "namespace dxfg::tape::scheme {\n\n"
                + "namespace {\n\n"
                + fields
                + "} // namespace\n\n"
                + "const char QD_VERSION[] = " + literal(version) + ";\n\n"
                + "const Record RECORDS[] = {\n" + records + "};\n\n"
                + variants
                + "const std::int32_t RECORD_COUNT = " + recordCount + ";\n\n"
                + "} // namespace dxfg::tape::scheme\n";
        final List<String> conflatable = new ArrayList<>();
        tables.stream().filter(table -> table.conflatable).forEach(table -> conflatable.add(table.name));
        final String report = "The tape writer supports " + recordCount + " of the " + scheme.getRecordCount()
                + " records of the default dxFeed scheme of " + version + " (" + scheme.getClass().getName() + ", "
                + fieldCount + " fields).\n" + variantReport + "A network part under pressure conflates "
                + conflatable.size() + " of them: " + String.join(", ", conflatable) + ".\n";

        write(Path.of(args[0]), source);
        write(Path.of(args[1]), report);
        System.out.print(report);
    }

    // The rows of the field table of a supported record, or why it is not supported.
    private static final class RecordRows {
        final String name;
        final int id;
        final boolean hasTime;
        final boolean conflatable;
        final List<String> rows = new ArrayList<>();
        final List<String> names = new ArrayList<>();
        final List<Boolean> objects = new ArrayList<>();
        final List<Integer> types = new ArrayList<>();

        RecordRows(final DataRecord record) {
            name = record.getName();
            id = record.getId();
            hasTime = record.hasTime();
            conflatable = isConflatable(record);
        }

        // The same record with the same fields (names and kinds) in the same order; the serial types may differ.
        boolean sameRecordAs(final RecordRows other) {
            return name.equals(other.name) && id == other.id && hasTime == other.hasTime
                    && conflatable == other.conflatable && names.equals(other.names) && objects.equals(other.objects);
        }

        // The names of the fields whose serial types differ from those of the same record in another variant.
        List<String> changedNames(final RecordRows other) {
            final List<String> changed = new ArrayList<>();

            for (int i = 0; i < rows.size(); i++) {
                if (!types.get(i).equals(other.types.get(i))) {
                    changed.add(name + "." + names.get(i));
                }
            }

            return changed;
        }
    }

    private static RecordRows rows(final DataRecord record, final Set<String> unknownTypes,
            final List<String> nameErrors) {
        final RecordRows result = new RecordRows(record);

        for (int i = 0; i < record.getIntFieldCount() + record.getObjFieldCount(); i++) {
            final boolean object = i >= record.getIntFieldCount();
            final int qdIndex = object ? i - record.getIntFieldCount() : i;
            final DataField field = object ? record.getObjField(qdIndex) : record.getIntField(qdIndex);
            final SerialFieldType type = field.getSerialType();

            if (type.getId() == SerialFieldType.VOID.getId()) {
                continue; // the second half of a 64-bit field: no bytes of its own
            }

            if (SUPPORTED.stream().noneMatch(supported -> supported.getId() == type.getId())) {
                unknownTypes.add(type + " (" + record.getName() + "." + field.getPropertyName() + ")");
                continue;
            }

            if (!isPrintableAscii(field.getPropertyName())) {
                nameErrors.add("the name of the field " + record.getName() + "." + field.getPropertyName()
                        + " is not printable ASCII");
            }

            result.rows.add("    {" + literal(field.getPropertyName()) + ", " + type.getId() + ", " + qdIndex + ", "
                    + object + "},\n");
            result.names.add(field.getPropertyName());
            result.objects.add(object);
            result.types.add(type.getId());
        }

        return result;
    }

    private static String recordLine(final DataRecord record, final String table, final RecordRows rows) {
        return "    {" + literal(record.getName()) + ", " + record.getId() + ", " + record.hasTime() + ", " + table + ", "
                + rows.rows.size() + ", " + countEventFields(rows.names) + ", " + rows.conflatable + "},\n";
    }

    // Whether a network part may conflate the record under pressure: a dxFeed event of the record is published to the
    // ticker contract, where QD keeps the last value of each symbol, and the record has no time, so its symbol alone is
    // the key. A record that only streams (with no time, as Message) or keeps a history is dropped instead: conflating
    // it would lose events that its consumers expect one by one.
    private static boolean isConflatable(final DataRecord record) {
        if (record.hasTime()) {
            return false;
        }

        for (final EventDelegateFactory factory : EVENT_DELEGATE_FACTORIES) {
            for (final EventDelegate<?> delegate : factory.createDelegates(record)) {
                if (delegate.isPub() && delegate.getContract() == QDContract.TICKER) {
                    return true;
                }
            }
        }

        return false;
    }

    // The scheme of an endpoint with a dxscheme. property, built as DXEndpointImpl.Builder.build() builds it, without
    // an endpoint (an endpoint starts the monitoring of QD, which a build does not need). DXFeedScheme.withProperties
    // is package-private: a QD that renames it fails the build here.
    private static DataScheme schemeWith(final String property, final String value) {
        final Properties properties = new Properties();
        properties.setProperty(property, value);
        final DataScheme scheme = QDFactory.getDefaultScheme();

        if (scheme == DXFeedScheme.getInstance()) {
            try {
                final Method method = DXFeedScheme.class.getDeclaredMethod("withProperties", SchemeProperties.class);
                method.setAccessible(true);
                return (DataScheme) method.invoke(null, new SchemeProperties(properties));
            } catch (final ReflectiveOperationException e) {
                throw new IllegalStateException("No DXFeedScheme.withProperties(SchemeProperties) in this QD", e);
            }
        }

        if (scheme instanceof ConfigurableDataScheme) {
            return ((ConfigurableDataScheme) scheme).withProperties(properties);
        }

        throw new IllegalStateException("The default scheme " + scheme.getClass().getName() + " takes no " + property);
    }

    // BinaryRecordDesc.countEventFields: the number of the leading fields named "Event..." (BuiltinFields), the fields
    // that a record with the REMOVE_EVENT flag keeps.
    private static int countEventFields(final List<String> names) {
        int count = 0;

        while (count < names.size() && names.get(count).startsWith(EVENT_FIELDS_PREFIX)) {
            count++;
        }

        return count;
    }

    private static boolean isPrintableAscii(final String text) {
        return text.chars().allMatch(c -> c >= 0x20 && c < 0x7F);
    }

    // A C string literal; the names of the scheme are ASCII, anything else is escaped.
    private static String literal(final String text) {
        final StringBuilder result = new StringBuilder("\"");

        for (final byte b : text.getBytes(StandardCharsets.UTF_8)) {
            final int c = b & 0xFF;

            if (c == '"' || c == '\\') {
                result.append('\\').append((char) c);
            } else if (c >= 0x20 && c < 0x7F) {
                result.append((char) c);
            } else {
                result.append(String.format("\\%03o", c));
            }
        }

        return result.append('"').toString();
    }

    // Writes the file only when its text changes, so that an unchanged scheme does not rebuild the writer.
    private static void write(final Path file, final String text) throws IOException {
        Files.createDirectories(file.toAbsolutePath().getParent());

        if (Files.exists(file) && Files.readString(file, StandardCharsets.UTF_8).equals(text)) {
            return;
        }

        Files.writeString(file, text, StandardCharsets.UTF_8);
    }
}
