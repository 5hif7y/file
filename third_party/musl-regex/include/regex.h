/*
 * regex.h for the bundled musl/TRE POSIX regex (third_party/musl-regex).
 *
 * Same layout and constants as musl's include/regex.h. The functions are
 * renamed with a file_tre_ prefix so that a static libmagic never clashes
 * with a regcomp/regexec the host program or its C library provides.
 */
#ifndef FILE_MUSL_REGEX_H
#define FILE_MUSL_REGEX_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef ptrdiff_t regoff_t;

typedef struct re_pattern_buffer {
	size_t re_nsub;
	void *__opaque, *__padding[4];
	size_t __nsub2;
	char __padding2;
} regex_t;

typedef struct {
	regoff_t rm_so;
	regoff_t rm_eo;
} regmatch_t;

#define REG_EXTENDED    1
#define REG_ICASE       2
#define REG_NEWLINE     4
#define REG_NOSUB       8

#define REG_NOTBOL      1
#define REG_NOTEOL      2

#define REG_OK          0
#define REG_NOMATCH     1
#define REG_BADPAT      2
#define REG_ECOLLATE    3
#define REG_ECTYPE      4
#define REG_EESCAPE     5
#define REG_ESUBREG     6
#define REG_EBRACK      7
#define REG_EPAREN      8
#define REG_EBRACE      9
#define REG_BADBR       10
#define REG_ERANGE      11
#define REG_ESPACE      12
#define REG_BADRPT      13

#define REG_ENOSYS      -1

#define regcomp  file_tre_regcomp
#define regexec  file_tre_regexec
#define regfree  file_tre_regfree
#define regerror file_tre_regerror

int regcomp(regex_t *, const char *, int);
int regexec(const regex_t *, const char *, size_t, regmatch_t *, int);
void regfree(regex_t *);
size_t regerror(int, const regex_t *, char *, size_t);

#ifdef __cplusplus
}
#endif

#endif /* FILE_MUSL_REGEX_H */
