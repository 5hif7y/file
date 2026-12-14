# Bundled POSIX regex (musl / TRE)

POSIX `regcomp`/`regexec`/`regerror`/`regfree` for platforms without a
`<regex.h>` (native MSVC), used by default there (`FILE_REGEX=auto`), or
anywhere with `-DFILE_REGEX=bundled`.

* Source: musl 1.2.5, `src/regex/{regcomp,regexec,regerror,tre-mem}.c` and
  `tre.h`, tag `v1.2.5`, commit `0784374d561435f7c787a555aeab8ede699ed298`
  (the official release; fetched from a GitHub mirror of
  `git.musl-libc.org`).
* License: TRE is Copyright (c) 2001-2009 Ville Laurikari, 2-clause BSD (text
  in each source file); musl's changes are MIT. See [`COPYRIGHT`](COPYRIGHT).

## Changes from musl

All marked `file:` in the sources.

* `include/regex.h` is new: musl's layout and constants, with the functions
  renamed `file_tre_*` so that a static libmagic never clashes with the host
  program's regex.
* `tre.h`:
  * **C-locale byte semantics.** libmagic always runs its regexes in the C
    locale. musl's code goes through `mbtowc()` and `iswalpha()` & co., whose
    C locale differs between C libraries: glibc's `mbtowc()` rejects bytes
    >= 0x80 (no match at all on binary data), MSVC's `iswalpha()` accepts
    Latin-1 letters. Here a byte is a character 0..255 and the classes are
    the ASCII ones, which is what glibc's own regex does in the C locale.
  * `ALIGN()` and the scratch-buffer padding in `regexec.c` used `long`,
    which is pointer-sized only on LP64. On Win64 (LLP64) they use a pointer
    instead; LP64 results are unchanged.
  * `CHARCLASS_NAME_MAX` and `RE_DUP_MAX` (from musl's `<limits.h>`), an empty
    `hidden`, `NDEBUG` only if not already defined.
* `regexec.c`: `regmatch_t pmatch[restrict]` → `regmatch_t *restrict pmatch`
  (MSVC has no array parameter qualifiers).
* `regerror.c`: no message translation (`LCTRANS_CUR`).

## Behaviour

On the 367 regexes of the magic database, run over 760 files (the test
suite, the sources, `Magdir`, Linux scripts and `/etc` files), this copy
gives the same match and the same offsets as glibc in every one of the
278,920 cases, both on Linux and on Windows. It differs from glibc only on
GNU extensions that POSIX leaves undefined and that no magic file uses:
`x{,3}` is rejected, `\d` is a digit (glibc: a literal `d`) and there are no
back-references in EREs.
