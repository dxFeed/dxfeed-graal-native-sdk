# DxFeed.Graal.Native

The native libraries of the [dxFeed Graal Native SDK](https://github.com/dxFeed/dxfeed-graal-native-sdk): the dxFeed
Java API compiled with GraalVM Native Image into a shared library with a C API, for Windows, Linux and macOS.

Applications usually do not reference this package: it is a dependency of
[DxFeed.Graal.Net](https://www.nuget.org/packages/DxFeed.Graal.Net/), the dxFeed .NET API
([dxfeed-graal-net-api](https://github.com/dxFeed/dxfeed-graal-net-api)). Reference it directly only to call the C
API with P/Invoke.

## Contents

| Runtime identifier | Library                           |
|--------------------|-----------------------------------|
| `win-x64`          | `DxFeedGraalNativeSdk.dll`        |
| `linux-x64`        | `libDxFeedGraalNativeSdk.so`      |
| `linux-arm64`      | `libDxFeedGraalNativeSdk.so`      |
| `osx-arm64`        | `libDxFeedGraalNativeSdk.dylib`   |

There is no `osx-x64` library since 4.0.0: an application for Intel Macs stays on 3.21.

The libraries are in `runtimes/<runtime identifier>/native`. The Linux libraries need glibc 2.17 or later.

## Build variants

The libraries of this package are the `compact` build variant: GraalVM Community Edition at `-O2` with the Serial GC,
about 55 MB each, the libraries of the `-compact` archives of the release. Packages of the same version replace it:

* [DxFeed.Graal.Native.O3](https://www.nuget.org/packages/DxFeed.Graal.Native.O3/): the regular build at `-O3`,
  GraalVM Community Edition and the Serial GC, all four runtime identifiers. It spends less CPU per event (17-24% less
  per published event on Windows x64 and macOS arm64) and is larger: about 94 MB per library. Since 3.21.0.
* [DxFeed.Graal.Native.Oracle](https://www.nuget.org/packages/DxFeed.Graal.Native.Oracle/): Oracle GraalVM at `-O3`,
  the Serial GC.
* [DxFeed.Graal.Native.Oracle.G1](https://www.nuget.org/packages/DxFeed.Graal.Native.Oracle.G1/): Oracle GraalVM at
  `-O3`, the G1 GC, one isolate per process, no Windows.

Their pages show how to use them with DxFeed.Graal.Net.

## How the library gets to the application

* .NET Core and .NET 5 or later: the .NET SDK copies the library of the runtime identifier of the application, as
  for any native asset of a package (into the output directory when the runtime identifier is set, into
  `runtimes/<runtime identifier>/native` of a portable application).
* .NET Framework 4.6.1 or later: the MSBuild targets of the package copy `DxFeedGraalNativeSdk.dll` (`win-x64`) into
  the output directory after the build.

## Links

* [The C API, the samples and the build](https://github.com/dxFeed/dxfeed-graal-native-sdk)
* [The C API reference](https://dxfeed.github.io/dxfeed-graal-native-sdk/latest/) of the latest release (every release
  from 3.9.0 on: `https://dxfeed.github.io/dxfeed-graal-native-sdk/<version>/`)
* [The release notes](https://github.com/dxFeed/dxfeed-graal-native-sdk/blob/main/ReleaseNotes.md)
* [The releases](https://github.com/dxFeed/dxfeed-graal-native-sdk/releases): the archives of the libraries with the
  C headers for every platform (including iOS) and the HTML documentation of the C API
  (`graal-native-sdk-<version>-c-api-docs-html.zip`)

## License

[MPL-2.0](https://licenses.nuget.org/MPL-2.0)
