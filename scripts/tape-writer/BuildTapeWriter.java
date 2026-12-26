// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.attribute.PosixFilePermissions;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;
import java.util.TreeSet;
import java.util.function.Consumer;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.stream.Stream;

/**
 * Builds the tape writer (src/main/cpp/tape and its generated scheme tables) into a static library that the native
 * image links, before native-image runs, and checks the exports of the built library. It is called from Maven on every
 * platform, so the build needs no CMake.
 *
 * <p>The writer uses no part of the C++ runtime library: no exceptions, no RTTI, no operator new, no standard library
 * that is not header-only; it calls the C runtime and the system only. So the SDK library needs no C++ runtime it did
 * not need before (Windows: no msvcp140.dll; Linux: no libstdc++; macOS: no libc++), and the static library of the SDK
 * stays one library for any C runtime of the application. The build checks it: an object of the writer that refers to
 * a C++ runtime symbol, or on Windows names the C++ standard library as a default library, fails the build.
 *
 * <p>{@code build} writes to the output directory:
 * <ul>
 *   <li>Windows: {@code dxfg_v4_tape_md.lib} (/MD, the default DLL) and {@code dxfg_v4_tape_mt.lib} (/MT, the DLL with
 *   the static C runtime and the static library of the SDK); the image link takes the whole archive
 *   ({@code /WHOLEARCHIVE}), and the /EXPORT directives of the objects export the functions;</li>
 *   <li>Linux and macOS: {@code libdxfg_v4_tape.a} and {@code cc}, the C compiler of native-image
 *   ({@code -H:CCompilerPath}): it runs the compiler of the system with the arguments of native-image (on macOS with
 *   {@code -arch} of the image first), except for the link of the image, where it adds the writer functions to the
 *   export list of native-image and the archive to the link. So the exports keep their form (on Linux one anonymous
 *   version script, no symbol versions);</li>
 *   <li>iOS and the simulator: {@code libdxfg_v4_tape.a} (arm64 for iOS; arm64 and x86_64 for the simulator, one fat
 *   archive), which the iOS archives of the SDK carry next to the image object: native-image links nothing there, the
 *   application links the image object with the libraries (see jre-ios/build.py). Network parts are not supported on
 *   iOS (DXFG_TAPE_NO_NETWORK, which net_socket.hpp defines there);</li>
 *   <li>{@code exports.txt}: the writer functions, one per line (the ones of src/main/c/api/dxfg_v4_qtp_writer.h and
 *   of the deprecated src/main/c/api/dxfg_v4_tape.h).</li>
 * </ul>
 *
 * <p>{@code check} fails the build unless the library exports every writer function and every function of the header
 * that native-image generates, exports no internal symbol of the writer and needs no C++ runtime library; on Linux,
 * its exports have no symbol versions either (an application linked against it would then need those versions from
 * every later SDK) and every symbol that it needs is defined by one of its libraries. With {@code allowed} as the C++
 * runtime argument, the library may need the C++ runtime: the image itself needs it then (the G1 GC of Oracle GraalVM
 * links libstdc++ on Linux and libc++ on macOS), and the writer still adds none, since {@code build} checks its
 * objects. On iOS and the simulator, where there is no linked library, {@code check} takes the writer archive instead:
 * every architecture of it defines every writer function and no other dxfg_ function, its zlib objects define only
 * names with the dxfg_z_ prefix, and it needs no C++ runtime symbol
 * ({@code jre-ios/build.py check} then links the image object with it, as an application does).
 *
 * <p>Usage:
 * <pre>
 * java BuildTapeWriter.java build &lt;platform&gt; &lt;project directory&gt; &lt;generated scheme .cpp&gt; &lt;output directory&gt;
 *     [&lt;minimum macOS or iOS version&gt;]
 * java BuildTapeWriter.java check &lt;platform&gt; &lt;library&gt; &lt;generated header of the image&gt; &lt;exports.txt&gt;
 *     [forbidden|allowed (the C++ runtime, forbidden by default)]
 * java BuildTapeWriter.java --self-test
 * </pre>
 * {@code --self-test} runs the parsers of the tool output and the rules of {@code build} and {@code check} on samples
 * of every platform: each broken sample must fail, each clean one pass.
 * The platform is windows, linux, macos (osx as os-maven-plugin names it), ios or ios-simulator; the minimum iOS
 * version is required for the last two. The compiler is cl.exe on Windows (from PATH, else from the vcvars64.bat of
 * the Visual Studio that vswhere finds), the clang of the iOS SDK for iOS ({@code xcrun --sdk iphoneos|iphonesimulator
 * clang -target ... -isysroot ...}), else {@code $TAPE_WRITER_CXX}, the newest devtoolset g++ of Oracle Linux 7 (its
 * system g++ 4.8 has no C++17), or {@code c++}.
 */
public final class BuildTapeWriter {

    private static final Pattern DECLARATION = Pattern.compile("\\b(dxfg_v4_(?:qtp|tape)_\\w+)\\s*\\(");
    private static final Pattern FUNCTION = Pattern.compile("\\b(dxfg_\\w+)\\s*\\(");
    private static final Pattern COMMENTS = Pattern.compile("/\\*.*?\\*/|//[^\\n]*", Pattern.DOTALL);
    // The deflate side of zlib (src/main/cpp/tape/zlib), which compresses the .gz and .zip tapes.
    private static final List<String> ZLIB_SOURCES = List.of("adler32.c", "crc32.c", "deflate.c", "trees.c",
            "zutil.c");

    // C++ runtime symbols an object must not need. ELF and Mach-O (with or without the leading underscore): mangled
    // names (operator new, std::), the C++ ABI (__cxa_*, __gxx_personality_*) and the unwinder of exceptions.
    private static final Pattern UNIX_CXX_RUNTIME = Pattern.compile("^_?(_Z|__cxa_|__gxx_|_Unwind_).*");
    // MSVC: mangled names (operator new is ??2@..., std:: functions are ?...@std@@...) and the exception helpers.
    private static final Pattern WINDOWS_CXX_RUNTIME = Pattern.compile("^(\\?.*|__CxxFrameHandler.*|_CxxThrowException|"
            + "__std_.*|__RTDynamicCast|__RTtypeid)$");
    // MSVC: the C++ standard library as a default library.
    private static final Pattern WINDOWS_CXX_LIBRARY = Pattern.compile("(?i)/DEFAULTLIB:\"?(msvcprt?d?|libcpmtd?)\\b");
    // The internal symbols of the writer (namespace dxfg::tape), which the library must not export. Itanium names (ELF;
    // Mach-O with one more leading underscore): functions _ZN4dxfg4tape..., const member functions _ZNK4dxfg4tape...,
    // local statics _ZZN4dxfg4tape..., vtables _ZTVN4dxfg4tape.... MSVC names: ?function@tape@dxfg@@...,
    // ?method@Class@tape@dxfg@@..., constructors and destructors ??0Class@tape@dxfg@@... and ??1Class@tape@dxfg@@....
    private static final Pattern ITANIUM_WRITER_INTERNAL = Pattern.compile("^_?_Z.*4dxfg4tape.*");
    private static final Pattern MSVC_WRITER_INTERNAL = Pattern.compile("^\\?.*@tape@dxfg@@.*");
    // A line of dumpbin /exports: ordinal, hint, RVA, name.
    private static final Pattern WINDOWS_EXPORT = Pattern.compile("^\\s+\\d+\\s+[0-9A-Fa-f]+\\s+[0-9A-Fa-f]{8}\\s+(\\S+)");
    // ldd -r: "undefined symbol: name (library)" or "symbol name, version V not defined in file F ...".
    private static final Pattern LINUX_UNRESOLVED = Pattern.compile("(?m)^(?:undefined symbol: |symbol )([^\\s,]+)");
    // The C++ runtime libraries that the library must not need.
    private static final Pattern CXX_LIBRARY = Pattern.compile("(?i)(libstdc\\+\\+|libc\\+\\+|msvcp\\d+)");
    // The member of an archive that nm names before its symbols: "path/libdxfg_v4_tape.a(writer.o):".
    private static final Pattern ARCHIVE_MEMBER = Pattern.compile("\\(([^()]+\\.o)\\)[^()]*(\\([^()]*\\))?:$");
    // The minimum iOS version of the arm64 simulator, the first one that has it (SIMULATOR_ARM64_MIN_VERSION of
    // jre-ios/build.py).
    private static final String SIMULATOR_ARM64_MIN_VERSION = "14.0";

    private BuildTapeWriter() {
    }

    public static void main(final String[] args) throws IOException, InterruptedException {
        if (args.length >= 5 && args[0].equals("build")) {
            build(platform(args[1]), Path.of(args[2]).toAbsolutePath(), Path.of(args[3]).toAbsolutePath(),
                    Path.of(args[4]).toAbsolutePath(), args.length > 5 ? args[5].trim() : "");
        } else if ((args.length == 5 || args.length == 6) && args[0].equals("check")) {
            check(platform(args[1]), Path.of(args[2]).toAbsolutePath(), Path.of(args[3]).toAbsolutePath(),
                    Path.of(args[4]).toAbsolutePath(), cxxRuntimeAllowed(args.length > 5 ? args[5].trim() : ""));
        } else if (args.length == 1 && args[0].equals("--self-test")) {
            selfTest();
        } else {
            System.err.println("Usage: java BuildTapeWriter.java build <platform> <project directory> "
                    + "<generated scheme .cpp> <output directory> [<minimum macOS or iOS version>]");
            System.err.println("       java BuildTapeWriter.java check <platform> <library> "
                    + "<generated header of the image> <exports.txt> [forbidden|allowed]");
            System.err.println("       java BuildTapeWriter.java --self-test");
            System.exit(2);
        }
    }

    /**
     * Returns the architecture of the macOS image, as {@code clang -arch} names it: the one of this JVM, which is the
     * JVM of native-image (pom.xml runs this tool with the same {@code java.home}), x86_64 under Rosetta. The objects
     * of the writer and every call of the compiler of native-image get it as {@code -arch}, so the target does not
     * depend on the slice that the universal {@code cc} runs as: a Rosetta agent once ran it as arm64 under an x86_64
     * JVM, and native-image failed its check of the toolchain ("Darwin native toolchain (arm64) implies native-image
     * target architecture ... AArch64 but configured native-image target architecture is ... AMD64").
     */
    private static String macosArch() {
        final String arch = System.getProperty("os.arch");

        return switch (arch) {
            case "x86_64", "amd64" -> "x86_64";
            case "aarch64", "arm64" -> "arm64";
            default -> {
                fail("unknown macOS architecture " + arch + ": x86_64 or aarch64");
                yield arch;
            }
        };
    }

    private static String platform(final String name) {
        return switch (name) {
            case "windows", "linux", "macos", "ios", "ios-simulator" -> name;
            case "osx" -> "macos";
            default -> {
                fail("unknown platform " + name + ": windows, linux, macos, ios or ios-simulator");
                yield name;
            }
        };
    }

    private static boolean ios(final String platform) {
        return platform.equals("ios") || platform.equals("ios-simulator");
    }

    /**
     * The slices of the writer archive for iOS or the simulator, as jre-ios/build.py builds its libraries (SLICES): the
     * SDK, the architecture and the target of clang, which also declares the platform and the minimum version of the
     * objects (LC_BUILD_VERSION), so the linker of the application checks them.
     */
    private record IosSlice(String sdk, String arch, String target) {
    }

    private static List<IosSlice> iosSlices(final String platform, final String minimum) {
        if (!minimum.matches("\\d+\\.\\d+")) {
            fail("the minimum iOS version of " + platform + " is '" + minimum + "', expected <major>.<minor>");
        }

        if (platform.equals("ios")) {
            return List.of(new IosSlice("iphoneos", "arm64", "arm64-apple-ios" + minimum));
        }

        final String[] version = minimum.split("\\.");
        final String arm64Minimum = Integer.parseInt(version[0]) < 14 ? SIMULATOR_ARM64_MIN_VERSION : minimum;

        return List.of(new IosSlice("iphonesimulator", "arm64", "arm64-apple-ios" + arm64Minimum + "-simulator"),
                new IosSlice("iphonesimulator", "x86_64", "x86_64-apple-ios" + minimum + "-simulator"));
    }

    private static List<String> iosArchitectures(final String platform) {
        return platform.equals("ios") ? List.of("arm64") : List.of("arm64", "x86_64");
    }

    // The C++ runtime argument of check: forbidden (also empty, the default) or allowed.
    private static boolean cxxRuntimeAllowed(final String value) {
        return switch (value) {
            case "", "forbidden" -> false;
            case "allowed" -> true;
            default -> {
                fail("unknown C++ runtime argument " + value + ": forbidden or allowed");
                yield false;
            }
        };
    }

    private static void build(
            final String platform,
            final Path project,
            final Path scheme,
            final Path output,
            final String minimum
    ) throws IOException, InterruptedException {
        final Path sourceDirectory = project.resolve("src/main/cpp/tape");
        final Path apiDirectory = project.resolve("src/main/c/api");
        final List<Path> sources = new ArrayList<>();

        try (Stream<Path> files = Files.list(sourceDirectory)) {
            files.filter(file -> file.toString().endsWith(".cpp")).sorted().forEach(sources::add);
        }

        sources.add(scheme);
        final List<Path> zlibSources = ZLIB_SOURCES.stream().map(sourceDirectory.resolve("zlib")::resolve).toList();
        Files.createDirectories(output);

        final Set<String> exports = exports(apiDirectory.resolve("dxfg_v4_qtp_writer.h"));
        exports.addAll(exports(apiDirectory.resolve("dxfg_v4_tape.h")));
        Files.writeString(output.resolve("exports.txt"), String.join("\n", exports) + "\n", StandardCharsets.UTF_8);
        final List<String> extra = new ArrayList<>();

        if (platform.equals("macos")) {
            // The objects of the writer get the architecture of the image and the minimum macOS version of the
            // library, else the linker warns of them.
            extra.addAll(List.of("-arch", macosArch()));

            if (!minimum.isEmpty()) {
                extra.add("-mmacosx-version-min=" + minimum);
            }
        }

        if (platform.equals("linux") && System.getProperty("os.arch").equals("aarch64")) {
            // GCC 10 and later replace the atomic operations by calls of __aarch64_* functions of their own libgcc.a.
            // The gcc that links the image may be older (4.8 on Oracle Linux 7) and have none, which would leave them
            // undefined in the library.
            extra.add("-mno-outline-atomics");
        }

        if (platform.equals("windows")) {
            final Map<String, String> environment = msvcEnvironment();
            buildWindows(environment, "md", "/MD", sources, zlibSources, sourceDirectory, apiDirectory, output, exports,
                    extra);
            buildWindows(environment, "mt", "/MT", sources, zlibSources, sourceDirectory, apiDirectory, output, exports,
                    extra);
        } else if (ios(platform)) {
            buildIos(platform, minimum, sources, zlibSources, sourceDirectory, apiDirectory, output, exports);
        } else {
            final Path archive = buildUnix(platform, sources, zlibSources, sourceDirectory, apiDirectory, output,
                    exports, extra);
            writeCompilerWrapper(platform, output, archive, exports);
        }

        System.out.println("[INFO] The tape writer (" + exports.size() + " functions) for " + platform + ": " + output);
    }

    private static void check(
            final String platform,
            final Path library,
            final Path header,
            final Path exportsFile,
            final boolean cxxRuntimeAllowed
    ) throws IOException, InterruptedException {
        final Set<String> writer = new TreeSet<>(Files.readAllLines(exportsFile, StandardCharsets.UTF_8).stream()
                .map(String::trim).filter(line -> !line.isEmpty()).toList());
        final Set<String> entryPoints = new TreeSet<>();
        final Matcher matcher = FUNCTION.matcher(
                COMMENTS.matcher(Files.readString(header, StandardCharsets.UTF_8)).replaceAll(" "));

        while (matcher.find()) {
            entryPoints.add(matcher.group(1));
        }

        if (entryPoints.isEmpty()) {
            fail("no dxfg_ function is declared in " + header);
        }

        for (final String name : writer) {
            if (entryPoints.contains(name)) {
                fail(name + " is both a writer function and an entry point of the image (" + header + ")");
            }
        }

        final Set<String> exported = new TreeSet<>();
        final List<String> problems = new ArrayList<>();
        // The C++ runtime rules write here; when the runtime is allowed, what they find is not a problem.
        final List<String> runtimeProblems = cxxRuntimeAllowed ? new ArrayList<>() : problems;

        if (ios(platform)) {
            checkIos(platform, library, writer, problems, runtimeProblems, cxxRuntimeAllowed);
            return;
        }

        switch (platform) {
            case "windows" -> {
                final Map<String, String> environment = msvcEnvironment();
                exported.addAll(windowsExports(run(environment, List.of("dumpbin.exe", "/nologo", "/exports",
                        library.toString()))));
                dependencies(run(environment, List.of("dumpbin.exe", "/nologo", "/dependents", library.toString())),
                        runtimeProblems);
            }
            case "linux" -> {
                final Map<String, String> environment = System.getenv();
                linuxSymbols(run(environment, List.of("readelf", "-W", "--dyn-syms", library.toString())), exported,
                        problems, runtimeProblems);
                linuxSections(run(environment, List.of("readelf", "-W", "-S", library.toString())), problems);
                dependencies(run(environment, List.of("readelf", "-d", library.toString())), runtimeProblems);
                unresolvedSymbols(run(environment, List.of("ldd", "-r", library.toString())), problems,
                        runtimeProblems);
            }
            default -> {
                final Map<String, String> environment = System.getenv();
                exported.addAll(macosExports(run(environment, List.of("nm", "-gU", library.toString()))));
                dependencies(run(environment, List.of("otool", "-L", library.toString())), runtimeProblems);
            }
        }

        exportProblems(writer, entryPoints, exported, problems);

        if (!problems.isEmpty()) {
            problems.forEach(problem -> System.err.println("ERROR: " + library.getFileName() + " " + problem));
            System.exit(1);
        }

        if (cxxRuntimeAllowed) {
            runtimeProblems.forEach(problem -> System.out.println("[INFO] " + library.getFileName() + " " + problem
                    + " (allowed: the image needs it)"));
        }

        System.out.println("[INFO] " + library.getFileName() + " exports the " + writer.size() + " writer functions and "
                + "the " + entryPoints.size() + " entry points, no internal symbol of the writer, and "
                + (cxxRuntimeAllowed ? "may need the C++ runtime of the image" : "needs no C++ runtime library"));
    }

    // The writer archive for iOS or the simulator: there is no linked library to check, so the rules of the build run
    // on the archive itself, per architecture.
    private static void checkIos(
            final String platform,
            final Path archive,
            final Set<String> writer,
            final List<String> problems,
            final List<String> runtimeProblems,
            final boolean cxxRuntimeAllowed
    ) throws IOException, InterruptedException {
        final Map<String, String> environment = System.getenv();
        final List<String> architectures = iosArchitectures(platform);
        final Set<String> found = new TreeSet<>(List.of(run(environment, List.of("xcrun", "lipo", "-archs",
                archive.toString())).trim().split("\\s+")));

        if (!found.equals(new TreeSet<>(architectures))) {
            problems.add("has the architectures " + found + ", expected " + architectures);
        } else {
            for (final String arch : architectures) {
                archiveProblems(arch, writer, run(environment, List.of("nm", "-arch", arch, "-g", archive.toString())),
                        problems, runtimeProblems);
            }
        }

        if (!problems.isEmpty()) {
            problems.forEach(problem -> System.err.println("ERROR: " + archive.getFileName() + " " + problem));
            System.exit(1);
        }

        if (cxxRuntimeAllowed) {
            runtimeProblems.forEach(problem -> System.out.println("[INFO] " + archive.getFileName() + " " + problem
                    + " (allowed)"));
        }

        System.out.println("[INFO] " + archive.getFileName() + " (" + platform + ": " + String.join(", ", architectures)
                + ") defines the " + writer.size() + " writer functions and no other dxfg_ function, its zlib has the "
                + "dxfg_z_ prefix, and it " + (cxxRuntimeAllowed ? "may need" : "needs no") + " C++ runtime symbol");
    }

    // The parsers and rules below take the text of the tools, so that the self-test runs them on samples.

    // nm -arch <arch> -g of the writer archive for iOS (Mach-O names have a leading underscore): the defined names by
    // member, the undefined ones. Every writer function is defined and no other dxfg_ function is, the zlib objects
    // (zlib-*.o) define only prefixed names, and no undefined symbol that the archive itself does not define belongs to
    // the C++ runtime.
    private static void archiveProblems(
            final String arch,
            final Set<String> writer,
            final String text,
            final List<String> problems,
            final List<String> runtimeProblems
    ) {
        final Map<String, Set<String>> definedByMember = new TreeMap<>();
        final Set<String> undefined = new TreeSet<>();
        String member = "";

        for (final String line : text.split("\\R")) {
            final String trimmed = line.trim();
            final Matcher header = ARCHIVE_MEMBER.matcher(trimmed);

            if (trimmed.isEmpty()) {
                continue;
            } else if (header.find()) {
                member = header.group(1);
                continue;
            }

            final String[] parts = trimmed.split("\\s+");

            if (parts.length == 3) {
                definedByMember.computeIfAbsent(member, key -> new TreeSet<>()).add(parts[2]);
            } else if (parts.length == 2 && parts[0].matches("[Uwv]")) {
                undefined.add(parts[1]);
            }
        }

        final Set<String> defined = new TreeSet<>();
        definedByMember.values().forEach(defined::addAll);
        final Set<String> names = new TreeSet<>();
        defined.forEach(name -> names.add(name.replaceFirst("^_", "")));

        for (final String name : writer) {
            if (!names.contains(name)) {
                problems.add(arch + ": does not define the writer function " + name);
            }
        }

        for (final String name : names) {
            if (name.startsWith("dxfg_") && !name.startsWith("dxfg_z_") && !writer.contains(name)) {
                problems.add(arch + ": defines " + name + ", which the writer headers do not declare");
            }
        }

        if (definedByMember.keySet().stream().noneMatch(name -> name.startsWith("zlib-"))) {
            problems.add(arch + ": has no object of zlib (zlib-*.o)");
        }

        definedByMember.forEach((name, symbols) -> {
            if (name.startsWith("zlib-")) {
                unprefixedZlibNames(symbols, true).forEach(symbol -> problems.add(arch + ": " + name
                        + " (zlib) defines the global name " + symbol + " without the dxfg_z_ prefix"));
            }
        });
        runtimeSymbols(undefined, defined, UNIX_CXX_RUNTIME).forEach(symbol -> runtimeProblems.add(arch
                + ": needs the C++ runtime symbol " + symbol));
    }

    // The names that dumpbin /exports lists.
    private static Set<String> windowsExports(final String text) {
        final Set<String> exported = new TreeSet<>();

        for (final String line : text.split("\\R")) {
            final Matcher name = WINDOWS_EXPORT.matcher(line);

            if (name.find()) {
                exported.add(name.group(1));
            }
        }

        return exported;
    }

    // readelf -W --dyn-syms: the defined symbols are the exports, none with a symbol version; no undefined symbol of the
    // C++ runtime (GLIBCXX_*, CXXABI_* versions of libstdc++), which goes to runtimeProblems.
    private static void linuxSymbols(
            final String text,
            final Set<String> exported,
            final List<String> problems,
            final List<String> runtimeProblems
    ) {
        for (final String line : text.split("\\R")) {
            final String[] parts = line.trim().split("\\s+");

            if (parts.length < 8 || !parts[0].endsWith(":")) {
                continue;
            }

            final String name = parts[7];

            if (parts[6].equals("UND")) {
                if (name.contains("@GLIBCXX") || name.contains("@CXXABI")) {
                    runtimeProblems.add("needs the C++ runtime symbol " + name);
                }
            } else if (name.contains("@")) {
                problems.add("exports " + name + " with a symbol version");
            } else {
                exported.add(name);
            }
        }
    }

    // readelf -W -S: no section of symbol version definitions.
    private static void linuxSections(final String text, final List<String> problems) {
        if (text.contains(".gnu.version_d")) {
            problems.add("defines symbol versions (.gnu.version_d)");
        }
    }

    // ldd -r: every symbol that the library needs is defined by it or by a library that it loads. The link of a shared
    // library does not check that, and an application could then neither link with the library nor call the symbol. A
    // symbol of the C++ runtime goes to runtimeProblems: the build system may have an older libstdc++ than the image
    // needs (the G1 GC needs _ZdlPvm of GCC 5, Oracle Linux 7 has the libstdc++ of GCC 4.8).
    private static void unresolvedSymbols(
            final String text,
            final List<String> problems,
            final List<String> runtimeProblems
    ) {
        final Matcher matcher = LINUX_UNRESOLVED.matcher(text);

        while (matcher.find()) {
            final String name = matcher.group(1);

            (UNIX_CXX_RUNTIME.matcher(name).matches() ? runtimeProblems : problems).add("needs the symbol " + name
                    + ", which none of its libraries defines");
        }
    }

    // nm -gU (macOS): address, type, name with the leading underscore of Mach-O.
    private static Set<String> macosExports(final String text) {
        final Set<String> exported = new TreeSet<>();

        for (final String line : text.split("\\R")) {
            final String[] parts = line.trim().split("\\s+");

            if (parts.length == 3) {
                exported.add(parts[2].replaceFirst("^_", ""));
            }
        }

        return exported;
    }

    // The libraries that the library loads (dumpbin /dependents, readelf -d, otool -L): none of the C++ runtime.
    private static void dependencies(final String text, final List<String> problems) {
        final Matcher matcher = CXX_LIBRARY.matcher(text);

        if (matcher.find()) {
            problems.add("needs the C++ runtime library " + matcher.group(1));
        }
    }

    // Every writer function and every entry point is exported, no internal symbol of the writer is.
    private static void exportProblems(
            final Set<String> writer,
            final Set<String> entryPoints,
            final Set<String> exported,
            final List<String> problems
    ) {
        for (final String name : writer) {
            if (!exported.contains(name)) {
                problems.add("does not export the writer function " + name);
            }
        }

        for (final String name : entryPoints) {
            if (!exported.contains(name)) {
                problems.add("does not export the entry point " + name);
            }
        }

        for (final String name : exported) {
            if (ITANIUM_WRITER_INTERNAL.matcher(name).matches() || MSVC_WRITER_INTERNAL.matcher(name).matches()) {
                problems.add("exports the internal symbol " + name + " of the writer");
            }
        }
    }

    // dumpbin /symbols of an object: the external symbols, undefined (UNDEF) or defined (in a section).
    private static void windowsSymbols(final String text, final Set<String> defined, final Set<String> undefined) {
        for (final String line : text.split("\\R")) {
            final int bar = line.indexOf("| ");

            if (bar < 0 || !line.contains(" External ")) {
                continue;
            }

            final String name = line.substring(bar + 2).trim().split("\\s")[0];
            (line.contains(" UNDEF ") ? undefined : defined).add(name);
        }
    }

    // nm -u of an object: "U name", weak ones "w name" or "v name" (some nm print the name alone).
    private static Set<String> nmUndefined(final String text) {
        final Set<String> undefined = new TreeSet<>();

        for (final String line : text.split("\\R")) {
            final String symbol = line.replaceFirst("^\\s*[Uwv]\\s+", "").trim();

            if (!symbol.isEmpty()) {
                undefined.add(symbol);
            }
        }

        return undefined;
    }

    // nm -g --defined-only of an object: address, type, name.
    private static Set<String> nmDefined(final String text) {
        final Set<String> defined = new TreeSet<>();

        for (final String line : text.split("\\R")) {
            final String[] parts = line.trim().split("\\s+");

            if (parts.length == 3) {
                defined.add(parts[2]);
            }
        }

        return defined;
    }

    // The undefined symbols that no object of the writer defines and that belong to the C++ runtime.
    private static List<String> runtimeSymbols(
            final Set<String> undefined,
            final Set<String> defined,
            final Pattern runtime
    ) {
        return new TreeSet<>(undefined).stream()
                .filter(name -> !defined.contains(name) && runtime.matcher(name).matches()).toList();
    }

    // The C++ standard library that the directives of an object (dumpbin /directives) name as a default library.
    private static String cxxLibrary(final String directives) {
        final Matcher library = WINDOWS_CXX_LIBRARY.matcher(directives);

        return library.find() ? library.group(1) : null;
    }

    // The writer functions that the header declares, in the order of the names.
    private static Set<String> exports(final Path header) throws IOException {
        final String text = COMMENTS.matcher(Files.readString(header, StandardCharsets.UTF_8)).replaceAll(" ");
        final Set<String> names = new TreeSet<>();
        final Matcher matcher = DECLARATION.matcher(text);

        while (matcher.find()) {
            names.add(matcher.group(1));
        }

        if (names.isEmpty()) {
            fail("no writer function is declared in " + header);
        }

        return names;
    }

    private static void buildWindows(
            final Map<String, String> environment,
            final String flavor,
            final String runtime,
            final List<Path> sources,
            final List<Path> zlibSources,
            final Path sourceDirectory,
            final Path apiDirectory,
            final Path output,
            final Set<String> exports,
            final List<String> extra
    ) throws IOException, InterruptedException {
        final Path objects = clean(output.resolve(flavor));
        final List<String> compile = new ArrayList<>(List.of("cl.exe", "/nologo", "/c", "/std:c++17", "/O2", "/W4",
                "/WX", "/permissive-", "/utf-8", runtime, "/EHs-c-", "/GR-", "/D_HAS_EXCEPTIONS=0",
                "/Zc:threadSafeInit-", "/Z7", "/I" + sourceDirectory, "/I" + apiDirectory, "/Fo" + objects + "\\"));
        compile.addAll(extra);
        sources.forEach(source -> compile.add(source.toString()));
        run(environment, compile);

        // zlib is C, built as its own build files build it, with its global names prefixed (dxfg_z_), into objects of
        // its own directory: their names must not collide with those of the writer.
        final Path zlibObjects = clean(output.resolve(flavor + "-zlib"));
        final List<String> compileZlib = new ArrayList<>(List.of("cl.exe", "/nologo", "/c", "/O2", "/W3", runtime,
                "/Z7", "/DZ_PREFIX", "/D_CRT_SECURE_NO_DEPRECATE", "/D_CRT_NONSTDC_NO_DEPRECATE",
                "/Fo" + zlibObjects + "\\"));
        zlibSources.forEach(source -> compileZlib.add(source.toString()));
        run(environment, compileZlib);

        final List<Path> zlibObjectFiles = list(zlibObjects, ".obj");
        final List<Path> objectFiles = new ArrayList<>(list(objects, ".obj"));
        objectFiles.addAll(zlibObjectFiles);
        final Set<String> defined = new TreeSet<>();
        final Map<String, Path> undefined = new HashMap<>();

        for (final Path object : objectFiles) {
            final Set<String> objectUndefined = new TreeSet<>();
            final Set<String> objectDefined = new TreeSet<>();
            windowsSymbols(run(environment, List.of("dumpbin.exe", "/nologo", "/symbols", object.toString())),
                    objectDefined, objectUndefined);
            defined.addAll(objectDefined);
            objectUndefined.forEach(name -> undefined.putIfAbsent(name, object));

            if (zlibObjectFiles.contains(object)) {
                checkZlibNames(objectDefined, object, false);
            }

            final String library = cxxLibrary(run(environment,
                    List.of("dumpbin.exe", "/nologo", "/directives", object.toString())));

            if (library != null) {
                fail(object.getFileName() + " (" + runtime + ") names the C++ standard library " + library
                        + ": the writer may use the C runtime and Win32 only");
            }
        }

        checkRuntime(undefined, defined, WINDOWS_CXX_RUNTIME, runtime);
        checkDefined(exports, defined, runtime);
        final Path archive = output.resolve("dxfg_v4_tape_" + flavor + ".lib");
        final List<String> lib = new ArrayList<>(List.of("lib.exe", "/nologo", "/MACHINE:X64", "/OUT:" + archive));
        objectFiles.forEach(object -> lib.add(object.toString()));
        run(environment, lib);
    }

    private static Path buildUnix(
            final String platform,
            final List<Path> sources,
            final List<Path> zlibSources,
            final Path sourceDirectory,
            final Path apiDirectory,
            final Path output,
            final Set<String> exports,
            final List<String> extra
    ) throws IOException, InterruptedException {
        final String compiler = unixCompiler();
        System.out.println("The C++17 compiler of the tape writer: " + compiler + " (TAPE_WRITER_CXX sets another one;"
                + " on Oracle Linux 7 it is g++ of devtoolset-10-gcc-c++, the system g++ 4.8 has no C++17)");
        final List<Path> objectFiles = compileUnix(platform, List.of(compiler), sources, zlibSources, sourceDirectory,
                apiDirectory, output.resolve("obj"), exports, extra, platform.equals("macos"));
        final Path archive = output.resolve("libdxfg_v4_tape.a");
        Files.deleteIfExists(archive);
        final List<String> ar = new ArrayList<>(List.of("ar", "rcs", archive.toString()));
        objectFiles.forEach(object -> ar.add(object.toString()));
        run(System.getenv(), ar);
        return archive;
    }

    // The writer archive for iOS or the simulator: one archive per slice (xcrun libtool, as jre-ios/build.py makes its
    // libraries), then one fat archive of them for the simulator.
    private static void buildIos(
            final String platform,
            final String minimum,
            final List<Path> sources,
            final List<Path> zlibSources,
            final Path sourceDirectory,
            final Path apiDirectory,
            final Path output,
            final Set<String> exports
    ) throws IOException, InterruptedException {
        final Map<String, String> environment = System.getenv();
        final List<String> sliceArchives = new ArrayList<>();

        for (final IosSlice slice : iosSlices(platform, minimum)) {
            final String sysroot = run(environment, List.of("xcrun", "--sdk", slice.sdk(), "--show-sdk-path")).trim();
            final List<String> compiler = List.of("xcrun", "--sdk", slice.sdk(), "clang");
            System.out.println("The tape writer for " + platform + " " + slice.arch() + ": "
                    + String.join(" ", compiler) + " -target " + slice.target() + " -isysroot " + sysroot);
            final List<Path> objectFiles = compileUnix(platform + " " + slice.arch(), compiler, sources, zlibSources,
                    sourceDirectory, apiDirectory, output.resolve("obj-" + slice.arch()), exports,
                    List.of("-target", slice.target(), "-isysroot", sysroot), true);
            final Path sliceArchive = output.resolve("libdxfg_v4_tape-" + slice.arch() + ".a");
            Files.deleteIfExists(sliceArchive);
            final List<String> libtool = new ArrayList<>(List.of("xcrun", "libtool", "-static",
                    "-no_warning_for_no_symbols", "-o", sliceArchive.toString()));
            objectFiles.forEach(object -> libtool.add(object.toString()));
            run(environment, libtool);
            sliceArchives.add(sliceArchive.toString());
        }

        final Path archive = output.resolve("libdxfg_v4_tape.a");
        Files.deleteIfExists(archive);
        final List<String> lipo = new ArrayList<>(List.of("xcrun", "lipo", "-create"));
        lipo.addAll(sliceArchives);
        lipo.addAll(List.of("-output", archive.toString()));
        run(environment, lipo);
        System.out.print(run(environment, List.of("xcrun", "lipo", "-info", archive.toString())));
    }

    // Compiles the writer and zlib into the objects directory and checks the objects: no C++ runtime symbol, every
    // writer function defined and no other dxfg_ function, zlib names prefixed. Returns the objects.
    private static List<Path> compileUnix(
            final String what,
            final List<String> compiler,
            final List<Path> sources,
            final List<Path> zlibSources,
            final Path sourceDirectory,
            final Path apiDirectory,
            final Path objectDirectory,
            final Set<String> exports,
            final List<String> extra,
            final boolean underscore
    ) throws IOException, InterruptedException {
        final Map<String, String> environment = System.getenv();
        final Path objects = clean(objectDirectory);
        final List<Path> objectFiles = new ArrayList<>();

        for (final Path source : sources) {
            final Path object = objects.resolve(source.getFileName().toString().replaceAll("\\.cpp$", ".o"));
            final List<String> compile = new ArrayList<>(compiler);
            compile.addAll(List.of("-c", "-std=c++17", "-O2", "-g", "-fPIC", "-fvisibility=hidden", "-fno-exceptions",
                    "-fno-rtti", "-fno-threadsafe-statics", "-Wall", "-Wextra", "-Werror", "-I" + sourceDirectory,
                    "-I" + apiDirectory, "-o", object.toString()));
            compile.addAll(extra);
            compile.add(source.toString());
            run(environment, compile);
            objectFiles.add(object);
        }

        // zlib is C (the C++ compiler driver compiles it as C), with its global names prefixed (dxfg_z_) and hidden,
        // without the warnings of the writer: it is not our code.
        final List<Path> zlibObjectFiles = new ArrayList<>();

        for (final Path source : zlibSources) {
            final Path object = objects.resolve("zlib-" + source.getFileName().toString().replaceAll("\\.c$", ".o"));
            final List<String> compile = new ArrayList<>(compiler);
            compile.addAll(List.of("-c", "-x", "c", "-std=c99", "-O2", "-g", "-fPIC", "-fvisibility=hidden",
                    "-DZ_PREFIX", "-o", object.toString()));
            compile.addAll(extra);
            compile.add(source.toString());
            run(environment, compile);
            zlibObjectFiles.add(object);
        }

        objectFiles.addAll(zlibObjectFiles);
        final Set<String> defined = new TreeSet<>();
        final Map<String, Path> undefined = new HashMap<>();

        for (final Path object : objectFiles) {
            nmUndefined(run(environment, List.of("nm", "-u", object.toString())))
                    .forEach(name -> undefined.putIfAbsent(name, object));
            final Set<String> objectDefined = nmDefined(run(environment, List.of("nm", "-g", "--defined-only",
                    object.toString())));
            defined.addAll(objectDefined);

            if (zlibObjectFiles.contains(object)) {
                checkZlibNames(objectDefined, object, underscore);
            }
        }

        checkRuntime(undefined, defined, UNIX_CXX_RUNTIME, what);
        final Set<String> names = new TreeSet<>();
        defined.forEach(name -> names.add(underscore ? name.replaceFirst("^_", "") : name));
        checkDefined(exports, names, what);
        return objectFiles;
    }

    // Every global name that an object of zlib defines has the prefix dxfg_z_: an unprefixed one could bind to
    // another zlib of the process (of the JDK, of the system or of the application) or take its place.
    private static void checkZlibNames(final Set<String> defined, final Path object, final boolean underscore) {
        for (final String name : unprefixedZlibNames(defined, underscore)) {
            fail(object.getFileName() + " (zlib) defines the global name " + name + " without the dxfg_z_ prefix: "
                    + "zlib must be compiled with Z_PREFIX and the zconf.h of the SDK (see its README.md)");
        }
    }

    // The defined names without the dxfg_z_ prefix (_dxfg_z_ on macOS), except the constants of the MSVC optimizer and
    // its string literals (??_C@...), which MSVC names after their bytes and merges across objects. The z_ of Z_PREFIX
    // alone is not enough: the JDK builds its zlib with it too.
    private static List<String> unprefixedZlibNames(final Set<String> defined, final boolean underscore) {
        final String prefix = underscore ? "_dxfg_z_" : "dxfg_z_";

        return defined.stream().filter(name -> !name.startsWith(prefix)).filter(name -> !name.startsWith("__real@")
                && !name.startsWith("__xmm@") && !name.startsWith("__ymm@") && !name.startsWith("??_C@")).toList();
    }

    // A symbol that no object of the writer defines comes from a library; it must not be one of the C++ runtime.
    private static void checkRuntime(
            final Map<String, Path> undefined,
            final Set<String> defined,
            final Pattern runtime,
            final String what
    ) {
        for (final String name : runtimeSymbols(undefined.keySet(), defined, runtime)) {
            fail(undefined.get(name).getFileName() + " (" + what + ") needs the C++ runtime symbol " + name
                    + ": the writer may use the C runtime and the system only");
        }
    }

    // Every declared function is defined by the writer, and the writer defines no other dxfg_ function. The names of
    // zlib (dxfg_z_) are not functions of the API: checkZlibNames checks them.
    private static void checkDefined(final Set<String> exports, final Set<String> defined, final String what) {
        for (final String name : exports) {
            if (!defined.contains(name)) {
                fail(name + " is declared in the writer headers, but the writer (" + what + ") does not define it");
            }
        }

        for (final String name : defined) {
            if (name.startsWith("dxfg_") && !name.startsWith("dxfg_z_") && !exports.contains(name)) {
                fail("the writer (" + what + ") defines " + name + ", which the writer headers do not declare");
            }
        }
    }

    // The C compiler of native-image on Linux and macOS: the compiler of the system, plus the writer at the link of the
    // image. native-image links a shared library with an export list: on Linux an anonymous version script
    // (-Wl,--version-script,<file>, "global:" then the symbols, then "local: *;"), on macOS -exported_symbols_list.
    private static void writeCompilerWrapper(
            final String platform,
            final Path output,
            final Path archive,
            final Set<String> exports
    ) throws IOException {
        final boolean mac = platform.equals("macos");
        final Path names = output.resolve(mac ? "exports-macos.list" : "exports-linux.list");
        final StringBuilder list = new StringBuilder();
        exports.forEach(name -> list.append(mac ? "_" + name + "\n" : "\"" + name + "\";\n"));
        Files.writeString(names, list.toString(), StandardCharsets.UTF_8);

        // On macOS every call gets the architecture of the image (see macosArch), the toolchain check of native-image
        // (cc -v) included.
        final String target = mac ? """
                # The architecture of the image, whatever slice of the universal compiler runs.
                set -- -arch %s "$@"
                """.formatted(macosArch()) : "";
        final String script = """
                #!/bin/sh
                # Generated by scripts/tape-writer/BuildTapeWriter.java: the C compiler of native-image
                # (-H:CCompilerPath). It runs %1$s with the arguments of native-image, except for the link of the image
                # (the call with the export list of native-image): it adds the tape writer functions to that list and
                # the writer archive to the link, so the library exports them next to the entry points, in the same
                # form.
                real='%1$s'
                archive='%2$s'
                names='%3$s'
                %5$slist=
                previous=
                for argument in "$@"; do
                    case "$argument" in
                        -Wl,--version-script,*) list="${argument#-Wl,--version-script,}" ;;
                        -Wl,-exported_symbols_list,*) list="${argument#-Wl,-exported_symbols_list,}" ;;
                        -Wl,*) [ "$previous" = "-Wl,-exported_symbols_list" ] && list="${argument#-Wl,}" ;;
                    esac
                    previous="$argument"
                done
                if [ -z "$list" ]; then
                    exec "$real" "$@"
                fi
                if [ ! -f "$list" ]; then
                    echo "tape writer: the export list $list of the link is not a file" >&2
                    exit 1
                fi
                %4$s
                """.formatted(mac ? "cc" : "gcc", archive, names, mac ? """
                cat "$names" >> "$list" || exit 1
                exec "$real" "$@" "-Wl,-force_load,$archive"
                """ : """
                merged="$list.tape"
                found=
                : > "$merged" || exit 1
                while IFS= read -r line || [ -n "$line" ]; do
                    printf '%s\\n' "$line" >> "$merged"
                    case "$line" in
                        *global:*) [ -z "$found" ] && cat "$names" >> "$merged" && found=yes ;;
                    esac
                done < "$list"
                if [ -z "$found" ]; then
                    echo "tape writer: no global: in the version script $list of the link" >&2
                    exit 1
                fi
                mv "$merged" "$list" || exit 1
                exec "$real" "$@" -Wl,--whole-archive "$archive" -Wl,--no-whole-archive
                """, target);
        final Path wrapper = output.resolve("cc");
        Files.writeString(wrapper, script, StandardCharsets.UTF_8);
        Files.setPosixFilePermissions(wrapper, PosixFilePermissions.fromString("rwxr-xr-x"));
    }

    // $TAPE_WRITER_CXX, else the newest devtoolset g++ (Oracle Linux 7: the system g++ 4.8 has no C++17), else c++.
    private static String unixCompiler() throws IOException {
        final String configured = System.getenv("TAPE_WRITER_CXX");

        if (configured != null && !configured.isBlank()) {
            return configured;
        }

        final Path scl = Path.of("/opt/rh");

        if (Files.isDirectory(scl)) {
            try (Stream<Path> toolsets = Files.list(scl)) {
                final List<Path> compilers = toolsets
                        .filter(path -> path.getFileName().toString().matches("devtoolset-\\d+"))
                        .sorted((a, b) -> Integer.compare(number(b), number(a)))
                        .map(path -> path.resolve("root/usr/bin/g++")).filter(Files::isExecutable).toList();

                if (!compilers.isEmpty()) {
                    return compilers.get(0).toString();
                }
            }
        }

        return "c++";
    }

    private static int number(final Path toolset) {
        return Integer.parseInt(toolset.getFileName().toString().replaceAll("\\D", ""));
    }

    // The environment of cl.exe: this one when cl.exe is in PATH, else the one of vcvars64.bat.
    private static Map<String, String> msvcEnvironment() throws IOException, InterruptedException {
        final Map<String, String> current = System.getenv();

        if (onPath(current, "cl.exe")) {
            return current;
        }

        final Path vcvars = vcvars();
        final String set = run(current, List.of("cmd.exe", "/c", "call \"" + vcvars + "\" >nul && set"));
        final Map<String, String> environment = new HashMap<>();

        for (final String line : set.split("\\R")) {
            final int equals = line.indexOf('=');

            if (equals > 0) {
                environment.put(line.substring(0, equals), line.substring(equals + 1));
            }
        }

        if (!onPath(environment, "cl.exe")) {
            fail("cl.exe is not in PATH after " + vcvars);
        }

        return environment;
    }

    private static Path vcvars() throws IOException, InterruptedException {
        final Path vswhere = Path.of(System.getenv().getOrDefault("ProgramFiles(x86)", "C:\\Program Files (x86)"),
                "Microsoft Visual Studio", "Installer", "vswhere.exe");

        if (Files.isRegularFile(vswhere)) {
            final String installation = run(System.getenv(), List.of(vswhere.toString(), "-latest", "-products", "*",
                    "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property",
                    "installationPath")).trim();

            if (!installation.isEmpty()) {
                final Path vcvars = Path.of(installation.lines().findFirst().orElseThrow(),
                        "VC", "Auxiliary", "Build", "vcvars64.bat");

                if (Files.isRegularFile(vcvars)) {
                    return vcvars;
                }
            }
        }

        final Path buildTools = Path.of("C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\"
                + "Auxiliary\\Build\\vcvars64.bat");

        if (!Files.isRegularFile(buildTools)) {
            fail("cl.exe is not in PATH and no vcvars64.bat is found: run in the MSVC environment");
        }

        return buildTools;
    }

    private static boolean onPath(final Map<String, String> environment, final String tool) {
        final String path = environment.entrySet().stream().filter(entry -> entry.getKey().equalsIgnoreCase("PATH"))
                .map(Map.Entry::getValue).findFirst().orElse("");

        for (final String directory : path.split(";")) {
            if (!directory.isBlank() && Files.isRegularFile(Path.of(directory.trim(), tool))) {
                return true;
            }
        }

        return false;
    }

    private static Path clean(final Path directory) throws IOException {
        if (Files.isDirectory(directory)) {
            try (Stream<Path> files = Files.list(directory)) {
                for (final Path file : files.toList()) {
                    Files.delete(file);
                }
            }
        }

        return Files.createDirectories(directory);
    }

    private static List<Path> list(final Path directory, final String extension) throws IOException {
        try (Stream<Path> files = Files.list(directory)) {
            return files.filter(file -> file.toString().toLowerCase(Locale.ROOT).endsWith(extension)).sorted()
                    .toList();
        }
    }

    // Runs a tool and returns its output; a failure prints the output and fails the build.
    private static String run(final Map<String, String> environment, final List<String> command)
            throws IOException, InterruptedException {
        final List<String> resolved = new ArrayList<>(command);

        if (resolved.get(0).endsWith(".exe") && !resolved.get(0).contains("\\")) {
            resolved.set(0, resolve(environment, resolved.get(0)));
        }

        final ProcessBuilder builder = new ProcessBuilder(resolved).redirectErrorStream(true);
        builder.environment().clear();
        builder.environment().putAll(environment);

        final Process process = builder.start();
        final ByteArrayOutputStream bytes = new ByteArrayOutputStream();

        try (InputStream input = process.getInputStream()) {
            input.transferTo(bytes);
        }

        final String text = bytes.toString(StandardCharsets.UTF_8);

        if (process.waitFor() != 0) {
            System.err.print(text);
            fail(String.join(" ", command) + " failed with exit code " + process.exitValue());
        }

        return text;
    }

    // ProcessBuilder looks a tool up in the PATH of this process, not of the given environment.
    private static String resolve(final Map<String, String> environment, final String tool) {
        final String path = environment.entrySet().stream().filter(entry -> entry.getKey().equalsIgnoreCase("PATH"))
                .map(Map.Entry::getValue).findFirst().orElse("");

        for (final String directory : path.split(";")) {
            if (!directory.isBlank() && Files.isRegularFile(Path.of(directory.trim(), tool))) {
                return Path.of(directory.trim(), tool).toString();
            }
        }

        return tool;
    }

    // The parsers and rules of build and check on samples of the tools: every broken sample must give a problem and every
    // clean one none, so that a parser that stops matching cannot pass a broken library. pom.xml runs it before build.
    private static void selfTest() {
        final List<String> failures = new ArrayList<>();
        final List<String> cases = new ArrayList<>();
        final Set<String> writer = Set.of("dxfg_v4_tape_writer_open");
        final Set<String> entryPoints = Set.of("dxfg_v4_system_get_build_info");

        // check, Windows: dumpbin /exports and /dependents.
        final String windowsExports = lines(
                "    ordinal hint RVA      name",
                "",
                "       3026  BD1 01A1BC40 dxfg_v4_tape_writer_open",
                "       3027  BD2 006C0CA0 dxfg_v4_system_get_build_info",
                "       3032  BD7 006C0CB0 graal_create_isolate");
        final String windowsDependents = lines(
                "  Image has the following dependencies:",
                "",
                "    KERNEL32.dll",
                "    WS2_32.dll");
        expect(cases, failures, "check, Windows: a clean library", false, problems -> {
            exportProblems(writer, entryPoints, windowsExports(windowsExports), problems);
            dependencies(windowsDependents, problems);
        });
        expect(cases, failures, "check, Windows: an exported method of the writer", true, problems ->
                exportProblems(writer, entryPoints, windowsExports(windowsExports
                        + "       3040  BDF 01A1BD00 ?close@Writer@tape@dxfg@@QEAAHXZ\n"), problems));
        expect(cases, failures, "check, Windows: an exported constructor of the writer", true, problems ->
                exportProblems(writer, entryPoints, windowsExports(windowsExports
                        + "       3041  BE0 01A1BD80 ??0Writer@tape@dxfg@@AEAA@XZ\n"), problems));
        expect(cases, failures, "check, Windows: a writer function not exported", true, problems ->
                exportProblems(writer, entryPoints, windowsExports(windowsExports
                        .replace("dxfg_v4_tape_writer_open", "dxfg_v4_tape_writer_close")), problems));
        expect(cases, failures, "check, Windows: an entry point not exported", true, problems ->
                exportProblems(writer, entryPoints, windowsExports(windowsExports
                        .replace("dxfg_v4_system_get_build_info", "dxfg_v4_system_other")), problems));
        expect(cases, failures, "check, Windows: msvcp140.dll", true, problems ->
                dependencies(windowsDependents + "    MSVCP140.dll\n", problems));

        // check, Linux: readelf -W --dyn-syms, -W -S and -d.
        final String linuxSymbols = lines(
                "Symbol table '.dynsym' contains 4 entries:",
                "   Num:    Value          Size Type    Bind   Vis      Ndx Name",
                "     0: 0000000000000000     0 NOTYPE  LOCAL  DEFAULT  UND ",
                "     1: 0000000000000000     0 FUNC    GLOBAL DEFAULT  UND free@GLIBC_2.2.5 (2)",
                "     2: 00000000001a2b30   120 FUNC    GLOBAL DEFAULT   12 dxfg_v4_tape_writer_open",
                "     3: 00000000001a2c00    64 FUNC    GLOBAL DEFAULT   12 dxfg_v4_system_get_build_info");
        final String linuxSections = lines(
                "  [ 5] .gnu.version      VERSYM          0000000000004a1c 004a1c 0016aa 02   A  3   0  2",
                "  [ 6] .gnu.version_r    VERNEED         00000000000060c8 0060c8 0000a0 00   A  4   3  8");
        final String linuxDependencies = lines(
                " 0x0000000000000001 (NEEDED)             Shared library: [libz.so.1]",
                " 0x0000000000000001 (NEEDED)             Shared library: [libc.so.6]");
        final String linuxLoaded = lines(
                "\tlinux-vdso.so.1 (0x000070ece47e9000)",
                "\tlibc.so.6 => /lib64/libc.so.6 (0x000070ecde600000)",
                "\t/lib64/ld-linux-x86-64.so.2 (0x000070ece47eb000)");
        expect(cases, failures, "check, Linux: a clean library", false, problems -> {
            final Set<String> exported = new TreeSet<>();
            linuxSymbols(linuxSymbols, exported, problems, problems);
            linuxSections(linuxSections, problems);
            dependencies(linuxDependencies, problems);
            exportProblems(writer, entryPoints, exported, problems);
        });
        expect(cases, failures, "check, Linux: an export with a symbol version", true, problems ->
                linuxSymbols(linuxSymbols.replace(" dxfg_v4_tape_writer_open", " dxfg_v4_tape_writer_open@@DXFG_1"),
                        new TreeSet<>(), problems, problems));
        final String linuxGlibcxx =
                "     4: 0000000000000000     0 FUNC    GLOBAL DEFAULT  UND _ZdlPvm@GLIBCXX_3.4.9 (3)\n";
        expect(cases, failures, "check, Linux: a GLIBCXX symbol", true, problems ->
                linuxSymbols(linuxSymbols + linuxGlibcxx, new TreeSet<>(), problems, problems));
        expect(cases, failures, "check, Linux: a CXXABI symbol", true, problems -> linuxSymbols(linuxSymbols
                + "     4: 0000000000000000     0 FUNC    GLOBAL DEFAULT  UND __gxx_personality_v0@CXXABI_1.3 (4)\n",
                new TreeSet<>(), problems, problems));
        // The C++ runtime allowed (check ... allowed): its rules write to a list of their own, the others still fail.
        expect(cases, failures, "check, Linux: the C++ runtime allowed, a GLIBCXX symbol and libstdc++", false,
                problems -> {
                    final List<String> runtimeProblems = new ArrayList<>();
                    final Set<String> exported = new TreeSet<>();
                    linuxSymbols(linuxSymbols + linuxGlibcxx, exported, problems, runtimeProblems);
                    dependencies(linuxDependencies
                            + " 0x0000000000000001 (NEEDED)             Shared library: [libstdc++.so.6]\n",
                            runtimeProblems);
                    exportProblems(writer, entryPoints, exported, problems);

                    if (runtimeProblems.size() != 2) {
                        problems.add("the C++ runtime rules found " + runtimeProblems);
                    }
                });
        expect(cases, failures, "check, Linux: the C++ runtime allowed, an export with a symbol version", true,
                problems -> linuxSymbols(linuxSymbols.replace(" dxfg_v4_tape_writer_open",
                        " dxfg_v4_tape_writer_open@@DXFG_1") + linuxGlibcxx, new TreeSet<>(), problems,
                        new ArrayList<>()));
        expect(cases, failures, "check, Linux: symbol version definitions", true, problems -> linuxSections(
                linuxSections + "  [ 7] .gnu.version_d    VERDEF          0000000000006168 006168 000038 00   A  4"
                        + "   2  8\n", problems));
        expect(cases, failures, "check, Linux: libstdc++", true, problems -> dependencies(linuxDependencies
                + " 0x0000000000000001 (NEEDED)             Shared library: [libstdc++.so.6]\n", problems));
        final String linuxHelper = "undefined symbol: __aarch64_cas8_acq_rel\t(./libDxFeedGraalNativeSdk.so)\n";
        final String linuxSizedDelete = "undefined symbol: _ZdlPvm\t(./libDxFeedGraalNativeSdk.so)\n";
        expect(cases, failures, "check, Linux: every needed symbol is defined", false, problems ->
                unresolvedSymbols(linuxLoaded, problems, problems));
        expect(cases, failures, "check, Linux: a symbol that no library defines", true, problems -> unresolvedSymbols(
                linuxLoaded + linuxHelper, problems, new ArrayList<>()));
        expect(cases, failures, "check, Linux: a C++ runtime symbol that no library defines", true, problems ->
                unresolvedSymbols(linuxLoaded + linuxSizedDelete, problems, problems));
        expect(cases, failures, "check, Linux: the C++ runtime allowed, its symbol that no library defines", false,
                problems -> {
                    final List<String> runtimeProblems = new ArrayList<>();
                    unresolvedSymbols(linuxLoaded + linuxSizedDelete, problems, runtimeProblems);

                    if (runtimeProblems.size() != 1) {
                        problems.add("the C++ runtime rules found " + runtimeProblems);
                    }
                });
        expect(cases, failures, "check, Linux: a symbol version that no library defines", true, problems ->
                unresolvedSymbols(linuxLoaded + "symbol memcpy, version GLIBC_2.99 not defined in file libc.so.6 with "
                        + "link time reference\t(./libDxFeedGraalNativeSdk.so)\n", problems, new ArrayList<>()));
        expect(cases, failures, "check, Linux: an exported function of the writer", true, problems -> {
            final Set<String> exported = new TreeSet<>();
            linuxSymbols(linuxSymbols + "     4: 00000000001a3000    80 FUNC    GLOBAL DEFAULT   12 "
                    + "_ZN4dxfg4tape6Writer4openEPKcRNS0_5ErrorE\n", exported, problems, problems);
            exportProblems(writer, entryPoints, exported, problems);
        });
        expect(cases, failures, "check, Linux: an exported const method of the writer", true, problems ->
                exportProblems(writer, entryPoints, Set.of("dxfg_v4_tape_writer_open", "dxfg_v4_system_get_build_info",
                        "_ZNK4dxfg4tape6Writer6activeEv"), problems));

        // check, macOS: nm -gU and otool -L.
        final String macosSymbols = lines(
                "0000000000012340 T _dxfg_v4_tape_writer_open",
                "0000000000012400 T _dxfg_v4_system_get_build_info");
        final String macosDependencies = lines(
                "libDxFeedGraalNativeSdk.dylib:",
                "\t@rpath/libDxFeedGraalNativeSdk.dylib (compatibility version 0.0.0, current version 0.0.0)",
                "\t/usr/lib/libSystem.B.dylib (compatibility version 1.0.0, current version 1351.0.0)");
        expect(cases, failures, "check, macOS: a clean library", false, problems -> {
            exportProblems(writer, entryPoints, macosExports(macosSymbols), problems);
            dependencies(macosDependencies, problems);
        });
        expect(cases, failures, "check, macOS: an exported function of the writer", true, problems ->
                exportProblems(writer, entryPoints, macosExports(macosSymbols
                        + "0000000000012500 T __ZN4dxfg4tape6Writer5closeEv\n"), problems));
        expect(cases, failures, "check, macOS: libc++", true, problems -> dependencies(macosDependencies
                + "\t/usr/lib/libc++.1.dylib (compatibility version 1.0.0, current version 1700.255.0)\n", problems));

        // check, iOS: nm -arch <arch> -g of the writer archive. File's destructor is undefined in one member and
        // defined in another.
        final String iosArchive = lines(
                "",
                "/build/tape-writer/libdxfg_v4_tape.a(writer.o):",
                "0000000000000000 T _dxfg_v4_tape_writer_open",
                "                 U __ZN4dxfg4tape4FileD1Ev",
                "                 U _memcpy",
                "",
                "/build/tape-writer/libdxfg_v4_tape.a(file.o):",
                "0000000000000100 T __ZN4dxfg4tape4FileD1Ev",
                "",
                "/build/tape-writer/libdxfg_v4_tape.a(zlib-deflate.o) (for architecture arm64):",
                "0000000000000200 T _dxfg_z_deflate",
                "0000000000000300 S _dxfg_z_deflate_copyright");
        expect(cases, failures, "check, iOS: a clean archive", false, problems ->
                archiveProblems("arm64", writer, iosArchive, problems, problems));
        expect(cases, failures, "check, iOS: a missing writer function", true, problems ->
                archiveProblems("arm64", writer, iosArchive.replace("_dxfg_v4_tape_writer_open", "_other"), problems,
                        problems));
        expect(cases, failures, "check, iOS: an undeclared dxfg_ function", true, problems ->
                archiveProblems("arm64", writer, iosArchive.replace("(file.o):", "(file.o):\n"
                        + "0000000000000180 T _dxfg_v4_tape_internal"), problems, problems));
        expect(cases, failures, "check, iOS: an unprefixed zlib name", true, problems ->
                archiveProblems("arm64", writer, iosArchive + "0000000000000400 T _deflateInit2_\n", problems,
                        problems));
        expect(cases, failures, "check, iOS: no zlib", true, problems ->
                archiveProblems("arm64", writer, iosArchive.replace("zlib-deflate.o", "deflate.o"), problems,
                        problems));
        expect(cases, failures, "check, iOS: a C++ runtime symbol", true, problems ->
                archiveProblems("arm64", writer, iosArchive.replace("U _memcpy", "U __Znwm"), problems, problems));
        // build, iOS: the slices and their minimum versions (the arm64 simulator one as in jre-ios/build.py).
        expect(cases, failures, "build, iOS: the device slice", false, problems ->
                expectSlices(iosSlices("ios", "12.0"), problems,
                        new IosSlice("iphoneos", "arm64", "arm64-apple-ios12.0")));
        expect(cases, failures, "build, iOS: the arm64 simulator slice raises an older minimum", false, problems ->
                expectSlices(iosSlices("ios-simulator", "12.0"), problems,
                        new IosSlice("iphonesimulator", "arm64", "arm64-apple-ios14.0-simulator"),
                        new IosSlice("iphonesimulator", "x86_64", "x86_64-apple-ios12.0-simulator")));
        expect(cases, failures, "build, iOS: the simulator slices keep a newer minimum", false, problems ->
                expectSlices(iosSlices("ios-simulator", "15.2"), problems,
                        new IosSlice("iphonesimulator", "arm64", "arm64-apple-ios15.2-simulator"),
                        new IosSlice("iphonesimulator", "x86_64", "x86_64-apple-ios15.2-simulator")));

        // build, Windows: dumpbin /symbols and /directives of the objects. ??1File is undefined in this object and
        // defined in another one of the writer.
        final String windowsObject = lines(
                "045 00000000 SECT1B notype ()    External     | ?set@Error@tape@dxfg@@QEAAXHPEBDZZ (public: void "
                        + "__cdecl dxfg::tape::Error::set(int,char const *,...))",
                "048 00000000 UNDEF  notype ()    External     | ??1File@tape@dxfg@@QEAA@XZ (public: __cdecl "
                        + "dxfg::tape::File::~File(void))",
                "052 00000000 UNDEF  notype       External     | __imp_free",
                "05B 00000000 UNDEF  notype ()    External     | memcpy",
                "0FA 00000000 UNDEF  notype       External     | __security_cookie");
        final String windowsOtherObject = lines(
                "012 00000000 SECT5  notype ()    External     | ??1File@tape@dxfg@@QEAA@XZ (public: __cdecl "
                        + "dxfg::tape::File::~File(void))");
        expect(cases, failures, "build, Windows: clean objects", false, problems ->
                problems.addAll(windowsRuntime(windowsObject, windowsOtherObject)));
        expect(cases, failures, "build, Windows: operator new", true, problems ->
                problems.addAll(windowsRuntime(windowsObject + "05F 00000000 UNDEF  notype ()    External     | "
                        + "??2@YAPEAX_K@Z (void * __cdecl operator new(unsigned __int64))\n", windowsOtherObject)));
        expect(cases, failures, "build, Windows: the exception handler", true, problems ->
                problems.addAll(windowsRuntime(windowsObject + "060 00000000 UNDEF  notype ()    External     | "
                        + "__CxxFrameHandler4\n", windowsOtherObject)));
        final String directives = lines("   Linker Directives", "   -----------------", "   /DEFAULTLIB:\"MSVCRT\"",
                "   /DEFAULTLIB:\"OLDNAMES\"");
        expect(cases, failures, "build, Windows: the default libraries of the C runtime", false, problems -> {
            if (cxxLibrary(directives) != null) {
                problems.add(cxxLibrary(directives));
            }
        });
        for (final String library : List.of("/DEFAULTLIB:\"msvcprt\"", "/DEFAULTLIB:msvcprtd", "/DEFAULTLIB:libcpmt",
                "/DEFAULTLIB:\"LIBCPMTD\"")) {
            expect(cases, failures, "build, Windows: " + library, true, problems -> {
                final String found = cxxLibrary(directives + "   " + library + "\n");

                if (found != null) {
                    problems.add(found);
                }
            });
        }

        // build, Linux and macOS: nm -u and nm -g --defined-only of the objects.
        final String unixUndefined = lines(
                "                 U _ZN4dxfg4tape4FileD1Ev",
                "                 U __memcpy_chk",
                "                 U open");
        final String unixDefined = lines(
                "0000000000000000 T _ZN4dxfg4tape4FileD1Ev",
                "0000000000000630 T dxfg_v4_tape_writer_open");
        expect(cases, failures, "build, Linux: clean objects", false, problems ->
                problems.addAll(runtimeSymbols(nmUndefined(unixUndefined), nmDefined(unixDefined), UNIX_CXX_RUNTIME)));
        for (final String symbol : List.of("_Znwm", "__cxa_guard_acquire", "__gxx_personality_v0", "_Unwind_Resume",
                "__Znwm", "___cxa_guard_acquire")) {
            expect(cases, failures, "build, Linux and macOS: " + symbol, true, problems ->
                    problems.addAll(runtimeSymbols(nmUndefined(unixUndefined + "                 U " + symbol + "\n"),
                            nmDefined(unixDefined), UNIX_CXX_RUNTIME)));
        }
        expect(cases, failures, "build, Linux: a weak C++ runtime symbol", true, problems ->
                problems.addAll(runtimeSymbols(nmUndefined(unixUndefined + "                 w _ZdlPvm\n"),
                        nmDefined(unixDefined), UNIX_CXX_RUNTIME)));

        // build, zlib: the global names of its objects have the prefix dxfg_z_.
        final String zlibDefined = lines(
                "0000000000000000 T dxfg_z_deflate",
                "0000000000000400 T dxfg_z__tr_init",
                "0000000000000800 R dxfg_z_deflate_copyright");
        final String zlibWindows = lines(
                "01A 00000000 SECT3  notype ()    External     | dxfg_z_deflate",
                "02B 00000000 SECT9  notype       External     | __xmm@00000000000000000000000000000000",
                "02C 00000000 SECT10 notype       External     | ??_C@_00CNPNBAHC@@",
                "03C 00000000 SECT4  notype ()    Static       | deflate_stored");
        expect(cases, failures, "build, zlib: prefixed names", false, problems -> {
            problems.addAll(unprefixedZlibNames(nmDefined(zlibDefined), false));
            problems.addAll(unprefixedZlibNames(nmDefined(zlibDefined.replace(" dxfg_z_", " _dxfg_z_")), true));
            final Set<String> defined = new TreeSet<>();
            windowsSymbols(zlibWindows, defined, new TreeSet<>());
            problems.addAll(unprefixedZlibNames(defined, false));
        });
        expect(cases, failures, "build, zlib: an unprefixed name", true, problems ->
                problems.addAll(unprefixedZlibNames(nmDefined(zlibDefined + "0000000000000900 T deflateInit2_\n"),
                        false)));
        expect(cases, failures, "build, zlib: a name of Z_PREFIX alone", true, problems ->
                problems.addAll(unprefixedZlibNames(nmDefined(zlibDefined + "0000000000000900 R z_errmsg\n"), false)));
        expect(cases, failures, "build, zlib: an unprefixed name on macOS", true, problems ->
                problems.addAll(unprefixedZlibNames(nmDefined(zlibDefined.replace(" dxfg_z_", " _dxfg_z_")
                        + "0000000000000900 T _crc32\n"), true)));
        expect(cases, failures, "build, zlib: an unprefixed name on Windows", true, problems -> {
            final Set<String> defined = new TreeSet<>();
            windowsSymbols(zlibWindows + "04D 00000000 SECT5  notype ()    External     | adler32\n", defined,
                    new TreeSet<>());
            problems.addAll(unprefixedZlibNames(defined, false));
        });

        if (!failures.isEmpty()) {
            failures.forEach(failure -> System.err.println("ERROR: self-test: " + failure));
            System.exit(1);
        }

        System.out.println("[INFO] The self-test of BuildTapeWriter passed (" + cases.size() + " cases)");
    }

    // The C++ runtime symbols that objects with these dumpbin /symbols texts need.
    private static List<String> windowsRuntime(final String... objects) {
        final Set<String> defined = new TreeSet<>();
        final Set<String> undefined = new TreeSet<>();

        for (final String object : objects) {
            windowsSymbols(object, defined, undefined);
        }

        return runtimeSymbols(undefined, defined, WINDOWS_CXX_RUNTIME);
    }

    private static void expect(
            final List<String> cases,
            final List<String> failures,
            final String name,
            final boolean broken,
            final Consumer<List<String>> check
    ) {
        final List<String> problems = new ArrayList<>();
        check.accept(problems);
        cases.add(name);

        if (problems.isEmpty() == broken) {
            failures.add(name + (broken ? ": no problem found" : ": " + problems));
        }
    }

    private static void expectSlices(final List<IosSlice> slices, final List<String> problems,
            final IosSlice... expected) {
        if (!slices.equals(List.of(expected))) {
            problems.add(slices.toString());
        }
    }

    private static String lines(final String... lines) {
        return String.join("\n", lines) + "\n";
    }

    private static void fail(final String message) {
        System.err.println("ERROR: " + message);
        System.exit(1);
    }
}
