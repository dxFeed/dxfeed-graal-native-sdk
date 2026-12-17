// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

import com.devexperts.io.Marshalled;
import com.devexperts.io.Marshaller;
import com.devexperts.qd.DataField;
import com.devexperts.qd.DataIntField;
import com.devexperts.qd.DataObjField;
import com.devexperts.qd.DataRecord;
import com.devexperts.qd.DataScheme;
import com.devexperts.qd.QDFactory;
import com.devexperts.qd.SerialFieldType;
import com.devexperts.qd.SymbolCodec;
import com.devexperts.qd.ng.RecordBuffer;
import com.devexperts.qd.ng.RecordCursor;
import com.devexperts.qd.ng.RecordMode;
import com.devexperts.qd.qtp.MessageType;
import com.devexperts.qd.qtp.file.FileWriterImpl;
import com.devexperts.qd.util.Decimal;
import com.devexperts.qd.util.ShortString;
import com.devexperts.util.WideDecimal;
import com.dxfeed.api.impl.ConfigurableDataScheme;
import com.dxfeed.api.impl.DXFeedScheme;
import com.dxfeed.api.impl.SchemeProperties;
import com.dxfeed.scheme.impl.DXSchemeFactory;

import java.io.BufferedWriter;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Properties;
import java.util.SplittableRandom;
import java.util.TimeZone;
import java.util.stream.Stream;

/**
 * Writes the golden tapes of the tape writer with QD's own tape writer ({@code FileWriterImpl}, the writer of the
 * {@code tape:} connector) from the spec that the C++ test (src/main/c/tests/TapeWriterGoldenTest) writes through the
 * C API of the SDK; the test compares the bytes. The spec format is described at the top of the spec file.
 *
 * <p>Each batch of the spec is one {@code visitData} of QD, as the {@code tape:} connector calls it. The generators of
 * the spec ({@code records}, {@code quotes}, {@code options}) are mirrored bit for bit by the C++ test
 * (GoldenSpec.cpp and the options generator of TapeBench): a change here needs the same change there.
 *
 * <p>Usage: {@code java -cp <QD jars> GenerateTapeGolden.java <spec.txt> <output directory>}. The output directory
 * gets a directory {@code <name>} for each tape of the spec with the files that QD writes for it ({@code <name>.qds}
 * or the file of the tape), the scheme {@code <name>.scheme.txt} of each tape with a scheme of its own, and a copy of
 * the spec ({@code spec.txt}), by which the test sees that the golden tapes are older than the spec.
 *
 * <p>A text or csv tape ({@code format=text}, {@code format=csv}) has its times in the default time zone of the JVM ({@code TimeFormat.DEFAULT}
 * of QD): the build runs the generator with {@code -Duser.timezone=GMT-03:30}, a fixed zone with minutes, and the test
 * writes with {@code TZ=XXX3:30}, the same zone for the C runtime.
 */
public final class GenerateTapeGolden {

    // The time zone of the text tapes: GMT-03:30 (TZ=XXX3:30 of the test), without daylight saving time.
    static final int ZONE_OFFSET_MILLIS = -(3 * 3600 + 30 * 60) * 1000;

    // 2026-11-30 00:00:00 UTC in seconds and in milliseconds.
    static final int BASE_SECONDS = 1796040000;
    static final long BASE_MILLIS = BASE_SECONDS * 1000L;

    // The identifiers of the serial types (SerialFieldType.getId()) that the writer supports.
    static final int UTF_CHAR = 2;
    static final int COMPACT_INT = 8;
    static final int UTF_CHAR_ARRAY = 10;
    static final int DECIMAL = 24;
    static final int SHORT_STRING = 40;
    static final int TIME_SECONDS = 56;
    static final int SEQUENCE = 72;
    static final int DATE = 88;
    static final int LONG = 104;
    static final int WIDE_DECIMAL = 120;
    static final int TIME_MILLIS = 152;

    // The options of a tape that are properties of the scheme in QD (of the endpoint): dxscheme.bat alone is an option
    // of the writer too (Bid and Ask times in seconds or milliseconds), the others give the tape a scheme of its own.
    static final String SCHEME_PROPERTY_PREFIX = "dxscheme.";
    static final String BAT_PROPERTY = "dxscheme.bat";
    // The option of a tape for a scheme of XML (scheme=<file>, the file next to the spec): the XML scheme loader of QD.
    static final String SCHEME_OPTION = "scheme=";
    // The token after a tape of the spec that names its file.
    static final String FILE_TOKEN = "file=";

    // The scheme of the tape being written: the default one, or the one of its dxscheme.bat option.
    private DataScheme scheme = QDFactory.getDefaultScheme();
    private final SymbolCodec codec = scheme.getCodec();
    private final RecordBuffer buffer = new RecordBuffer(RecordMode.FLAGGED_DATA.withEventTimeSequence());
    private FileWriterImpl writer;

    private GenerateTapeGolden() {
    }

    // Deletes the directory and its files, if it exists (a directory of a tape has no subdirectories).
    private static void deleteDirectory(final Path directory) throws IOException {
        if (!Files.isDirectory(directory)) {
            return;
        }

        try (Stream<Path> files = Files.list(directory)) {
            for (final Path file : (Iterable<Path>) files::iterator) {
                Files.delete(file);
            }
        }

        Files.delete(directory);
    }

    public static void main(final String[] args) throws IOException {
        if (args.length != 2) {
            System.err.println("Usage: java GenerateTapeGolden.java <spec.txt> <output directory>");
            System.exit(2);
        }

        final TimeZone zone = TimeZone.getDefault();

        if (zone.getRawOffset() != ZONE_OFFSET_MILLIS || zone.useDaylightTime()) {
            System.err.println("The default time zone is " + zone.getID() + ": run with -Duser.timezone=GMT-03:30");
            System.exit(2);
        }

        final Path spec = Path.of(args[0]);
        final Path output = Path.of(args[1]);
        final List<String> lines = Files.readAllLines(spec, StandardCharsets.UTF_8);
        final GenerateTapeGolden generator = new GenerateTapeGolden();
        int tapes = 0;

        Files.createDirectories(output);

        for (int start = 0; start < lines.size(); start++) {
            final String[] tokens = tokens(lines.get(start));

            if (tokens.length == 0) {
                continue;
            }

            if (!tokens[0].equals("tape")) {
                throw new IllegalArgumentException(spec + ":" + (start + 1) + ": a tape line must come first");
            }

            int end = start + 1;

            while (end < lines.size() && (tokens(lines.get(end)).length == 0
                    || !tokens(lines.get(end))[0].equals("tape"))) {
                end++;
            }

            for (int i = 1; i < tokens.length; i++) {
                final int colon = tokens[i].indexOf(':');

                if (colon <= 0) {
                    throw new IllegalArgumentException(spec + ":" + (start + 1) + ": not <name>:<options>: "
                            + tokens[i]);
                }

                final String name = tokens[i].substring(0, colon);
                final String tapeOptions = tokens[i].substring(colon + 1);
                // The file of the tape: <name>.qds, or the file= token after it.
                String fileName = name + ".qds";

                if (i + 1 < tokens.length && tokens[i + 1].startsWith(FILE_TOKEN)) {
                    fileName = tokens[++i].substring(FILE_TOKEN.length());

                    if (fileName.isEmpty() || fileName.contains("/") || fileName.contains("\\")
                            || fileName.contains(":")) {
                        throw new IllegalArgumentException(spec + ":" + (start + 1) + ": not a file name: "
                                + tokens[i]);
                    }
                }

                final List<String> rest = new ArrayList<>();
                final Properties schemeProperties = new Properties();
                Path xmlScheme = null;

                // The dxscheme. options are properties of the scheme in QD (of the endpoint), not of the tape address.
                for (final String option : tapeOptions.split(",")) {
                    if (option.startsWith(SCHEME_PROPERTY_PREFIX) && option.indexOf('=') > 0) {
                        final int eq = option.indexOf('=');
                        schemeProperties.setProperty(option.substring(0, eq), option.substring(eq + 1));
                    } else if (option.startsWith(SCHEME_OPTION)) {
                        xmlScheme = spec.toAbsolutePath().resolveSibling(option.substring(SCHEME_OPTION.length()));
                    } else if (!option.isEmpty()) {
                        rest.add(option);
                    }
                }

                if (xmlScheme != null && !schemeProperties.isEmpty()) {
                    throw new IllegalArgumentException(spec + ":" + (start + 1) + ": a scheme of XML takes no "
                            + "dxscheme. option: " + tokens[i]);
                }

                // A scheme of its own: the test writes the tape with a writer of that scheme (scheme.txt).
                final boolean ownScheme = xmlScheme != null || schemeProperties.stringPropertyNames().stream()
                        .anyMatch(property -> !property.equals(BAT_PROPERTY));
                final DataScheme scheme = xmlScheme != null ? xmlScheme(xmlScheme)
                        : schemeProperties.isEmpty() ? QDFactory.getDefaultScheme() : schemeWith(schemeProperties);
                final String options = String.join(",", rest);
                // The directory of the tape holds exactly the files that QD writes for it.
                final Path directory = output.resolve(name);
                final Path schemeFile = output.resolve(name + ".scheme.txt");

                deleteDirectory(directory);
                Files.createDirectories(directory);
                Files.deleteIfExists(schemeFile);

                if (ownScheme) {
                    writeScheme(schemeFile, scheme);
                }

                final String file = directory.resolve(fileName).toString();
                // The tape: connector (TapeConnector) saves the data as RAW_DATA by default, which the header names.
                final String saveAs = options.contains("saveAs=") ? "" : "saveAs=raw_data";
                final String all = options.isEmpty() || saveAs.isEmpty() ? options + saveAs : options + "," + saveAs;

                generator.writeTape(file + "[" + all + "]", scheme, lines, start + 1, end, spec);
                tapes++;
            }

            start = end - 1;
        }

        final int doubles = writeDecimalParity(output.resolve("decimal-parity.txt"));
        final long swept = writeDecimalSweeps(output.resolve("decimal-sweeps.txt"));

        Files.copy(spec, output.resolve("spec.txt"), java.nio.file.StandardCopyOption.REPLACE_EXISTING);
        System.out.println("Wrote " + tapes + " golden tapes, " + doubles + " decimal conversions and the hashes of "
                + swept + " more of " + QDFactory.getVersion() + " to " + output);
    }

    /**
     * Writes the table of the double conversion of QD that dxfg_v4_tape_writer_set_double() mirrors (DecimalParityTest
     * of TapeWriterGoldenTest compares it): a line per double with its raw bits, {@code WideDecimal.composeWide(double)}
     * and {@code Decimal.compose(double)}, in hex. The doubles are the edge values of both conversions (the
     * thresholds of their tables, the powers of 10 and 2 and their neighbours, the rounding boundaries, the 128ths of
     * Decimal) and their negations, then seeded random doubles: random bits, random decimals of 0 to 8 digits after the
     * point, random magnitudes, near-128ths and prices: every cent to $100.00, random cents to $100000.00, random
     * sub-cent prices and random walks summed in doubles (so not short decimals).
     */
    static int writeDecimalParity(final Path file) throws IOException {
        final List<Double> values = new ArrayList<>();

        for (final double value : new double[] {0.0, Double.NaN, Double.POSITIVE_INFINITY, Double.MIN_VALUE,
                2 * Double.MIN_VALUE, Double.MIN_NORMAL, Math.nextDown(Double.MIN_NORMAL), Double.MAX_VALUE,
                Math.nextDown(Double.MAX_VALUE), 150.55, 0.0001, 1e-12, 1e18, 9.223372036854776E18, 1.0 / 3, 2.0 / 3,
                0.1, 0.2, 0.3, 0.5, 1.5, 2.5, 99.99, 123456.789, 1e-9, 1e-8, 1e-7, 0.07, 1234.5678, 13421772700000000.0,
                Long.MAX_VALUE, Long.MIN_VALUE, Integer.MAX_VALUE, Integer.MIN_VALUE, 0x1p51, 0x1p53, 0x1p55,
                0x1p55 - 1, 0x1p55 + 2, 10 * (0x1p55 - 1), 100 * (0x1p55 - 1), 1000 * (0x1p55 - 1)}) {
            addWithNeighbours(values, value);
        }

        for (int exponent = -330; exponent <= 310; exponent++) {
            addWithNeighbours(values, Double.parseDouble("1E" + exponent));
            addWithNeighbours(values, Double.parseDouble("5E" + exponent));
        }

        // Each binary exponent: the rank of WideDecimal is estimated from it before the comparisons with MAX_DOUBLES.
        for (int exponent = -1080; exponent <= 1030; exponent++) {
            addWithNeighbours(values, Math.scalb(1.0, exponent));
            addWithNeighbours(values, Math.scalb(1.5, exponent));
        }

        // 1 to 17 significant digits at 0 to 20 digits after the point: the trailing zeros of the significand of
        // WideDecimal, stripped in chunks of 8, 4 and 2 and then one by one, at every rank of prices.
        for (int digits = 1; digits <= 17; digits++) {
            for (int scale = 0; scale <= 20; scale++) {
                addWithNeighbours(values, Double.parseDouble("12345678901234567".substring(0, digits) + "E-" + scale));
            }
        }

        for (int exponent = 0; exponent <= 64; exponent++) {
            addWithNeighbours(values, Math.scalb(1.0, exponent));
            addWithNeighbours(values, Math.scalb(1.0, exponent) - 0.5);
        }

        // The rounding boundaries: n.5 at each of 0 to 17 digits after the point.
        for (int digits = 0; digits <= 17; digits++) {
            for (final long n : new long[] {0, 1, 2, 7, 9, 12, 99, 123, 999, 1234567, 99999999, 134217727,
                    16777215, 123456789012L}) {
                addWithNeighbours(values, Double.parseDouble(n + "5E-" + (digits + 1)));
            }
        }

        // The thresholds of the tables of WideDecimal (MAX_DOUBLES) and Decimal (MAX_VALUES, MAX_M128_VALUE).
        for (final double value : (double[]) staticField(WideDecimal.class, "MAX_DOUBLES")) {
            addWithNeighbours(values, value);
        }

        for (final double value : (double[]) staticField(Decimal.class, "MAX_VALUES")) {
            addWithNeighbours(values, value);
        }

        addWithNeighbours(values, (Double) staticField(Decimal.class, "MAX_M128_VALUE"));

        // The 128ths of Decimal, the points half way between them and the values next to them.
        for (final int k : new int[] {1, 3, 64, 127, 129, 255, 1000, 12345, 16777214, 16777215, 16777216, 16777217}) {
            addWithNeighbours(values, k / 128.0);
            addWithNeighbours(values, (k + 0.5) / 128.0);
            addWithNeighbours(values, k / 128.0 + 4e-8);
            addWithNeighbours(values, k / 128.0 - 6e-8);
        }

        final int edgeCount = values.size();

        for (int i = 0; i < edgeCount; i++) {
            values.add(-values.get(i));
        }

        final SplittableRandom random = new SplittableRandom(657);

        for (int i = 0; i < 100_000; i++) {
            values.add(Double.longBitsToDouble(random.nextLong()));
        }

        for (int i = 0; i < 100_000; i++) {
            final long mantissa = random.nextLong(1, (long) Math.pow(10, random.nextInt(1, 19)));
            final double value = Double.parseDouble(mantissa + "E-" + random.nextInt(0, 9));

            values.add(random.nextBoolean() ? value : -value);
        }

        for (int i = 0; i < 70_000; i++) {
            final double value = random.nextDouble() * Math.pow(10, random.nextInt(-30, 31));

            values.add(random.nextBoolean() ? value : -value);
        }

        for (int i = 0; i < 50_000; i++) {
            final double value = random.nextInt(1 << 25) / 128.0 + (random.nextDouble() - 0.5) * 2e-7;

            values.add(random.nextBoolean() ? value : -value);
        }

        // Prices as a feed has them: every cent to $100.00, random cents to $100000.00, random sub-cent prices of 3 to
        // 8 digits after the point, and random walks of a cent per step summed in doubles (100.03000000000001 and the
        // like). The library takes them in the check of dxfg_v4_tape_writer_set_double() too; decimal-sweeps.txt has
        // every cent to $100000.00.
        for (int cents = 1; cents <= 10_000; cents++) {
            values.add(cents / 100.0);
        }

        for (int i = 0; i < 50_000; i++) {
            final double value = random.nextInt(1, 10_000_001) / 100.0;

            values.add(random.nextInt(8) == 0 ? -value : value);
        }

        for (int i = 0; i < 50_000; i++) {
            final int scale = random.nextInt(3, 9);
            final double value = random.nextLong(1, (long) Math.pow(10, scale + 4)) / Math.pow(10, scale);

            values.add(random.nextInt(8) == 0 ? -value : value);
        }

        for (int walk = 0; walk < 20; walk++) {
            double price = random.nextInt(100, 100_000) / 100.0;

            for (int i = 0; i < 1_000; i++) {
                price += (random.nextInt(3) - 1) * 0.01;
                values.add(price);
            }
        }

        try (BufferedWriter out = Files.newBufferedWriter(file, StandardCharsets.UTF_8)) {
            out.write("# The double conversion of " + QDFactory.getVersion()
                    + ": the bits of the double, WideDecimal.composeWide(double), Decimal.compose(double)\n");

            for (final double value : values) {
                out.write(hex(Double.doubleToRawLongBits(value), 16) + " " + hex(WideDecimal.composeWide(value), 16)
                        + " " + hex(Decimal.compose(value) & 0xFFFFFFFFL, 8) + "\n");
            }
        }

        return values.size();
    }

    // The sweeps of decimal-sweeps.txt: the doubles n / divisor for n from 1 to the last, as {divisor, last}. Every cent
    // to $100000.00 and every step of 4, 6 and 8 digits after the point over a million steps.
    static final long[][] SWEEPS = {{100, 10_000_000}, {10_000, 1_000_000}, {1_000_000, 1_000_000},
            {100_000_000, 1_000_000}};

    // The doubles of a line of decimal-sweeps.txt.
    static final int SWEEP_BLOCK = 100_000;

    /**
     * Writes the hashes of the double conversion of QD on long runs of prices (DecimalParityTest of
     * TapeWriterGoldenTest recomputes them): a line per block of {@link #SWEEP_BLOCK} doubles {@code n / divisor}
     * ({@code (double) n / divisor}, as C++ divides), with the divisor, the first and the last n, and the FNV-1a hashes
     * (over 64-bit words) of {@code WideDecimal.composeWide(double)} and of {@code Decimal.compose(double)} of the
     * block, in hex. A table of each double would take hundreds of megabytes; a mismatch names its block.
     */
    static long writeDecimalSweeps(final Path file) throws IOException {
        long count = 0;

        try (BufferedWriter out = Files.newBufferedWriter(file, StandardCharsets.UTF_8)) {
            out.write("# The double conversion of " + QDFactory.getVersion() + " on the doubles n / divisor: the divisor,"
                    + " the first and the last n, the FNV-1a hashes of WideDecimal.composeWide(double) and of"
                    + " Decimal.compose(double)\n");

            for (final long[] sweep : SWEEPS) {
                final double divisor = sweep[0];

                for (long first = 1; first <= sweep[1]; first += SWEEP_BLOCK) {
                    final long last = Math.min(first + SWEEP_BLOCK - 1, sweep[1]);
                    long wideHash = FNV_OFFSET;
                    long decimalHash = FNV_OFFSET;

                    for (long n = first; n <= last; n++) {
                        final double value = n / divisor;

                        wideHash = (wideHash ^ WideDecimal.composeWide(value)) * FNV_PRIME;
                        decimalHash = (decimalHash ^ (Decimal.compose(value) & 0xFFFFFFFFL)) * FNV_PRIME;
                    }

                    out.write(sweep[0] + " " + first + " " + last + " " + hex(wideHash, 16) + " " + hex(decimalHash, 16)
                            + "\n");
                    count += last - first + 1;
                }
            }
        }

        return count;
    }

    static final long FNV_OFFSET = 0xcbf29ce484222325L;
    static final long FNV_PRIME = 0x100000001b3L;

    static void addWithNeighbours(final List<Double> values, final double value) {
        values.add(value);
        values.add(Math.nextUp(value));
        values.add(Math.nextDown(value));
    }

    static String hex(final long value, final int digits) {
        final String text = Long.toHexString(value);

        return "0".repeat(Math.max(0, digits - text.length())) + text;
    }

    // A private static field of a QD class: the tables of WideDecimal and Decimal, so that the edge values follow them.
    static Object staticField(final Class<?> type, final String name) {
        try {
            final Field field = type.getDeclaredField(name);

            field.setAccessible(true);
            return field.get(null);
        } catch (final ReflectiveOperationException e) {
            throw new IllegalStateException("No " + type.getSimpleName() + "." + name + " in this QD", e);
        }
    }

    static String[] tokens(final String line) {
        final String trimmed = line.trim();

        if (trimmed.isEmpty() || trimmed.startsWith("#")) {
            return new String[0];
        }

        return trimmed.split("\\s+");
    }

    // The bytes of a token with %XX escapes as a string (UTF-8).
    static String unescape(final String token) {
        final ByteArrayOutputStream bytes = new ByteArrayOutputStream();

        for (int i = 0; i < token.length(); i++) {
            final char c = token.charAt(i);

            if (c == '%') {
                bytes.write(Integer.parseInt(token.substring(i + 1, i + 3), 16));
                i += 2;
            } else {
                bytes.write(c);
            }
        }

        return bytes.toString(StandardCharsets.UTF_8);
    }

    // The scheme of an endpoint with dxscheme. properties, built as DXEndpointImpl.Builder.build() builds it, without
    // an endpoint (as GenerateTapeScheme builds the scheme variants of the writer).
    static DataScheme schemeWith(final Properties properties) {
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

        throw new IllegalStateException("The default scheme " + scheme.getClass().getName() + " takes no "
                + properties.stringPropertyNames());
    }

    // A scheme of XML (scheme=<file>), loaded as QD loads the scheme of its system property scheme=ext:<file>.
    static DataScheme xmlScheme(final Path file) {
        if (!Files.isRegularFile(file)) {
            throw new IllegalArgumentException("No scheme file " + file);
        }

        return new DXSchemeFactory().createDataScheme("ext:" + file.toUri());
    }
    // The scheme of a tape with a scheme of its own, from which the test (GoldenSpec.cpp) builds the scheme of the
    // writer, the way Qds record builds it (TapeWriterNative.addRecord).
    static void writeScheme(final Path file, final DataScheme scheme) throws IOException {
        final List<String> lines = new ArrayList<>();

        lines.add("# The scheme of a golden tape, written by GenerateTapeGolden.java from the scheme of QD. Lines:");
        lines.add("#   R <record> <id> <hasTime>: a record (DataRecord.getName(), getId(), hasTime() as 1 or 0);");
        lines.add("#   F <field> <serial type>: a field of the record of the R line above (getPropertyName(), the");
        lines.add("#   id of its serial type): its int fields as the record has them (the VOID ones too), then its");
        lines.add("#   object fields.");

        for (int r = 0; r < scheme.getRecordCount(); r++) {
            final DataRecord record = scheme.getRecord(r);

            lines.add("R " + schemeToken(record.getName()) + " " + record.getId() + " " + (record.hasTime() ? 1 : 0));

            for (int i = 0; i < record.getIntFieldCount(); i++) {
                lines.add(fieldLine(record.getIntField(i)));
            }

            for (int i = 0; i < record.getObjFieldCount(); i++) {
                lines.add(fieldLine(record.getObjField(i)));
            }
        }

        Files.write(file, lines, StandardCharsets.UTF_8);
    }

    private static String fieldLine(final DataField field) {
        return "F " + schemeToken(field.getPropertyName()) + " " + field.getSerialType().getId();
    }

    // A name of the scheme as a token of scheme.txt: one without spaces, which the test splits at the spaces.
    private static String schemeToken(final String name) {
        if (name.isEmpty() || name.chars().anyMatch(Character::isWhitespace)) {
            throw new IllegalArgumentException("A name of the scheme that scheme.txt cannot hold: '" + name + "'");
        }

        return name;
    }

    private void writeTape(final String address, final DataScheme tapeScheme, final List<String> lines,
            final int from, final int to, final Path spec) {
        scheme = tapeScheme;
        writer = FileWriterImpl.open(address, scheme);

        for (int i = from; i < to; i++) {
            final String[] t = tokens(lines.get(i));

            if (t.length == 0) {
                continue;
            }

            try {
                switch (t[0]) {
                case "R":
                    writeLine(t);
                    break;
                case "repeat":
                    for (int k = 0; k < Integer.parseInt(t[1]); k++) {
                        final String index = Integer.toString(k);
                        final String[] line = new String[t.length - 2];

                        for (int j = 2; j < t.length; j++) {
                            line[j - 2] = t[j].replace("{i}", index);
                        }

                        writeLine(line);
                    }
                    break;
                case "B":
                    endBatch();
                    break;
                case "records":
                    writeAllRecords(Integer.parseInt(t[1]), Long.decode(t[2]).intValue(), Long.parseLong(t[3]));
                    break;
                case "quotes":
                    writeQuotes(Integer.parseInt(t[1]), Integer.parseInt(t[2]), Long.parseLong(t[3]),
                            Integer.parseInt(t[4]), Integer.parseInt(t[5]));
                    break;
                case "options":
                    writeOptions(Integer.parseInt(t[1]), Integer.parseInt(t[2]), Long.parseLong(t[3]),
                            Integer.parseInt(t[4]), Integer.parseInt(t[5]), Integer.parseInt(t[6]));
                    break;
                default:
                    throw new IllegalArgumentException("unknown line");
                }
            } catch (final RuntimeException e) {
                throw new IllegalArgumentException(spec + ":" + (i + 1) + ": " + e.getMessage(), e);
            }
        }

        endBatch();
        writer.close();
    }

    private void endBatch() {
        while (writer.visitData(buffer, MessageType.RAW_DATA)) {
            // the writer takes the buffer in parts
        }

        buffer.clear();
    }

    private RecordCursor add(final DataRecord record, final String symbol, final int flags, final long timeMillis) {
        final int cipher = codec.encode(symbol);
        final RecordCursor cursor = buffer.add(record, cipher, cipher == 0 ? symbol : null);

        cursor.setEventFlags(flags);
        cursor.setEventTimeSequence(timeSequence(timeMillis));
        return cursor;
    }

    // The time sequence of a time in milliseconds, as the writer makes it: the seconds and the milliseconds << 22.
    static long timeSequence(final long timeMillis) {
        // floorMod of a long and a long: floorMod(long, int) is an int, whose << 22 would overflow from 512 ms.
        return Math.floorDiv(timeMillis, 1000L) << 32 | Math.floorMod(timeMillis, 1000L) << 22;
    }

    // The fields of a record that a tape carries, in the order of the writer: the int fields without the VOID halves,
    // then the object fields.
    static List<DataField> fields(final DataRecord record) {
        final List<DataField> fields = new ArrayList<>();

        for (int i = 0; i < record.getIntFieldCount(); i++) {
            if (record.getIntField(i).getSerialType().getId() != SerialFieldType.VOID.getId()) {
                fields.add(record.getIntField(i));
            }
        }

        for (int i = 0; i < record.getObjFieldCount(); i++) {
            fields.add(record.getObjField(i));
        }

        return fields;
    }

    static boolean isSupported(final DataRecord record) {
        return fields(record).stream()
                .noneMatch(f -> f.getSerialType().hasSameRepresentationAs(SerialFieldType.SERIAL_OBJECT));
    }

    // The bytes of hex digits, two a byte (none for the empty array).
    static byte[] hexBytes(final String hex) {
        if (hex.length() % 2 != 0) {
            throw new IllegalArgumentException("an odd number of hex digits: " + hex);
        }

        final byte[] bytes = new byte[hex.length() / 2];

        for (int i = 0; i < bytes.length; i++) {
            bytes[i] = (byte) Integer.parseInt(hex.substring(2 * i, 2 * i + 2), 16);
        }

        return bytes;
    }

    static boolean isLong(final int serialType) {
        return serialType == LONG || serialType == WIDE_DECIMAL || serialType == TIME_MILLIS;
    }

    // Sets a field from a value: an int or a long, or the index of a string of the table (-1 for null) for an object.
    private static void set(final RecordCursor cursor, final DataField field, final long value, final String text) {
        if (field instanceof DataObjField) {
            cursor.setObj(((DataObjField) field).getIndex(), text);
        } else if (isLong(field.getSerialType().getId())) {
            cursor.setLong(((DataIntField) field).getIndex(), value);
        } else {
            cursor.setInt(((DataIntField) field).getIndex(), (int) value);
        }
    }

    // R <record> <symbol> <flags> <timeMillis> <field>=<value>...
    private void writeLine(final String[] t) {
        final DataRecord record = scheme.findRecordByName(t[1]);

        if (record == null) {
            throw new IllegalArgumentException("no record " + t[1]);
        }

        final long timeMillis = Long.parseLong(t[4]);
        final RecordCursor cursor = add(record, t[2].equals("-") ? "" : unescape(t[2]), Long.decode(t[3]).intValue(),
                timeMillis);
        long eventTimeSequence = cursor.getEventTimeSequence();
        boolean virtualTime = false;

        for (int i = 5; i < t.length; i++) {
            final int eq = t[i].indexOf('=');
            final String name = t[i].substring(0, eq);
            final String value = t[i].substring(eq + 1);

            // The virtual fields of time=field: the time sequence of the record.
            if (name.equals("EventTime")) {
                eventTimeSequence = Long.decode(value) << 32 | (eventTimeSequence & 0xFFFFFFFFL);
                virtualTime = true;
                continue;
            }

            if (name.equals("EventSequence")) {
                eventTimeSequence = (eventTimeSequence & ~0xFFFFFFFFL) | (Long.decode(value) & 0xFFFFFFFFL);
                virtualTime = true;
                continue;
            }

            final DataField field = fields(record).stream().filter(f -> f.getPropertyName().equals(name))
                    .findFirst().orElseThrow(() -> new IllegalArgumentException(t[1] + " has no field " + name));
            final int type = field.getSerialType().getId();

            if (value.equals("N")) {
                set(cursor, field, 0, null);
            } else if (value.startsWith("X")) {
                // The bytes of a serialized object for a SERIAL_OBJECT field, as Marshalled.getBytes() gives them.
                if (!field.getSerialType().hasSameRepresentationAs(SerialFieldType.SERIAL_OBJECT)) {
                    throw new IllegalArgumentException("bytes for " + name + ", not a SERIAL_OBJECT field");
                }

                cursor.setObj(((DataObjField) field).getIndex(),
                        Marshalled.forBytes(hexBytes(value.substring(1)), Marshaller.SERIALIZATION));
            } else if (value.startsWith("S")) {
                final String text = unescape(value.substring(1));

                if (type == UTF_CHAR) {
                    if (text.codePointCount(0, text.length()) > 1) {
                        throw new IllegalArgumentException("more than one char for " + name);
                    }

                    set(cursor, field, text.isEmpty() ? 0 : text.codePointAt(0), null);
                } else if (type == SHORT_STRING) {
                    set(cursor, field, (int) ShortString.encode(text), null);
                } else {
                    set(cursor, field, 0, text);
                }
            } else if (value.startsWith("D")) {
                // A double, composed as the event delegates of QD compose a price.
                final double number = Double.parseDouble(value.substring(1));

                if (type == WIDE_DECIMAL) {
                    set(cursor, field, WideDecimal.composeWide(number), null);
                } else if (type == DECIMAL) {
                    set(cursor, field, Decimal.compose(number), null);
                } else {
                    throw new IllegalArgumentException("a double for " + name + ", not a decimal field");
                }
            } else {
                set(cursor, field, Long.decode(value), null);
            }
        }

        if (virtualTime) {
            cursor.setEventTimeSequence(eventTimeSequence);
        }
    }

    // records <variant> <flags> <timeMillis>: every record without a SERIAL_OBJECT field (Message and Configuration have
    // their own lines in the spec, binary tapes only), with the edge values.
    private void writeAllRecords(final int variant, final int flags, final long timeMillis) {
        int index = 0;

        for (int r = 0; r < scheme.getRecordCount(); r++) {
            final DataRecord record = scheme.getRecord(r);

            if (!isSupported(record)) {
                continue;
            }

            final RecordCursor cursor = add(record, EdgeValues.symbol(index, variant), flags, timeMillis);

            for (final DataField field : fields(record)) {
                final int type = field.getSerialType().getId();
                final int pick = EdgeValues.pick(record.getName(), field.getPropertyName(), variant);

                if (type == UTF_CHAR_ARRAY) {
                    set(cursor, field, 0, EdgeValues.STRINGS[pick % EdgeValues.STRINGS.length]);
                } else {
                    set(cursor, field, EdgeValues.value(type, pick), null);
                }
            }

            index++;
        }
    }

    // quotes <records> <symbols> <seed> <batch> <recordsPerMs>: the deterministic Quote records.
    private void writeQuotes(final int count, final int symbolCount, final long seed, final int batch,
            final int perMs) {
        final DataRecord quote = scheme.findRecordByName("Quote");
        final Map<String, DataField> byName = new HashMap<>();
        final QuoteGen gen = new QuoteGen(seed, symbolCount, perMs);

        fields(quote).forEach(f -> byName.put(f.getPropertyName(), f));

        for (int i = 0; i < count; i++) {
            gen.next(i);

            final RecordCursor cursor = add(quote, gen.symbols[gen.symbol], 0, gen.timeMillis);

            set(cursor, byName.get("BidTime"), gen.time(byName.get("BidTime"), gen.bidTime), null);
            set(cursor, byName.get("BidExchangeCode"), gen.bidExchange, null);
            set(cursor, byName.get("BidPrice"), gen.bidPrice, null);
            set(cursor, byName.get("BidSize"), gen.bidSize, null);
            set(cursor, byName.get("AskTime"), gen.time(byName.get("AskTime"), gen.askTime), null);
            set(cursor, byName.get("AskExchangeCode"), gen.askExchange, null);
            set(cursor, byName.get("AskPrice"), gen.askPrice, null);
            set(cursor, byName.get("AskSize"), gen.askSize, null);

            if ((i + 1) % batch == 0) {
                endBatch();
            }
        }
    }

    // options <records> <symbols> <seed> <batch> <tickMillis> <recordsPerTick>: the options mix of TapeBench.
    private void writeOptions(final int count, final int symbolCount, final long seed, final int batch,
            final int tickMillis, final int perTick) {
        final OptionsGen gen = new OptionsGen(scheme, seed, symbolCount);

        for (int i = 0; i < count; i++) {
            gen.next(i, tickMillis, perTick);

            final DataRecord record = gen.kinds[gen.kind];
            final RecordCursor cursor = add(record, gen.symbols[gen.symbol], gen.flags, gen.timeMillis);
            final List<DataField> fields = gen.fields[gen.kind];

            for (int f = 0; f < fields.size(); f++) {
                final int type = fields.get(f).getSerialType().getId();
                final long value = gen.values[f];

                set(cursor, fields.get(f), value,
                        type == UTF_CHAR_ARRAY && value >= 0 ? OptionsGen.STRINGS[(int) value] : null);
            }

            if ((i + 1) % batch == 0) {
                endBatch();
            }
        }
    }

    /** SplitMix64, as the C++ generators have it. */
    static class Random {
        private long state;

        Random(final long seed) {
            state = seed;
        }

        long nextLong() {
            long z = (state += 0x9E3779B97F4A7C15L);
            z = (z ^ (z >>> 30)) * 0xBF58476D1CE4E5B9L;
            z = (z ^ (z >>> 27)) * 0x94D049BB133111EBL;
            return z ^ (z >>> 31);
        }

        int rnd(final int n) {
            return (int) Long.remainderUnsigned(nextLong(), n);
        }
    }

    static String base26(int k) {
        final StringBuilder sb = new StringBuilder();

        do {
            sb.append((char) ('A' + k % 26));
            k /= 26;
        } while (k > 0);

        return sb.toString();
    }

    // A raw WideDecimal: the significand and the rank (128 + the scale) in the low byte.
    static long wide(final long significand, final int scale) {
        return significand << 8 | (128 + scale);
    }

    /** The edge values of the records line: a value of each serial type picked by the names of the field. */
    static final class EdgeValues {
        static final int[] INTS = {0, 1, -1, 63, 64, -64, -65, 8191, 8192, -8192, -8193, 1048575, 1048576, -1048576,
                134217727, 134217728, -134217728, Integer.MAX_VALUE, Integer.MIN_VALUE, BASE_SECONDS, 20400};
        static final int[] UTF_CHARS = {0, 'A', 0x7F, 0x80, 0x7FF, 0x800, 0xE9, 0x20AC, 0xFFFD, 0x10000, 0x1F600,
                0x10FFFF};
        static final String[] SHORT_STRINGS = {"", "A", "AB", "ABC", "ABCD", "é", "Zÿ"};
        static final long[] LONGS = {0, 1, -1, 63, 64, 8191, -8193, Integer.MAX_VALUE, 1L << 31, -(1L << 31) - 1,
                (1L << 35) - 1, 1L << 35, BASE_MILLIS + 123, Long.MAX_VALUE, Long.MIN_VALUE, 0x123456789ABCDEFL};
        static final String[] STRINGS = {null, "", "a", "Text é", "😀 emoji", "0123456789".repeat(20),
                "nul \u0000 char"};
        static final String[] SYMBOLS = {"IBM", "AAPL", "$SPX", ".AAPL261218C150", "/ESZ26:XCME", "BRK.A",
                "été", "", "SPY", "GOOGL", "MSFT{=d}"};

        // FNV-1a of "<record>.<field>" plus the variant, as an unsigned int.
        static int pick(final String record, final String field, final int variant) {
            int hash = 0x811C9DC5;

            for (final byte b : (record + "." + field).getBytes(StandardCharsets.UTF_8)) {
                hash ^= b & 0xFF;
                hash *= 0x01000193;
            }

            return Integer.remainderUnsigned(hash + variant, 1 << 30);
        }

        static long value(final int type, final int pick) {
            switch (type) {
            case UTF_CHAR:
                return UTF_CHARS[pick % UTF_CHARS.length];
            case SHORT_STRING:
                return (int) ShortString.encode(SHORT_STRINGS[pick % SHORT_STRINGS.length]);
            case LONG:
            case WIDE_DECIMAL:
            case TIME_MILLIS:
                return LONGS[pick % LONGS.length];
            default:
                return INTS[pick % INTS.length];
            }
        }

        static String symbol(final int record, final int variant) {
            return SYMBOLS[(record + variant) % SYMBOLS.length];
        }
    }

    /** The deterministic Quote records, with the fields of the Quote of the SDK's scheme. */
    static final class QuoteGen extends Random {
        final String[] symbols;
        final int perMs;
        int symbol;
        long timeMillis;
        int bidTime;
        int bidExchange;
        int askTime;
        int askExchange;
        long bidPrice;
        long bidSize;
        long askPrice;
        long askSize;

        QuoteGen(final long seed, final int symbolCount, final int perMs) {
            super(seed);
            this.perMs = perMs;
            symbols = new String[symbolCount];

            for (int k = 0; k < symbolCount; k++) {
                symbols[k] = k % 7 == 0 ? ".XSP" + (261130 + k) + "C" + (k % 50) : "S" + base26(k);
            }
        }

        int exchange() {
            final int r = rnd(32);
            return r < 26 ? 'A' + r : r - 26;
        }

        long price() {
            if (rnd(64) == 0) {
                return 0;
            }

            final int significand = rnd(1000000);
            return wide(significand, rnd(4));
        }

        int time(final int seconds) {
            return rnd(100) == 0 ? 0 : seconds - rnd(5);
        }

        // A time of a Quote field: the seconds of the time for TIME_SECONDS; for TIME_MILLIS (dxscheme.bat=millis) the
        // seconds with the milliseconds of the record, 0 for 0.
        long time(final DataField field, final int seconds) {
            return field.getSerialType().getId() == TIME_MILLIS && seconds != 0
                    ? seconds * 1000L + timeMillis % 1000 : seconds;
        }

        void next(final int i) {
            final int tick = i / perMs;
            final int seconds = BASE_SECONDS + tick / 1000;

            timeMillis = seconds * 1000L + tick % 1000;
            symbol = rnd(symbols.length);
            rnd(1000); // a draw kept for the sequence of the generator (no field of the Quote of the SDK takes it)
            bidTime = time(seconds);
            bidExchange = exchange();
            bidPrice = price();
            bidSize = wide(rnd(100000), 0);
            askTime = time(seconds);
            askExchange = exchange();
            askPrice = price();
            askSize = wide(rnd(100000), 0);
        }
    }

    /**
     * The options generator of TapeBench (OptionsGenerator.hpp): option symbols in random order with repeats, regional
     * records, a share of TimeAndSale and OptionSale, event flags on the indexed and time series records.
     */
    static final class OptionsGen extends Random {
        static final String REGIONS = "ABCDEHIJKMNPQTVWXYZ";
        static final String[] UNDERLYINGS = {"AAPL", "SPY", "IBM", "F", "GE", "GOOGL", "$SPX", "$VIX", "$NDX",
                "BRK/A", "QQQ", "TSLA", "SPXW"};
        static final String[] STRINGS = {"", "T", "@FTI", "é"};
        static final int[] FLAGS = {0x02, 0x01, 0x04, 0x08, 0x11, 0x40, 0x81, 0x28};

        final DataRecord[] kinds;
        final List<DataField>[] fields;
        final boolean[] indexed;
        final int[] quoteKinds = new int[REGIONS.length() + 1];
        final int[] tradeKinds = new int[REGIONS.length() + 1];
        final int[] saleKinds = new int[REGIONS.length() + 1];
        final int[] summaryKinds = new int[REGIONS.length() + 1];
        final int optionSale;
        final int profile;
        final int greeks;
        final int theoPrice;
        final int underlying;
        final int series;
        final String[] symbols;
        final long[] values = new long[64];
        int kind;
        int symbol = -1;
        int flags;
        long timeMillis;

        @SuppressWarnings("unchecked")
        OptionsGen(final DataScheme scheme, final long seed, final int symbolCount) {
            super(seed);

            final List<String> names = new ArrayList<>();

            for (final String base : new String[] {"Quote", "Trade", "TimeAndSale", "Summary"}) {
                names.add(base);

                for (int r = 0; r < REGIONS.length(); r++) {
                    names.add(base + "&" + REGIONS.charAt(r));
                }
            }

            names.addAll(List.of("OptionSale", "Profile", "Greeks", "TheoPrice", "Underlying", "Series"));
            kinds = new DataRecord[names.size()];
            fields = new List[names.size()];
            indexed = new boolean[names.size()];

            for (int k = 0; k < names.size(); k++) {
                kinds[k] = scheme.findRecordByName(names.get(k));

                if (kinds[k] == null) {
                    throw new IllegalStateException("no record " + names.get(k));
                }

                fields[k] = fields(kinds[k]);
                // The indexed and time series records, which carry the event flags.
                indexed[k] = names.get(k).startsWith("TimeAndSale") || List.of("OptionSale", "Greeks", "TheoPrice",
                        "Underlying", "Series").contains(names.get(k));
            }

            for (int r = 0; r <= REGIONS.length(); r++) {
                quoteKinds[r] = r;
                tradeKinds[r] = REGIONS.length() + 1 + r;
                saleKinds[r] = 2 * (REGIONS.length() + 1) + r;
                summaryKinds[r] = 3 * (REGIONS.length() + 1) + r;
            }

            optionSale = names.indexOf("OptionSale");
            profile = names.indexOf("Profile");
            greeks = names.indexOf("Greeks");
            theoPrice = names.indexOf("TheoPrice");
            underlying = names.indexOf("Underlying");
            series = names.indexOf("Series");
            symbols = new String[symbolCount];

            for (int k = 0; k < symbolCount; k++) {
                symbols[k] = symbolOf(k);
            }
        }

        static String symbolOf(final int k) {
            if (k % 64 == 0) {
                return UNDERLYINGS[k / 64 % UNDERLYINGS.length];
            }

            if (k % 64 == 32) {
                return ".SPXW" + (261218 + k / 64 % 10) + (k % 3 == 0 ? "P" : "C") + (1000 + k % 4000) + ".25";
            }

            return "." + base26(k / 400 + 2000) + (261211 + k % 5 * 7) + (k % 2 == 1 ? "P" : "C")
                    + ((k / 10 % 40) * 25 + 5) + (k % 3 == 0 ? ".5" : "");
        }

        // The kind of the record of a roll of 0..99, with one more roll for the region of a regional record.
        int kindOf(final int roll) {
            if (roll < 40) {
                return quoteKinds[0];
            }

            if (roll < 60) {
                return quoteKinds[1 + rnd(REGIONS.length())];
            }

            if (roll < 64) {
                return tradeKinds[0];
            }

            if (roll < 68) {
                return tradeKinds[1 + rnd(REGIONS.length())];
            }

            if (roll < 74) {
                return saleKinds[0];
            }

            if (roll < 78) {
                return saleKinds[1 + rnd(REGIONS.length())];
            }

            if (roll < 86) {
                return optionSale;
            }

            if (roll < 88) {
                return summaryKinds[0];
            }

            if (roll < 89) {
                return summaryKinds[1 + rnd(REGIONS.length())];
            }

            if (roll < 90) {
                return profile;
            }

            if (roll < 93) {
                return greeks;
            }

            if (roll < 95) {
                return theoPrice;
            }

            if (roll < 97) {
                return underlying;
            }

            return series;
        }

        void next(final int i, final int tickMillis, final int perTick) {
            kind = kindOf(rnd(100));

            if (!(i > 0 && rnd(8) == 0)) {
                symbol = rnd(symbols.length);
            }

            flags = indexed[kind] ? (rnd(2) == 0 ? FLAGS[rnd(FLAGS.length)] : 0) : 0;
            timeMillis = BASE_MILLIS + (long) (i / perTick) * tickMillis;

            final int seconds = (int) (timeMillis / 1000);
            final int millis = (int) (timeMillis % 1000);
            final List<DataField> list = fields[kind];

            for (int f = 0; f < list.size(); f++) {
                values[f] = value(list.get(f).getSerialType().getId(), seconds, millis);
            }
        }

        long value(final int type, final int seconds, final int millis) {
            switch (type) {
            case UTF_CHAR: {
                final int r = rnd(32);
                return r < 26 ? 'A' + r : 0;
            }
            case COMPACT_INT:
                return rnd(16) == 0 ? rnd(1 << 30) : rnd(1000);
            case DECIMAL:
                return rnd(1000000);
            case SHORT_STRING: {
                if (rnd(2) == 0) {
                    return 0;
                }

                final int first = 'A' + rnd(26);
                final int second = 'A' + rnd(26);
                return first << 8 | second;
            }
            case TIME_SECONDS:
                return rnd(100) == 0 ? 0 : seconds - rnd(5);
            case SEQUENCE:
                return millis << 22 | rnd(1 << 22);
            case DATE:
                return 20400 + rnd(30);
            case LONG:
                return rnd(8) == 0 ? nextLong() : rnd(100000);
            case WIDE_DECIMAL: {
                if (rnd(64) == 0) {
                    return 0;
                }

                final int significand = rnd(1000000);
                return wide(significand, rnd(4));
            }
            case TIME_MILLIS:
                return timeMillis - rnd(1000);
            case UTF_CHAR_ARRAY: {
                final int r = rnd(8);
                return r < 4 ? -1 : r - 4;
            }
            default:
                throw new IllegalStateException("serial type " + type);
            }
        }
    }
}
