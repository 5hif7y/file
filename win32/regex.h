/*
 * win32/regex.h - POSIX <regex.h> for MSVC, backed by PCRE2's POSIX
 * wrapper (vcpkg port "pcre2"). pcre2posix.h maps regcomp/regexec/
 * regerror/regfree to pcre2_regcomp & co. and provides regex_t,
 * regmatch_t, REG_EXTENDED, REG_ICASE, REG_NEWLINE, REG_NOSUB,
 * REG_STARTEND and REG_NOMATCH.
 *
 * Caveat: PCRE is Perl-compatible, not strictly POSIX ERE (leftmost-
 * longest vs. leftmost-first alternation, a few escape differences).
 * The upstream test suite does not hit those differences.
 */
#ifndef FILE_WIN32_REGEX_H
#define FILE_WIN32_REGEX_H
#include <pcre2posix.h>
#endif
