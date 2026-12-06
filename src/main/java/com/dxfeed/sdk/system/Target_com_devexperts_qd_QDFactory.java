// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

package com.dxfeed.sdk.system;

import com.devexperts.qd.QDFactory;
import com.oracle.svm.core.annotate.Alias;
import com.oracle.svm.core.annotate.Substitute;
import com.oracle.svm.core.annotate.TargetClass;

/**
 * Keeps {@link QDFactory#getVersion()} of the library the same on every platform (MDAPI-710).
 *
 * <p>QD writes {@code QDFactory.getVersion()} into the header of every tape and into the describe message of its
 * connections. The version is {@code QDS-<version of com.devexperts.qd>}, followed by {@code +<name>-<version>} for
 * every other QD package ({@code com.devexperts.qd.qds.file}, {@code com.dxfeed.api} and others) that
 * {@link Package#getPackage(String)} finds with another version. On a JVM it returns {@code null} for a package
 * without classes, and {@code com.devexperts.qd.qds.file} has none in QDS 3.359, so the version is {@code QDS-3.359}.
 *
 * <p>GraalVM 25.0.1, which builds the macOS x64 and iOS Simulator x86_64 libraries, substitutes
 * {@code jdk.internal.loader.BootLoader.getDefinedPackage(String)} with a method that returns a new {@link Package}
 * without versions for any name. {@code Package.getPackage()} asks the boot loader last, so there it finds a package
 * for every name, and QD appended {@code +file-UNKNOWN}. Newer GraalVM versions return {@code null}, as the JVM does.
 *
 * <p>This substitution is the method of QDS 3.359 with the package looked up in the class loader of QD and its parents
 * only, not in the boot loader: QD packages are never there. It gives the same result as QD on a JVM and on the newer
 * GraalVM versions, so it is in every image: the tests of every platform run it, and a QD version that renames or
 * changes the method fails the build of every platform, not only that of macOS x64.
 */
@TargetClass(QDFactory.class)
final class Target_com_devexperts_qd_QDFactory {

    /** Returns the {@code Implementation-Version} of the package, or {@code UNKNOWN}. */
    @Alias
    private static native String getImplementationVersion(Package p);

    @Substitute
    private static void checkOtherPackageVersion(StringBuilder sb, String mainVersion, String shortName,
            String fqName) {
        Package otherPackage = null;

        for (ClassLoader loader = QDFactory.class.getClassLoader(); loader != null && otherPackage == null;
                loader = loader.getParent()) {
            otherPackage = loader.getDefinedPackage(fqName);
        }

        if (otherPackage != null) {
            String otherVersion = getImplementationVersion(otherPackage);

            if (!otherVersion.equals(mainVersion)) {
                sb.append('+').append(shortName).append('-').append(otherVersion);
            }
        }
    }
}
