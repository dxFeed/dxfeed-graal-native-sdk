// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

import java.io.BufferedInputStream;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Enumeration;
import java.util.zip.CRC32;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;
import java.util.zip.ZipInputStream;

/**
 * Reads a zip file of one entry as QD reads a zip tape, by a ZipInputStream (StreamCompression.decompress), which
 * checks the CRC and the sizes of the data descriptor, and by its central directory (ZipFile); fails unless both give
 * the entry with the expected size and the same CRC. TapeWriterUnitTest runs it on a zip64 entry of the tape writer:
 * {@code java ZipCheck.java <file> <size>}.
 */
public final class ZipCheck {
    private ZipCheck() {
    }

    public static void main(final String[] args) throws IOException {
        final String file = args[0];
        final long size = Long.parseLong(args[1]);
        final CRC32 crc = new CRC32();
        long read = 0;

        try (ZipInputStream in = new ZipInputStream(new BufferedInputStream(new FileInputStream(file), 1 << 16))) {
            final ZipEntry entry = in.getNextEntry();

            if (entry == null) {
                throw new IOException("No entry in " + file);
            }

            final byte[] buffer = new byte[1 << 20];

            for (int n; (n = in.read(buffer)) > 0; ) {
                crc.update(buffer, 0, n);
                read += n;
            }

            if (in.getNextEntry() != null) {
                throw new IOException("More than one entry in " + file);
            }
        }

        if (read != size) {
            throw new IOException("ZipInputStream read " + read + " bytes, not " + size);
        }

        try (ZipFile zip = new ZipFile(file)) {
            final Enumeration<? extends ZipEntry> entries = zip.entries();
            final ZipEntry entry = entries.nextElement();

            if (entries.hasMoreElements() || entry.getSize() != size || entry.getCrc() != crc.getValue()) {
                throw new IOException("The central directory has " + entry.getSize() + " bytes of CRC "
                        + Long.toHexString(entry.getCrc()) + ", the data " + size + " bytes of CRC "
                        + Long.toHexString(crc.getValue()));
            }

            try (InputStream data = zip.getInputStream(entry)) {
                if (size > 0 && data.read() < 0) {
                    throw new IOException("ZipFile cannot read the entry");
                }
            }
        }

        System.out.println("ZipCheck: " + file + ": " + read + " bytes, CRC " + Long.toHexString(crc.getValue()));
    }
}
