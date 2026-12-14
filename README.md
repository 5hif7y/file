# Portable File Utility (CMake Build)

This repository is a **portable fork** of the original [`file`](https://github.com/file/file)
project (file(1) and libmagic, version 5.47). It adds a **CMake** build that
works with GNU toolchains (gcc, clang) on Linux and with **native MSVC** on
Windows: no Cygwin or MSYS.

The original documentation is kept in [`ORIGINAL-README.md`](ORIGINAL-README.md).
For porting notes (what libmagic assumes from POSIX and how each assumption
is handled on Windows), see [`docs/LECCIONES-PORTEO.md`](docs/LECCIONES-PORTEO.md) (in Spanish).

## What gets built

| Target       | Output                                   |
|--------------|------------------------------------------|
| `magic`      | libmagic: static by default, shared with `-DBUILD_SHARED_LIBS=ON` (`libmagic.lib`/`libmagic.dll` on MSVC) |
| `file`       | the `file` command-line tool              |
| `magic_mgc`  | `magic.mgc`, compiled from `magic/Magdir` with the freshly built `file -C` |
| `file_test`  | upstream's `tests/test.c` driver, used by `ctest` |

Options:

| Option               | Default | Meaning |
|----------------------|---------|---------|
| `BUILD_SHARED_LIBS`  | `OFF`   | Build libmagic as a shared library |
| `FILE_ENABLE_ZLIB`   | `ON`    | Built-in gzip/zlib decompression, if zlib is found |
| `FILE_ENABLE_BZLIB`  | `ON`    | Built-in bzip2 decompression, if bzip2 is found |
| `FILE_ENABLE_XZLIB`  | `ON`    | Built-in xz/lzma decompression, if liblzma is found |
| `FILE_ENABLE_ZSTD`   | `ON`    | Built-in zstd decompression, if zstd is found |
| `FILE_REGEX`         | `auto`  | Regex backend: `system` (the C library's `<regex.h>`), `bundled` (musl's POSIX regex in [`third_party/musl-regex`](third_party/musl-regex)), `pcre2` (PCRE2's POSIX wrapper), or `auto`: system if there is one, else bundled |
| `FILE_BUILD_TESTS`   | `ON`    | Build the test driver and register the upstream tests |

The compression libraries are optional: when one isn't found, the build
continues without it. The configure step prints a summary line listing the
regex backend, the decompressors and the replacement functions in use.

## Building on Linux (gcc or clang)

Requirements: CMake ≥ 3.16, a C compiler, and optionally the development
packages for zlib, bzip2, xz (liblzma) and zstd.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build -j8
./build/file -m build/magic.mgc /bin/ls
```

Use clang with `-DCMAKE_C_COMPILER=clang`. To install:
`cmake --install build --prefix /usr/local` (installs `magic.mgc` to
`<prefix>/share/misc/magic.mgc`).

## Building on Windows (MSVC x64, native)

Requirements: Visual Studio 2022 or newer with the C++ workload, CMake ≥ 3.16
and [vcpkg](https://github.com/microsoft/vcpkg). The dependencies are listed
in [`vcpkg.json`](vcpkg.json) (manifest mode); all of them are optional.
MSVC has no `<regex.h>`, so the bundled POSIX regex is used.

```powershell
git clone https://github.com/microsoft/vcpkg C:\path\to\vcpkg
C:\path\to\vcpkg\bootstrap-vcpkg.bat -disableMetrics

cmake -S . -B build -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE=C:\path\to\vcpkg\scripts\buildsystems\vcpkg.cmake `
  -DVCPKG_TARGET_TRIPLET=x64-windows-static-md
cmake --build build --config Release
ctest --test-dir build -C Release -j8
.\build\Release\file.exe .\build\Release\file.exe
```

With Visual Studio 2026, use `-G "Visual Studio 18 2026"`. To use PCRE2 instead
of the bundled regex, add `-DFILE_REGEX=pcre2 -DVCPKG_MANIFEST_FEATURES=pcre2`
(not recommended: see below). The
`x64-windows-static-md` triplet links the dependencies statically, so
`file.exe` needs only the system and VC++ runtime DLLs. With `x64-windows`, the dependency DLLs
must sit next to `file.exe`.

The build copies `magic.mgc` next to `file.exe`. On Windows, libmagic looks
for the database next to the executable or DLL (or in `..\share\misc\` when
it lives in a `bin` directory). You can also set the `MAGIC` environment
variable or pass `-m`.

> Keep `magic/` and `tests/` byte-exact: `.gitattributes` disables line-ending
> conversion for them. If you cloned with `core.autocrlf=true` before this
> file existed, run `git rm -r --cached magic tests && git checkout -- magic tests`.

## Status

Upstream test suite (`tests/*.testfile` vs `*.result`, 86 tests) plus the port
tests in `tests/port/` (POSIX regex semantics, output escaping and number
formats, and external decompression when `gzip` is found), run through `ctest`:

| Toolchain                                      | libmagic | Result |
|------------------------------------------------|----------|--------|
| gcc 16.2, Linux (Arch, glibc)                  | static   | 92/92 |
| gcc 16.2, Linux (Arch), bundled regex          | static   | 92/92 |
| gcc 16.2, Linux (Arch, glibc)                  | shared   | 92/92 |
| clang 23, Linux (Arch, glibc)                  | static   | 92/92 |
| gcc 15.2, Linux (Alpine, musl)                 | static   | 92/92 |
| MSVC 19.51 x64, Windows 10, bundled regex      | static   | 92/92 |
| MSVC 19.51 x64, Windows 10, bundled regex      | DLL      | 92/92 |

What works on Windows:

* identification of files, directories and stdin (`file -`), `-i`/`--mime`, `-k`, `-e`…;
* compiling the database (`file -C`) and loading it from a file or a directory;
* `-z` with the built-in decompressors (gzip/zlib, bzip2, xz, zstd) and with
  external ones run through `CreateProcess` (`gzip -cd` for `.Z`/pack/LZH,
  `lzip`, `lz4`, `lrzip`...), looked up in `PATH` only, never in the current
  directory. As on Linux, a missing program is reported in the output, e.g.
  ``ERROR:[lz4: Cannot run `lz4', not found in PATH]``. `.Z` files are tried
  with `gzip` and then `uncompress`, like upstream: without an `uncompress`
  in `PATH` the second attempt adds such an error after the result;
* symbolic links, directory links and junctions (`mklink`, `mklink /D`,
  `mklink /J`) and the symlinks WSL creates (`ln -s` on an NTFS drive):
  `symbolic link to ...`, `broken symbolic link to ...`, `inode/symlink`, and
  `-L` follows them (WSL links included, with `/mnt/<drive>/` targets);
  AF_UNIX socket files are reported as `socket`;
* regex magic with POSIX semantics, through the bundled musl regex (see
  below).

Limitations on Windows:

* a WSL symlink whose target is an absolute Linux path outside `/mnt/<drive>/`
  (say `/etc/passwd`) can't be followed and is reported as broken;
* no **seccomp/landlock** sandboxing (`-S` does nothing);
* `magic.mgc` produced by MSVC isn't byte-identical to the glibc one. The
  sort order of DER entries with equal strength depends on `qsort`; the
  results are the same.

## Regex backend: bundled musl/TRE vs PCRE2

MSVC has no `<regex.h>`. Both candidates were measured on the 367 regexes of
the magic database, each run over 760 files (the test suite, the sources,
`Magdir`, Linux scripts and `/etc` files), against glibc as the reference:

|                                   | bundled musl/TRE | PCRE2 POSIX wrapper |
|-----------------------------------|------------------|---------------------|
| same result as glibc (278,920 cases) | all           | 25 regexes differ in 8,789 cases |
| alternation                       | leftmost-longest (POSIX) | leftmost-first |
| `[^x]` under `REG_NEWLINE`        | excludes newline (POSIX) | matches newline |
| `file` on the 760 files, Windows  | 2.6 s            | 2.45 s              |
| `file.exe` size (static)          | 474 KB           | 750 KB              |
| dependency                        | none (in tree)   | vcpkg `pcre2`       |

The difference shows in real output: a SAM file without optional fields
(`tests/port/sam-11-columns.sam`) is plain `ASCII text` to upstream, but
`Sequence Alignment/Map (SAM)` with PCRE2, because `^[!-?A-~]{1,255}(\t[^\t]+){11}`
runs across lines. The bundled regex is therefore the default; it works on
bytes with the C locale's classes, which is how libmagic uses regexes
(details in [`third_party/musl-regex/README.md`](third_party/musl-regex/README.md)).

## Differences from upstream

* Added `CMakeLists.txt`, `cmake/config.h.cmake`, `vcpkg.json`, the
  `win32/` shims and `third_party/musl-regex`. The autotools build is untouched and still works.
* `src/softmagic.c`: backport of upstream commit `fbac7e72`, which fixes a
  regression that broke relative continuations (62/86 tests failed without it).
* `src/compress.c`, `src/funcs.c`, `src/file.h`: `-z` with the built-in
  decompressors no longer requires `fork` (`FILE_ZMAGIC_NOFORK`); on Windows
  the external ones run through `win32/spawn.c` (`CreateProcess`). Unlike
  upstream, the text a failing decompressor writes to stderr is kept: upstream
  passes the stdout length to `filter_error()` and prints an empty message.
* `src/fsmagic.c`: on Windows a link is checked for being broken by `stat()`ing
  the link itself, as on Linux, since its target can be `C:\x`, `..\x` or a
  POSIX path. `lstat`, `readlink`, `stat` and `open` come from `win32/posix.c`.
* `src/file.h`: with MSVC, `SIZE_T_FORMAT`, `INT64_T_FORMAT` and
  `INTMAX_T_FORMAT` are the C99 modifiers (`z`, `ll`, `j`). Upstream used
  `PRIu64` there, a full conversion, and the code appends another letter, so
  64-bit Windows printed `with very long lines (532u)`.
* `win32/compat.h`: `isprint()` is the C locale one. After
  `setlocale(LC_CTYPE, "")` MSVC treats `\t` and bytes 0x80-0xff as
  printable, so tabs in descriptions came out raw instead of as `\011`. With
  both changes `file` and `file -k` print the same as Linux on a 760-file
  corpus.

## License

Same license as upstream (BSD-2-Clause style, see [`COPYING`](COPYING)).
