/*
 * win32/regex.h - <regex.h> for MSVC with FILE_REGEX=pcre2: PCRE2's POSIX
 * wrapper (vcpkg feature "pcre2"). pcre2posix.h maps regcomp/regexec/
 * regerror/regfree to pcre2_regcomp & co.
 *
 * The default on MSVC is the bundled musl/TRE regex
 * (third_party/musl-regex), whose include directory comes first, so this
 * file is not seen then.
 *
 * Caveat: PCRE is Perl-compatible, not POSIX ERE: it takes the leftmost
 * alternative instead of the longest match, and under REG_NEWLINE its
 * [^x] still matches a newline. Some magic regexes then match across
 * lines (tests/port/regex_posix.c and sam-11-columns.sam show both).
 */
#ifndef FILE_WIN32_REGEX_H
#define FILE_WIN32_REGEX_H
#include <pcre2posix.h>
#endif
