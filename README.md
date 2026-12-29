
![DXFEED-GRAAL-NATIVE-SDK](./docs/images/logo_dark.svg#gh-dark-mode-only)
![DXFEED-GRAAL-NATIVE-SDK](./docs/images/logo_light.svg#gh-light-mode-only)

This package grants you access to [dxFeed market data](https://dxfeed.com/market-data/). The library
is designed as a C library and was
compiled using [GraalVM Native Image](https://www.graalvm.org/latest/reference-manual/native-image/)
and our flagship [dxFeed Java API](https://docs.dxfeed.com/dxfeed/api/overview-summary.html), making
it easily integrable
into your projects.

![QDS](https://img.shields.io/badge/QDS-v3.360-yellow)
![MDD](https://img.shields.io/badge/MDD-v549-red)
![GraalVM](https://img.shields.io/badge/GraalVM-25.6-orange)
[![NuGet](https://img.shields.io/nuget/v/DxFeed.Graal.Native)](https://www.nuget.org/packages/DxFeed.Graal.Native)
![Platform](https://img.shields.io/badge/platform-win--x64%20%7C%20linux--x64%20%7C%20linux--arm64%20%7C%20osx--x64%20%28deprecated%29%20%7C%20osx--arm64%20%7C%20ios%20%7C%20ios--simulator-lightgrey)
[![License](https://img.shields.io/badge/license-MPL--2.0-orange)](./LICENSE)

## Table of Contents

- [Overview](#overview)
  * [Reasons](#reasons)
  * [Benefits](#benefits)
  * [Future development](#future-development)
- [Installation](#installation)
  * [SBOM and checksums](#sbom-and-checksums)
  * [Windows archives](#windows-archives)
  * [iOS and macOS](#ios-and-macos)
  * [Debug builds](#debug-builds)
  * [Build variants](#build-variants)
  * [Security updates of GraalVM and the JDK](#security-updates-of-graalvm-and-the-jdk)
  * [Windows on ARM and 32-bit systems](#windows-on-arm-and-32-bit-systems)
- [Using the C API](#using-the-c-api)
  * [Conventions](#conventions)
  * [Example](#example)
  * [Samples and wrappers](#samples-and-wrappers)
  * [Wrapper guide and conformance kit](#wrapper-guide-and-conformance-kit)
  * [Version and features](#version-and-features)
  * [API description](#api-description)
  * [Isolates](#isolates)
  * [Listeners](#listeners)
  * [Event queue](#event-queue)
  * [Message connectors](#message-connectors)
  * [Authentication](#authentication)
  * [ORCS requests](#orcs-requests)
  * [Instrument profile requests](#instrument-profile-requests)
  * [Data scheme](#data-scheme)
  * [Shutdown](#shutdown)
  * [LeakSanitizer](#leaksanitizer)
  * [Network activity](#network-activity)
  * [Deserialization](#deserialization)
- [Documentation](#documentation)
- [Current State](#current-state)
- [Contribution](#contribution)
  * [Requirements](#requirements)
  * [Building](#building)
  * [IntelliJ IDEA](#intellij-idea)
  * [CLion](#clion)
  * [Scripts](#scripts)
  * [To regenerate META-INF/native-image](#to-regenerate-meta-infnative-image)
  * [To release a new version](#to-release-a-new-version)
- [Support](#support)
- [License](#license)

## Overview

### Reasons

Our Java API serves as the cornerstone of our technology, and with our SDK, you can seamlessly
integrate it into any language, leveraging it as a native library, even on iOS platforms.

### Benefits

- :rocket: Increased performance
- :milky_way: Wider functionality
- :gemini: Identical programming interfaces to our best API
- :thumbsup: Higher quality of support and service

### Future development

Our team is committed to continuously improving the library by regularly releasing updates to our
Java API and implementing them in the native library.

## Installation

The archives of every version are attached to its
[GitHub release](https://github.com/dxFeed/dxfeed-graal-native-sdk/releases):

| Archive                                                   | Platform                                                                      |
|-----------------------------------------------------------|-------------------------------------------------------------------------------|
| `graal-native-sdk-<version>-amd64-linux.zip`              | Linux x64, glibc 2.17+                                                        |
| `graal-native-sdk-<version>-aarch64-linux.zip`            | Linux arm64, glibc 2.17+                                                      |
| `graal-native-sdk-<version>-amd64-windows.zip`            | Windows x64, needs the Visual C++ Redistributable (VCRUNTIME140.dll)          |
| `graal-native-sdk-<version>-amd64-windows-static-crt.zip` | Windows x64, linked with the static C runtime: no Visual C++ Redistributable  |
| `graal-native-sdk-<version>-amd64-windows-static-lib.zip` | Windows x64, the static library: the SDK inside the executable, any C runtime |
| `graal-native-sdk-<version>-x86_64-osx.zip`               | macOS x64, 11.0+; deprecated, removed in 4.0.0                                |
| `graal-native-sdk-<version>-aarch64-osx.zip`              | macOS arm64, 14.0+                                                            |
| `graal-native-sdk-<version>-aarch64-ios.zip`              | iOS arm64, 12.0+                                                              |
| `graal-native-sdk-<version>-ios-simulator.zip`            | iOS Simulator arm64 (14.0+) and x64 (12.0+; deprecated, removed in 4.0.0)     |
| `graal-native-sdk-<version>-xcframework.zip`              | `DxFeedGraalNativeSdk.xcframework` for iOS, the iOS Simulator and macOS       |
| `graal-native-sdk-<version>-c-api-docs-html.zip`          | The C API documentation (HTML)                                                |

The Linux and Windows archives have `-debug` variants (`amd64-windows-debug-static-crt`,
`amd64-windows-debug-static-lib`), see [Debug builds](#debug-builds). The desktop archives also have the build variant
`-compact` (`-O2`, smaller), and some of them `-oracle` and `-oracle-g1`, built with Oracle GraalVM, see
[Build variants](#build-variants). Which Windows archive to take: see
[Windows archives](#windows-archives). There are no archives for Windows on ARM and 32-bit systems: see
[Windows on ARM and 32-bit systems](#windows-on-arm-and-32-bit-systems).

An archive contains the library, the headers (`dxfg_api.h` includes the others) and the license. The desktop archives
also contain `CMakeLists.txt`, which imports the library as the CMake target `DxFeedGraalNativeSdk`:

```cmake
add_subdirectory(<the unpacked archive> graal-native-sdk)
target_link_libraries(<your target> PRIVATE DxFeedGraalNativeSdk)
```

Every archive has `docs/graal-native-sdk-build-info.properties`, which records how it was built: the SDK version, the
GraalVM that built the library (its `release` file), what native-image resolved (the optimization level, the target
machine of `-march`, the garbage collector, PGO, the C compiler) and the options the build passed to native-image.
The iOS archives have no resolved values: their build stops before native-image reports them.

### SBOM and checksums

Every archive with a library, except the XCFramework, has `docs/graal-native-sdk-sbom.cdx.json`, its software bill of
materials ([CycloneDX](https://cyclonedx.org/) 1.6 JSON): the Java libraries compiled into the library (QDS, Netty and
the others, with their versions and licenses), the GraalVM that built it and the JDK of that GraalVM, and the zlib that
the QTP writer compiles in, so a vulnerability scanner can tell
whether an advisory concerns a version. The iOS Simulator archive names two GraalVM versions, one per
slice (see [Security updates of GraalVM and the JDK](#security-updates-of-graalvm-and-the-jdk)). The XCFramework is
made of the libraries of the macOS, iOS and iOS Simulator archives, and their SBOMs describe it. A build with Maven
offline (`-o`) makes no SBOM: cyclonedx-maven-plugin needs the repositories. The GitHub release also has the SBOM of
each archive as a file of its own (`graal-native-sdk-<version>-<platform>.cdx.json`) and `SHA256SUMS`, the SHA-256
checksums of all its files. To check the downloaded files:

```shell
sha256sum --check --ignore-missing SHA256SUMS
```

On Windows, compare the output of `Get-FileHash <file> -Algorithm SHA256` (PowerShell) with the line of the file in
`SHA256SUMS`.

The libraries for .NET are published to nuget.org as the package
[DxFeed.Graal.Native](https://www.nuget.org/packages/DxFeed.Graal.Native) (the `compact` libraries) and its drop-in
replacements, see [Build variants](#build-variants). Inside Devexperts, the archives are also in
the Maven repository `qd` of Nexus: `com.dxfeed:graal-native-sdk:<version>`, type `zip`, the classifier is the
platform of the archive name (`amd64-linux`, `xcframework`, etc.).

### Windows archives

| Archive                    | The library                                                           | The application needs                      |
|----------------------------|-----------------------------------------------------------------------|--------------------------------------------|
| `amd64-windows`            | `DxFeedGraalNativeSdk.dll`, linked with the dynamic C runtime (`/MD`) | the DLL and the Visual C++ Redistributable |
| `amd64-windows-static-crt` | `DxFeedGraalNativeSdk.dll`, linked with the static C runtime (`/MT`)  | the DLL                                    |
| `amd64-windows-static-lib` | `DxFeedGraalNativeSdk_static.lib`, the static library                 | nothing: the SDK is inside the executable  |

Each of them fits an application built with `/MT`, `/MTd`, `/MD` or `/MDd`: the DLLs do not share their C runtime with
the application, and the static library uses the C runtime of the application (one library for all four, linked
without `/NODEFAULTLIB`).

The `-static-lib` archive contains `DxFeedGraalNativeSdk_static.lib`, the headers, `link-flags.txt` (the Windows
libraries that the static library needs, one per line) and `CMakeLists.txt`, which imports it as the CMake target
`DxFeedGraalNativeSdk` with these libraries: the same `add_subdirectory` and `target_link_libraries` as above link it.
Without CMake, link the library and the libraries of `link-flags.txt`:

```shell
cl /MT /I <the unpacked archive> app.c <the unpacked archive>\DxFeedGraalNativeSdk_static.lib psapi.lib winhttp.lib ncrypt.lib crypt32.lib version.lib advapi32.lib ws2_32.lib secur32.lib iphlpapi.lib userenv.lib mswsock.lib
```

Only the `dxfg_*` and `graal_*` functions of the static library are visible to the application: the JDK inside it (its
zlib, `JNU_*`) does not clash with the symbols of the application, and the executable exports nothing. The libraries
of GraalVM in it are built with MSVC 19.43 (Visual Studio 2022 17.13): link the application with this toolset or a
newer one.

### iOS and macOS

The archives for iOS (`aarch64-ios`), the iOS Simulator (`ios-simulator`) and macOS (`aarch64-osx`, `x86_64-osx`)
contain `link-flags.txt`: the linker flags of an application (the files and the system libraries), the platforms and
the minimum versions. The build makes it from the files of the archive and checks that the iOS image links with these
flags only before the archive is published. The iOS archives have the QTP writer in `libdxfg_v4_tape.a`, next to the
image object; `link-flags.txt` lists it.

`graal-native-sdk-<version>-xcframework.zip` (in the GitHub release and in the Maven repository, classifier
`xcframework`) contains `DxFeedGraalNativeSdk.xcframework` made from these archives: static frameworks for iOS (arm64)
and the iOS Simulator (arm64, x86_64), a dynamic framework for macOS (arm64, x86_64), with the headers and the Clang
module `DxFeedGraalNativeSdk`. The x86_64 slices are deprecated: 4.0.0 removes them, and the XCFramework becomes
arm64-only. With Swift Package Manager:

```swift
.binaryTarget(
    name: "DxFeedGraalNativeSdk",
    url: "https://github.com/dxFeed/dxfeed-graal-native-sdk/releases/download/v<version>/graal-native-sdk-<version>-xcframework.zip",
    checksum: "<swift package compute-checksum of the zip>"
)
```

and `import DxFeedGraalNativeSdk` in Swift (`#include <DxFeedGraalNativeSdk/dxfg_api.h>` in C and Objective-C). The
frameworks link the system libraries that they need themselves (autolinking).

### Debug builds

The `*-debug.zip` archives contain the SDK built with `-g -O0`.

On Linux, `libDxFeedGraalNativeSdk.so` is stripped, its debug info (DWARF, including the unwind info of the SDK code)
is in `libDxFeedGraalNativeSdk.so.debug`. Keep it next to the `.so` (gdb finds it by `.gnu_debuglink`;
`install()` of the bundled `CMakeLists.txt` copies it), otherwise set `debug-file-directory` in gdb.
`gdb-debughelpers.py` is the GraalVM gdb extension (pretty-printers of Java objects), load it with
`source <path>/gdb-debughelpers.py` after the SDK library is loaded (e.g. at a breakpoint in the application).
The Java sources are not included.

The SDK code keeps frame pointers in the debug builds, so the sanitizers (LSan/ASan with the default fast unwinder)
unwind the stack through the SDK back to the application code. Build the application code with
`-fno-omit-frame-pointer` for that.

gdb unwinds through the SDK using `libDxFeedGraalNativeSdk.so.debug`. The unwind info that GraalVM generates
for the SDK entry points does not describe the saved `rbp`, so gdb stops at the first application frame
that is addressed by `rbp` (`previous frame inner to this frame`). To get the full stack in gdb, build the calling
code with `-fomit-frame-pointer`.

### Build variants

The regular archives are built with GraalVM Community Edition at `-O3` (at `-O2` before 3.21.0): the Linux, Windows
and macOS libraries, with their static C runtime and static library archives. The `-debug` archives are built at `-O0`,
the iOS and iOS Simulator archives at the default level of native-image (`-O2`). Three build variants of the same
version are built for the desktop platforms: `compact` with GraalVM CE at `-O2`, smaller and slower than the regular
library (since 3.21.0), and two with Oracle GraalVM at `-O3`, for the platforms where Oracle GraalVM supports them.
They have the same C API, headers, library names and layout as the regular archives, and the token of the variant at the
end of the archive name:

| Variant     | GraalVM        | Optimization | GC     | Isolates per process | Default maximum heap | Archives                                                                     |
|-------------|----------------|--------------|--------|----------------------|----------------------|------------------------------------------------------------------------------|
| (regular)   | GraalVM CE     | `-O3`        | Serial | several              | 80 % of RAM          | all, see the table above                                                     |
| `compact`   | GraalVM CE     | `-O2`        | Serial | several              | 80 % of RAM          | `amd64-linux`, `aarch64-linux`, `aarch64-osx`, `amd64-windows`, `x86_64-osx` |
| `oracle`    | Oracle GraalVM | `-O3`        | Serial | several              | 80 % of RAM          | `amd64-linux`, `aarch64-linux`, `aarch64-osx`, `amd64-windows`               |
| `oracle-g1` | Oracle GraalVM | `-O3`        | G1     | one                  | 25 % of RAM          | `amd64-linux`, `aarch64-linux`, `aarch64-osx`                                |

For example, `graal-native-sdk-<version>-amd64-linux-compact.zip`, `graal-native-sdk-<version>-amd64-linux-oracle.zip`
and `graal-native-sdk-<version>-aarch64-osx-oracle-g1.zip`; the classifier in the Maven repository is the platform and
the variant (`amd64-linux-oracle`). The debug, static C runtime, static library and iOS archives have no variants, and
no variant has an XCFramework. `compact` is built for macOS x64 with the GraalVM CE of the regular macOS x64 library
(GraalVM for JDK 25.0.1, see below) and is deprecated with it; Oracle GraalVM has no macOS x64 build, so there is no
Oracle variant for macOS x64.

The `compact` library is about 55 MB instead of 94 MB on Linux, Windows and macOS arm64, and spends more CPU per event:
against it, the regular library publishes 7-32% more events per second in the C NetTest and spends 14-21% less CPU per
received event on Windows and macOS (see the release notes of 3.21.0). On macOS x64 the two libraries are about the
same size (66-68 MB), and no speed-up of the regular one is expected there. For .NET:

| Package                                                                                       | Libraries              |
|-----------------------------------------------------------------------------------------------|------------------------|
| [DxFeed.Graal.Native](https://www.nuget.org/packages/DxFeed.Graal.Native)                     | `compact`              |
| [DxFeed.Graal.Native.O3](https://www.nuget.org/packages/DxFeed.Graal.Native.O3)               | regular (since 3.21.0) |
| [DxFeed.Graal.Native.Oracle](https://www.nuget.org/packages/DxFeed.Graal.Native.Oracle)       | `oracle`               |
| [DxFeed.Graal.Native.Oracle.G1](https://www.nuget.org/packages/DxFeed.Graal.Native.Oracle.G1) | `oracle-g1`            |

`DxFeed.Graal.Net` depends on `DxFeed.Graal.Native`; each of the other packages replaces it with the same version (its
README shows how: `ExcludeAssets="all"` on `DxFeed.Graal.Native`).

**One isolate per process in `oracle-g1`.** A second `graal_create_isolate`, or one after `graal_tear_down_isolate`,
aborts the process. Create one isolate and keep it for the lifetime of the process.

**A wrong heap or GC value ends the process in `oracle-g1`.** The G1 GC reads `-Xmx`, `-Xms`, `-Xmn`,
`-XX:MaxHeapSize`, `-XX:MinHeapSize`, `-XX:MaxNewSize`, `-XX:MaxRAM`, `-XX:MaxRAMPercentage`,
`-XX:ReservedAddressSpaceSize`, `-XX:ParallelGCThreads`, `-XX:ConcGCThreads` and `-XX:MaxGCPauseMillis` when
`graal_create_isolate` starts. A value that it cannot parse (`-Xmx64q`), or a maximum heap size larger than the address
space, makes Oracle GraalVM print one line to stderr (`Error while parsing '-Xmx64q'`) and end the process with the exit
code 1: `graal_create_isolate` does not return, also with `ignore_unrecognized_args`. Check these values before the
call. Other wrong options fail `graal_create_isolate` as in the other variants.

`docs/graal-native-sdk-build-info.properties` of an archive records the variant and what native-image resolved for it.

**License.** The libraries of the Oracle variants are built with Oracle GraalVM and contain its runtime, which is distributed
under the [GraalVM Free Terms and Conditions](https://www.oracle.com/downloads/licenses/graal-free-license.html); the
code of the SDK stays under MPL-2.0.

**Benchmark archives.** To compare builds, the library can also be built with another GraalVM and for a newer CPU level
than the releases. Such archives are never released: the TeamCity build `Benchmark archive` builds them for Linux x64
and keeps them as its artifacts only, named
`graal-native-sdk-<version>-amd64-linux-bench-<variant>-<GraalVM>-<march>.zip`, next to their build-info files (see
[.teamcity/README.MD](.teamcity/README.MD#benchmark-archives)). The `graalvm.*` and `native-image.*` values of the
build-info file name the build. Two Maven options make them:

- `-Dmarch=<level>`: the target machine of native-image (`-march`). Every release archive is built with the default,
  `compatibility`, the baseline CPU of its architecture. A newer level, such as `x86-64-v3` (AVX2) or `armv8.1-a`, runs
  only on a CPU that has it, and `native` is the CPU of the build machine; `native-image -march=list` prints the levels.
  The archive keeps its name, `native-image.march` of its build-info file names the level, and the build fails when
  native-image resolved another one. Not for the iOS builds.
- `-Dgraalvm.version=<version>` with `JAVA_HOME` at that GraalVM: the `GRAALVM_VERSION` of its `release` file, such as
  `25.6.5.1` or `25.0.1`. The limits:
  - the code is compiled against `org.graalvm.sdk:graal-sdk` of that version, which must be in the Maven repositories;
  - the svm dependencies: GraalVM 25.4 and later (with `lib/svm/builder/svm-shared.jar`) give the build their own svm
    jars; an older GraalVM selects the `svm-core` profile, which takes `org.graalvm.nativeimage:svm` of
    `svm-core.version` (`25.0.1`) from Maven, so set `-Dsvm-core.version` to the same version; the sources of
    `src/main/java-svm-shared` or `src/main/java-svm-core` use internal classes of svm and may need changes for
    another version;
  - the plugin version: native-maven-plugin `graalvm-native-maven-plugin.version` is 1.1.14 for GraalVM 25.4 and later
    and 0.10.6 in the `svm-core` profile; another GraalVM may need another `-Dgraalvm-native-maven-plugin.version`;
  - the build fails when `graal_isolate.h` of that GraalVM declares something else than the headers of the SDK (not
    checked in the `svm-core` profile: a GraalVM before 25.4 generates an older version of the header);
  - the `oracle` and `oracle-g1` variants need Oracle GraalVM of exactly that version;
  - the Docker image tag: on TeamCity, a Linux build runs in the image `graalvm:linux-x64-<GraalVM version>`
    (`graal-<version>`, `oracle-graal-<version>`, `jdk-<version>`, see
    [GraalVM versions](.teamcity/README.MD#graalvm-versions)), which `Build & Push a Docker Image [Linux, x64]` has to
    build first with that `env.GRAALVM_VERSION`.

### Security updates of GraalVM and the JDK

A library contains the JDK classes and the compiled code of the GraalVM that built it, so a security fix of the JDK or
of GraalVM reaches an application only with a new version of the SDK. The release notes of a version that changes the
GraalVM name the GraalVM of its platforms, and `docs/graal-native-sdk-build-info.properties` of an archive names the GraalVM that built
its library.

The SDK follows the Critical Patch Updates of the JDK (the third Tuesday of January, April, July and October) and the
GraalVM releases that fix vulnerabilities between them: a version built with the fixed GraalVM is released within 30
days, and at once when a fixed vulnerability is known to affect the libraries (see
[Security updates](#security-updates) in the release instructions).

**macOS x64 and the iOS Simulator x64.** No GraalVM newer than GraalVM for JDK 25.0.1 is released for macOS x64, so the
`x86_64-osx` library, the x64 library of `ios-simulator` and the macOS x64 and iOS Simulator x64 parts of the
XCFramework are built with it. They get no security fixes of the JDK or of GraalVM made after JDK 25.0.1 (October 2025);
only their trust store (`cacerts`, `blocked.certs`) comes from the GraalVM of the other platforms. They are deprecated
in 3.21.0 and removed in 4.0.0: macOS 26 is the last macOS for Intel Macs, and Xcode 27 runs on Apple silicon only.
On Apple silicon, use the arm64 libraries; on an Intel Mac, take this into account when the application connects to
servers that you do not control.

### Windows on ARM and 32-bit systems

**Windows on ARM.** The SDK is built with GraalVM Native Image, which does not build for Windows on ARM yet
([oracle/graal#9215](https://github.com/oracle/graal/issues/9215)). The arm64 archive will appear when it does. Until
then, an arm64 process cannot load the SDK. An x64 application runs on Windows on ARM under the x64 emulation of
Windows 11 and can load the x64 library, but we do not test this configuration.

**32-bit systems.** There will be no 32-bit archives: GraalVM Native Image builds only 64-bit libraries, and the JDK no
longer has the 32-bit x86 ports (removed in JDK 24 on Windows and in JDK 25 on Linux). This also applies to 32-bit
applications on a 64-bit system. Such an application can receive the data over
[dxLink](https://kb.dxfeed.com/en/market-data-api/dxlink.html), the WebSocket protocol of dxFeed, without a native
library.

## Using the C API

### Conventions

- **Names.** A function is named `dxfg_<Java class>_<method>` after the class and the method of the
  [dxFeed Java API](https://docs.dxfeed.com/dxfeed/api/overview-summary.html) that it calls, so the Java API
  documentation describes what it does. A number at the end tells the overloads apart (`dxfg_DXFeed_getLastEvent2`).
  The functions of the SDK itself have lower-case names (`dxfg_system_set_property`).
- **Threads.** Every function takes the `graal_isolatethread_t *` of the calling thread first, see
  [Isolates](#isolates).
- **Handles.** The structures with the `handler` field (`dxfg_endpoint_t`, `dxfg_subscription_t`, the listeners, etc.)
  are handles of Java objects: the Java object is not collected until its handle is released with
  `dxfg_v4_JavaObjectHandler_release(thread, &object->handler)`. The other structures (events, symbols, instrument
  profiles, lists) are copies of the data of Java objects.
- **Memory.** What a function returns belongs to the caller, who releases it with the function that its description
  names: `dxfg_v4_JavaObjectHandler_release` for handles, `dxfg_v4_EventType_release` and
  `dxfg_v4_event_type_list_release` for events, `dxfg_v4_String_release` for strings, etc. What the caller passes
  stays the caller's: the SDK copies what it needs during the call. The data passed to a callback (the events of a
  listener) belongs to the SDK and is released when the callback returns, so copy what is needed later.
- **Errors.** A function that returns a pointer returns `NULL` on error, the functions that return `int32_t` return
  `DXFG_EXECUTE_SUCCESSFULLY` (0) or `DXFG_EXECUTE_FAIL` (-1), and the ones that return `int64_t` return -1 on error.
  A boolean is an `int32_t`: 1 is true, 0 is false, -1 is an error. Results that are not returned are written to the
  parameters marked `DXFG_OUT`. A failed call stores the Java exception in the calling thread:
  `dxfg_v4_get_and_clear_thread_exception` writes it (the class, the message, the stack trace and the cause) to its
  out parameter and clears it, `dxfg_v4_Exception_release` releases it.
- **Deprecation.** The deprecated functions are marked `DXFG_DEPRECATED`: the compilers warn where they are used, and
  their descriptions name the replacements. To build code that still uses them without the warnings, define the macro
  empty before the headers: `#define DXFG_DEPRECATED(message)` (or disable the warning C4996 of MSVC).
  The deprecated functions are removed in 4.0.0, the next major release: keep the warnings on to find their calls and
  move each call to the function that its warning names.
- **The 3.x releases.** 3.21 is the last minor release of 3.x. When 4.0.0 is out, the 3.21 releases get only urgent
  fixes: an application that cannot move to 4.0.0 yet stays on the last 3.21 release.
- **Migrate by the replacement, never by the name.** The v4 functions name an overload by what it takes, so the same
  name may stand for another overload in the two generations: `dxfg_DXEndpoint_getInstance2` is replaced by
  `dxfg_v4_DXEndpoint_createWithRole`, not by `dxfg_v4_DXEndpoint_getInstance` (the twin of
  `dxfg_DXEndpoint_getInstance`), and `dxfg_Schedule_getInstance` by `dxfg_v4_Schedule_getInstanceByProfileHandle`,
  not by `dxfg_v4_Schedule_getInstance`. Take the replacement from the deprecation message or from the `replacements`
  of the function in `dxfg-api.json` (see [API description](#api-description)). The 11 older functions whose
  `dxfg_v4_` name is another overload, and the replacements that are alternatives of another shape
  (`dxfg_DXEndpoint_executor` -> `dxfg_v4_DXEndpoint_Builder_withExecutor`), are listed in the "The v4 functions"
  group of the C API reference and in the wrapper guide ("Tiers and versioning").
- **The v4 functions.** The `dxfg_v4_` functions (`dxfg_v4_<area>.h`, included by `dxfg_api.h`) do what the older
  functions do in one form: they return the `int32_t` status only, write the result to the last parameter, marked
  `DXFG_OUT`, take the exception with `dxfg_v4_get_and_clear_thread_exception`, return collections as
  `dxfg_v4_<element>_list` and have no digit suffixes. An older function that has a v4 twin is deprecated. The rules
  are in the "The v4 functions" group of the C API reference. The older and the v4 functions can be mixed.
- **The v4 generation.** The `dxfg_v4_` prefix names a generation of the C API, not a release of the SDK: later
  releases, major ones included, add functions with the same prefix. A new generation appears only when the rules of
  the v4 functions change. It is named after the major release in which it becomes the only one: the v4 functions
  become the only ones in 4.0.0.
- **Stable and experimental functions.** A stable function changes only by deprecation and is removed only in a major
  release. An experimental function is marked `DXFG_EXPERIMENTAL` and says so in its description (the "Experimental
  declarations" page of the C API reference lists them): it may change or be removed in a minor release, and an
  incompatible change gives it a new name. The experimental functions are the ones whose shape is not settled yet: the
  feed filters, the ready signal of an event queue, the event peek of `TimeSeriesTxModel`, the listener of the message
  connectors and the last connection errors. The login handler was experimental in 3.20.0 and is stable since 3.21.0,
  with the same names. The transaction models (`IndexedTxModel`, `TimeSeriesTxModel`,
  `IndexedEventTxModel`), `SubscriptionController`, `DXFeedSubscription.getSubscriptionController` and
  `getTotalDroppedEvents` and the Nuam and `OrderImbalance` events were experimental from 3.13.0 to 3.18.0 and are
  stable now. Some of them call Java members that are `@Experimental` in QD: a change of such a member does not reach
  the C function, and if the member is removed without a replacement, the function stays, its body is replaced by one
  that fails with `UnsupportedOperationException`, and the function is deprecated and removed only in a major release.
  The marker expands to nothing; to see where the experimental functions are used, define it before the headers, e.g.
  `#define DXFG_EXPERIMENTAL [[deprecated("experimental")]]`.

### Example

Prints the quotes of AAPL until Enter is pressed:

```c
#include <stdio.h>

#include "dxfg_api.h"

// Called on the threads of the SDK. The events are valid only during the call.
static void printQuotes(graal_isolatethread_t *thread, dxfg_v4_event_type_list *events, void *userData) {
    (void)thread;
    (void)userData;

    for (int32_t i = 0; i < events->size; i++) {
        if (events->elements[i]->clazz == DXFG_EVENT_QUOTE) {
            const dxfg_v4_quote_t *quote = (const dxfg_v4_quote_t *)events->elements[i];

            printf("%s bid %g x %g, ask %g x %g\n", quote->market_event.event_symbol, quote->bid_price,
                   quote->bid_size, quote->ask_price, quote->ask_size);
        }
    }
}

// Prints and releases the exception of the last failed call on this thread.
static int printException(graal_isolatethread_t *thread) {
    dxfg_v4_exception_t *exception = NULL;

    if (dxfg_v4_get_and_clear_thread_exception(thread, &exception) == DXFG_EXECUTE_SUCCESSFULLY && exception != NULL) {
        fprintf(stderr, "%s: %s\n", exception->class_name, exception->message != NULL ? exception->message : "");
        dxfg_v4_Exception_release(thread, exception);
    }

    return 1;
}

int main(void) {
    graal_isolate_t *isolate = NULL;
    graal_isolatethread_t *thread = NULL;

    if (graal_create_isolate(NULL, &isolate, &thread) != 0) {
        return 1;
    }

    dxfg_v4_endpoint_t *endpoint = NULL;
    if (dxfg_v4_DXEndpoint_create(thread, &endpoint) != DXFG_EXECUTE_SUCCESSFULLY ||
        dxfg_v4_DXEndpoint_connect(thread, endpoint, "demo.dxfeed.com:7300") != DXFG_EXECUTE_SUCCESSFULLY) {
        return printException(thread);
    }

    dxfg_v4_feed_t *feed = NULL;
    dxfg_v4_subscription_t *subscription = NULL;
    dxfg_v4_feed_event_listener_t *listener = NULL;
    if (dxfg_v4_DXEndpoint_getFeed(thread, endpoint, &feed) != DXFG_EXECUTE_SUCCESSFULLY ||
        dxfg_v4_DXFeed_createSubscription(thread, feed, DXFG_EVENT_QUOTE, &subscription) != DXFG_EXECUTE_SUCCESSFULLY ||
        dxfg_v4_DXFeedEventListener_new(thread, &printQuotes, NULL, &listener) != DXFG_EXECUTE_SUCCESSFULLY ||
        dxfg_v4_DXFeedSubscription_addEventListener(thread, subscription, listener) != DXFG_EXECUTE_SUCCESSFULLY) {
        return printException(thread);
    }

    // The symbol is copied by the call, so it can be on the stack.
    dxfg_v4_string_symbol_t symbol = {{STRING}, "AAPL"};
    if (dxfg_v4_DXFeedSubscription_addSymbol(thread, subscription, &symbol.supper) != DXFG_EXECUTE_SUCCESSFULLY) {
        return printException(thread);
    }

    printf("Press Enter to stop\n");
    getchar();

    // Releasing the last handle of the listener waits for its calls in progress: no calls after it.
    dxfg_v4_DXFeedSubscription_close(thread, subscription);
    dxfg_v4_JavaObjectHandler_release(thread, &listener->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &subscription->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &feed->handler);
    dxfg_v4_DXEndpoint_close(thread, endpoint);
    dxfg_v4_JavaObjectHandler_release(thread, &endpoint->handler);

    // Stops the listeners and the endpoints that are still open, otherwise graal_tear_down_isolate waits for their
    // threads.
    dxfg_v4_system_shutdown(thread);
    graal_tear_down_isolate(thread);

    return 0;
}
```

Add the listeners before the symbols: adding a listener to an attached subscription that already has symbols fails
(`IllegalStateException`).

### Samples and wrappers

[DxfgClient](src/main/c/src/apps/DxfgClient) is a console application with a sample for every part of the API:
`DxfgClient --list` lists them with their options and examples, `DxfgClient <case> [-D<name>=<value>...] [<options>]`
runs one (the `-D` options set system properties).

| Area                       | Cases (short names)                                                                                                                    |
|----------------------------|----------------------------------------------------------------------------------------------------------------------------------------|
| Endpoints, subscriptions   | `DxEndpointSubscriptionCase` (`es`), `DxEndpointTimeSeriesSubscriptionCase` (`ets`), `DxEndpointMonitoringCase` (`em`), `MessageConnectorsCase` (`mc`), `DxLinkCase` (`dxl`), `LoginHandlerCase` (`lh`) |
| Last events, promises      | `GetLastEventCase` (`gle`), `LastEventIfSubscribedCase` (`le`), `PromiseCase` (`p`), `PromisesAllOfCase` (`pao`), `IndexedEventsPromiseCase` (`iep`) |
| Models                     | `OrderBookModelCase` (`obm`), `IndexedEventModelCase` (`iem`), `TxIndexedEventModelCase` (`txiem`), `IndexedEventTxModelCase` (`ietxm`) |
| Historical data            | `OnDemandServiceCase` (`ods`), `HistoryEndpointCase` (`he`)                                                                            |
| Instrument profiles        | `LiveIpfCase` (`li`), `ReaderIpfCase` (`ri`), `InstrumentProfileReaderBench` (`ipf`), `InstrumentProfileFieldCase` (`ipfi`), `InstrumentProfileCustomFieldsCase` (`ipcf`) |
| Schedule                   | `ScheduleCase` (`sch`), `Schedule2Case` (`sch2`)                                                                                       |
| Glossary                   | `AdditionalUnderlyingsCase` (`au`), `CfiCase` (`cfi`), `PriceIncrementsCase` (`pi`)                                                    |
| Price levels (ORCS)        | `OrcsCase` (`orcs`)                                                                                                                    |
| System                     | `SystemPropertiesCase` (`sp`), `LoggingCase` (`l`), `ExceptionCase` (`ex`), `ExecutorBaseOnConcurrentLinkedQueueCase` (`eb`), `FinalizeListenerCase` (`fl`) |
| QDS tools                  | `Qds`: the QDS tools of the Java API (`DxfgClient qds connect demo.dxfeed.com:7300 Quote AAPL`)                                         |

To record a tape without losses, use `dump -t` for what a source sends (a file, a tape, data pushed to the address)
and the tool `record` of the SDK for a subscription:
`DxfgClient qds record demo.dxfeed.com:7300 TimeAndSale AAPL -c stream -t tape.qds --stop-after 1m`. Both write on the
reading thread of the connection, so a tape that falls behind makes the source wait. `connect -t` writes from the
buffer of its endpoint and drops the oldest records when the buffer is full. `record` writes with the QTP writer of
the SDK (`.gz`, `.zip` and split files too). The source must not drop records either: a `STREAM_PUBLISHER`
endpoint, a tape, or a feed server with room for a slow client. Ctrl+C or SIGTERM stops `record` cleanly: the tape is
drained and closed, and the exit code is 0; a second one ends the process at once. The clone form
`DxfgClient qds record <address> :7701 -t tape.qds` records the subscription of the peers that connect to `:7701` and
sends them no data. The details and the size of the buffer of `connect` are in the description of `dxfg_v4_Tools_main`
in [dxfg_v4_qds.h](src/main/c/api/dxfg_v4_qds.h).

[NetTest](src/main/c/src/apps/NetTest) publishes generated events at a fixed rate and prints the statistics of the QD
tool `NetTest p`, for publishing benchmarks over the C API.

The [C tests](src/main/c/tests) are small programs too. Our ready-made wrappers:

- .NET: [dxfeed-graal-net-api](https://github.com/dxFeed/dxfeed-graal-net-api)
- C++: [dxfeed-graal-cxx-api](https://github.com/dxFeed/dxfeed-graal-cxx-api)
- Swift: [dxfeed-graal-swift-api](https://github.com/dxFeed/dxfeed-graal-swift-api)
- Go: [dxfeed-graal-go-api](https://github.com/dxFeed/dxfeed-graal-go-api)

### Wrapper guide and conformance kit

For a wrapper of your own (3.14.0 and newer):

- The [wrapper guide](docs/wrapper-guide/index.md) states the contract between the SDK and a wrapper: threads and
  attachment, ownership, return codes and outcomes, tiers and the start-up check, which delivery to use for what, and
  how to bind the [QTP writer](docs/wrapper-guide/tape.md), which writes QD tapes and publishes records to QD peers
  without an isolate. It is the "Wrapper guide" of the C API reference, and every archive has it in
  `docs/wrapper-guide/`.
- The conformance kit checks a wrapper by running it: a runner (C++17 source) sends the requests of scenarios to an
  adapter that you write in the wrapper's language, and checks the responses against an endpoint with the role
  `DXFG_ENDPOINT_ROLE_LOCAL_HUB`, with no network. The archives with a dynamic library and `CMakeLists.txt` have it in
  `kit/`: the runner, the [protocol](src/main/kit/protocol.md), the scenarios and a reference adapter on the C API,
  see [src/main/kit/README.md](src/main/kit/README.md). What it proves and what it cannot is on
  [its page](docs/wrapper-guide/kit.md) of the guide.

### Version and features

A wrapper checks the library before it binds the other functions, with three functions of `dxfg_v4_system.h`
(3.13.0 and newer; a library without them is older):

- `dxfg_v4_system_get_version` writes the release version (`3.13.0`), released with `dxfg_v4_String_release`;
- `dxfg_v4_system_get_advanced_revision` writes the revision of the experimental functions;
- `dxfg_v4_system_is_feature_supported` tells whether a feature is supported (`DXFG_V4_FEATURE_EVENT_QUEUE`,
  `DXFG_V4_FEATURE_SHARED_EVENT_QUEUE`, `DXFG_V4_FEATURE_EVENT_QUEUE_READY_SIGNAL`, `DXFG_V4_FEATURE_FEED_FILTER`,
  `DXFG_V4_FEATURE_TIME_SERIES_TX_MODEL_EVENT_PEEK`, `DXFG_V4_FEATURE_MESSAGE_CONNECTORS` and the others of
  `dxfg_v4_system.h`); an unknown name is not supported, not an error.

Bind the stable functions always, and the experimental ones only when the revision equals
`DXFG_V4_ADVANCED_REVISION` of the headers the wrapper was built with; otherwise treat the experimental part as
missing. A wrapper that links to the library checks the same at start-up and stops before it calls an experimental
function.

```c
const char *version = NULL;
int32_t revision = 0;
int32_t supported = 0;

if (dxfg_v4_system_get_version(thread, &version) == DXFG_EXECUTE_SUCCESSFULLY) {
    printf("dxFeed Graal Native SDK %s\n", version);
    dxfg_v4_String_release(thread, version);
}

const int experimental = dxfg_v4_system_get_advanced_revision(thread, &revision) == DXFG_EXECUTE_SUCCESSFULLY &&
                         revision == DXFG_V4_ADVANCED_REVISION;

dxfg_v4_system_is_feature_supported(thread, DXFG_V4_FEATURE_SHARED_EVENT_QUEUE, &supported);
```

### API description

Every archive has `dxfg-api.json` next to the library (3.13.0 and newer): the C API in a form a wrapper generator
reads instead of parsing the headers. It is generated from the headers by the build, sorted and with LF line endings,
so it is the same on every platform:

- `schema_version`: the version of the format, now 1. It grows only when a field changes its meaning or goes away;
  a new field does not change it, so a reader ignores the fields it does not know;
- `sdk_version`, `advanced_revision` and `features`: what the three functions above report at runtime;
- `headers`: every header with its tier, `basic` or `advanced` (an advanced header declares experimental functions
  only and `dxfg_v4_api.h` does not include it);
- `functions`, `types` and `macros`, sorted by name: each with its header, its tier (`stable` or `experimental`) and
  `since`, the version that added it: `x.y.z` of a release (`3.12.0`, the first release of the v4 API, for its
  declarations of that release), or `before 3.12.0` for the older ones. A pre-release such as `3.13.0-rc1` or
  `3.13.0-SNAPSHOT` comes before `3.13.0`, so a declaration with `since` 3.13.0 is already in it;
- a function has its return type and its parameters with their types and `out` (`DXFG_OUT`). A returned pointer and
  an out parameter that receives a pointer (`**`) have `release`, the function that releases it, from its description
  or by the `<type>_release` convention. `deprecated` is null, or the message and the `replacements` of
  `DXFG_DEPRECATED`;
- a struct has its fields, an enum its enumerators, a function pointer type its parameters. Types, values and
  sizes are C text as the header writes it, not evaluated: an enumerator `value` is null when the header gives none,
  and then it is the previous value plus 1 (0 for the first), as in C;
- a field that has no machine-readable source is `unknown`: `threads` (reserved; the thread rules are in the
  descriptions) and a `release` that the description does not name.

The description covers the `dxfg_*` API only: `graal_isolate.h` and `graal_isolate_dynamic.h`, the isolate functions
that GraalVM declares (see [Isolates](#isolates)), are outside it, and a wrapper binds them by hand.

The build also checks the headers against the description of the last release,
[scripts/check-api-headers/baseline/dxfg-api.json](scripts/check-api-headers/baseline/dxfg-api.json): a stable
declaration is not changed or removed (a deprecated function may be removed from 4.0.0 on), an experimental one is
changed or removed only together with a higher `DXFG_V4_ADVANCED_REVISION`, and a new declaration has `@since` in its
description with a version later than the baseline. Parameter names may change; an enum may get new enumerators as
long as every enumerator keeps its value. So that the description is complete, the headers declare nothing inside a
conditional block other than the include guard and `#ifdef __cplusplus`, and no function bodies.

### Isolates

The SDK runs in an isolate (`graal_isolate.h`): a GraalVM instance with its own heap and Java state, created by
`graal_create_isolate`. Every thread that calls the SDK must be attached to it (`graal_create_isolate` attaches the
calling thread, `graal_attach_thread` the others) and passes its own `graal_isolatethread_t` to the SDK functions;
a thread detaches with `graal_detach_thread` before it exits. The handles of one isolate cannot be used in another.

The isolate arguments are passed in `graal_create_isolate_params_t.argv`, parsed like a command line (`argv[0]`, the
program name, is skipped):

```c
char *argv[] = {"app", "-Dlog.level=OFF", "-Xmx512m", "-XX:TearDownWarningSeconds=10"};
graal_create_isolate_params_t params;
memset(&params, 0, sizeof(params));
params.version = __graal_create_isolate_params_version;
params.argc = 4;
params.argv = argv;

graal_isolate_t *isolate = NULL;
graal_isolatethread_t *thread = NULL;
if (graal_create_isolate(&params, &isolate, &thread) != 0) {
    // the reason is printed to stderr
}
```

- `-D<name>=<value>`: a system property, as `dxfg_system_set_property` sets it after the creation.
- `-Xmx`, `-Xms`, `-Xmn`: the maximum, the initial and the young generation sizes of the heap.
- `-XX:` options of the isolate: `-XX:TearDownWarningSeconds=<seconds>` (see [Shutdown](#shutdown)),
  `-XX:-EnableSignalHandling` (on Linux and macOS the isolate does not install its no-op handlers of `SIGPIPE` and
  `SIGXFSZ`).

An unknown `-XX:` option or a wrong value fails `graal_create_isolate`, unless `ignore_unrecognized_args` is 1. In the
`oracle-g1` variant a wrong heap or GC value ends the process instead, see [Build variants](#build-variants).
`graal_isolate_dynamic.h` declares the same functions as pointer types (`graal_create_isolate_fn_t`, etc.) for loading
the library at run time (`dlopen`/`dlsym`, `LoadLibrary`/`GetProcAddress`); include it before `dxfg_api.h`, as both
headers have the same include guard. The C API documentation describes both headers.

`dxfg_v4_system_get_runtime_statistics()` (`dxfg_v4_system.h`, since 3.17.0) reads the heap use, the garbage
collections, the threads and the uptime of the isolate and the CPU time of the process into a
`dxfg_v4_runtime_stats_t`; the counters are cumulative, so a benchmark or a monitor reads it periodically and reports
the change. A value that the platform or the GC does not give is -1. The header documents the unit and the
availability of each field. A wrapper that loads the library at run time checks `DXFG_V4_FEATURE_RUNTIME_STATISTICS`
with `dxfg_v4_system_is_feature_supported()` first.

`dxfg_v4_system_get_build_info()` (`dxfg_v4_system.h`, since 3.19.0) tells how the library was built and
what runs it, for a benchmark to record next to its results: the QDS version (`DXFG_V4_BUILD_INFO_QD_VERSION`), the
vendor and version of the runtime (`DXFG_V4_BUILD_INFO_VENDOR`, e.g. `GraalVM CE 25.0.1+8.1`), the target machine of
the build (`DXFG_V4_BUILD_INFO_MARCH`, e.g. `compatibility`) and the garbage collectors (`DXFG_V4_BUILD_INFO_GC`; the
G1 GC of the `oracle-g1` variant names none, so the value is then the GC of the variant, `G1 GC`). The build-info file
of the archive (`docs/graal-native-sdk-build-info.properties`) has the same values and more; the function gives them
to a program that has only the library. The values are text for display and records, not for
parsing; new keys may come in any release. A wrapper checks `DXFG_V4_FEATURE_BUILD_INFO` first.

### Listeners

A listener created by a `dxfg_*Listener_new` function calls its function with the user data until it is deactivated:
when the last handle of the listener is released (`dxfg_v4_JavaObjectHandler_release`, the clones made by
`dxfg_v4_JavaObjectHandler_clone` count) or by `dxfg_v4_NativeListener_deactivate`. Both wait for the calls that are
in progress on other threads, so the user data can be freed right after they return. Do not hold the locks that
the listener's function takes while releasing it. A listener may be released or deactivated from its own callback.

QD may call a listener once more after `dxfg_v4_DXEndpoint_close`, `dxfg_v4_DXFeedSubscription_close` or
`dxfg_*_remove*Listener` returns, so remove the listener first and then release it. The state changes
of an endpoint are coalesced (e.g. `NOT_CONNECTED -> CONNECTED` without `CONNECTING`).

### Event queue

An application that cannot take calls from the threads of the SDK (e.g. a wrapper for a language with its own runtime)
receives the events of a subscription on its own thread with an event queue (`dxfg_v4_event_queue.h`):

1. Create the queue with `dxfg_v4_EventQueue_new`. As with a listener, do it before adding the symbols to a
   subscription attached to a feed; a detached subscription may already have symbols, but then add its listeners
   before the queue (QD refuses a listener on a subscription with symbols once a feed or a queue is attached).
2. On a thread of your own, call `dxfg_v4_EventQueue_poll` in a loop: it waits for the events and returns them as a
   `dxfg_v4_event_type_list` (release it with `dxfg_v4_event_type_list_release`). It returns
   `DXFG_EVENT_QUEUE_NO_EVENTS` after the timeout or `dxfg_v4_EventQueue_wakeUp`, and `DXFG_EVENT_QUEUE_CLOSED` once
   the queue is closed (`dxfg_v4_EventQueue_close`, the release of its handle, the close of the subscription,
   `dxfg_v4_system_shutdown`).
3. After a poll, compare `dxfg_v4_EventQueue_getDroppedEvents` with its previous value: a larger one means that events
   were lost before the returned ones.

The SDK retrieves the events only when the queue is polled. Meanwhile the lasting events (e.g. Quote) are conflated,
and the other ones (e.g. TimeAndSale) wait in a buffer of the subscription: up to 1000000 events by default (the system
property `com.devexperts.qd.impl.matrix.Agent.MaxBufferSize`, set before the first endpoint), beyond that the oldest
ones are dropped and counted. A `STREAM_FEED` endpoint drops nothing: it stops receiving data for all its
subscriptions until the full queue is polled. Poll a queue from one thread at a time. Closing an endpoint does not
end a poll, so poll with a finite timeout if the application closes the endpoints itself. The rules are in the
"Event queue" group of the C API reference.

One thread can serve many subscriptions and the models: create a shared queue with `dxfg_v4_EventQueue_create`, attach
each subscription with `dxfg_v4_EventQueue_attach` and a tag of your choice, and give the queue's executor
(`dxfg_v4_EventQueue_getExecutor`) to the models and the instrument profile collector. `dxfg_v4_EventQueue_pollTagged`
returns the events with the tag of their subscription (release the list with `dxfg_v4_tagged_event_list_release`), and
calls the listeners of the models on the polling thread:

```c
dxfg_v4_event_queue_t *queue = NULL;
dxfg_v4_EventQueue_create(thread, &queue);
dxfg_v4_EventQueue_attach(thread, queue, quotes, 1);  // before the symbols are added
dxfg_v4_EventQueue_attach(thread, queue, trades, 2);

dxfg_v4_executor_t *executor = NULL;
dxfg_v4_EventQueue_getExecutor(thread, queue, &executor);
dxfg_v4_IndexedTxModel_Builder_withExecutor(thread, builder, executor, &builder2);  // the model's listener runs in polls

for (;;) {
    dxfg_v4_tagged_event_list *events = NULL;
    int32_t result = dxfg_v4_EventQueue_pollTagged(thread, queue, 1000, 0, &events);
    if (result == DXFG_EVENT_QUEUE_CLOSED || result < 0) {
        break;
    }
    if (result == DXFG_EXECUTE_SUCCESSFULLY) {
        for (int32_t i = 0; i < events->size; i++) {
            handle(events->tags[i], events->elements[i]);
        }
        dxfg_v4_tagged_event_list_release(thread, events);
    }
}
```

Closing a subscription detaches only it; closing the queue or releasing the last handle of the queue and of its
executor stops every listener on the queue. Keep the queue or executor handle until the models are closed.

A host with an event loop (Python asyncio, an `epoll` loop, libuv) can poll without a reader thread: the experimental
`dxfg_v4_EventQueue_setReadySignal` gives the queue an OS object of the host (check
`DXFG_V4_FEATURE_EVENT_QUEUE_READY_SIGNAL`), which the SDK makes ready whenever the queue has work. The host creates,
owns and closes the object, resets it before each poll, and polls with the timeout 0 when the loop reports it ready.
On Linux, macOS and iOS the object is a non-blocking file descriptor, an `eventfd` or the write end of a pipe; a
descriptor that is blocking or read-only is refused:

```c
int fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
dxfg_v4_EventQueue_setReadySignal(thread, queue, DXFG_V4_READY_SIGNAL_FD, fd);

int epfd = epoll_create1(EPOLL_CLOEXEC);
struct epoll_event ev = { .events = EPOLLIN, .data.fd = fd };
epoll_ctl(epfd, EPOLL_CTL_ADD, fd, &ev);

for (bool running = true; running;) {
    struct epoll_event ready;
    if (epoll_wait(epfd, &ready, 1, -1) > 0) {
        uint64_t counter;
        read(fd, &counter, sizeof counter);  // reset before the poll
        dxfg_v4_event_type_list *events = NULL;
        int32_t result = dxfg_v4_EventQueue_poll(thread, queue, 0, 0, &events);
        if (result == DXFG_EXECUTE_SUCCESSFULLY) {
            handle(events);
            dxfg_v4_event_type_list_release(thread, events);
        } else if (result == DXFG_EVENT_QUEUE_CLOSED) {
            running = false;
        }  // DXFG_EVENT_QUEUE_NO_EVENTS: wait again
    }
}
close(fd);  // the loop closes the object, after the queue is closed
```

On Windows the object is an event: pass `(int64_t)(intptr_t)handle` of an auto-reset event with
`DXFG_V4_READY_SIGNAL_WINDOWS_EVENT` and wait for it with `RegisterWaitForSingleObject` or `WaitForSingleObject`.
Loops that cannot wait for a foreign object (the asyncio proactor loop and libuv on Windows) keep a reader thread that
polls with a timeout. A signal without work is possible (its poll returns `DXFG_EVENT_QUEUE_NO_EVENTS`); work is never
left without a signal. The contract is in the "Event queue" group of the C API reference.

### Message connectors

The message connectors of an endpoint (`dxfg_v4_message_connector.h`, since 3.14.0) tell what the endpoint is connected
to and how much data flows: one connector per address of the address string. Check
`dxfg_v4_system_is_feature_supported(thread, DXFG_V4_FEATURE_MESSAGE_CONNECTORS, &supported)` before binding the
functions. A sketch without error handling:

```c
#include <inttypes.h>
#include <stdio.h>

#include "dxfg_api.h"

// Called on the SDK thread `dxfg-MessageConnectorListener`; the handle is valid during the call only.
static void onStateChanged(graal_isolatethread_t *thread, dxfg_v4_message_connector_t *connector, void *userData) {
    int32_t state = -1;
    dxfg_v4_MessageConnector_getState(thread, connector, &state);
    printf("state %d\n", state); // the current state, which may be newer than the change that caused the call
}

void printConnectors(graal_isolatethread_t *thread, dxfg_v4_endpoint_t *endpoint) {
    dxfg_v4_message_connector_list *connectors = NULL;
    dxfg_v4_DXEndpoint_getConnectors(thread, endpoint, &connectors);

    for (int32_t i = 0; i < connectors->size; i++) {
        dxfg_v4_message_connector_t *connector = connectors->elements[i];
        const char *address = NULL;
        dxfg_v4_string_list *current = NULL;
        int32_t state = -1;
        dxfg_v4_message_connector_stats_t stats;

        dxfg_v4_MessageConnector_getAddress(thread, connector, &address); // the credentials are masked
        dxfg_v4_MessageConnector_getCurrentAddresses(thread, connector, &current);
        dxfg_v4_MessageConnector_getState(thread, connector, &state); // DXFG_V4_MESSAGE_CONNECTOR_STATE_*
        dxfg_v4_MessageConnector_getStatistics(thread, connector, &stats);
        printf("%s: state %d, %d current address(es), %" PRId64 " data records read\n", address, state,
               current->size, stats.read_data_records);

        dxfg_v4_String_release(thread, address);
        dxfg_v4_string_list_release(thread, current);
    }

    dxfg_v4_message_connector_list_release(thread, connectors); // releases the connector handles too
}

void watchConnectors(graal_isolatethread_t *thread, dxfg_v4_endpoint_t *endpoint) {
    // The listener is experimental: bind it only when the library has the revision of the headers.
    int32_t revision = -1;
    dxfg_v4_system_get_advanced_revision(thread, &revision);

    if (revision != DXFG_V4_ADVANCED_REVISION) {
        return;
    }

    dxfg_v4_message_connector_listener_t *listener = NULL;
    dxfg_v4_MessageConnectorListener_new(thread, &onStateChanged, NULL, &listener);
    dxfg_v4_DXEndpoint_addMessageConnectorListener(thread, endpoint, listener);
    printConnectors(thread, endpoint); // the listener gets the later changes only, not the current states
    // ...
    dxfg_v4_DXEndpoint_removeMessageConnectorListener(thread, endpoint, listener);
    dxfg_v4_JavaObjectHandler_release(thread, &listener->handler); // waits for a call in progress
}
```

- Lifetimes. `dxfg_v4_message_connector_list_release` releases the whole list with its handles; keep a connector
  longer with `dxfg_v4_JavaObjectHandler_clone`. The handles may be released in any order, also after the endpoint
  is closed. A connect to another address replaces the connectors (a replaced one answers as `DISCONNECTED`), so read
  the list anew rather than keeping it.
- Polling or a listener. Reading the list on a timer is enough for a status display. The listener is called on one
  SDK thread for all the endpoints of the isolate, one call at a time; fast changes may come as one call, so it reads
  the current state. It should return quickly; it may call any function of the SDK, `dxfg_v4_DXEndpoint_connect`
  included.
- Data flow. Data arrives when `read_data_records` grows between two reads of the statistics; `read_bytes` grows on
  heartbeats too. The counters are never reset: compute the rates from the differences.
- I/O statistics. `dxfg_v4_MessageConnector_getIoStatistics()` (since 3.18.0; check
  `DXFG_V4_FEATURE_MESSAGE_CONNECTOR_IO_STATISTICS` first) reads all ten cumulative I/O counters of QD's statistics
  into a `dxfg_v4_message_connector_io_stats_t`: the data and subscription records, the bytes, the lags and the
  round-trip times read and written, with the open and closed connections. The counters are cumulative since the
  connector was created, closed connections included. Units: records, bytes, and microseconds. The lags and the
  round-trip times are sums over the records: divide the difference of `read_data_lag_sum_us` by that of
  `read_data_records` for the average lag of the data received in an interval (the lag the peer reports plus the
  round-trip time), and the round-trip sums by the records of their direction (data plus subscription) for the
  round-trip time; an interval without records has no average. The round-trip time is 0 until the first heartbeats have gone both ways, about a second after the
  connect. QD's time marks are microseconds of a 30-bit clock that wraps every 17.9 minutes, so a single lag or
  round-trip time beyond about 537 s comes out wrong. The lag is meaningful on the side that receives data: a
  publisher reads no data, and its written lag counts the composing time only. On iOS and the iOS Simulator the ten
  counters stay 0 (no QD monitoring there). A connector stopped by a connect to another address, a disconnect or the
  close of its endpoint reads 0 for them (QD closes its statistics), so read the final values before the stop.
  `dxfg_v4_MessageConnector_getStatistics()` and its struct are unchanged.
- Control. Since 3.21.0 (check `DXFG_V4_FEATURE_MESSAGE_CONNECTOR_CONTROL` first) one connector of a multi-address
  endpoint can be stopped and started again, restarted or reconnected, and its reconnect delay read and set:
  `dxfg_v4_MessageConnector_stop()`, `_stopAndWait()`, `_start()`, `_restart()`, `_reconnect()`,
  `_getReconnectDelay()` and `_setReconnectDelay()` (milliseconds; a negative delay fails, a new delay restarts a
  started connector). A stopped connector stays in the list of its endpoint and starts again only through its handle
  (a start, a restart or a reconnect): `dxfg_v4_DXEndpoint_reconnect()` reconnects the started connectors only, and
  `dxfg_v4_DXEndpoint_connect()` to the same address does nothing, even with all the connectors stopped. The
  endpoint's state follows its connectors: with all of them stopped it is `NOT_CONNECTED`. The control of a connector
  that its endpoint closed (a connect to another address, a disconnect, the close) succeeds and changes nothing but
  the reconnect delay. `_stopAndWait()` may be called from the connector listener, which then waits for it, but not
  from the function of a login handler, which runs on a thread of the connector.
- Shutdown. `dxfg_v4_system_shutdown` stops the listener thread; release the handles after it.

The case `DxfgClient mc` ([MessageConnectorsCase](src/main/c/src/apps/DxfgClient/MessageConnectorsCase.hpp)) prints the
connectors every second with the rates and the state changes from a listener.

### Authentication

An address carries its credentials in one of three ways:

- a token in the address, `host:port[login=...]` as QDS defines it, or the `user` and `password` properties
  (`dxfg_v4_DXEndpoint_user`, `dxfg_v4_DXEndpoint_password`): fixed for the life of the connect, so a new token needs a
  connect with a new address;
- a login handler (since 3.20.0, stable since 3.21.0): `host:port[login=callback:<name>]` selects a handler that the
  application created with `dxfg_v4_LoginHandler_new` in `dxfg_v4_endpoint.h`. The handler keeps a current token,
  which the application can replace at any time, and calls a C function when the server asks for a login and the
  handler has no token to send. A token can thus be renewed without a restart.

The SDK masks the credentials as `****` in the texts it gives back: the message and the printed stack trace of an
exception (QD puts the address of a failed connect into it), the records of the logging listener, the address of a
message connector and of a connection error. It knows the keys `user`, `password`, `login`, `token`, `authToken` and
`auth` and the userinfo of a URL (`https://user:password@host`); a secret under another key passes, so an application
that logs an address itself masks it too.

A sketch of a token that expires, without error handling; `fetchTokenAsync` stands for the application's own code that
gets a token on another thread (an HTTP request) and then calls `onTokenFetched` on a thread attached to the isolate.
The `DxfgClient` case [LoginHandlerCase](src/main/c/src/apps/DxfgClient/LoginHandlerCase.hpp) is a complete sample:
`DxfgClient lh local` runs it against a local publisher that requires a login.

```c
#include "dxfg_api.h"

// Called on the thread that reads the connection, which receives nothing until the function returns: do not block.
static void onLogin(graal_isolatethread_t *thread, dxfg_v4_login_request_t *request, const char *reason,
                    void *userData) {
    // reason: "LOGIN Required" at the first login, "Access denied" when the server rejected the token
    // ("UNAUTHORIZED" in both cases for a dxlink: address)
    fetchTokenAsync(request); // keeps the request handle and answers it later
}

static void onTokenFetched(graal_isolatethread_t *thread, dxfg_v4_login_request_t *request, const char *value) {
    dxfg_v4_auth_token_t *token = NULL;
    dxfg_v4_AuthToken_createBearerToken(thread, value, &token);
    dxfg_v4_LoginRequest_complete(thread, request, token); // also the current token of the handler
    dxfg_v4_JavaObjectHandler_release(thread, &token->handler);
    dxfg_v4_JavaObjectHandler_release(thread, &request->handler);
}

void connectWithHandler(graal_isolatethread_t *thread, dxfg_v4_endpoint_t *endpoint) {
    dxfg_v4_login_handler_t *handler = NULL;
    dxfg_v4_LoginHandler_new(thread, "main", NULL, &onLogin, NULL, &handler);
    dxfg_v4_DXEndpoint_connect(thread, endpoint, "demo.example.com:7300[login=callback:main]");
    // ... shortly before the token expires, with a new token:
    //     dxfg_v4_LoginHandler_setToken(thread, handler, newToken);
    //     dxfg_v4_DXEndpoint_reconnect(thread, endpoint); // only when the live connection must switch at once
    // ... after the endpoint is closed or connected elsewhere:
    dxfg_v4_JavaObjectHandler_release(thread, &handler->handler); // waits for a call in progress
}
```

- Names. The name is the application's own string, so it can come from a configuration file. It is unique while its
  handler lives: a second `dxfg_v4_LoginHandler_new` with the same name fails, and the release frees the name. A
  connect with the name of no handler fails and the exception names it. The prefix `callback:` is reserved: a basic
  login of a user named `callback` (`login=callback:<password>`) is taken for a handler name, so give such a user with
  `user=` and `password=` instead.
- When the function is called. Every new connection and every login request of a server send the current token
  without a call if it differs from the token sent before. The function is called when there is no current token or the
  server rejected that same token; the reason gives the text of the server.
- Answers. `dxfg_v4_LoginRequest_complete` answers during the call or later from any thread attached to the isolate; the
  token also becomes the current token, unless `dxfg_v4_LoginHandler_setToken` or another request changed it after the
  request was made, so a slow answer does not revert a newer token. The function owns the request handle and releases
  it before or after answering. A NULL token is an error and leaves the request unanswered.
- Renewal. `dxfg_v4_LoginHandler_setToken` before the token expires is enough for the next connection and the next
  login request of the server. It does not answer a request that is already waiting: answer that one with
  `dxfg_v4_LoginRequest_complete`, or its connection stays without data until the server's authentication timeout.
  An authorized connection keeps its token until it connects again: QTP has no way to send
  a new token over a live connection. Call `dxfg_v4_DXEndpoint_reconnect` when it must switch at once.
  `dxfg_v4_LoginHandler_setToken` with NULL clears the token, so the next connection calls the function; QDS 3.359 can
  fail a later login request of a server on a live connection without a token with an internal error, so clear the
  token before a reconnect, not on a live connection.
- Failures. `dxfg_v4_LoginRequest_fail` logs the message (never put a secret in it). QDS 3.359 neither closes nor
  reconnects the connection of a failed request: it stays connected without data until the server closes it after its
  authentication timeout (5 minutes by default) and the connection reconnects. To try again sooner, set or clear the
  token and call `dxfg_v4_DXEndpoint_reconnect`.
- Release. After `dxfg_v4_JavaObjectHandler_release` of the handler returns, the function is not running and is not
  called again, so the user data can be freed; the pending requests fail. The connections that still use the handler
  send its current token when they connect again and fail every later login request; clear the token before the release
  to stop that.
- dxLink. A `dxlink:` address takes `[login=callback:<name>]` too and sends the value of the tokens as the dxLink AUTH
  token: the bearer token `abc` goes as `abc`. A dxLink server asks for a login on every connection and gives the same
  reason, `UNAUTHORIZED`, after a rejected token, so the handler cannot tell a rejection from a new connection. Each
  connector of the address therefore sends each current token once without a call: the next login request with the same
  current token, whether a new connection or a rejection, calls the function. A rejected token is thus never sent
  again by itself, and a connect again with an unchanged token costs one call. The function cannot tell whether the
  server rejected the token it has: answer with that token only when it is known to be still valid, otherwise fetch a
  new one or fail the request. An answer with a rejected token is rejected again and calls the function again, so the
  connection keeps sending it until the function answers otherwise. `dxfg_v4_LoginHandler_setToken` arms a send
  without a call again, also with the same value.

### ORCS requests

A request to the ORCS price level service (`dxfg_v4_orcs.h`) holds its thread until the result comes. Two timeouts, in
milliseconds, limit the wait since 3.21.0 (check `DXFG_V4_FEATURE_ORCS_REQUEST_TIMEOUTS` first):

- `dxfg_v4_PriceLevelService_setRequestSendingTimeout()`: the time until the request is sent, a missing connection
  included; 60 seconds by default.
- `dxfg_v4_PriceLevelService_setRequestRunningTimeout()`: the time from the sending to the result; no limit by default,
  so set it when the server may stay silent.

The timeout 0 means no limit, a negative one fails. To cancel a request, close the service from another thread with
`dxfg_v4_PriceLevelService_close()`: every request of this service in progress fails. Release the handle of the service
after the requests have returned.

### Instrument profile requests

`dxfg_v4_InstrumentProfileReader_readFromFilePromise()` (`dxfg_v4_ipf.h`, since 3.21.0; check
`DXFG_V4_FEATURE_IPF_READ_PROMISE` first) reads the instrument profiles from a URL or a file without blocking the
calling thread. The connect and read timeouts, in milliseconds, belong to this read only; 0 means no timeout. The
variants `...WithUserAndPasswordPromise()` and `...WithTokenPromise()` take the credentials.
`dxfg_v4_Promise_cancel()` closes the connection and frees the thread.
`dxfg_v4_Promise_List_InstrumentProfile_getResult()` returns the profiles.

The other reads and `dxfg_v4_IPFSymbolFilter_create()` hold the calling thread and use the timeouts of the isolate: 30
seconds for the connect and 60 seconds for each read. The system properties
`com.devexperts.io.URLInputStream.connectTimeout` and `com.devexperts.io.URLInputStream.readTimeout` change them: set them before the first read.

### Data scheme

The data scheme lists the QD records, their fields and the types of the fields. Two kinds of properties change it:

- `scheme` selects the scheme of the isolate. It is read once, when the first endpoint is created: set it before that,
  with `dxfg_v4_system_set_property` or as a `-D` option of the isolate (see [Isolates](#isolates)); a later change has
  no effect. The value `ext:dxfeed,<file>` puts an XML file of your own over the built-in scheme. Several files are
  separated by commas. A file is a path relative to the current directory or a URL; an absolute Windows path must be
  written as a URL, such as `file:///C:/app/overlay.xml`.
- `dxscheme.*` properties adjust the scheme, the built-in or your own, for each endpoint: `dxscheme.nanoTime` set to
  `true` turns on the nanosecond precision of the event times. Set them for one endpoint with
  `dxfg_v4_DXEndpoint_Builder_withProperty`, or as system properties for the endpoints created after that; a property of
  the builder takes precedence. So endpoints of one isolate can have different schemes.

This overlay file stores the decimal fields as tiny decimals:

```xml
<?xml version="1.0" encoding="UTF-8"?>
<dxfeed xmlns="https://www.dxfeed.com/datascheme">
    <types>
        <type name="decimal" base="tiny_decimal" mode="update"/>
    </types>
</dxfeed>
```

```c
dxfg_v4_system_set_property(thread, "scheme", "ext:dxfeed,overlay.xml");
```

A file that is missing or wrong fails the creation of the endpoint with an `IllegalArgumentException` that names the
cause. The log line `Using scheme` of the first endpoint shows the digest of the scheme, which differs from the digest
of the built-in one. The format of the file is described by
[dxfeed-schema.xsd](https://github.com/devexperts/QD/blob/master/dxfeed-scheme/src/main/resources/dxfeed-schema.xsd).
### Shutdown

The threads of an open endpoint do not stop on `Thread.interrupt()`, so `graal_tear_down_isolate` waits
for them forever while any endpoint is open. Before tearing down the isolate (or exiting the process):

1. Call `dxfg_v4_system_shutdown`. It deactivates all the listeners (`dxfg_v4_NativeListener_deactivateAll`: no
   listener is called after it returns, the ones created later are never called) and closes the event queues (the
   polls return `DXFG_EVENT_QUEUE_CLOSED`), then closes all the endpoints
   (including the default ones of `dxfg_v4_DXEndpoint_getInstance`, `dxfg_v4_DXFeed_getInstance`, etc.) and instrument
   profile connections created through the SDK and waits for the termination of the endpoints
   (`dxfg_v4_system_close_all_and_await_termination`). It cannot be undone; call it in the explicit shutdown of the
   application, not from an exit handler of a DLL.
2. Release the remaining handles and call `graal_tear_down_isolate`. It also waits for the other threads attached to
   the isolate to detach (`graal_detach_thread`). A wrapper that keeps threads attached until they end (a thread pool,
   isolate threads kept in thread-local storage) calls `graal_detach_all_threads_and_tear_down_isolate` instead, once
   none of those threads runs an SDK function: it detaches them all and tears the isolate down.

What `dxfg_v4_system_shutdown` guarantees and what it does not (`dxfg_v4_system.h` has the details):

- A second call is allowed. The listeners stay deactivated; the call closes what was created since the previous one
  (event queues, endpoints, instrument profile connections) and returns at once when nothing is left.
- Only the listeners of the `dxfg_*Listener_new` functions and `dxfg_v4_PromiseHandler_new` stop. The handlers of
  `dxfg_v4_Promise_whenDone` and `dxfg_v4_Promise_whenDoneAsync`, the functions of `dxfg_v4_Object_finalize` and the
  schedule filters of `dxfg_v4_DayFilter_new`/`dxfg_v4_SessionFilter_new` (and their `WithUserData` variants) are
  still called afterwards, so their user data lives until they have run or the isolate is torn down (a filter: until
  it is released). Their stoppable twins take a listener handle and stop with the other listeners:
  `dxfg_v4_Promise_whenDoneWithHandler`/`dxfg_v4_Promise_whenDoneAsyncWithHandler`,
  `dxfg_v4_Object_finalizeWithListener` and `dxfg_v4_DayFilter_newWithListener`/`dxfg_v4_SessionFilter_newWithListener`.
- It acts on its own isolate. A new isolate created after it works, also after `graal_tear_down_isolate` of the old
  one, except in `oracle-g1`, which allows one isolate per process: there a process does not get a new isolate after
  the shutdown.
- It waits without a limit. To bound the wait, call it on a thread of its own (attached to the isolate) and wait for
  that thread with a timeout. If the timeout expires, the call is still running: do not free the listeners' user data
  and do not tear the isolate down (the tear-down waits for that thread); keep waiting, or report the hang and end the
  process.

An endpoint terminates only after the tasks it scheduled on its executor have run. For an endpoint with the executor
of `dxfg_v4_ExecutorBaseOnConcurrentLinkedQueue_new`, which runs tasks only when asked, `dxfg_v4_system_shutdown`,
`dxfg_v4_system_close_all_and_await_termination` and `dxfg_v4_DXEndpoint_closeAndAwaitTermination` run those tasks on
the calling thread while they wait.

To find the threads that block the tear-down, pass `-XX:TearDownWarningSeconds=<seconds>` in
`graal_create_isolate_params_t.argv` (the debug builds use 10 seconds by default).

### LeakSanitizer

A process that exits without tearing the isolate down gets LeakSanitizer reports inside `libDxFeedGraalNativeSdk`:
up to about 11 KB in a few blocks (measured on Linux x64). They are not leaks. The blocks belong to the runtime of the
isolate, and the pointers to them are in the Java heap and the image heap, which the isolate maps itself; LSan does not
scan that memory. The blocks are:

- the heap size parameters (128 bytes) and the nodes of the heap address space (56 bytes each);
- the cached temporary direct buffers of the JDK, 8 KB and 2 KB, filled by the jvmstat thread;
- about 140 bytes for each thread that is still attached at exit (its parker).

Their total does not grow with the threads that attach and detach or with the endpoints, and after
`graal_tear_down_isolate` LSan reports none of them.

For the sanitizer tests of an application or a wrapper, either:

- tear the isolate down before the exit, as [Shutdown](#shutdown) describes (with
  `graal_detach_all_threads_and_tear_down_isolate` when threads stay attached). Nothing then needs to be suppressed, and
  LSan reports the leaks of the calling code, including the handles that are never released
  (`dxfg_v4_JavaObjectHandler_release`);
- or suppress the library: `leak:libDxFeedGraalNativeSdk` in the file of `LSAN_OPTIONS=suppressions=<file>`. LSan
  matches a suppression against every frame of the stack, so this one also hides the leaks of the calling code in the
  listeners and other callbacks that the SDK calls, and the handles that are never released. The release libraries have
  no symbols of their internal code, so a narrower suppression is not possible.

### Network activity

The QD monitoring started with the first endpoint includes the MARS plugin `TimeSyncTracker`, which sends UDP multicast
packets (`239.192.51.45:5145` by default) from every process to compare the clocks of the hosts. The SDK disables it
by default. To enable it, set the system property `com.dxfeed.sdk.TimeSyncTracker.enable` to `true` with
`dxfg_system_set_property` before creating the first endpoint.

### Deserialization

The SDK deserializes Java objects that come from a remote peer: the attachments of `Message` and `Configuration`, the
object fields of QD records and the results of the ORCS `PriceLevelService`. It accepts only the classes of the
allow-list `META-INF/SerialClassWhitelist.txt` in the library: the dxFeed and QD classes, the JDK collections, boxed
values and exceptions. An attachment of another class is NULL in C, an ORCS result of another class fails the call. QD
reads the list itself into its default deserialization context (since QD 3.358; QD 3.357 did not find it and the SDK
installed it by reflection).

The endpoint property `jmx.rmi.port` (set with `dxfg_DXEndpoint_Builder_withProperty`, `withProperties` or the
properties file of the endpoint) starts a JMX RMI connector and an RMI registry on that port. They listen on all
network interfaces, with no authentication and no TLS: whoever reaches the port can call the operations of the QD
MBeans and sends serialized Java objects that the allow-list does not cover. The property is not set by default. Do not
set it in production; if you need it, open the port only on a trusted network behind a firewall.

QD gives the connector no filter of its own. The process-wide filter of the JDK applies to every deserialization in the
isolate, the connector too: pass `-Djdk.serialFilter=<pattern>` in `graal_create_isolate_params_t.argv` (see
[Isolates](#isolates)) with the classes your JMX clients send, the classes of the allow-list and limits such as
`maxdepth`, then `!*`. The pattern syntax is described in
[ObjectInputFilter.Config](https://docs.oracle.com/en/java/javase/25/docs/api/java.base/java/io/ObjectInputFilter.Config.html#createFilter(java.lang.String)).
A class rejected by the filter is rejected even if the allow-list accepts it.

## Documentation

The C API reference (generated from the headers by Doxygen) of the latest release is at
https://dxfeed.github.io/dxfeed-graal-native-sdk/latest/, the reference of every release from 3.9.0 on at
`https://dxfeed.github.io/dxfeed-graal-native-sdk/<version>/` (the list of the versions:
https://dxfeed.github.io/dxfeed-graal-native-sdk/). It is also attached to every
[GitHub release](https://github.com/dxFeed/dxfeed-graal-native-sdk/releases) as
`graal-native-sdk-<version>-c-api-docs-html.zip`.

Find useful information in our self-service dxFeed Knowledge Base:

- [dxFeed Knowledge Base](https://kb.dxfeed.com/index.html?lang=en)
  * [Getting Started](https://kb.dxfeed.com/en/getting-started.html)
  * [Troubleshooting](https://kb.dxfeed.com/en/troubleshooting-guidelines.html)
  * [Market Events](https://kb.dxfeed.com/en/data-model/dxfeed-api-market-events.html)
  * [Event Delivery contracts](https://kb.dxfeed.com/en/data-model/model-of-event-publishing.html#event-delivery-contracts)
  * [dxFeed API Event classes](https://kb.dxfeed.com/en/data-model/model-of-event-publishing.html#dxfeed-api-event-classes)
  * [Exchange Codes](https://kb.dxfeed.com/en/data-model/exchange-codes.html)
  * [Order Sources](https://kb.dxfeed.com/en/data-model/qd-model-of-market-events.html#order-x)
  * [Order Book reconstruction](https://kb.dxfeed.com/en/data-model/dxfeed-order-book/order-book-reconstruction.html)
  * [Symbology Guide](https://kb.dxfeed.com/en/data-model/symbology-guide.html)

## Current State

### Event Types

- [x] [Order](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/Order.html) is a snapshot
  of the full available
  market depth for a symbol
- [x] [SpreadOrder](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/SpreadOrder.html) is
  a snapshot of the
  full available market depth for all spreads
- [x] [AnalyticOrder](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/AnalyticOrder.html)
  represents an
  extension of Order introducing analytic information, e.g., adding iceberg-related
  information to this order
- [x] [Trade](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/Trade.html) is a snapshot
  of the price and size
  of the last trade during regular trading hours and an overall day
  volume and day turnover
- [x] [TradeETH](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/TradeETH.html) is a
  snapshot of the price
  and size of the last trade during extended trading hours and the extended
  trading hours day volume and day turnover
- [x] [Candle](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/candle/Candle.html) - event with
  open, high, low, and
  close prices and other information for a specific period
- [x] [Quote](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/Quote.html) is a snapshot
  of the best bid and
  ask prices and other fields that change with each quote
- [x] [Profile](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/Profile.html) is a
  snapshot that contains the
  security instrument description
- [x] [Summary](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/Summary.html) is a
  snapshot of the trading
  session, including session highs, lows, etc.
- [x] [TimeAndSale](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/TimeAndSale.html) -
  represents a trade or
  other market event with price, like market open/close price, etc.
- [x] [Greeks](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/option/Greeks.html) is a snapshot
  of the option
  price, Black-Scholes volatility, and Greeks
- [x] [Series](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/option/Series.html) is a snapshot
  of computed values
  available for all options series for a given underlying symbol based on options market prices
- [x] [TheoPrice](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/option/TheoPrice.html) is a
  snapshot of the
  theoretical option price computation that is periodically performed
  by [dxPrice](http://www.devexperts.com/en/products/price.html) model-free computation
- [x] [Underlying](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/option/Underlying.html) is a
  snapshot of computed
  values available for an option underlying symbol based on the market’s option prices
- [x] [OptionSale](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/OptionSale.html) is a
  represents a trade or another market event with the price (for example, market open/close price,
  etc.) for each option symbol listed under the specified Underlying.
- [x] [Configuration](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/misc/Configuration.html)
  is an event with an
  application-specific attachment. In the C API the attachment is only a string (see `dxfg_message_t`):
  arbitrary Java attachments cannot be created or read in C, for a string payload prefer `TextConfiguration`
- [x] [Message](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/misc/Message.html) is an event
  with an
  application-specific attachment. In the C API the attachment is only a string (see `dxfg_message_t`):
  arbitrary Java attachments cannot be created or read in C, for a string payload prefer `TextMessage`
- [x] [TextConfiguration](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/misc/TextConfiguration.html)
  is an event with an application-specific text
- [x] [TextMessage](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/misc/TextMessage.html) is an event
  with an application-specific text
- [x] [OtcMarketsOrder](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/OtcMarketsOrder.html) is
  an extension of Order for the symbols traded on the OTC Markets
- [x] [MarketMaker](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/MarketMaker.html) is a
  snapshot of the aggregated top quotes of the market participants (such as market makers) for a symbol
- [x] [OrderImbalance](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/market/OrderImbalance.html) is the
  order book statistics during auctions: the imbalance between the buy and sell orders
- [x] [NuamOrder](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/custom/NuamOrder.html),
  [NuamTrade](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/custom/NuamTrade.html),
  [NuamTimeAndSale](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/custom/NuamTimeAndSale.html) are
  the extensions of Order, Trade and TimeAndSale for the symbols traded on the Nuam Exchange
- [x] [DailyCandle](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/candle/DailyCandle.html) (deprecated
  in the Java API, use Candle)

### Subscription Symbols

- [x] String
- [x] [TimeSeriesSubscriptionSymbol](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/osub/TimeSeriesSubscriptionSymbol.html) -
  represents subscription to time-series events
- [x] [IndexedSubscriptionSymbol](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/osub/IndexedEventSubscriptionSymbol.html) -
  represents subscription to a specific source of indexed events
- [x] [WildcardSymbol.ALL](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/osub/WildcardSymbol.html) -
  represents a
  *wildcard* subscription to all events of the specific event type
- [x] [CandleSymbol](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/candle/CandleSymbol.html) -
  symbol used
  with [DXFeedSubscription](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeedSubscription.html)
  class to
  subscribe for [Candle](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/event/candle/Candle.html)
  events

### Subscriptions & Models

- [x] [CreateSubscription](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeedSubscription.html)
  creates a new
  subscription for multiple event types *attached* to a specified feed
- [x] [CreateTimeSeriesSubscription](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeedTimeSeriesSubscription.html)
  extends DXFeedSubscription to conveniently subscribe to time series of events for a set of symbols
  and event
  types ([Java API sample](https://github.com/devexperts/QD/blob/master/dxfeed-samples/src/main/java/com/dxfeed/sample/api/DXFeedConnect.java))
- [x] [GetLastEvent](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeed.html#getLastEvent-E-)
  returns the last
  event for the specified event
  instance ([Java API sample](https://github.com/devexperts/QD/blob/master/dxfeed-samples/src/main/java/com/dxfeed/sample/api/DXFeedSample.java))
- [x] [GetLastEvents](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeed.html#getLastEvents-java.util.Collection-)
  returns the last events for the specified event instances list
- [x] [GetLastEventPromise](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeed.html#getLastEventPromise-java.lang.Class-java.lang.Object-)
  requests the last event for the specified event type and
  symbol ([Java API sample](https://github.com/devexperts/QD/blob/master/dxfeed-samples/src/main/java/com/dxfeed/sample/console/LastEventsConsole.java))
- [x] [GetLastEventsPromises](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeed.html#getLastEventsPromises-java.lang.Class-java.util.Collection-)
  requests the last events for the specified event type and symbol collection
- [x] [GetLastEventIfSubscribed](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeed.html#getLastEventIfSubscribed-java.lang.Class-java.lang.Object-)
  returns the last event for the specified event type and symbol if there’s a subscription for it
- [x] [GetIndexedEventsPromise](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeed.html#getIndexedEventsPromise-java.lang.Class-java.lang.Object-com.dxfeed.event.IndexedEventSource-)
  requests an indexed events list for the specified event type, symbol, and source
- [x] [GetIndexedEventsIfSubscribed](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeed.html#getIndexedEventsIfSubscribed-java.lang.Class-java.lang.Object-com.dxfeed.event.IndexedEventSource-)
  requests an indexed events list for the specified event type, symbol, and source if there’s a
  subscription for it
- [x] [GetTimeSeriesPromise](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeed.html#getTimeSeriesPromise-java.lang.Class-java.lang.Object-long-long-)
  requests time series of events for the specified event type, symbol, and time
  range ([Java API sample](https://github.com/devexperts/QD/blob/master/dxfeed-samples/src/main/java/com/dxfeed/sample/_simple_/FetchDailyCandles.java))
- [x] [GetTimeSeriesIfSubscribed](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXFeed.html#getTimeSeriesIfSubscribed-java.lang.Class-java.lang.Object-long-long-)
  requests time series of events for the specified event type, symbol, and time range if there’s a
  subscription for it
- [x] [TimeSeriesEventModel](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/model/TimeSeriesEventModel.html) -
  is a model
  of a list of time series
  events ([Java API sample](https://github.com/devexperts/QD/blob/master/dxfeed-samples/src/main/java/com/dxfeed/sample/ui/swing/DXFeedCandleChart.java))
- [x] [IndexedEventModel](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/model/IndexedEventModel.html)
  is a model of a
  list of indexed
  events ([Java API sample](https://github.com/devexperts/QD/blob/master/dxfeed-samples/src/main/java/com/dxfeed/sample/ui/swing/DXFeedTimeAndSales.java))
- [x] [OrderBookModel](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/model/market/OrderBookModel.html)
  is a model of
  convenient Order Book
  management ([Java API sample](https://github.com/devexperts/QD/blob/master/dxfeed-samples/src/main/java/com/dxfeed/sample/ui/swing/DXFeedMarketDepth.java))
- [x] IndexedTxModel and TimeSeriesTxModel (`com.dxfeed.sdk.model.tx`) are the models of the indexed
  and time series events that deliver the transactions and the snapshots in whole

### IPF & Schedule

- [x] [InstrumentProfile](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/ipf/InstrumentProfile.html)
  represents basic
  profile information about a market
  instrument ([Java API sample](https://github.com/devexperts/QD/blob/master/dxfeed-samples/src/main/java/com/dxfeed/sample/ipf/DXFeedIpfConnect.java))
- [x] [InstrumentProfileCollector](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/ipf/live/InstrumentProfileCollector.html)
  collects instrument profile updates and provides the live instrument profiles
  list ([Java API sample](https://github.com/devexperts/QD/blob/master/dxfeed-samples/src/main/java/com/dxfeed/sample/ipf/DXFeedLiveIpfSample.java))
- [x] [Schedule](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/schedule/Schedule.html) provides API
  to retrieve and
  explore various exchanges’ trading schedules and different financial instrument
  classes ([Java API sample](https://github.com/devexperts/QD/blob/master/dxfeed-samples/src/main/java/com/dxfeed/sample/schedule/ScheduleSample.java))
- [x] [InstrumentProfileReader](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/ipf/InstrumentProfileReader.html)
  and [InstrumentProfileConnection](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/ipf/live/InstrumentProfileConnection.html)
  read the instrument profiles from files and URLs, InstrumentProfileField and InstrumentProfileCustomFields
  access their fields
- [x] IPFSymbolFilter (`com.dxfeed.ipf.filter`) accepts the symbols of an instrument profile source, with updates
- [x] [PriceIncrements](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/glossary/PriceIncrements.html),
  [AdditionalUnderlyings](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/glossary/AdditionalUnderlyings.html),
  [CFI](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/glossary/CFI.html): the price increments, the additional
  underlyings of an option and the CFI code (ISO 10962) of an instrument

### Services

- [x] [OnDemandService](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/ondemand/OnDemandService.html)
  provides on-demand
  historical tick data replay
  controls ([Java API sample](https://github.com/devexperts/QD/blob/master/dxfeed-samples/src/main/java/com/dxfeed/sample/ondemand/OnDemandSample.java))
- [x] PriceLevelService (`com.dxfeed.orcs.api`) requests the price levels of the order books from ORCS
- [x] HistoryEndpoint requests the candles from the candle web service of dxFeed (`dxfg_candlewebservice.h`)
- [x] [DXPublisher](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXPublisher.html) publishes the events
  to an endpoint

### Endpoint Roles

- [x] [FEED](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXEndpoint.Role.html#FEED) connects
  to the remote data
  feed provider and is optimized for real-time or delayed data processing (**this is a default role
  **)
- [x] [STREAM_FEED](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXEndpoint.Role.html#STREAM_FEED)
  is similar to
  FEED and also connects to the remote data feed provider but is designed for bulk data parsing from
  files
- [x] [LOCAL_HUB](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXEndpoint.Role.html#LOCAL_HUB)
  is a local hub
  without the ability to establish network connections. Events published via publisher are delivered
  to local feed only.
- [x] [PUBLISHER](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXEndpoint.Role.html#PUBLISHER)
  connects to the
  remote publisher hub (also known as multiplexor) or creates a publisher on the local
  host ([Java API sample](https://github.com/devexperts/QD/blob/master/dxfeed-samples/src/main/java/com/dxfeed/sample/_simple_/WriteTapeFile.java))
- [x] [STREAM_PUBLISHER](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXEndpoint.Role.html#STREAM_PUBLISHER)
  is
  similar to PUBLISHER and also connects to the remote publisher hub, but is designed for bulk data
  publishing
- [x] [ON_DEMAND_FEED](https://docs.dxfeed.com/dxfeed/api/com/dxfeed/api/DXEndpoint.Role.html#ON_DEMAND_FEED)
  is similar
  to FEED, but it is designed to be used with OnDemandService for historical data replay only

## Contribution

[Conventional Commits](https://www.conventionalcommits.org/en/v1.0.0/)

[Semantic Versioning](https://semver.org/)

### Requirements

- GraalVM `graalvm.version` of `pom.xml` (now GraalVM 25 Innovation 6, `graal-25.6.5.1`) in `JAVA_HOME`. The
  macOS x64 and iOS Simulator libraries are built with GraalVM `jdk-25.0.1`, the last one published for macOS x64.
  See the [GraalVM versions](.teamcity/README.MD#graalvm-versions) that the build supports.
- Maven 3.8 or later (the CI uses 3.8.9).
- The C toolchain that Native Image needs: GCC with the glibc and zlib headers on Linux, the Xcode Command Line Tools on
  macOS (Xcode with the iOS and iOS Simulator SDKs for iOS), Build Tools for Visual Studio 2022 on Windows (run Maven
  from the Developer Command Prompt; the resource compiler is found by [scripts/rc.cmd](scripts/rc.cmd) itself).
- Access to the Devexperts Maven repositories of `pom.xml`: QD and the other dependencies are taken from there.

### Building

```shell
mvn clean package
```

builds the library of the current platform in `target/native-image` and its archive
`target/graal-native-sdk-<platform>.zip`. Options:

- `-P buildDebug`: the debug build, see [Debug builds](#debug-builds);
- `-Dc-api-docs`: also the C API documentation in `target/docs/c-api` and its archive (Doxygen must be in
  `PATH`); with `-Dc-api-docs.html=<absolute path>`, the archive packs that prebuilt `html` directory instead, and the
  build fails unless its `index.html` has the version of the project (the release builds pack the reference generated
  by the Doxygen of the pull request check, see [.teamcity/README.MD](.teamcity/README.MD#deploying-artifacts)). The
  check of the documentation, as in the pull request build, is
  `mkdir -p target/c-api-docs-check && doxygen docs/Doxyfile.check`: every undocumented declaration or parameter is a
  warning in `target/c-api-docs-check/warnings.log`, and any warning fails the pull request build. The check needs
  Doxygen 1.13 or later (older versions report the described parameters as undocumented); the pull request build runs
  Doxygen 1.18.0 in the image of [.teamcity/README.MD](.teamcity/README.MD#testing);
- `-DmacIos=true` on a Mac with Apple silicon: the iOS library. The iOS Simulator library is built after it without
  `clean`, with the x64 GraalVM under Rosetta: `arch -x86_64 mvn -DmacIosSimulator=true package` (its arm64 slice is
  the object of the iOS build). The x86_64 builds need the compilers of Xcode 26: with Xcode 27 selected, native-image
  finds an arm64 toolchain under Rosetta, so prefix them with
  `DEVELOPER_DIR=<Xcode 26>.app/Contents/Developer NATIVE_IMAGE_OPTIONS=-EDEVELOPER_DIR`, as CI does (native-image
  passes the variable to the compiler only with the option). The JDK and Substrate VM libraries for iOS are in
  [jre-ios](jre-ios/README.MD).
- `-DwindowsStaticRuntime=true` on Windows: `DxFeedGraalNativeSdk.dll` is linked with the static C runtime (`/MT`) and
  does not need the Visual C++ Redistributable (no `VCRUNTIME140.dll`, `api-ms-win-crt-*.dll`); the archive is
  `amd64-windows-static-crt` (`amd64-windows-debug-static-crt` with `-P buildDebug`). The JDK libraries of GraalVM are
  built with `/MD`, so [New-CrtShim.ps1](scripts/windows-static-runtime/New-CrtShim.ps1) assembles the pointers of
  their CRT imports to the static CRT (`dumpbin` and `ml64` of the MSVC environment). With the phase
  `integration-test` or a later one (`verify` checks the archives), the same build packs the image object into the
  static library of the SDK, the archive `amd64-windows-static-lib` (`amd64-windows-debug-static-lib`), see
  [Windows archives](#windows-archives).
- `-Dsdk.variant=compact` with `JAVA_HOME` at GraalVM CE (the GraalVM of the regular build of the platform): the build
  variant `compact`, `-O2` and the Serial GC, the archive `<platform>-compact` (`amd64-linux`, `aarch64-linux`,
  `aarch64-osx`, `amd64-windows`, `x86_64-osx`), the libraries of the `DxFeed.Graal.Native` NuGet package.
  `-Dsdk.variant=oracle` with `JAVA_HOME` at Oracle GraalVM of the `graalvm.version` of `pom.xml`: the build variant
  `oracle`, `-O3` and the Serial GC, the archive `<platform>-oracle` (`amd64-linux`, `aarch64-linux`, `aarch64-osx`,
  `amd64-windows`). `-Dsdk.variant=oracle-g1`: `-O3` and the G1 GC, the archive `<platform>-oracle-g1` (`amd64-linux`,
  `aarch64-linux`, `aarch64-osx`); G1 supports one isolate per process, so its tests are run with
  `ctest -LE multi-isolate`. The build fails on another GraalVM (its `release` file: `IMPLEMENTOR` for `compact`, also
  `GRAALVM_VERSION` for the Oracle variants) or platform, with `-P buildDebug` or `-DwindowsStaticRuntime=true`, and
  when native-image did not resolve the level, the GC or the GraalVM vendor of the variant (the
  `docs/graal-native-sdk-build-info.properties` of the archive).
- `-Dmarch=<level>` (`compatibility` by default) and `-Dgraalvm.version=<version>`: the CPU level and the GraalVM of a
  benchmark archive, see [Build variants](#build-variants);
- `-Dsdk.optimize=O0`: the library is built at `-O0` (after the level of a variant), to tell a miscompilation from a
  test failure; `-Dsdk.optimize=O2`: at `-O2`, the level of the regular build before 3.21.0 (a smaller and slower
  library). The archive keeps its name, its build-info file records the level, and the build fails when native-image
  resolved another one. Not for the iOS builds.

### IntelliJ IDEA

- Open `pom.xml` as a project. Set the GraalVM of the [requirements](#requirements) as the project SDK, as the JDK for
  the importer (Settings | Build, Execution, Deployment | Build Tools | Maven | Importing) and as the JRE of the runner
  (... | Maven | Runner).
- The TeamCity settings (`.teamcity/settings.kts`, Kotlin DSL) are a separate Maven project with JDK 21: until it is
  added (right-click `.teamcity/pom.xml` | Add as Maven Project), everything in them is red. See
  [IntelliJ IDEA](.teamcity/README.MD#intellij-idea) in `.teamcity/README.MD`.

### CLion

The C/C++ samples ([DxfgClient](#samples-and-wrappers)) and the C tests are a CMake project in `src/main/c` that links
the library built by Maven:

1. Build the library: `mvn clean package` (`-P buildDebug` to debug the SDK code too).
2. Open `src/main/c` in CLion. It takes the presets of `CMakePresets.json`: enable `conf-debug` or `conf-release`
   (Settings | Build, Execution, Deployment | CMake). On Windows, use the Visual Studio toolchain: the library is built
   by MSVC.
3. The project imports the library from `target/native-image` (`GRAAL_CUSTOM_BIN_LOCATION` in
   `src/main/c/CMakeLists.txt`) and copies it next to the executables after the build, so they run and debug as they
   are. CLion runs the tests with CTest.

Rebuild the library with Maven after changing the Java code. [build.sh and build.cmd](src/main/c) configure, build,
test, install and pack the project from the command line, as the CI does.

### Scripts

**Native Image metadata (`scripts/native-image-metadata`)**

| Script                             | Purpose                                                                                                                                                                                                                                                                             |
|------------------------------------|-------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `update-native-image-metadata.ps1` | Collects the Native Image metadata with the native-image-agent (GraalVM 23+) by running the scenario classes (`NewCases` by default) and merges it into `src/main/resources/META-INF/native-image`. See [To regenerate META-INF/native-image](#to-regenerate-meta-infnative-image). |
| `merge-agent-metadata.py`          | Merges the agent output into `reachability-metadata.json` and the legacy `*-config.json` files (existing entries are never removed). Used by `update-native-image-metadata.ps1`.                                                                                                    |

**Build**

| Script                                                         | Purpose                                                                                                                                                                                                                                                                        |
|----------------------------------------------------------------|--------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `scripts/rc.cmd`                                               | Wrapper for the Windows resource compiler used by the `windows` Maven profile to compile `src/main/windows/version.rc` (version info of `DxFeedGraalNativeSdk.dll`) into `target/version.res`. If `rc.exe` is not in `PATH`, it initializes the Visual Studio environment (`vcvars64.bat`). |
| `scripts/windows-static-runtime/New-CrtShim.ps1`               | Assembles the pointers of the CRT imports of the JDK libraries of GraalVM to the static CRT, so that the `windowsStaticRuntime` Maven profile links `DxFeedGraalNativeSdk.dll` without the Visual C++ Redistributable (`/MT`), see [Building](#building).                      |
| `scripts/windows-static-runtime/New-StaticLibrary.ps1`         | Packs the image object of native-image and the libraries it is linked with into `DxFeedGraalNativeSdk_static.lib`, the static library of the `-static-lib` archive (the `windowsStaticRuntime` Maven profile, see [Windows archives](#windows-archives)).                      |
| `scripts/windows-static-runtime/Hide-StaticLibrarySymbols.ps1` | Hides the internal symbols of the static library (the prefix `__dxfg_`) and removes its export and C runtime directives, so that it links with any C runtime of the application. The COFF code is in `StaticLibrary.cs`, which Windows PowerShell compiles.                    |
| `scripts/windows-static-runtime/Test-StaticLibrary.ps1`        | Checks the `-static-lib` archive before the deploy: a program links with it with `/MT`, `/MTd`, `/MD` and `/MDd`, with and without `/DEBUG`, without linker warnings, exports nothing and works.                                                                               |
| `scripts/windows-static-runtime/Test-StaticRuntime.ps1`        | Checks the `-static-crt` archive before the deploy: its DLL and a program built with `/MT` against it do not import the dynamic C runtime, and the program works, also in a Windows container without the Visual C++ Redistributable (`-Dwindows.static.runtime.check.image`). |
| `src/main/c/build.cmd`, `src/main/c/build.sh`                  | Configure, build, test (ctest), install and pack the C/C++ samples (`DxfgClient`) and tests against the library in `target/native-image`.                                                                                                                                      |
| `scripts/check-doc-names/CheckDocNames.java`                   | Checks in the `package` phase that the wrapper guide and the conformance kit name only what `dxfg-api.json` has: every `dxfg_`/`DXFG_` name exists and is not deprecated, the features and event fields of the scenarios exist (skip: `-Ddoc.names.check.skip`).               |
| `jre-ios/build.py`                                             | Builds the JRE libraries for iOS, declares the platform of the iOS images, checks that they link and assembles the XCFramework, see [jre-ios](jre-ios/README.MD).                                                                                                              |

**CI (`.teamcity`)**, see also [.teamcity/README.MD](.teamcity/README.MD)

| Script                                                                           | Purpose                                                                                                                                                                                                                                                                 |
|----------------------------------------------------------------------------------|-------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `settings.kts`                                                                   | TeamCity project configuration (Kotlin DSL).                                                                                                                                                                                                                            |
| `Common.kt`                                                                      | Its shared parts: the Maven options with the credentials, the Docker images, the steps and the agents.                                                                                                                                                                  |
| `scripts/install.sh`, `scripts/install.ps1`                                      | Download and install Maven, GraalVM (see the [supported version formats](.teamcity/README.MD#graalvm-versions)) and Build Tools for Visual Studio. Used by the Dockerfiles and the macOS and Windows builds.                                                            |
| `docker/graalvm-linux-x64.Dockerfile`, `docker/graalvm-linux-aarch64.Dockerfile` | Linux build images (Oracle Linux 7, glibc 2.17).                                                                                                                                                                                                                        |
| `docker/cpp-test-linux-x64.Dockerfile`                                           | Linux test image (Oracle Linux 9): CMake, GCC 13 and 11, Clang, the sanitizer runtimes, GDB, Valgrind. The "Test [Linux, x64]" build runs the C tests in it, see [Testing](.teamcity/README.MD#testing).                                                                |
| `docker/docs-check-linux-x64.Dockerfile`                                         | Image of the C API documentation check (Ubuntu 24.04, the official Doxygen release binary). The "Test [Linux, x64]" build checks the headers with `docs/Doxyfile.check` in it, see [Testing](.teamcity/README.MD#testing).                                              |
| `docker/graalvm-win-x64-v2.Dockerfile`                                           | Windows build image.                                                                                                                                                                                                                                                    |
| `docker/docker-entrypoint.cmd`                                                   | Entry point of the Windows build image: initializes the Visual Studio environment and runs the passed command.                                                                                                                                                          |
| `docker/graalvm-win-x64.Dockerfile`                                              | Previous Windows build image based on MSYS2 (not used by the CI).                                                                                                                                                                                                       |
| `docker/run-mvn-vs.ps1`                                                          | Initializes the Visual Studio environment (`VsDevCmd.bat`) and runs Maven with the passed arguments; `-SetupOnly` only initializes the environment.                                                                                                                     |
| `docker/build.ps1`                                                               | Diagnostic build in the Windows build image: prints the environment and runs `mvn clean package`.                                                                                                                                                                       |
| `docker/nuget.Dockerfile`                                                        | Image with the NuGet CLI to pack and publish `NuGet/DxFeed.Graal.Native.nuspec`.                                                                                                                                                                                        |
| `jira-sync/cxx_api_jira_sync.py`                                                 | Moves the MDAPI tickets of the C++ API through the Jira workflow by its GitHub pull requests and releases its Jira versions, see [Syncing the C++ API with Jira](.teamcity/README.MD#syncing-the-c-api-with-jira).                                                      |
| `jira-sync/github_jira_sync.py`                                                  | The sync of `cxx_api_jira_sync.py` and `go_api_jira_sync.py`: the entry script gives the repository, the Jira versions and the release mail.                                                                                                                            |
| `jira-sync/go_api_jira_sync.py`                                                  | Moves the MDAPI tickets of the Go API through the Jira workflow by its GitHub pull requests and releases its Jira versions, see [Syncing the C++ API with Jira](.teamcity/README.MD#syncing-the-c-api-with-jira).                                                       |
| `jira-sync/sdk_jira_release.py`                                                  | Releases the Jira version of a GitHub release of the SDK after "Publish GitHub Release", see [Releasing the SDK in Jira](.teamcity/README.MD#releasing-the-sdk-in-jira).                                                                                                |
| `jira-sync/jira_sync_common.py`                                                  | The parts that the Jira scripts share: the REST clients of GitHub and Jira, the build log, the release mail and the dry run.                                                                                                                                            |
| `gh-pages/publish_c_api_docs.py`                                                 | Publishes the C API reference of a release to the branch `gh-pages` of the GitHub mirror (`<version>/`, `latest/`, the list of the versions), see [Publishing the C API Reference to GitHub Pages](.teamcity/README.MD#publishing-the-c-api-reference-to-github-pages). |

### To regenerate META-INF/native-image

`src/main/resources/META-INF/native-image` contains the metadata in both formats:
`reachability-metadata.json` (read by GraalVM 23+) and the legacy `*-config.json` files (read by all versions,
required for GraalVM < 23). GraalVM 23+ merges both.

After changing dependency versions (e.g. `qd.version`), collect the metadata with the native-image-agent:

```powershell
# JAVA_HOME must point to GraalVM 23+, Maven and Python 3 are required.
.\scripts\native-image-metadata\update-native-image-metadata.ps1
# Scenarios that need an address or credentials:
.\scripts\native-image-metadata\update-native-image-metadata.ps1 -MainClass com.dxfeed.NewCases,com.dxfeed.NativeLibMain -JavaArgs "-Dtoken=<TOKEN>"
```

The script runs the scenario classes (`src/test/java/com/dxfeed/NewCases.java` by default) under the agent,
accumulates the result in `reachability-metadata.json` and merges the new entries into the legacy files
(`merge-agent-metadata.py`, existing entries are never removed). Add a new case to `NewCases.java` to cover a new
feature, then review the diff. `-JavaArgs "-Dcases=<case1>,<case2>"` runs only the given cases.

`connectorPropertiesCase` sets every property of the QD connectors, codecs and file parameters the way QD does it
for `address[property=value]` (by reflection), so that all their setters get into the metadata, not only the used ones.

### To release a new version

The releases are built by the Release chain of
[TeamCity](https://dxcity.in.devexperts.com/project/Mdapi_DxfeedGraalNativeSdk), see
[.teamcity/README.MD](.teamcity/README.MD). Only the first build is run by hand; each next build starts by itself when
the one before it succeeds:

1. Run "Release (Major.Minor.Patch[-rcN])" with `env.RELEASE_VERSION` (`3.14.0`, `3.14.0-rc1`), or "Release The Next
   Patch\RC", which releases the version of `pom.xml` without `-SNAPSHOT` (`3.13.1-SNAPSHOT`: `3.13.1`). It tags the
   version and deploys the Linux x64 archives and the C API documentation.
2. "Build & Deploy [All]" builds and deploys the archives of the other platforms, the XCFramework and the `compact`
   archives from the tag (the release needs all of them), and the Oracle variants, deployed when their switch is on (see
   [.teamcity/README.MD](.teamcity/README.MD#build-variants)).
3. "Pack NuGet" packs the `DxFeed.Graal.Native` package from the `compact` archives, `DxFeed.Graal.Native.O3` from the
   regular archives and the packages of the Oracle variants whose archives are all deployed.
4. "Publish GitHub Release" pushes `main` and the tag to GitHub, publishes the release with the archives, the packages,
   the SBOM of each archive with a library except the XCFramework (from its `docs/`; an archive without one fails the
   build), `SHA256SUMS` of these files and the notes of the version from `ReleaseNotes.md`, and publishes the packages to
   nuget.org with a GitHub Actions workflow (see [Creating and Publishing NuGet Package](.teamcity/README.MD#creating-and-publishing-nuget-package)).
5. After it, "Release in Jira" releases the Jira version of the SDK and resolves its tickets (see
   [Releasing the SDK in Jira](.teamcity/README.MD#releasing-the-sdk-in-jira); a pre-release changes nothing there),
   and "Publish C API Docs to GitHub Pages" puts the C API reference of the release on
   [GitHub Pages](.teamcity/README.MD#publishing-the-c-api-reference-to-github-pages).

For a release (not a pre-release), the Linux x64 release build also makes the description of its headers the
baseline of the [API description](#api-description) check and commits it to `main` ("Update the API baseline to
vX.Y.Z"). If that step failed, run it by hand with the `java` of the GraalVM of the build (the generator is a
multi-file source program, which needs Java 22 or newer) and commit the result:

```shell
git fetch --tags
java scripts/check-api-headers/GenerateApiJson.java --update-baseline v3.13.0 scripts/check-api-headers/baseline/dxfg-api.json
```

Until the baseline is updated, the build warns that it is older than the last release in `ReleaseNotes.md`; it keeps
the `since` of the declarations from the old baseline.

#### Security updates

A library carries the JDK of the GraalVM that built it (see
[Security updates of GraalVM and the JDK](#security-updates-of-graalvm-and-the-jdk)), so the SDK is rebuilt when
GraalVM fixes a vulnerability:

1. After each Critical Patch Update of the JDK (the third Tuesday of January, April, July and October) and each GraalVM
   release that fixes vulnerabilities between them (the
   [release calendar](https://www.graalvm.org/release-calendar/) and the
   [vulnerability advisories](https://www.graalvm.org/vulnerability-advisories/) of GraalVM), check the fixed
   vulnerabilities against the libraries: the JDK classes and the compiler intrinsics in them, and what the SDK and QDS
   use.
2. Update the GraalVM: `graalvm.version` in `pom.xml` and `env.GRAALVM_VERSION` in `.teamcity/settings.kts`, then rebuild
   the GraalVM images of the CI (the TeamCity builds that build `.teamcity/docker/graalvm-*.Dockerfile`), once more
   with `env.GRAALVM_VERSION=oracle-<version>` for the images of the Oracle GraalVM variants (see "Build Variants" in
   [.teamcity/README.MD](.teamcity/README.MD)). Check whether a newer GraalVM exists for macOS x64
   (`env.GRAALVM_VERSION_MACOS_X64`).
3. Release within 30 days of the GraalVM release, at once when a fixed vulnerability affects the libraries. The release
   notes of the version name the GraalVM of each platform.

#### Pre-releases

A pre-release (e.g. a release candidate) is released by "Release (Major.Minor.Patch[-rcN])" with a version with a
qualifier: `env.RELEASE_VERSION=3.6.0-rc1`.

- Use a qualifier that Maven orders before the release: `rc1`, `beta-1`, `alpha1`, `M1` (`3.6.0-rc1` < `3.6.0`).
  Maven orders unknown qualifiers such as `pre` or `draft` after the release (`3.6.0-pre` > `3.6.0`), so they look
  newer than the release in the repositories.
- After a pre-release, the release plugin increments the number of the qualifier for the next development version:
  `3.6.0-rc1` -> `3.6.0-rc2-SNAPSHOT` ("Release The Next Patch\RC" would release `3.6.0-rc2` then). Release the final
  version with "Release (Major.Minor.Patch[-rcN])" as well: `env.RELEASE_VERSION=3.6.0`, the next development version
  is `3.6.1-SNAPSHOT`.
- `ReleaseNotes.md`: the header of the new version replaces the headers of the pre-releases of the same version at
  the top (`## v3.6.0-rc2` replaces `## v3.6.0-rc1`, `## v3.6.0` replaces both), so the section of the version, and
  the notes of its GitHub release, list all the changes since the previous release. The GitHub release of a version
  with a qualifier is marked as a pre-release.
- Windows: the file version of `DxFeedGraalNativeSdk.dll` is `MAJOR.MINOR.PATCH.N`, where `N` is the number of the
  pre-release (the last number of the qualifier: `3.6.0-rc2` -> `3.6.0.2`), 0 for a release and for a qualifier
  without a number. The product version (the string) is the full version: `3.6.0-rc2`. Note that the file version of
  the release (`3.6.0.0`) is lower than the ones of its pre-releases.
- NuGet: the package `DxFeed.Graal.Native` of a version with a qualifier is a pre-release package, NuGet clients take
  it only when pre-releases are allowed (`-Prerelease`, `Version="3.*-*"`). NuGet compares the qualifiers as strings
  (`3.6.0-rc10` < `3.6.0-rc2`) and ignores their case (`rc1` and `RC1` are the same version). A qualifier after a dot
  (`3.6.0.rc1`) is not a valid NuGet version.

## Support

Our support team on
our [customer portal](https://jira.in.devexperts.com/servicedesk/customer/portal/1) is
ready to answer any questions and help with the transition.

## License

MPL-2.0

<!-- ping -->