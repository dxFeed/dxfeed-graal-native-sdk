// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;
import java.util.TreeSet;
import java.util.regex.MatchResult;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.stream.Stream;

/**
 * Checks that the wrapper guide ({@code docs/wrapper-guide}), the conformance kit ({@code src/main/kit}), the
 * headers of the C API ({@code src/main/c/api}) and {@code README.md} name only what the C API has, against its description
 * {@code dxfg-api.json} (see {@code scripts/check-api-headers}):
 *
 * <ul>
 *   <li>every {@code dxfg_*} and {@code DXFG_*} name in the {@code *.md}, {@code *.scenario} and {@code *.h} files is a
 *   function, a type, an enumerator or a macro of the description (or one of the attribute macros {@code DXFG_OUT},
 *   {@code DXFG_DEPRECATED} and {@code DXFG_EXPERIMENTAL}), and no function is deprecated; a name followed by
 *   {@code .h} is a header, and a name followed by {@code *} is the start of a name ({@code dxfg_v4_InstrumentProfile_get*}). A
 *   header may name a deprecated function, which it declares, and its preprocessor lines (the include guards) and
 *   {@code //} comments are not checked. A name that ends with {@code _} is a prefix ({@code dxfg_v4_<area>.h}) and is
 *   not checked, nor are the {@code graal_*} names of GraalVM, which the description does not cover;</li>
 *   <li>the features of the {@code requires feature} lines of the scenarios are features of the description;</li>
 *   <li>the event types of the scenarios ({@code Quote} is {@code dxfg_quote_t}, {@code TimeAndSale} is
 *   {@code dxfg_time_and_sale_t}) are structs of the description, and the fields they name are fields of the struct,
 *   with the members of embedded structs flattened recursively (as the kit's protocol does). The fields of
 *   {@code last} and {@code increasing} checks must be fields of one of the types of the scenario's queues.</li>
 *   <li>the lists of the migration to the functions of the current generation ({@code dxfg_v4_}), kept by hand between
 *   HTML comments in the {@code *.md} files and in the documentation comments of the {@code *.h} files. They are
 *   checked against the previous description: the one of the last release that
 *   had the older functions, frozen next to this program, since the removed functions are not in the current one. Each
 *   list item names an older function first and then its replacements, all of them (the {@code replacements} of the
 *   previous description). Deprecated and removed names are allowed inside the blocks, elsewhere they are errors:
 *   <ul>
 *     <li>{@code <!-- dxfg-renamed:begin -->} ... {@code <!-- dxfg-renamed:end -->}: exactly the older functions
 *     without a digit suffix whose {@code dxfg_v4_} name is a function that does not replace them (another
 *     overload). An item names the older functions that this {@code dxfg_v4_} function replaces, all of them and
 *     no other;</li>
 *     <li>{@code <!-- dxfg-alternatives:begin -->} ... {@code end}: older functions whose replacements are
 *     alternatives of another shape, chosen by hand; no {@code dxfg_v4_} function has their names;</li>
 *     <li>{@code <!-- dxfg-migration:begin -->} ... {@code end}: the table of the migration. The first cell of a row
 *     names a function of the previous description, the second one exactly its replacements, which exist and are not
 *     deprecated. The table has every function that the current description lacks, and no function that is still
 *     there. A replacement that is deprecated later needs a change of this rule or of the table;</li>
 *     <li>{@code <!-- dxfg-deprecated:begin -->} ... {@code end}: prose that names deprecated functions.</li>
 *   </ul>
 *   </li>
 * </ul>
 *
 * <p>Usage: {@code java CheckDocNames.java <generation prefix> <dxfg-api.json> <previous dxfg-api.json> <directory or
 * file>... [--require-renamed-list <file>]... [--require-migration-table <file>]...}. The files of the last two options
 * must have a {@code dxfg-renamed} list and a {@code dxfg-migration} table. The errors name the file and the line.
 *
 * <p>Self-test: {@code java CheckDocNames.java --self-test <directory of fixtures>}. The directory has a
 * {@code dxfg-api.json} and a {@code dxfg-api-previous.json}, and each of its subdirectories is a fixture: the files to
 * check, {@code expected.txt} with the errors the check must report (a part of each error, one per line; an empty file
 * when the check must pass) and, optionally, a {@code dxfg-api-previous.json} of its own and
 * {@code require-renamed-list.txt} and {@code require-migration-table.txt} with the files of the fixture that must have
 * a {@code dxfg-renamed} list and a {@code dxfg-migration} table. The self-test fails if a fixture reports another set
 * of errors.
 */
public final class CheckDocNames {

    private static final Pattern NAME = Pattern.compile("\\b(?:dxfg|DXFG)_[A-Za-z0-9_]*");

    // The attribute macros of dxfg_common.h, which the description gives as the out flags, `deprecated` and the tiers.
    private static final Set<String> ATTRIBUTE_MACROS = Set.of("DXFG_OUT", "DXFG_DEPRECATED", "DXFG_EXPERIMENTAL");

    // The markers of the blocks in which deprecated names are allowed (see the class description).
    private static final Pattern BLOCK =
            Pattern.compile("<!--\\s*dxfg-(renamed|alternatives|migration|deprecated):(begin|end)\\s*-->");

    // A list item of a Markdown file or of a documentation comment (" *  - ").
    private static final Pattern ITEM = Pattern.compile("^\\s*(?:\\*\\s*)?- (.*)$");

    private static final String RENAMED = "renamed";
    private static final String ALTERNATIVES = "alternatives";
    private static final String MIGRATION = "migration";

    private static final Pattern GENERATION_PREFIX = Pattern.compile("dxfg_v\\d+_");
    private static final String FIXTURE_PREFIX = "dxfg_v4_";
    private static final String CURRENT_API = "dxfg-api.json";
    private static final String PREVIOUS_API = "dxfg-api-previous.json";

    // The kinds of blocks that a file may be required to have, with the options that require them.
    private static final Map<String, String> REQUIRE_OPTIONS = Map.of(
            "--require-renamed-list", RENAMED, "--require-migration-table", MIGRATION);

    private CheckDocNames() {
    }

    public static void main(final String[] args) throws IOException {
        if (args.length == 2 && args[0].equals("--self-test")) {
            System.exit(selfTest(Path.of(args[1])) ? 0 : 1);
        }

        final List<Path> paths = new ArrayList<>();
        final Map<String, List<Path>> required = new TreeMap<>();

        for (int i = 3; i < args.length; i++) {
            if (REQUIRE_OPTIONS.containsKey(args[i]) && i + 1 < args.length) {
                required.computeIfAbsent(REQUIRE_OPTIONS.get(args[i]), kind -> new ArrayList<>())
                        .add(Path.of(args[++i]));
            } else {
                paths.add(Path.of(args[i]));
            }
        }

        if (paths.isEmpty() || !GENERATION_PREFIX.matcher(args[0]).matches()) {
            System.err.println("Usage: java CheckDocNames.java <generation prefix, such as dxfg_v4_> <dxfg-api.json>"
                    + " <previous dxfg-api.json> <directory or file>... [--require-renamed-list <file>]..."
                    + " [--require-migration-table <file>]...");
            System.err.println("       java CheckDocNames.java --self-test <directory of fixtures>");
            System.exit(2);
        }

        final Api api = Api.read(args[0], Path.of(args[1]), Path.of(args[2]));
        final List<String> errors = new ArrayList<>();
        final Map<String, Set<Path>> blocks = new TreeMap<>();
        int files = 0;

        for (final Path path : paths) {
            files += check(api, path, errors, blocks);
        }

        for (final Map.Entry<String, List<Path>> entry : required.entrySet()) {
            checkRequired(entry.getKey(), entry.getValue(), blocks, errors);
        }

        if (!errors.isEmpty()) {
            errors.forEach(error -> System.err.println("ERROR: " + error));
            System.err.println(errors.size() + " problems in the names of the documentation (checked against "
                    + args[1] + " and " + args[2] + ")");
            System.exit(1);
        }

        System.out.println("The names of the documentation are in the API description: " + files + " files");
    }

    // Runs the check over every fixture and compares its errors with the expected ones.
    private static boolean selfTest(final Path fixtures) throws IOException {
        final List<Path> directories;

        try (Stream<Path> paths = Files.list(fixtures)) {
            directories = paths.filter(Files::isDirectory).sorted().toList();
        }

        if (directories.isEmpty()) {
            System.err.println("ERROR: no fixtures in " + fixtures);
            return false;
        }

        boolean passed = true;

        for (final Path fixture : directories) {
            final List<String> expected = Files.readAllLines(fixture.resolve("expected.txt"), StandardCharsets.UTF_8)
                    .stream().map(String::strip).filter(line -> !line.isEmpty()).toList();
            final Path previous = fixture.resolve(PREVIOUS_API);
            final Api api = Api.read(FIXTURE_PREFIX, fixtures.resolve(CURRENT_API),
                    Files.exists(previous) ? previous : fixtures.resolve(PREVIOUS_API));
            final List<String> unexpected = new ArrayList<>();
            final Map<String, Set<Path>> blocks = new TreeMap<>();
            check(api, fixture, unexpected, blocks);

            for (final Map.Entry<String, String> option : new TreeMap<>(REQUIRE_OPTIONS).entrySet()) {
                final Path list = fixture.resolve(option.getKey().substring("--".length()) + ".txt");

                if (Files.exists(list)) {
                    checkRequired(option.getValue(), Files.readAllLines(list, StandardCharsets.UTF_8).stream()
                            .map(String::strip).filter(line -> !line.isEmpty()).map(fixture::resolve).toList(), blocks,
                            unexpected);
                }
            }

            final List<String> missing = new ArrayList<>();

            for (final String part : expected) { // each expected line takes one error, so a duplicate is unexpected
                final int index = indexOfError(unexpected, part);

                if (index < 0) {
                    missing.add(part);
                } else {
                    unexpected.remove(index);
                }
            }

            if (missing.isEmpty() && unexpected.isEmpty()) {
                System.out.println("Fixture " + fixture.getFileName() + ": "
                        + (expected.isEmpty() ? "passes" : "reports " + expected));
                continue;
            }

            passed = false;
            missing.forEach(part -> System.err.println(
                    "ERROR: fixture " + fixture.getFileName() + " does not report an error with \"" + part + "\""));
            unexpected.forEach(error -> System.err.println(
                    "ERROR: fixture " + fixture.getFileName() + " reports an unexpected error: " + error));
        }

        if (passed) {
            System.out.println("The self-test of the documentation name check passed: " + directories.size()
                    + " fixtures");
        }

        return passed;
    }

    // Checks the *.md, *.scenario and *.h files under the directory (or the file itself); returns the number of the
    // files. Adds the files that have a block to the set of its kind in blocks.
    private static int check(final Api api, final Path directory, final List<String> errors,
                             final Map<String, Set<Path>> blocks) throws IOException {
        final List<Path> files;

        try (Stream<Path> paths = Files.walk(directory)) {
            files = paths.filter(Files::isRegularFile)
                    .filter(path -> path.toString().endsWith(".md") || path.toString().endsWith(".scenario")
                            || path.toString().endsWith(".h"))
                    .sorted().toList();
        }

        for (final Path file : files) {
            final List<String> lines = Files.readAllLines(file, StandardCharsets.UTF_8);

            for (final String kind : checkNames(api, file, lines, errors)) {
                blocks.computeIfAbsent(kind, key -> new LinkedHashSet<>()).add(file.toAbsolutePath().normalize());
            }

            if (file.toString().endsWith(".scenario")) {
                checkScenario(api, file, lines, errors);
            }
        }

        return files.size();
    }

    private static int indexOfError(final List<String> errors, final String part) {
        for (int i = 0; i < errors.size(); i++) {
            if (errors.get(i).contains(part)) {
                return i;
            }
        }

        return -1;
    }

    // Each of the files must have a block of the kind.
    private static void checkRequired(final String kind, final List<Path> required, final Map<String, Set<Path>> blocks,
                                      final List<String> errors) {
        for (final Path file : required) {
            if (!blocks.getOrDefault(kind, Set.of()).contains(file.toAbsolutePath().normalize())) {
                errors.add(file + ": no " + (kind.equals(RENAMED)
                        ? "list of the older functions whose name in the current generation is another overload"
                        : "table of the migration") + " (<!-- dxfg-" + kind + ":begin -->)");
            }
        }
    }

    // A list item or a table row of a block: where it starts and its text, continuation lines included.
    private static final class Item {

        final String where;
        final StringBuilder text;

        Item(final String where, final String text) {
            this.where = where;
            this.text = new StringBuilder(text);
        }
    }

    // Checks the names of the file and its blocks; returns the kinds of its blocks.
    private static Set<String> checkNames(final Api api, final Path file, final List<String> lines,
                                      final List<String> errors) {
        final boolean header = file.toString().endsWith(".h");
        final List<Item> items = new ArrayList<>();
        final Set<String> kinds = new TreeSet<>();
        String block = null;
        String blockWhere = null;
        Item item = null;

        for (int i = 0; i < lines.size(); i++) {
            final String line = lines.get(i);
            final String where = file + ":" + (i + 1) + ": ";
            final Matcher marker = BLOCK.matcher(line);

            if (marker.find()) {
                final String kind = marker.group(1);

                if (marker.group(2).equals("begin")) {
                    if (block != null) {
                        errors.add(where + "a dxfg-" + kind + " block inside the dxfg-" + block + " block");
                    }

                    block = kind;
                    blockWhere = where;
                    items.clear();
                } else if (!kind.equals(block)) {
                    errors.add(where + "the end of a dxfg-" + kind + " block that is not open");
                } else {
                    checkBlock(api, blockWhere, block, items, errors);
                    kinds.add(block);
                    block = null;
                }

                item = null;
                continue;
            }

            if (RENAMED.equals(block) || ALTERNATIVES.equals(block)) {
                final Matcher itemMatcher = ITEM.matcher(line);
                final String text = line.strip().replaceFirst("^\\*", "").strip();

                if (itemMatcher.matches()) {
                    item = new Item(where, itemMatcher.group(1));
                    items.add(item);
                } else if (text.isEmpty()) {
                    item = null;
                } else if (item != null) {
                    item.text.append(' ').append(text);
                }
            }

            if (MIGRATION.equals(block) && line.startsWith("|") && NAME.matcher(line).find()) {
                items.add(new Item(where, line));
            }

            if (header && (line.startsWith("#") || line.strip().matches("//(?!/).*"))) {
                continue; // the include guards, the macros and the comments that are not documentation
            }

            final Matcher matcher = NAME.matcher(line);

            while (matcher.find()) {
                final String name = matcher.group();

                if (name.endsWith("_")) {
                    continue; // a prefix: dxfg_v4_<area>.h, DXFG_V4_FEATURE_*
                }

                if (line.startsWith(".h", matcher.end())) {
                    if (!api.headers.contains(name + ".h")
                            && (block == null || !api.previous.headers.contains(name + ".h"))) {
                        errors.add(where + "unknown header " + name + ".h");
                    }
                } else if (line.startsWith("*", matcher.end())) {
                    if (api.names.stream().noneMatch(known -> known.startsWith(name))) {
                        errors.add(where + "no name starts with " + name);
                    }
                } else if (api.deprecated.containsKey(name)) {
                    if (block == null && !header) {
                        errors.add(where + name + " is deprecated: " + api.deprecated.get(name));
                    }
                } else if (!api.names.contains(name)) {
                    if (!api.previous.deprecated.containsKey(name)) {
                        errors.add(where + "unknown name " + name);
                    } else if (block == null) {
                        errors.add(where + name + " is removed: " + api.previous.deprecated.get(name));
                    }
                }
            }
        }

        if (block != null) {
            errors.add(blockWhere + "the dxfg-" + block + " block is not closed");
        }

        return kinds;
    }

    // Checks the rows of the table of the migration against both descriptions.
    private static void checkMigration(final Api api, final String blockWhere, final List<Item> rows,
                                       final List<String> errors) {
        final Api previous = api.previous;
        final Set<String> listed = new TreeSet<>();

        for (final Item row : rows) {
            final String[] cells = row.text.substring(1).split("\\|", -1);
            final List<String> first = names(cells[0]);

            if (first.size() != 1 || !previous.functions.contains(first.get(0))) {
                errors.add(row.where + "the row does not start with a function of " + previous.version + ": "
                        + row.text);
                continue;
            }

            final String older = first.get(0);
            final List<String> replacements = previous.replacements.getOrDefault(older, List.of());
            final List<String> named = cells.length < 2 ? List.of() : names(cells[1]);

            if (!listed.add(older)) {
                errors.add(row.where + older + " is listed twice");
            }

            if (api.functions.contains(older)) {
                errors.add(row.where + older + " is still declared");
            }

            if (!named.equals(replacements)) {
                errors.add(row.where + "the replacement of " + older + " is " + String.join(", ", replacements)
                        + ", not " + String.join(", ", named));
            }

            for (final String replacement : named) { // checkNames() reports a replacement that has never existed
                if (!api.functions.contains(replacement) && previous.deprecated.containsKey(replacement)) {
                    errors.add(row.where + "the replacement " + replacement + " of " + older + " is removed: "
                            + previous.deprecated.get(replacement));
                }

                if (api.deprecated.containsKey(replacement)) {
                    errors.add(row.where + "the replacement " + replacement + " of " + older + " is deprecated: "
                            + api.deprecated.get(replacement));
                }
            }
        }

        for (final String function : previous.functions) {
            if (!api.functions.contains(function) && !listed.contains(function)) {
                errors.add(blockWhere + "the table of the migration misses " + function + " ("
                        + previous.deprecated.getOrDefault(function, "it was not deprecated") + ")");
            }
        }
    }

    private static List<String> names(final CharSequence text) {
        return NAME.matcher(text).results().map(MatchResult::group).toList();
    }

    // Checks the items of a block against the descriptions: the older functions and their replacements are the ones of
    // the previous description.
    private static void checkBlock(final Api current, final String blockWhere, final String block,
                                   final List<Item> items, final List<String> errors) {
        if (block.equals(MIGRATION)) {
            checkMigration(current, blockWhere, items, errors);
        }

        if (!block.equals(RENAMED) && !block.equals(ALTERNATIVES)) {
            return;
        }

        final Api api = current.previous;
        final Set<String> listed = new TreeSet<>();

        for (final Item item : items) {
            final List<String> named = names(item.text);

            if (named.isEmpty() || !api.isOlderDeprecated(named.get(0))) {
                errors.add(item.where + "the item does not start with a deprecated older function: " + item.text);
                continue;
            }

            final String older = named.get(0);
            final String sameName = api.sameName(older);

            if (!listed.add(older)) {
                errors.add(item.where + older + " is listed twice");
            }

            for (final String replacement : api.replacements.get(older)) {
                if (!named.contains(replacement)) {
                    errors.add(item.where + "the item of " + older + " does not name its replacement " + replacement);
                }
            }

            if (block.equals(ALTERNATIVES)) {
                if (api.functions.contains(sameName)) {
                    errors.add(item.where + older + " has a " + api.prefix + " function of the same name: " + sameName);
                }

                continue;
            }

            if (!api.renamed().contains(older)) {
                errors.add(item.where + older + " has no " + api.prefix
                        + " function of the same name that is another overload");
                continue;
            }

            for (final String other : named.subList(1, named.size())) {
                if (api.isOlderDeprecated(other) && !api.replacements.get(other).contains(sameName)) {
                    errors.add(item.where + other + " is not replaced by " + sameName);
                }
            }

            for (final Map.Entry<String, List<String>> entry : api.replacements.entrySet()) {
                if (api.isOlderDeprecated(entry.getKey()) && entry.getValue().contains(sameName)
                        && !named.contains(entry.getKey())) {
                    errors.add(item.where + "the item of " + older + " does not name " + entry.getKey()
                            + ", which " + sameName + " replaces");
                }
            }
        }

        if (block.equals(RENAMED)) {
            for (final String older : api.renamed()) {
                if (!listed.contains(older)) {
                    errors.add(blockWhere + "the list of the renamed overloads misses " + older + " (use "
                            + String.join(", ", api.replacements.get(older)) + ")");
                }
            }
        }
    }

    private static void checkScenario(final Api api, final Path file, final List<String> lines,
                                      final List<String> errors) {
        final Set<String> queueTypes = new LinkedHashSet<>();
        final List<String[]> laterFields = new ArrayList<>(); // {where, field} of `last` and `increasing`

        for (int i = 0; i < lines.size(); i++) {
            final String line = lines.get(i).strip();

            if (line.isEmpty() || line.startsWith("#")) {
                continue;
            }

            final String where = file + ":" + (i + 1) + ": ";
            final String[] tokens = line.split(" +");
            List<String> request = null;

            switch (tokens[0]) {
                case "requires" -> {
                    if (tokens.length >= 3 && tokens[1].equals("feature") && !api.features.contains(tokens[2])) {
                        errors.add(where + "unknown feature " + tokens[2]);
                    }
                }
                case "send" -> request = List.of(tokens).subList(1, tokens.length);
                case "expect" -> {
                    final int arrow = List.of(tokens).indexOf("->");
                    request = List.of(tokens).subList(1, arrow < 0 ? tokens.length : arrow);
                }
                case "event" -> {
                    if (tokens.length >= 2) {
                        checkFields(api, where, tokens[1], List.of(tokens).subList(2, tokens.length), errors);
                    }
                }
                case "last", "increasing" -> {
                    if (tokens.length >= 3) {
                        laterFields.add(new String[] {where, tokens[2].split("=", 2)[0]});
                    }
                }
                default -> {
                }
            }

            if (request == null || request.isEmpty()) {
                continue;
            }

            if (request.get(0).equals("publish") && request.size() >= 3) {
                checkFields(api, where, request.get(2), request.subList(3, request.size()), errors);
            } else if (request.get(0).equals("queue") && request.size() >= 4) {
                for (final String type : request.get(3).split(",")) {
                    if (api.eventFields(type) == null) {
                        errors.add(where + "unknown event type " + type + " (no struct " + structName(type) + ")");
                    } else {
                        queueTypes.add(type);
                    }
                }
            }
        }

        for (final String[] later : laterFields) {
            if (queueTypes.stream().noneMatch(type -> api.eventFields(type).contains(later[1]))) {
                errors.add(later[0] + "unknown field " + later[1] + " of the types " + queueTypes);
            }
        }
    }

    // Checks the `field=value` tokens of an event of the type.
    private static void checkFields(final Api api, final String where, final String type, final List<String> tokens,
                                    final List<String> errors) {
        final Set<String> fields = api.eventFields(type);

        if (fields == null) {
            errors.add(where + "unknown event type " + type + " (no struct " + structName(type) + ")");
            return;
        }

        for (final String token : tokens) {
            final String field = token.split("=", 2)[0];

            if (!fields.contains(field)) {
                errors.add(where + "unknown field " + field + " of " + type + " (" + structName(type) + ")");
            }
        }
    }

    // The struct of an event type of the kit: TimeAndSale is dxfg_time_and_sale_t.
    private static String structName(final String type) {
        return "dxfg_" + type.replaceAll("(?<=[a-z0-9])([A-Z])", "_$1").toLowerCase() + "_t";
    }

    /** What the check needs of the API description. */
    private static final class Api {

        final Set<String> names = new TreeSet<>();
        final Map<String, String> deprecated = new LinkedHashMap<>(); // the name and what to use instead
        final Set<String> headers = new TreeSet<>();
        final Set<String> features = new TreeSet<>();
        final Map<String, Map<String, Object>> types = new LinkedHashMap<>();
        final Map<String, Set<String>> eventFields = new LinkedHashMap<>();
        final Set<String> functions = new TreeSet<>();
        final Map<String, List<String>> replacements = new LinkedHashMap<>(); // of the deprecated functions
        final String prefix; // of the current generation
        final String version;
        Api previous; // the description of the last release that had the older functions
        private Set<String> renamed;

        private Api(final String prefix, final String version) {
            this.prefix = prefix;
            this.version = version;
        }

        // The name of an older function in the current generation: dxfg_Schedule_getInstance ->
        // dxfg_v4_Schedule_getInstance, dxfg_v4_X -> dxfg_v5_X.
        String sameName(final String older) {
            final Matcher generation = GENERATION_PREFIX.matcher(older);
            return prefix + older.substring(generation.lookingAt() ? generation.end() : "dxfg_".length());
        }

        // A deprecated function of an older generation.
        boolean isOlderDeprecated(final String name) {
            return replacements.containsKey(name) && !name.startsWith(prefix);
        }

        // The older deprecated functions without a digit suffix whose name in the current generation is a function that
        // does not replace them: another overload, so a migration by the name calls another function.
        Set<String> renamed() {
            if (renamed == null) {
                renamed = new TreeSet<>();

                for (final Map.Entry<String, List<String>> entry : replacements.entrySet()) {
                    final String older = entry.getKey();
                    final String sameName = older.startsWith(prefix) ? null : sameName(older);

                    if (sameName != null && !Character.isDigit(older.charAt(older.length() - 1))
                            && functions.contains(sameName) && !entry.getValue().contains(sameName)) {
                        renamed.add(older);
                    }
                }
            }

            return renamed;
        }

        static Api read(final String prefix, final Path path, final Path previous) throws IOException {
            final Api api = read(prefix, path);
            api.previous = read(prefix, previous);
            return api;
        }

        @SuppressWarnings("unchecked")
        private static Api read(final String prefix, final Path path) throws IOException {
            final Map<String, Object> root =
                    (Map<String, Object>) new Json(Files.readString(path, StandardCharsets.UTF_8)).parse();
            final Api api = new Api(prefix, String.valueOf(root.get("sdk_version")));
            api.names.addAll(ATTRIBUTE_MACROS);

            for (final Object header : list(root, "headers")) {
                api.headers.add((String) ((Map<String, Object>) header).get("name"));
            }

            for (final Object feature : list(root, "features")) {
                api.features.add((String) feature);
            }

            for (final Object item : list(root, "functions")) {
                final Map<String, Object> function = (Map<String, Object>) item;
                final String name = (String) function.get("name");
                final Map<String, Object> deprecation = (Map<String, Object>) function.get("deprecated");
                api.names.add(name);
                api.functions.add(name);

                if (deprecation != null) {
                    final List<Object> replacements = (List<Object>) deprecation.get("replacements");
                    api.replacements.put(name, replacements == null ? List.of()
                            : replacements.stream().map(String::valueOf).toList());
                    api.deprecated.put(name, replacements == null || replacements.isEmpty()
                            ? String.valueOf(deprecation.get("message"))
                            : "use " + String.join(", ", replacements.stream().map(String::valueOf).toList()));
                }
            }

            for (final Object item : list(root, "types")) {
                final Map<String, Object> type = (Map<String, Object>) item;
                final String name = (String) type.get("name");
                api.names.add(name);
                api.types.put(name, type);

                for (final Object enumerator : list(type, "enumerators")) {
                    api.names.add((String) ((Map<String, Object>) enumerator).get("name"));
                }
            }

            for (final Object macro : list(root, "macros")) {
                api.names.add((String) ((Map<String, Object>) macro).get("name"));
            }

            return api;
        }

        // The flattened fields of the struct of an event type of the kit, or null if there is no such struct.
        Set<String> eventFields(final String type) {
            return eventFields.computeIfAbsent(type, key -> {
                final Map<String, Object> struct = resolve(structName(key));

                if (struct == null || !"struct".equals(struct.get("kind"))) {
                    return null;
                }

                final Set<String> fields = new LinkedHashSet<>();
                flatten(struct, fields, 0);
                return fields;
            });
        }

        @SuppressWarnings("unchecked")
        private void flatten(final Map<String, Object> struct, final Set<String> fields, final int depth) {
            for (final Object item : list(struct, "fields")) {
                final Map<String, Object> field = (Map<String, Object>) item;
                final String type = String.valueOf(field.get("type")).replace("const ", "").strip();
                final Map<String, Object> member = type.contains("*") ? null : resolve(type);

                if (member != null && "struct".equals(member.get("kind")) && depth < 16) {
                    flatten(member, fields, depth + 1);
                } else {
                    fields.add((String) field.get("name"));
                }
            }
        }

        // The type of the name, through its aliases; null if the description has none.
        private Map<String, Object> resolve(final String name) {
            Map<String, Object> type = types.get(name.replaceFirst("^struct ", ""));

            for (int i = 0; type != null && "alias".equals(type.get("kind")) && i < 16; i++) {
                type = types.get(String.valueOf(type.get("type")).replaceFirst("^struct ", ""));
            }

            return type;
        }

        @SuppressWarnings("unchecked")
        private static List<Object> list(final Map<String, Object> object, final String key) {
            final Object value = object.get(key);
            return value instanceof List<?> ? (List<Object>) value : List.of();
        }
    }

    /** A JSON parser: objects become maps, arrays lists, numbers longs or doubles. */
    private static final class Json {

        private final String text;
        private int position;

        Json(final String text) {
            this.text = text;
        }

        Object parse() {
            final Object value = value();
            skipWhitespace();

            if (position != text.length()) {
                throw error("the end of the text");
            }

            return value;
        }

        private Object value() {
            skipWhitespace();

            if (position >= text.length()) {
                throw error("a value");
            }

            final char c = text.charAt(position);

            if (c == '{') {
                final Map<String, Object> object = new LinkedHashMap<>();
                position++;
                skipWhitespace();

                if (peek('}')) {
                    return object;
                }

                do {
                    skipWhitespace();
                    final String key = string();
                    skipWhitespace();
                    expect(':');
                    object.put(key, value());
                    skipWhitespace();
                } while (peek(','));

                expect('}');
                return object;
            }

            if (c == '[') {
                final List<Object> array = new ArrayList<>();
                position++;
                skipWhitespace();

                if (peek(']')) {
                    return array;
                }

                do {
                    array.add(value());
                    skipWhitespace();
                } while (peek(','));

                expect(']');
                return array;
            }

            if (c == '"') {
                return string();
            }

            for (final String literal : new String[] {"true", "false", "null"}) {
                if (text.startsWith(literal, position)) {
                    position += literal.length();
                    return literal.equals("null") ? null : Boolean.valueOf(literal);
                }
            }

            final int start = position;

            while (position < text.length() && "+-.0123456789eE".indexOf(text.charAt(position)) >= 0) {
                position++;
            }

            if (start == position) {
                throw error("a value");
            }

            final String number = text.substring(start, position);
            return number.matches("-?\\d+") ? (Object) Long.parseLong(number) : (Object) Double.parseDouble(number);
        }

        private String string() {
            expect('"');
            final StringBuilder builder = new StringBuilder();

            while (position < text.length() && text.charAt(position) != '"') {
                char c = text.charAt(position++);

                if (c == '\\') {
                    if (position >= text.length()) {
                        throw error("an escape");
                    }

                    c = text.charAt(position++);

                    switch (c) {
                        case 'b' -> builder.append('\b');
                        case 'f' -> builder.append('\f');
                        case 'n' -> builder.append('\n');
                        case 'r' -> builder.append('\r');
                        case 't' -> builder.append('\t');
                        case 'u' -> {
                            if (position + 4 > text.length()) {
                                throw error("four hex digits");
                            }

                            builder.append((char) Integer.parseInt(text.substring(position, position + 4), 16));
                            position += 4;
                        }
                        default -> builder.append(c);
                    }
                } else {
                    builder.append(c);
                }
            }

            expect('"');
            return builder.toString();
        }

        private void skipWhitespace() {
            while (position < text.length() && Character.isWhitespace(text.charAt(position))) {
                position++;
            }
        }

        private boolean peek(final char c) {
            if (position < text.length() && text.charAt(position) == c) {
                position++;
                return true;
            }

            return false;
        }

        private void expect(final char c) {
            if (!peek(c)) {
                throw error("'" + c + "'");
            }
        }

        private IllegalArgumentException error(final String expected) {
            return new IllegalArgumentException("JSON: expected " + expected + " at " + position);
        }
    }
}
