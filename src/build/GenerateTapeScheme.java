// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

import com.devexperts.qd.DataField;
import com.devexperts.qd.DataIntField;
import com.devexperts.qd.DataRecord;
import com.devexperts.qd.DataScheme;
import com.devexperts.qd.QDFactory;
import com.devexperts.qd.SerialFieldType;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.Set;
import java.util.TreeSet;

/**
 * Generates the scheme tables of the tape writer (src/main/cpp/tape/scheme.hpp) from the default dxFeed scheme of the
 * QD on the classpath: the records, their fields with the QD serial types and the version of QD that a tape names in
 * its header. A new QD regenerates them; no table is written by hand.
 *
 * <p>A record is left out when one of its fields has a serial type that the writer does not support (SERIAL_OBJECT:
 * serialized Java objects); the report lists those records. The build fails when a record of the OPRA feed would be
 * left out, or when the scheme has a serial type that the generator does not know.
 *
 * <p>Usage: {@code java -cp <QD jars> GenerateTapeScheme.java <tape_scheme.cpp> <report.txt>}.
 */
public final class GenerateTapeScheme {

    // The base names of the records of the OPRA feed, which the writer must support.
    private static final Set<String> OPRA_RECORDS = Set.of("Quote", "Trade", "TimeAndSale", "Summary", "Profile",
            "OptionSale", "Greeks", "TheoPrice", "Underlying", "Series");

    // The serial types that the writer supports. A named type has the identifier of the type whose bytes it has (e.g.
    // EXCHANGE is UTF_CHAR, BID_TIME is TIME_SECONDS), so the identifiers are compared, not the names.
    // hasSameRepresentationAs() compares only the representation flags (EXCHANGE has the one of VOID).
    private static final List<SerialFieldType> SUPPORTED = List.of(SerialFieldType.UTF_CHAR,
            SerialFieldType.COMPACT_INT, SerialFieldType.UTF_CHAR_ARRAY, SerialFieldType.TIME_SECONDS,
            SerialFieldType.SEQUENCE, SerialFieldType.DATE, SerialFieldType.DECIMAL, SerialFieldType.SHORT_STRING,
            SerialFieldType.WIDE_DECIMAL, SerialFieldType.LONG, SerialFieldType.TIME_MILLIS);

    // The prefix of the names of the event fields (com.devexperts.qd.kit.BuiltinFields.EVENT_FIELDS_PREFIX).
    private static final String EVENT_FIELDS_PREFIX = "Event";

    // The longest version of QD that the header of a tape can name (binary_encoder.cpp).
    private static final int MAX_VERSION_LENGTH = 64;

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
        final List<String> unsupported = new ArrayList<>();
        final Set<String> unknownTypes = new TreeSet<>();
        final List<String> nameErrors = new ArrayList<>();
        int recordCount = 0;
        int fieldCount = 0;

        for (int r = 0; r < scheme.getRecordCount(); r++) {
            final DataRecord record = scheme.getRecord(r);
            final List<String> recordFields = new ArrayList<>();
            final List<String> recordFieldNames = new ArrayList<>();
            String reason = null;

            for (int i = 0; i < record.getIntFieldCount() + record.getObjFieldCount(); i++) {
                final boolean object = i >= record.getIntFieldCount();
                final int qdIndex = object ? i - record.getIntFieldCount() : i;
                final DataField field = object ? record.getObjField(qdIndex) : record.getIntField(qdIndex);
                final SerialFieldType type = field.getSerialType();

                if (type.hasSameRepresentationAs(SerialFieldType.SERIAL_OBJECT)) {
                    reason = field.getPropertyName() + " is " + type;
                    continue;
                }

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

                recordFields.add("    {" + literal(field.getPropertyName()) + ", " + type.getId() + ", " + qdIndex
                        + ", " + object + "},\n");
                recordFieldNames.add(field.getPropertyName());
            }

            if (reason != null) {
                unsupported.add(record.getName() + ": " + reason);
                continue;
            }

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

            final int eventFields = countEventFields(recordFieldNames);
            fields.append("const Field FIELDS_").append(recordCount).append("[] = {\n");
            recordFields.forEach(fields::append);
            fields.append("};\n\n");
            records.append("    {").append(literal(record.getName())).append(", ").append(record.getId()).append(", ")
                    .append(record.hasTime()).append(", FIELDS_").append(recordCount).append(", ")
                    .append(recordFields.size()).append(", ").append(eventFields).append("},\n");
            recordCount++;
            fieldCount += recordFields.size();
        }

        final List<String> errors = new ArrayList<>(nameErrors);
        unknownTypes.forEach(type -> errors.add("the serial type " + type + " is unknown to the writer"));

        // The writer composes the header of a tape in a fixed buffer (binary_encoder.cpp).
        if (!isPrintableAscii(version) || version.length() > MAX_VERSION_LENGTH) {
            errors.add("the version of QD " + literal(version) + " is not printable ASCII of at most "
                    + MAX_VERSION_LENGTH + " chars");
        }
        unsupported.stream().filter(line -> OPRA_RECORDS.contains(line.split("[:#&.]")[0]))
                .forEach(line -> errors.add("the OPRA record " + line + " is not supported"));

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
                + "const std::int32_t RECORD_COUNT = " + recordCount + ";\n\n"
                + "} // namespace dxfg::tape::scheme\n";
        final String report = "The tape writer supports " + recordCount + " of the " + scheme.getRecordCount()
                + " records of the default dxFeed scheme of " + version + " (" + scheme.getClass().getName() + ", "
                + fieldCount + " fields).\nUnsupported records: " + unsupported.size() + "\n"
                + unsupported.stream().map(line -> "  " + line + "\n").reduce("", String::concat);

        write(Path.of(args[0]), source);
        write(Path.of(args[1]), report);
        System.out.print(report);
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
