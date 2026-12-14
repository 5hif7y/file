/*
 * win32/spawn.h - run an external decompressor with CreateProcess.
 *
 * This replaces the fork()/posix_spawnp() + pipe() + waitpid() sequence of
 * uncompressbuf() in src/compress.c on Windows.
 */
#ifndef FILE_WIN32_SPAWN_H
#define FILE_WIN32_SPAWN_H

#include <stddef.h>

/*
 * Runs argv[0], looked up in the directories of PATH only (never in the
 * current directory), with argv[1..] as its arguments.
 *
 * The child's standard input is the file behind `fd' (rewound to the start)
 * when fd != -1, or else the `inlen' bytes at `in', fed through a pipe.
 * Up to `outmax' bytes of its standard output go to `out', and up to `errmax'
 * bytes of its standard error to `err'. If the output reaches `outmax', the
 * pipe is closed and the child is ended, like the SIGPIPE path on POSIX.
 *
 * Returns 0 when the child ran (whatever its exit status), with *outlen and
 * *errlen set. Returns -1 when it could not be started, with a message in
 * `emsg'.
 */
int file_win32_filter(const char *const *argv, int fd,
    const void *in, size_t inlen,
    unsigned char *out, size_t outmax, size_t *outlen,
    unsigned char *err, size_t errmax, size_t *errlen,
    char *emsg, size_t emsgsz);

#endif /* FILE_WIN32_SPAWN_H */
