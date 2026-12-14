/* win32/unistd.h - the subset of <unistd.h> libmagic/file use, for MSVC. */
#ifndef FILE_WIN32_UNISTD_H
#define FILE_WIN32_UNISTD_H

#include <io.h>
#include <process.h>
#include <direct.h>
#include <stdio.h>
#include <fcntl.h>

#ifndef STDIN_FILENO
# define STDIN_FILENO  0
# define STDOUT_FILENO 1
# define STDERR_FILENO 2
#endif

#ifndef R_OK
# define F_OK 0
# define W_OK 2
# define R_OK 4
# define X_OK 0   /* _access() rejects X_OK (1) on MSVC */
#endif

/* getopt(3): implemented by upstream's src/getopt_long.c (REPLACE_GETOPT). */
extern char *optarg;
extern int optind, opterr, optopt, optreset;
int getopt(int, char * const *, const char *);

/* Only reached by file_pipe_closexec(); external decompressors are off. */
#define pipe(fds) _pipe((fds), 4096, _O_BINARY)

#define isatty _isatty
#define getpid _getpid
#define unlink _unlink

#endif /* FILE_WIN32_UNISTD_H */
