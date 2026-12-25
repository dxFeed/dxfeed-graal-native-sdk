# Table of Contents

- [Editing the Settings](#editing-the-settings)
  * [IntelliJ IDEA](#intellij-idea)
  * [A Build Paused by ci-cd-admins-bot](#a-build-paused-by-ci-cd-admins-bot)
- [Building on Windows](#building-on-windows)
  * [Requirements for a TeamCity Agent](#requirements-for-a-teamcity-agent)
  * [How to install docker on Windows](#how-to-install-docker-on-windows)
- [Building on Linux](#building-on-linux)
  * [Requirements for a TeamCity Agent](#requirements-for-a-teamcity-agent-1)
- [Testing](#testing)
- [Building on macOS](#building-on-macos)
  * [Requirements for a TeamCity Agent](#requirements-for-a-teamcity-agent-2)
- [Creating and Publishing GraalVM Docker Image for Project Build](#creating-and-publishing-graalvm-docker-image-for-project-build)
- [Creating and Publishing NuGet Package](#creating-and-publishing-nuget-package)
- [Deploying Artifacts](#deploying-artifacts)
- [Build Variants](#build-variants)
- [Benchmark Archives](#benchmark-archives)
- [Syncing the C++ API with Jira](#syncing-the-c-api-with-jira)
- [Releasing the SDK in Jira](#releasing-the-sdk-in-jira)
- [Publishing the C API Reference to GitHub Pages](#publishing-the-c-api-reference-to-github-pages)

# Editing the Settings

TeamCity takes the settings of the project from `.teamcity` of `main` (Kotlin DSL): the builds are in `settings.kts`,
their shared parts (the Maven options with the credentials, the Docker images, the steps, the agents, the VCS root)
are in `Common.kt`. A change takes effect when it gets to `main`. Make the changes there, not in the TeamCity UI: a
change made in the UI is kept by TeamCity as a patch (`.teamcity/patches`) that has to be moved to `settings.kts`.

- `mvn teamcity-configs:generate` in `.teamcity` (with JDK 21, see below) compiles the settings without a server and
  writes the XML of the builds to `target/generated-configs`. Comparing it with the XML generated from `main` shows
  what a change does to the builds (a refactoring must not change it).
- The server compiles the DSL with Kotlin 2.0, so `pom.xml` sets the language and API versions to 2.0: the newer
  syntax, such as the multi-dollar strings (`$$"..."`), does not compile on the server.
- The id of a build is `RootProjectId_<object name>` in any subproject (Release chain, Images & Libraries, Checks,
  Tests, Etc.), so moving a build to another subproject keeps it and its history. Renaming the object changes the
  id; `id("<old name>")` in the build keeps it.
- The functions declared in `settings.kts` capture the script, put the shared code in `Common.kt`.

## IntelliJ IDEA

`.teamcity` is a Maven project of its own (`.teamcity/pom.xml`), not a module of the root `pom.xml`. Until IntelliJ
IDEA imports it, `settings.kts` and `Common.kt` are plain files: everything in them is red.

1. Add the project: right-click `.teamcity/pom.xml` | Add as Maven Project (or the `+` of the Maven tool window). The
   project `Mdapi_DxfeedGraalNativeSdk_dsl` appears in the Maven tool window next to `graal-native-sdk`.
2. Set its module SDK to JDK 21 (File | Project Structure | Modules | `Mdapi_DxfeedGraalNativeSdk_dsl` | Dependencies).
   The TeamCity plugin of the DSL is built for Java 21: with JDK 17 `teamcity-configs:generate` fails with
   `UnsupportedClassVersionError`, with JDK 25 the Kotlin compiler fails to start (`processing of -javaagent failed`).
   Run it from the command line with `JAVA_HOME` of JDK 21 as well.
3. Reload the project (Reload All Maven Projects). The parent `configs-dsl-kotlin-parent` and the DSL of the plugins
   of our server are downloaded from the server itself (`https://dxcity.in.devexperts.com/app/dsl-plugins-repository`,
   no credentials, the internal network), the rest from the JetBrains repository. A mirror of `*` in
   `~/.m2/settings.xml` hides them: exclude them in it (`<mirrorOf>*,!teamcity-server,!jetbrains-all</mirrorOf>`).
   The DSL artifacts are snapshots: after an update of the server, reload with Update Snapshots (`mvn -U`).
4. If IntelliJ IDEA shows "Load script configuration" over `settings.kts`, load it.

The project compiles with the language and API versions of Kotlin 2.0 (see above), so IntelliJ IDEA does not suggest
the features of a newer Kotlin. `@file:Suppress("CanConvertToMultiDollarString")` in `settings.kts` turns off the
inspection that the language version does not turn off.

## A Build Paused by ci-cd-admins-bot

`ci-cd-admins-bot` cancels a build that waits in the queue with no compatible agents and notifies the user who
started it. A build started by a trigger (the schedule of the Jira syncs, for example) has no such user, so the bot
pauses its configuration instead and replaces the description with "Build configuration is paused due to user not
found to notify for hanged build...". TeamCity keeps both changes as a patch in `.teamcity/patches` of `main`. The
cancel comment says "Cancelled after 24 hours", but the bot does not wait that long: on 2 Dec 2026 the four GitHub ->
Jira syncs, queued at 17:35 UTC, were cancelled and paused 27 minutes to 3.5 hours later, while their regular scheduled
builds ran on the agents.

1. Check the last cancelled build of the configuration: when it was queued and cancelled, and whether other builds of
   the configuration ran meanwhile (Compatible Agents shows the agents it may run on). If they did, the pause is a
   false alarm.
2. Resume the configuration through `main`: a pull request that deletes the patches of the bot
   (`.teamcity/patches/buildTypes/<build>.kts`, which change only `paused` and `description`), as pull request #195
   did. `mvn teamcity-configs:generate` compared with `main` must show that only `paused="true"` and the description
   go. Activate... in the UI resumes the configuration at once, but TeamCity keeps that as one more patch and the
   description of the bot stays: delete all these patches in the pull request.
3. Report it to the CI/CD admins with the queued and cancelled times of the build, the cancel comment and the builds
   that ran meanwhile: the bot pauses scheduled builds on a false alarm, and why the build got no agent is a question
   of the server.

# Building on Windows

This project is built using Docker on Windows. The `docker/graalvm-win-x64-v2.Dockerfile` is utilized for
constructing the Docker image. Detailed documentation and usage examples for running the image are
available in the corresponding Dockerfile.

## Requirements for a TeamCity Agent:

- The `docker` must be installed on the agent to containerize Windows environments.
- The `dxcity` user should have permissions to run Docker containers without admin privileges.
- The images are in the Docker registry of Nexus `nexus-docker-graalvm.in.devexperts.com`: the project feature
  `Nexus` (`dockerRegistry` in `settings.kts`) logs the builds in to it.
- "Build & Deploy [Windows, x64][Release][Static CRT]" and "[Debug][Static CRT]" build the archives of the static C
  runtime (`-DwindowsStaticRuntime=true`, see `scripts/windows-static-runtime`): the DLL linked with it (`-static-crt`)
  and, from the same image, the static library of the SDK (`-static-lib`). The static library is checked before the
  deploy on the agent (linked with `/MT`, `/MTd`, `/MD`, `/MDd`); the DLL also in
  `mcr.microsoft.com/windows/servercore:ltsc2019` (`Mvn.POWERSHELL_STATIC_RUNTIME` in `Common.kt`), which has no Visual
  C++ Redistributable: the base image of the Windows build image, already on the agents. The agents run Windows 11
  (build 26300), so the container runs in Hyper-V isolation (process isolation only when the image has the build of
  the agent); the image is pulled if it is missing.
- "Build [Win, x64]", the Windows releases and **Test [Windows, x64]** run directly on the agent, without Docker:
  `Util.prepareWinLocal` in `Common.kt` installs the VS Build Tools 2022, Maven and GraalVM into `C:\BuildCache` when
  they are missing. **Test [Windows, x64]** also installs CMake into `C:\BuildCache\cmake-<version>` (the official zip
  from GitHub, checked by its SHA-256; the version and the checksums are `CMake` in `Common.kt`), so the agents need no
  CMake of their own.

## How to install docker on Windows

* The agent must support Hyper-V (might have to enable virtualization in BIOS or something else).
* If the agent is running in a hypervisor, nested-virtualization must be enabled and the
  virtualization type must be set to `host` (not `KVM`, `QEMU`, `EPIC`, etc.)
* It may be necessary to temporarily disable the security policy before running next
  script `Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass`
* Run this
  [script](https://github.com/microsoft/Windows-Containers/blob/Main/helpful_tools/Install-DockerCE/install-docker-ce.ps1)
  in powershell as admin. This script is in Microsoft GitHub, it is possible to do the same thing
  manually, but it is just longer.
* Add `dxcity` to `docker-users` group `net localgroup docker-users "dxcity" /ADD`, if this group
  does not exist, create its.
* Create `C:\ProgramData\docker\config\daemon.json` with the following content:
  ```json
  {
    "dns": [
      "8.8.8.8",
      "8.8.4.4",
      "1.1.1.1"
    ],
    "hosts": [
      "npipe://"
    ],
    "group": "docker-users",
    "experimental": true
  }
  ```
* Sometimes it's necessary to manually start the dockerd service:
  ```shell
  dockerd.exe --register-service
  Start-Service docker
  ```
* Delete `credsStore` line from `C:\Users\dxcity\.docker\config.json`
* Reboot

# Building on Linux

This project is built using Docker on Linux. The `docker/graalvm-linux-x64.Dockerfile` is utilized for
constructing the Docker image. Detailed documentation and usage examples for running the image are
available in the corresponding Dockerfile.

## Requirements for a TeamCity Agent:

- The `docker` must be installed on the agent.
- The `dxcity` user should be capable of running containers without sudo.
- The images are in the Docker registry of Nexus `nexus-docker-graalvm.in.devexperts.com`: the project feature
  `Nexus` (`dockerRegistry` in `settings.kts`) logs the builds in to it.
- `github.com` does not have to be in the `known_hosts` of the agent: the builds that push to the GitHub mirror over
  SSH (`Publish GitHub Release`, `Publish C API Docs to GitHub Pages`) check its host keys against
  `.teamcity/github_known_hosts` (`GitHub.SSH_COMMAND` in `Common.kt`). If GitHub changes its keys, these builds fail
  with "Host key verification failed": take the new keys from `ssh_keys` of https://api.github.com/meta and check them
  against the fingerprints of
  https://docs.github.com/en/authentication/keeping-your-account-and-data-secure/githubs-ssh-key-fingerprints.

# Testing

The `Test [Linux, x64]` build builds the library in the Linux build image (`docker/graalvm-linux-x64.Dockerfile`) and runs
the C tests of `src/main/c` (CTest) in the test image (`docker/cpp-test-linux-x64.Dockerfile`, Oracle Linux 9). The library is
built for glibc 2.17, so the tests also check that it works on a newer distribution.

Then the step `Check the C API documentation` runs Doxygen with `docs/Doxyfile.check` in the docs check image
(`docker/docs-check-linux-x64.Dockerfile`, the official Doxygen binary; the Doxygen of the build image reports the
described parameters as undocumented) and logs its version, the number of warnings and the warnings (undocumented
declarations and parameters, broken references). It fails the build on any warning, when Doxygen fails and when it
writes no log. It needs only the headers, so it runs also after a failed step.

Before it, the step `Build and test NetTestApi` runs `mvn clean verify` of the separate Maven project `tools/nettest`
(the Java publisher benchmark, see `tools/nettest/README.md`) in the GraalVM build image: its unit tests, loopback runs
and the tests of the all-in-one jar. Its Surefire report is `tools/nettest/target/surefire-reports`
(`netTestApiTestsReport` of `Common.kt`). Only the regular `Test [Linux, x64]` runs it, neither the build variants nor
`Test [Linux, x64][O0]`.

The `Test [macOS, arm64]` build builds the library and runs the same C tests directly on a macOS agent (Apple Silicon,
no Docker), so the tests also check the arm64 macOS library. The Doxygen check runs only in the Linux build.

The `Test [macOS, x64]` build does the same for the macOS x64 library on the same agents under Rosetta: it builds the
library as `Build & Deploy [macOS, iOS]` does (GraalVM CE `env.GRAALVM_VERSION_MACOS_X64`, the `svm-core` profile,
`arch -x86_64` with the compilers of Xcode 26, see Building on macOS), and the step that builds and runs the C tests
runs as x86_64 with the same compilers (`CMakeLists.txt` takes the architecture of the tests and of the archive from the
host processor, which Rosetta reports as `x86_64`; `CMAKE_OSX_ARCHITECTURES` pins the target of the compilers). That
GraalVM is older than the one of the other platforms, so only this build checks what it builds (MDAPI-710 was such a
defect). Its timeout is 90 minutes. The iOS Simulator x86_64 library has no test (no simulator in CI).

The `Test [Windows, x64]` build builds the library and runs the same C tests directly on a Windows agent (no Docker),
with the toolchain of the Windows releases (see Building on Windows). It builds and tests the release variant only, as
the Linux and macOS builds do; the static CRT and Debug variants are built only by the releases. Its timeout is 90
minutes: the first run on an agent without the cache also installs the VS Build Tools. The timeout of
`Test [macOS, arm64]` is 60 minutes, since the library is built at `-O3`.

- The builds run for every pull request to `main` (the branches `pull-requests/<N>`) and for every change of `main`.
- The status of each build is published to the pull request in Bitbucket (with a link to the build). The results of the
  tests are in the build in TeamCity: the JUnit report of CTest and the Surefire report of the Java tests, which TeamCity
  does not pick up by itself because Maven runs inside a script step (Docker, a shell or PowerShell).
- A build configuration appears in TeamCity when `.teamcity/settings.kts` with it gets to `main`.

`Test [Linux, x64][O0]`, `Test [macOS, arm64][O0]` and `Test [Windows, x64][O0]` build the regular library at `-O0`
(`-Dsdk.optimize=O0`) and run the same C tests every week for `main`, not for the pull requests. They are the
reference for the regular tests: a test that fails in `Test [...]` and passes in `Test [...][O0]` may be a
miscompilation at `-O3`. The comparison is by hand.

One-time setup:

1. Run `Build & Push a Test Docker Image [Linux, x64]` to publish `nexus-docker-graalvm.in.devexperts.com/cpp-test:linux-x64-ol9`.
   Run it again when `docker/cpp-test-linux-x64.Dockerfile` changes.
2. Run `Build & Push a Docs Check Docker Image [Linux, x64]` to publish
   `nexus-docker-graalvm.in.devexperts.com/docs-check:linux-x64-doxygen-<version>`, the image with the official Doxygen
   binary for the check of the C API documentation (`docker/docs-check-linux-x64.Dockerfile`; the version and the SHA-256
   of the release archive are `Doxygen` in `Common.kt`). Run it again when the Dockerfile changes, and right after a new
   Doxygen version gets to `main`: the image of a new version has a new tag, which the check finds only once it is built.
3. To block merging a pull request until the builds succeed, add a condition under Required builds in the settings of
   the repository in Bitbucket for the target branch `main` with the build keys of `Test [Linux, x64]`,
   `Test [macOS, arm64]`, `Test [Windows, x64]` and `Test [macOS, x64]`: `Mdapi_DxfeedGraalNativeSdk_TestForLinux`,
   `Mdapi_DxfeedGraalNativeSdk_TestForMacOS`, `Mdapi_DxfeedGraalNativeSdk_TestForWindows` and
   `Mdapi_DxfeedGraalNativeSdk_TestForMacOSX64` (TeamCity publishes the status of a build under the ID of its
   configuration). Each of them must succeed on the latest commit of the pull request. Add a new build to the condition
   only after its first run on `main` is green. While the macOS or Windows agents are unavailable, the pull requests
   wait for them; a failed build is rerun in TeamCity.

The same locally (after `mvn clean package` in the Linux build image):

```shell
docker build --pull -t cpp-test:linux-x64-ol9 -f .teamcity/docker/cpp-test-linux-x64.Dockerfile .teamcity
docker run --rm -v "$(pwd):/mnt" cpp-test:linux-x64-ol9 "cd src/main/c && cmake --preset=conf-release . && cmake --build --preset=build-release -j\$(nproc) && ctest --test-dir build/conf-release --output-on-failure"
```

The same on Windows (after `mvn clean package`, in a Developer PowerShell for VS 2022 with CMake 3.21 or newer, which reads `CMakePresets.json` version 3):

```shell
src\main\c\build.cmd
```

The check of the C API documentation locally (the version and the SHA-256 from `Doxygen` in `Common.kt`):

```shell
docker build --pull --build-arg DOXYGEN_VERSION=<version> --build-arg DOXYGEN_SHA256=<sha256> -t docs-check -f .teamcity/docker/docs-check-linux-x64.Dockerfile .teamcity
docker run --rm -v "$(pwd):/mnt" docs-check "mkdir -p target/c-api-docs-check && doxygen docs/Doxyfile.check"
```

# Building on macOS

The project is built directly on the macOS host system.

## Requirements for a TeamCity Agent:

* The agent must be equipped with an Apple Silicon processor.
* Rosetta 2 must be installed on the agent (`softwareupdate --install-rosetta`).
* Xcode Command Line Tools must be installed on the agent (`xcode-select --install`).
* Xcode 26 must be installed on the agent, as `env.XCODE_26_HOME` of the agent says. The Maven builds under
  `arch -x86_64` (the macOS x64 library and the iOS Simulator library, `Test [macOS, x64]` included) take its compilers
  with `DEVELOPER_DIR` (`Util.ARCH_X86_64`), whatever Xcode is selected: other builds on the shared agents switch it
  (`sudo xcodes select 27.0`), and with the compilers of Xcode 27 native-image finds an arm64 toolchain under
  `arch -x86_64` and refuses to build for x64. The library for iOS takes them too (`Util.ARCH_IOS`): libc++ of the
  iOS 27 SDK warns that iOS 12, our minimum version, is no longer supported, and the build of the tape writer has
  `-Werror`. The macOS arm64 builds and the JRE libraries for iOS (`jre-ios/build.py`)
  use the selected Xcode. An agent without `env.XCODE_26_HOME` does not get these builds; on an agent whose
  `env.XCODE_26_HOME` points at no Xcode, or where `xcrun` under `arch -x86_64` fails or finds an SDK other than
  macOS 26, they fail at the start with a message saying so (`Util.checkXcode26()`).
* The builds that run x86_64 under Rosetta (`Test [macOS, x64]` and its variants, `Build [macOS, x64][compact]`,
  `Build [macOS, iOS]`, `Build & Deploy [macOS, iOS]`, `Build JRE Libraries [iOS]`) run only on the stable agents
  (`env.builder_status = stable`, `stableMacAgent()` in `Common.kt`). RM gives the next macOS and Xcode to the alpha
  agents first (the hosts ending in 0 or 5), and with macOS 27 and Xcode 27 there the x86_64 toolchain breaks: the
  Command Line Tools have no x86_64 slice of `libxcrun.dylib`, the linker cannot read the `.tbd` files of their SDK
  (`unknown architecture`), and it crashed with `Segmentation fault: 11`.
  `DEVELOPER_DIR` alone does not reach the compiler of native-image, which hides the environment from its build
  process: `NATIVE_IMAGE_OPTIONS=-EDEVELOPER_DIR` (in `Util.XCODE_26_DEVELOPER_DIR`) lets the variable through, else
  the compiler comes from the selected Xcode. The `cc` that `scripts/tape-writer/BuildTapeWriter.java` writes also
  passes `-arch` of the image to every call; the image of the iOS Simulator does not use it and depends on
  `DEVELOPER_DIR` only. `Test [macOS, x64]` prints
  the state of the agent first: a line `x86_64 C compiler: translated=1, selected Xcode ..., <clang>, Apple clang
  version ... Target: ...` (`Util.reportRosettaCompiler()`); a target other than `x86_64-apple-darwin...` there marks
  a broken agent.
* **Test [macOS, arm64]** and **Test [macOS, x64]** install CMake themselves into `~/.graal/cmake-<version>` (the official universal archive from
  GitHub, checked by its SHA-256; the version and the checksum are `CMake` in `Common.kt`), as the builds do with Maven
  and GraalVM: the agents need no CMake of their own.
* **Build JRE Libraries [iOS]**, which builds the libraries of [jre-ios](../jre-ios/README.MD), also needs Xcode with
  the iOS and iOS Simulator SDKs, selected with `sudo xcode-select -s /Applications/Xcode.app`: the Command Line
  Tools have only the macOS SDK.

# Creating and Publishing GraalVM Docker Image for Project Build

The Dockerfiles are in `docker`, the build context is `.teamcity` (the images take `scripts/install.sh` or
`scripts/install.ps1` from it).

The builds "Build & Push a Docker Image [Linux, x64]", "[Linux, aarch64]" and "[Windows, x64]" build the image of
`env.GRAALVM_VERSION` and push it to `nexus-docker-graalvm.in.devexperts.com/graalvm:<os>-<arch>-<version>`, the
tag that the other builds use. The same by hand:

```shell
# Authenticate with the Docker Registry
docker login nexus-docker-graalvm.in.devexperts.com
# Build and push the Docker image
docker build --build-arg GRAALVM_VERSION="<version>" -t nexus-docker-graalvm.in.devexperts.com/graalvm:<os>-<arch>-<version> -f .\.teamcity\docker\graalvm-<os>-<arch>.Dockerfile .\.teamcity\
docker push nexus-docker-graalvm.in.devexperts.com/graalvm:<os>-<arch>-<version>
```

Example build Windows docker image (from `.teamcity`):
```shell
docker build -m 8GB --build-arg GRAALVM_VERSION="graal-25.6.5.1" -t nexus-docker-graalvm.in.devexperts.com/graalvm:win-x64-graal-25.6.5.1 -f docker/graalvm-win-x64-v2.Dockerfile .
docker push nexus-docker-graalvm.in.devexperts.com/graalvm:win-x64-graal-25.6.5.1
```

Example build Linux docker image (from `.teamcity`):
```shell
docker build -m 8GB --build-arg GRAALVM_VERSION="graal-25.6.5.1" -t nexus-docker-graalvm.in.devexperts.com/graalvm:linux-x64-graal-25.6.5.1 -f docker/graalvm-linux-x64.Dockerfile .
docker push nexus-docker-graalvm.in.devexperts.com/graalvm:linux-x64-graal-25.6.5.1
```

## GraalVM versions

The `GRAALVM_VERSION` value (the `env.GRAALVM_VERSION` TeamCity parameter, the Docker build argument,
and the argument of `scripts/install.sh graalvm` / `Install-GraalVM`) supports the following formats:

| Format                         | Example                   | Distribution                                               |
|--------------------------------|---------------------------|------------------------------------------------------------|
| `java<java_version>-<version>` | `java11-22.3.1`           | GraalVM CE, legacy numbering (before 2023)                 |
| `jdk-<jdk_version>`            | `jdk-25.0.2`              | GraalVM Community, JDK-aligned releases                    |
| `graal-<graal_version>`        | `graal-25.6.5.1`          | GraalVM Community, innovation releases (GraalVM 25.1+)     |
| `oracle-jdk-<jdk_version>`     | `oracle-jdk-25.0.4`       | Oracle GraalVM (GFTC license), JDK-aligned releases        |
| `oracle-graal-<graal_version>` | `oracle-graal-25.6.5.1`   | Oracle GraalVM (GFTC license), innovation releases         |

An innovation release `graal-25.6.5.1` is GraalVM 25 Innovation 6 based on JDK 25.0.5.1.

GraalVM for macOS x64 is no longer published after `jdk-25.0.1`, so the macOS x64 and iOS simulator
builds use a separate `env.GRAALVM_VERSION_MACOS_X64` TeamCity parameter.

The project detects the GraalVM layout during the build: if the GraalVM contains `lib/svm/builder/svm-shared.jar`
(as GraalVM 25.4 does), the `svm-shared` Maven profile and `src/main/java-svm-shared` sources are used,
otherwise (e.g. `jdk-25.0.x` and older) the `svm-core` Maven profile and `src/main/java-svm-core` sources are used.

# Creating and Publishing NuGet Package

The `docker/nuget.Dockerfile` is used to build the docker image to create and publish NuGet packages.
Documentation and examples of how to run the image can be found in the corresponding Dockerfile.

The native packages of a release are published to nuget.org with
[Trusted Publishing](https://learn.microsoft.com/en-us/nuget/nuget-org/trusted-publishing) from GitHub Actions, so no
nuget.org API key is stored (nuget.org keys live 30 days at most):

1. `Pack NuGet` (Release chain, after `Build & Deploy [All]`) packs the packages of `NuGetPackage` in `Common.kt` with
   the archives of the release from `qd` and keeps the `.nupkg` files as its artifacts. `NuGet/` is the template of all
   of them: per package, the build copies it, puts the libraries of the package's runtime identifiers into `runtimes/`
   and passes the package id, its README and the note on the build to `nuget pack -Properties`. The MSBuild files
   are packed as `<package id>.targets`, which is the only name NuGet imports. `DxFeed.Graal.Native` (the libraries of
   the `-compact` archives) and `DxFeed.Graal.Native.O3` (the libraries of the regular archives) need all their
   archives (the build fails otherwise); `DxFeed.Graal.Native.Oracle` and `DxFeed.Graal.Native.Oracle.G1` are packed
   only when all the archives of their variant are in `qd` (otherwise a warning), that is, after `oracle.publish` /
   `oracle-g1.publish` deployed them.
2. `Publish GitHub Release` takes these packages (an artifact dependency on the last successful `Pack NuGet`; the build
   fails if `DxFeed.Graal.Native` or `DxFeed.Graal.Native.O3` of the version of the tag is missing; an Oracle package of
   another version is left out), attaches them to the GitHub release with the zips, runs the workflow
   [`.github/workflows/nuget-publish.yml`](../.github/workflows/nuget-publish.yml) of the GitHub mirror with
   `gh workflow run` and polls the run with `gh run view` (not `gh run watch`, which does not work with a fine-grained
   token); the build fails if the run fails.
3. The workflow downloads the packages of the version from the GitHub release (`DxFeed.Graal.Native` and
   `DxFeed.Graal.Native.O3` are required, the Oracle packages are taken when the release has them), gets a one-hour API key from nuget.org with the OIDC token of
   the run (`NuGet/login`) and pushes the packages, `DxFeed.Graal.Native` first (`--skip-duplicate`: a rerun of a
   published version passes).

The workflow can also be run by hand in the Actions tab of the mirror with the tag of a release that has the packages.

One-time setup:

- nuget.org, owner `dxFeed`: a Trusted Publishing policy for GitHub Actions, repository
  `dxFeed/dxfeed-graal-native-sdk`, workflow file `nuget-publish.yml`, no environment.
- The GitHub mirror: the repository secret `NUGET_USER` is the nuget.org profile name (not the e-mail) of the user who
  created the policy.
- `env.GH_TOKEN` of the root project (the token of `gh`) can also run and read the Actions workflows of the mirror
  (fine-grained token: `Actions: Read and write`; classic token: `repo` and `workflow`).

# Deploying Artifacts

`mvn deploy` publishes the pom and the platform zips to the internal repositories
(`qd` for releases, `qd-snapshot` for snapshots, see `distributionManagement` in `pom.xml`); the release deploys after
`release:perform` publish the zips only (see below).

Releases (not snapshots) are additionally deployed to the public repository
https://repo.devexperts.com/repository/mdd-maven/ by the `deploy-mdd-maven` execution of
`maven-deploy-plugin` in `pom.xml`. The deploy commands in `settings.kts` pass
`-Drepo.user=%dxcity.namecode.nexus% -Drepo.password=%dxcity.passcode.nexus%` (`Mvn.REPO` in `Common.kt`),
`.teamcity/settings.xml` uses them for the `mdd-maven` server.
`release:perform` passes the resolved settings to its forked build, so this works there as well.

**Currently disabled** (`<mdd-maven.deploy.skip>true</mdd-maven.deploy.skip>` in `pom.xml`):
repo.devexperts.com rejects the passed `%dxcity.namecode.nexus%` account (`dcsi-wrp`, the internal Nexus
account) with 401, the credentials of the `dxcity` bot are needed there. To enable deploying again,
set the property to `snapshots` and pass the `dxcity` credentials as `repo.user`/`repo.password`.

The release repository does not allow redeploying a file of a release (Nexus rejects a second upload of the same
file). So the pom of a release is deployed once, by `release:perform` with the Linux x64 archive and the C API
documentation. The platform deploys after it (the Linux x64 debug archive of the release build, Linux aarch64,
Windows, macOS and iOS) pass `-DdeployArchivesOnly` (`Mvn.ARCHIVES_ONLY` in `Common.kt`): the `deployArchivesOnly`
profile of `pom.xml` skips `default-deploy` and deploys only the archives of the build with `deploy:deploy-file`
(the Static CRT builds also their static library archive). The variants and the XCFramework deploy with
`deploy:deploy-file` anyway.

A platform deploy skips the archives of the tag that Nexus already has (`Util.deployedFunction()` and
`deployWithPowerShell()` in `Common.kt`), so it can be rerun as is, and so can `Build & Deploy [All]` after a failed
link: only the missing archives are built and deployed. When only the iOS Simulator archive is missing, the build for
iOS runs too, without a deploy: the simulator archive takes its arm64 object. The exception is the Static CRT builds,
which upload two archives of one build: if only the first is in Nexus, the rerun fails on it, and it has to be removed
there first.
`deploy-mdd-maven` must stay off for the archives-only deploys: it deploys the pom.

`Deploy [NetTestApi]` (Release chain, `DeployNetTestApi` in `settings.kts`) builds `tools/nettest` of the latest tag,
sets its version to that of the tag (`versions:set`; the pom keeps `0-SNAPSHOT` in git) and deploys
`com.dxfeed:graal-native-sdk-nettest` to `qd`: the jar and the all-in-one jar (classifier `all`). It is not part of the
SDK archives. `Build & Deploy [All]` waits for it, and its failure does not cancel the release; rerun it by hand. A run
longer than 30 minutes fails, so that a hung upload does not hold the chain.

The C API documentation (`graal-native-sdk-<version>-c-api-docs-html.zip`) is generated by Doxygen
(`docs/Doxyfile`) only in the Linux x64 release builds, by the Doxygen that the pull request check runs (1.18.0 of the
`docs-check` image, see [Testing](#testing)), not by the one of the build image (1.8.5 of Oracle Linux 7, which shows
the Markdown code blocks as text; the official Doxygen binaries require glibc 2.34+). After `release:prepare`, the
steps `C API reference: sources of the tag` (`git archive` of `docs` and `src/main/c/api` of the new tag) and
`C API reference: Doxygen in docs-check` (`cApiReferenceSteps` of `Common.kt`) generate the reference into
`%system.teamcity.build.tempDir%/c-api-reference/html`. `release:perform` passes
`-Darguments="-Dc-api-docs -Dc-api-docs.html=<that directory>"` to the forked release build: the `c-api-docs` Maven
profile packs that directory instead of running Doxygen, and fails unless its `index.html` has the version of the
release. The zip is deployed like the other artifacts, and "Publish GitHub Release" attaches all the zips of the
version from `qd` to the GitHub release; "Publish C API Docs to GitHub Pages" puts the reference online (see below).
To build the documentation locally: `mvn package -Dc-api-docs` (Doxygen must be in `PATH`).

The release builds push to Stash over SSH, never with the password of `dxcity` (a failed login with it elsewhere can
lock the account in Bitbucket). `release:prepare` commits and tags without pushing (`-DpushChanges=false`); the step
`release:push to Stash` then pushes the branch of the release and the tag with the git of the agent and the key
`dxcity for GIT` of the VCS root, which the SSH Agent feature of the build holds (`stashSshAgent` and `Stash` of
`Common.kt`; the host key of Stash is pinned in `.teamcity/stash_known_hosts`). The branch goes first: if a pull request
moved it during the release, the push is rejected, nothing is published or deployed, and the release is run again. If
only the tag push fails, the branch already has the release commits but the build has stopped before `release:perform`:
tag the `[maven-release-plugin] prepare release vX.Y.Z` commit by hand and deploy that tag by hand.
`release:perform` checks the tag out of the local repository (`-DlocalCheckout=true`). The pull request builds detect the pull requests and publish
their statuses with the refreshable Bitbucket token of `dxcity` (`pullRequestsToMain`).

After `release:perform`, the step `release:update API baseline in docker` (`Util.apiBaselineUpdateScript` of
`Common.kt`) makes the description of the API headers of the new tag the baseline of the API description check
(`GenerateApiJson.java --update-baseline <tag>` in the GraalVM image, which has Java 22+) and commits
`scripts/check-api-headers/baseline/dxfg-api.json` to `main` as `dxcity` ("Update the API baseline to vX.Y.Z") if it
changed; the step `release:push API baseline to Stash` (`Util.apiBaselinePushScript`) pushes it over SSH, and if a
pull request moved `main` meanwhile, it rebases the commit on top and pushes again. A pre-release (`-rcN`) or a release built from a branch other than `main`
leaves the baseline as it is. The step never fails the build: on an error it logs a warning, and the baseline is updated
by hand (step 4 of "To release a new version" in the [README](../README.md)). "Publish GitHub Release" then pushes the
commit to GitHub with `main`.

# Build Variants

The build variants (`-Dsdk.variant`, see "Build variants" in the [README](../README.md); `Variant` in `Common.kt`):

- `compact` (`-O2`, Serial GC), the libraries of the `DxFeed.Graal.Native` NuGet package, is built with the GraalVM CE of
  the regular build, in its images and on its agents: Linux x64 and aarch64, macOS arm64, Windows x64, and macOS x64
  under Rosetta with `env.GRAALVM_VERSION_MACOS_X64` (`Util.prepareMacOS()`). It is required: a release fails without
  all its archives.
- `oracle` and `oracle-g1` (`-O3`) are optional: a release goes on without them.

The Oracle variants are built with Oracle GraalVM of the `graalvm.version` of the regular build: the `env.GRAALVM_VERSION_ORACLE` parameter,
`oracle-%env.GRAALVM_VERSION%` by default (`OracleGraalVM` in `Common.kt`). The macOS and Windows agents install it like
GraalVM CE (`~/.graal/<version>-osx-arm64`, `C:\BuildCache\graalvm-<version>-win-x64`). The Linux images are the regular
ones with Oracle GraalVM: after a GraalVM bump, run "Build & Push a Docker Image [Linux, x64]" and "[Linux, aarch64]"
with `env.GRAALVM_VERSION` set to the Oracle version (`oracle-graal-<graal_version>`), which pushes
`graalvm:linux-<arch>-oracle-graal-<graal_version>`.

Tests (`testForLinux`, `testForMacOS`, `testForWindows` of `Common.kt` with a `TestKind`):

- `Test [<platform>][compact]` for Linux x64, macOS arm64, Windows x64 and macOS x64 (under Rosetta, as
  `Test [macOS, x64]`), `Test [<platform>][oracle]` for Linux x64, macOS arm64 and Windows x64, and
  `Test [<platform>][oracle-g1]` for Linux x64 and macOS arm64 (`ctest -LE multi-isolate`: G1 allows one isolate per
  process) run the steps of the regular tests for every change of `main` and every night, not for the pull requests.
  `Test [Windows, x64][oracle]` runs every night only, not for every change of `main`.
- `Test [<platform>][oracle][O0]` for Linux x64 and macOS arm64 builds the `oracle` library at `-O0`
  (`-Dsdk.optimize=O0`) every week. A test that fails in `Test [...][oracle]` and passes here may be a miscompilation
  at `-O3`; the comparison is by hand.

Release chain (`variantBuild` and `variantDeploy` of `Common.kt`):

- `Build [<platform>][<variant>]` builds the archive of the variant from the latest tag (`mvn package`, no deploy) and
  keeps it as its artifact only when the build succeeds.
- `Deploy [<variant>]` runs after the regular deploys of the platforms. It takes the archives of the variant builds and
  deploys them with `deploy:deploy-file` (classifier `<arch.name>-<variant>`) only when all of them are built; an Oracle
  variant only when the switch `oracle.publish` / `oracle-g1.publish` of the Release chain project is on (`true` since
  3.16.0). An archive that Nexus already has is skipped, so a rerun after a failed upload deploys the rest.
- A failed `compact` build fails or cancels `Deploy [compact]`, and with it `Build & Deploy [All]` and the release, as
  a failed regular platform does: rerun the failed build, then the chain after it. `Deploy [compact]` itself fails on an
  incomplete set; `compact` has no switch.
- A failed Oracle variant build leaves the set incomplete: the deploy then logs a warning and deploys nothing, and the
  release goes on without the variant. `Build & Deploy [All]` waits for the Oracle deploys too, but a failure there does
  not cancel it.
- So the variants are in Nexus before `Pack NuGet` and `Publish GitHub Release` start. `Publish GitHub Release` fails
  without all the `compact` archives and takes the archives of an Oracle variant only when those of all its platforms
  are in Nexus.

The Oracle variants are redistributed under the
[GraalVM Free Terms and Conditions](https://www.oracle.com/downloads/licenses/graal-free-license.html). At every bump of
`graalvm.version`, check the licence of the new Oracle GraalVM release: if it is no longer under these terms, turn the
switches off before the release.

# Benchmark Archives

`Benchmark archive` (project Benchmarks, `BenchmarkArchive` of `settings.kts`) builds the Linux x64 archive of the
branch or revision of its Run dialog for a benchmark (see "Build variants" in the [README](../README.md)). It is started
by hand, has no trigger, and deploys nothing: no Nexus, NuGet or GitHub, and no build of the release chain depends on
it. Its parameters (Run with the "..." button):

- Variant (`env.BENCHMARK_VARIANT`): `regular` (the default, no `-Dsdk.variant`), `compact`, `oracle` or `oracle-g1`
  (`-Dsdk.variant`).
- -march (`env.BENCHMARK_MARCH`): `-Dmarch`, `compatibility` by default, such as `x86-64-v3`.
- GraalVM version (`env.BENCHMARK_GRAALVM`): the tag of the image `graalvm:linux-x64-<version>`, `%env.GRAALVM_VERSION%`
  by default, such as `oracle-graal-25.6.5.1` or `jdk-25.0.1`. `-Dgraalvm.version` and `-Dsvm-core.version` are the
  `GRAALVM_VERSION` of the `release` file of that GraalVM.

The image of the GraalVM version must exist: run "Build & Push a Docker Image [Linux, x64]" with `env.GRAALVM_VERSION`
set to it first (see [GraalVM versions](#graalvm-versions)). `compact` needs a GraalVM CE image, the Oracle variants an
Oracle GraalVM image (`oracle-graal-<version>`). `-march=native` is the CPU of the build agent, not of the benchmark host.

The artifacts are `graal-native-sdk-<version>-amd64-linux-bench-<variant>-<GraalVM version>-<march>.zip` and its
`.build-info.properties` (the `docs/graal-native-sdk-build-info.properties` of the archive), which names the GraalVM,
the variant, the resolved `-march`, optimization level and GC; the status of the build is the name of the archive. A
benchmark stand downloads them from the artifacts of the build (with a TeamCity login), or they are copied to it.

# Syncing the C++ API with Jira

The C++ API (`dxfeed-graal-cxx-api`) is on GitHub, so the Jira triggers of Bitbucket do not move its MDAPI tickets. The
`C++ API: GitHub to Jira` build (Etc.) does it every 5 minutes with `jira-sync/cxx_api_jira_sync.py`, as the `dxcity`
bot (`%dxcity.token.jira%`):

- a branch with the MDAPI key is created (`feature/MDAPI-NNN-...`, `bugfix/MDAPI-NNN-...`, any name with the key) or a
  draft pull request is opened (the work starts or goes on): the development starts (Reported -> Confirmed, for a
  forgotten confirmation, -> In development; Confirmed -> In development), Waiting for build -> Waiting for review ->
  In development (there is no direct transition), Waiting for review -> In development if no other pull request of
  the ticket is in review;
- a pull request is opened (not a draft): the development starts if needed, then In development -> Waiting for
  review;
- a pull request is merged into `main` or `release/*`: Waiting for review -> Waiting for build once no other pull
  request of the ticket is open, or -> In development if only drafts are open. While another pull request is in
  review, the ticket waits: the last of them merged, or closed without a merge, moves it. A ticket moved to Waiting
  for build gets the fix version of the next release of its line (see below), unless it has an unreleased one of that
  line or a later one.
- a pull request is closed without a merge (or merged into another feature branch), and no pull request of the
  ticket has been merged: Waiting for review -> In development, unless another pull request of the ticket is in
  review.

The lines of the versions: `release/vN` collects the breaking changes of the next major, `main` has the patches of the
current major until `release/vN` is merged into it and `vN.0.0` is released; the earlier majors are not maintained
after that. A pull request merged into `release/vN` gives its ticket the unreleased `graal-cxx-api vN...` version
(`vN.0.0` is created if there is none), one merged into `main` the unreleased version of the major of the last release
(the patch after it is created if there is none). A ticket with parts in both gets the later line.

The checks (GitHub Actions) of the latest commits of the open pull requests are shown in their tickets: the status
icon at the link of a pull request follows them (passed, failed, running), and one comment per pull request shows the
result with the failed jobs, edited (not added again) when it changes. Running checks change the icon only, so Jira
mails the watchers for the results alone. A pull request merged (closed) right after its checks finished gets the
final checks once more.

The tickets are the MDAPI keys of the title and the branch of a pull request, of the name of a branch; the created
branches come from the events of the repository (GitHub may show them with a delay). Each pull request and branch is
applied to a ticket once (the ticket keeps them in the issue property `cxx-api-github-sync`), so a ticket moved back
by hand stays where it is. The pull requests and the branches are linked from the ticket, grouped by the branch
(the heading of a group is the distinct part of the name of the branch, as Jira cuts the heading at about 20
characters: `feature/MDAPI-427-warnings` -> `warnings`, `bugfix/MDAPI-411` -> `MDAPI-411`; the branch and its pull
requests are under it, the groups in the alphabetical order of Jira). The link of a pull request has its state in
the title (`(draft)`, `(merged)`, `(closed)`) and is struck through when it is merged or closed; the link of a branch
is struck through (`(deleted)`) when the branch is deleted, by the same events of the repository. To regroup the links
made before (or lost), run the build with `env.RELINK` set to the tickets (`MDAPI-427`) in the Run dialog.

A published GitHub release `vX.Y.Z` (not a draft, not a pre-release) releases the Jira version
`graal-cxx-api vX.Y.Z`:

- if there is no version of that name, the only unreleased `graal-cxx-api` version of the major of the tag (the
  placeholder of the next release of the line) is renamed to it, or else the version is created;
- the unreleased versions of the earlier majors (a new major is released) give their tickets to it and are archived;
- the tickets of the component of the API (`dxfeed-graal-cxx-api`) in Waiting for build without a fix version (moved
  by a merge elsewhere, as a change of its CI in this repository) get the version and are its tickets too;
- its tickets in Waiting for build are resolved (the transition `Resolve`, as the Release Steps of MDAPI do), as well
  as those in Waiting for test (left from the time with the testing step); the tickets in Testing stay as they are;
- its unfinished tickets (In development, Waiting for review and the other statuses not of the category "done") move
  to the next version `graal-cxx-api vX.Y.(Z+1)`, which is created if needed;
- the release mail is sent (see below), then the version is released with the date of the GitHub release (the
  Release Steps of MDAPI are not used, so there is no mail of Jira);
- the build warns about the tickets of the commits of the release without the version, and the other way round.

So a finished ticket gets the fix version of the placeholder of its line in Waiting for build (by the build, or by
hand for a ticket moved there by hand), and the tag of the release decides the number of the version. A ticket that
is not finished goes back to In development (by hand, by a draft pull request or a new branch): the release moves it
to the next version.

The release mail goes from `dxcity@bots.devexperts.com` through `mxeu0.devexperts.com` (the relay of the mail of Jira,
which takes the mail of the agents without a login) to `env.MAIL_TO`, with a copy to `env.MAIL_CC` (comma-separated
addresses; no `env.MAIL_TO`: no mail). It has the notes of the GitHub release as GitHub renders them, with the MDAPI
keys linked to the tickets and the code highlighted as on GitHub, and the links to the release, the documentation and
the Jira version. A failed mail leaves the version unreleased: the next run tries again. To send the mail of a release
again, run the build with `env.RESEND_MAIL` set to its tag (`v8.1.0`) in the Run dialog, where `env.MAIL_TO` and
`env.MAIL_CC` can be changed for that run too; the recipients of every release are the values in `settings.kts`.

`env.DRY_RUN` of the build is `0` (the default of the script too): the build makes the changes. Set it to `1` to only
read GitHub and Jira (including the transitions available to `dxcity`) and log the changes that it would make. The
tests (no network): `python3 -m unittest` in `jira-sync`.
`cxx_api_jira_sync.py` only gives the repository and its names (`RepoConfig`: the GitHub repository, the prefix of the
Jira versions, the Jira component, the issue property, the release mail) to `jira-sync/github_jira_sync.py`, the sync
itself.

The Go API (`dxfeed-graal-go-api`) is synced the same way by the `[DXFGO]: GitHub -> Jira Sync & EMail On Release` build
(Etc.) with `jira-sync/go_api_jira_sync.py`: the Jira versions `graal-go-api vX.Y.Z` (the release `v0.5.0` renames the
placeholder `graal-go-api v0.4.1` that the first merge after `v0.4.0` creates), the component `dxfeed-graal-go-api`, the
issue property `go-api-github-sync`, the release mail `[release][DXFGO]` to the same recipients. The builds share
the steps (`gitHubJiraSync` in `Common.kt`) and nothing else: each sees only the pull requests of its repository, so a
ticket belongs to one repository (a ticket with pull requests in both moves on with the first merge and gets the fix
version of that repository alone). A build for another repository starts with `scheduled = false` until a run with
`env.DRY_RUN` = `1` in the Run dialog has been checked: the Jira version of its last release has to be there and
released, or else the first merge creates the placeholder `v0.0.1` and that release renames it, releases it and sends
its mail.

The Rust API (`dxfeed-graal-rust-api`) is synced the same way by the `[DXFR]: GitHub -> Jira Sync & EMail On Release`
build (Etc.) with `jira-sync/rust_api_jira_sync.py`: the Jira versions `graal-rust-api vX.Y.Z`, the component
`dxfeed-graal-rust-api`, the issue property `rust-api-github-sync`, the release mail `[release][DXFR]` with the link to
docs.rs. Its dry run was checked before it was scheduled: `graal-rust-api v0.5.0` is there and released, and the
tickets of the next major release have the fix version `graal-rust-api v1.0.0` already, which a merge keeps.

The .NET API (`dxfeed-graal-net-api`) is synced the same way by the `[DXFNET]: GitHub -> Jira Sync & EMail On Release`
build (Etc.) with `jira-sync/net_api_jira_sync.py`: the Jira versions `graal-net-api vX.Y.Z`, the component
`dxfeed-graal-net-api`, the issue property `net-api-github-sync`, the release mail `[release][DXFNET]` with the link to
its documentation. Its releases up to `3.0.1` are tagged without `v` and are not seen by the sync; the Jira versions of
them are there and released by hand, and the first `v` release (the placeholder `graal-net-api v3.1.0`) has no
previous release to compare its commits with. Its dry run was checked before it was scheduled: the last released
Jira version it found was `graal-net-api v3.0.1`.

The code that the build shares with `Release in Jira` (below) is in `jira-sync/jira_sync_common.py`: the clients of
GitHub and Jira, the log, the mail, the dry run and the transitions.

# Releasing the SDK in Jira

`Release in Jira` (Release chain) runs after a successful `Publish GitHub Release` and releases the Jira version of the
SDK with `jira-sync/sdk_jira_release.py`, as the `dxcity` bot (`%dxcity.token.jira%`). It takes the release of `env.TAG`
(`v3.9.0`), or else the latest published GitHub release (the one the chain has just published); a pre-release (an rc),
a draft, or a version released in Jira already changes nothing, so the build after an rc, or a rerun, does nothing. The
earlier releases are never caught up: after an rc, an earlier release is completed only by a run with `env.TAG`. For the
release `vX.Y.Z`:

- the Jira version `graal-native-sdk vX.Y.Z` of MDAPI is created if there is none;
- the SDK tickets in Waiting for build and Waiting for test get it: added if a ticket has no fix version, or in place of
  its earlier unreleased `graal-native-sdk` versions;
- the tickets of the version in Waiting for build are resolved (the transition `Resolve`, as the Release Steps of MDAPI
  do), and those in Waiting for test if there is such a transition (else a warning); the ones in Testing and the
  unfinished ones (with a warning) stay as they are, in the version;
- the release mail is sent, then the version is released with the date of the GitHub release.

A ticket is of the SDK when its MDAPI key is in the commits of the release (from the previous release `vX.Y.Z`), its
summary has `[GRAAL]`, it has the component `dxfeed-graal-api` or `dxfeed-graal-native-sdk`, or it has the version
already (epics are not a sign: they hold the tickets of the other APIs too). MDAPI is shared with the other APIs, so a
ticket is left as it is, with a warning, when it has a fix version of another product (`graal-cxx-api v...`), a tag of
another API in the summary (`[C++]`, `[C#]`, `[.NET]`, `[Go]`, `[Swift]`) or a component of another API
(`dxfeed-graal-cxx-api`: any `dxfeed-graal-...` but the two above) and no commit of the release, or a released earlier
or a later `graal-native-sdk` version. A ticket whose only sign is the shared component `dxfeed-graal-api` is, as a
rule, of another API, so it is left with a line of the log instead of a warning. The keys of the commits that are
neither of the version nor waiting for build or test are warnings.

The release mail goes as the one of the C++ API (see above) to `env.MAIL_TO` and `env.MAIL_CC`: the notes of the GitHub
release with the MDAPI and QD keys linked to the tickets and the code highlighted as on GitHub, and the links to the
release, the Jira version and the APIs built on the SDK (the Swift API with its Stash repository). It is also the
artifact `release-mail.html`. A ticket that cannot be resolved from Waiting for build, a failed request or a failed mail
leaves the version unreleased and fails the build, which mails the problems to the same recipients; after the fix, a
rerun (Run, with `env.TAG` if a later release is out) completes the release, the tickets that are resolved already are
not changed again. To send the mail of a release again, run the build with `env.RESEND_MAIL` set to its tag.

`env.DRY_RUN` of the build is `1` until the first release is checked: the build only reads GitHub and Jira, logs the
changes that it would make and writes the mail to the artifact (no mail, `env.RESEND_MAIL` too, and no failure mail).
The check of a release (the first one: `v3.9.0`), in the Run dialog of the build (Run with the "..." button, the
values are of this run only):

1. `env.TAG` = `v3.9.0`, Dry run = "Only log the changes": the log lists the changes (`[dry run] ...`) and the warnings,
   the artifact `release-mail.html` is the mail;
2. the same with Dry run = "Make the changes": the tickets are resolved, the version is released, the mail is sent.

Then set `env.DRY_RUN` to `0` in `settings.kts`, so that the build after `Publish GitHub Release` makes the changes.
The tests (no network): `python3 -m unittest` in `jira-sync`.

# Publishing the C API Reference to GitHub Pages

`Publish C API Docs to GitHub Pages` (Release chain) runs after a successful `Publish GitHub Release` and puts the C API
reference of the release on GitHub Pages of the mirror (https://dxfeed.github.io/dxfeed-graal-native-sdk/) with
`gh-pages/publish_c_api_docs.py`. It takes the release of `env.TAG` (`v3.9.0`), or else the latest tag of `main` (the
one the chain has just published), downloads `html/` of `graal-native-sdk-<version>-c-api-docs-html.zip` from `qd` and
pushes the branch `gh-pages` of the mirror with the SSH key of `Publish GitHub Release` (and its pinned host keys of
`github.com`, see [Building on Linux](#building-on-linux)):

- `<version>/` (`3.9.0/`, `3.10.0-rc1/`) is replaced with the reference of the release;
- `latest/` is a copy of the highest `X.Y.Z` directory, never of an rc: a later patch of an older line (`3.9.1` after
  `3.10.0`) or an rc leaves it as it is;
- `index.html` at the root redirects to `latest/` and lists the versions; `.nojekyll` turns off Jekyll.

The branch is created as an orphan on the first run. A rerun for the same release changes nothing; a release whose zip
is not in `qd` fails the build before `gh-pages` is read. Only one build runs at a time, so two runs never race for the
push. The Pages of the mirror are built from the branch `gh-pages`, `/` (Settings | Pages of the GitHub repository; its
administrator sets it once).

`env.DRY_RUN` of the build is `0`, so the build after `Publish GitHub Release` publishes the pages. A release is
published again, or an older one for the first time, by a run with its tag (the Run dialog of the build: Run with the
"..." button, the values are of this run only): Release (`env.TAG`) = `v3.9.0`; Dry run (`env.DRY_RUN`) = "Only log
the changes" lays out the pages and logs the changed directories, but pushes nothing. The first release on the pages,
`3.9.0`, was published so, by hand.

Reference (`env.C_API_DOCS_SOURCE`) = "Generate from the tag" (`tag`; the default is `nexus`, the zip in `qd`) publishes
the reference generated from the tag by the steps of the release builds (`C API reference: ...`, the Doxygen of the
`docs-check` image) instead of the zip: the script gets its directory as `C_API_DOCS_HTML`. It publishes a release
again whose zip was built by an older Doxygen, such as `3.9.0` (Doxygen 1.8.5 of the build image); its zip in `qd` and
the GitHub release stay as they are.
The tests (no network, a local repository in place of the mirror): `python3 -m unittest` in `gh-pages`.
