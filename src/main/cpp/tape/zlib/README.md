# zlib 1.3.1

The deflate side of zlib compresses the `.gz` and `.zip` tapes of the tape writer, and the inflate side reads them
back in the tests. These are files of the zlib 1.3.1 release, unchanged but for the prefix in `zconf.h` and `zlib.h`
and a line at their top that says so (below):

- Source: https://github.com/madler/zlib/releases/tag/v1.3.1, `zlib-1.3.1.tar.gz`, SHA-256
  `9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23`.
- License: the zlib license, in [LICENSE](LICENSE) (also at the top of `zlib.h`). The distributions of the SDK carry it
  as `licenses/zlib/LICENSE`.
- The writer: `adler32.c`, `crc32.c`, `deflate.c`, `trees.c`, `zutil.c` and their headers (with `gzguts.h`, which
  `zutil.c` includes, though the writer has no gz* functions). The tests also compile
  `inflate.c`, `inftrees.c` and `inffast.c`.

Every file that includes `zlib.h` defines `Z_PREFIX`, and the build compiles the C files with it. `Z_PREFIX` of zlib
names the globals `z_deflate` and so on, and the JDK builds its own zlib with it too, so both zlibs of the library
would define the same names (`z_errmsg` clashed when the native image was linked on Windows). `zconf.h` here prefixes
them with `dxfg_z_` instead (`dxfg_z_deflate`, `dxfg_z__tr_init`), and also renames `z_errmsg`, the one global of
`zutil.c` that the block does not rename. So the writer does not clash with another zlib in the same process, the one
of the JDK or of the application. The build of the writer (`scripts/tape-writer/BuildTapeWriter.java`) checks that
the objects of zlib define no other global name.

To update zlib, replace these files with those of the new release, prefix the names of the `Z_PREFIX` block of
`zconf.h` and the `z_` macros of the `Z_PREFIX_SET` blocks of `zlib.h` (`z_deflateInit2` and the others) with
`dxfg_z_` instead of `z_`, add the line of `z_errmsg` again (the build checks it) and the line "Modified for
dxfeed-graal-native-sdk" at the top of both files, as the zlib license asks of altered sources, and update the
version, the source and the hash here. The SBOM of the archives reads the version from `ZLIB_VERSION` of `zlib.h`
(`src/build/FinishSbom.java`).
