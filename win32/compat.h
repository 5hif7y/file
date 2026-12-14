/*
 * win32/compat.h - minimal POSIX layer for building file/libmagic with
 * native MSVC (no Cygwin/MSYS). Force-included with /FI by CMakeLists.txt,
 * so it is seen before every translation unit, including config.h.
 *
 * Only what libmagic and file(1) actually use is provided here; the rest
 * (getopt_long, strlcpy, asprintf, getline, pread, *_r time functions...)
 * comes from upstream's own replacement sources in src/.
 */
#ifndef FILE_WIN32_COMPAT_H
#define FILE_WIN32_COMPAT_H

#ifdef _MSC_VER

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <direct.h>
#include <process.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <ctype.h>

/*
 * isprint() as in the C locale. file(1) calls setlocale(LC_CTYPE, ""), and
 * under a Windows code page MSVC's isprint() is true for '\t' and for
 * 0x80-0xff, so tabs and high bytes were printed raw instead of as \011.
 * glibc answers false for those in every locale, which is what upstream's
 * output assumes. Only isprint is replaced; the other classes are not used
 * to decide what gets escaped.
 */
static __inline int
file_win32_isprint(int c)
{
	return c >= 0x20 && c <= 0x7e;
}
#undef isprint
#define isprint(c) file_win32_isprint(c)

/* ssize_t / mode_t / pid_t */
#ifndef _SSIZE_T_DEFINED
#define _SSIZE_T_DEFINED
typedef intptr_t ssize_t;
#endif
#ifndef SSIZE_MAX
# ifdef _WIN64
#  define SSIZE_MAX INT64_MAX
# else
#  define SSIZE_MAX INT32_MAX
# endif
#endif
typedef unsigned short mode_t;
typedef int pid_t;
typedef unsigned int uid_t;
typedef unsigned int gid_t;

/* stat(2) mode bits */
#ifndef S_IFIFO
# define S_IFIFO _S_IFIFO
#endif
/* Links, junctions and AF_UNIX sockets are reparse points; see posix.c. */
#ifndef S_IFLNK
# define S_IFLNK 0xA000
#endif
#ifndef S_IFSOCK
# define S_IFSOCK 0xC000
#endif
#ifndef S_IFBLK
# define S_IFBLK 0x3000
#endif
#define S_ISREG(m)  (((m) & S_IFMT) == S_IFREG)
#define S_ISDIR(m)  (((m) & S_IFMT) == S_IFDIR)
#define S_ISCHR(m)  (((m) & S_IFMT) == S_IFCHR)
#define S_ISFIFO(m) (((m) & S_IFMT) == S_IFIFO)
#define S_ISBLK(m)  0
#define S_ISLNK(m)  (((m) & S_IFMT) == S_IFLNK)
#define S_ISSOCK(m) (((m) & S_IFMT) == S_IFSOCK)
#ifndef S_IRUSR
# define S_IRUSR _S_IREAD
# define S_IWUSR _S_IWRITE
# define S_IXUSR _S_IEXEC
#endif
#ifndef S_IRGRP
# define S_IRGRP 0
# define S_IWGRP 0
# define S_IXGRP 0
# define S_IROTH 0
# define S_IWOTH 0
# define S_IXOTH 0
#endif
#ifndef S_ISUID
# define S_ISUID 0
# define S_ISGID 0
# define S_ISVTX 0
#endif

/* libmagic opens and reads everything as bytes. */
#ifndef O_BINARY
# define O_BINARY _O_BINARY
#endif
#ifndef O_NONBLOCK
# define O_NONBLOCK 0
#endif
#ifndef O_NOCTTY
# define O_NOCTTY 0
#endif

/*
 * lstat(2) / readlink(2), and stat(2) / open(2) that follow WSL symlinks
 * too: win32/posix.c. Function-like, so `struct stat' is left alone.
 */
struct stat;
int file_win32_stat(const char *, struct stat *);
int file_win32_open(const char *, int, ...);
#define open(...) file_win32_open(__VA_ARGS__)
int file_win32_lstat(const char *, struct stat *);
ssize_t file_win32_readlink(const char *, char *, size_t);
#define stat(p, s) file_win32_stat((p), (s))
#define lstat(p, s) file_win32_lstat((p), (s))
#define readlink(p, b, n) file_win32_readlink((p), (b), (n))

/* strings.h */
#define strcasecmp  _stricmp
#define strncasecmp _strnicmp

/* setenv(3) for tests/test.c */
static __inline int
file_win32_setenv(const char *n, const char *v, int overwrite)
{
	if (!overwrite && getenv(n) != NULL)
		return 0;
	return _putenv_s(n, v) == 0 ? 0 : -1;
}
#define setenv(n, v, o) file_win32_setenv((n), (v), (o))
#define tzset _tzset

/* GCC attributes are not understood by MSVC. */
#ifndef __attribute__
# define __attribute__(x)
#endif

/* C99 restrict spelling used by some replacement sources. */
#ifndef __restrict
# define __restrict __restrict
#endif

#endif /* _MSC_VER */
#endif /* FILE_WIN32_COMPAT_H */
