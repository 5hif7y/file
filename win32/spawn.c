/*
 * win32/spawn.c - run an external decompressor with CreateProcess.
 *
 * POSIX file(1) feeds the compressed data to e.g. `gzip -cd' through pipes
 * created with O_CLOEXEC, forks a second child to write stdin so that the
 * two pipes cannot fill up against each other, and reads stdout then stderr.
 * Here the same roles are played by:
 *   - anonymous pipes whose parent ends are not inheritable, and an explicit
 *     PROC_THREAD_ATTRIBUTE_HANDLE_LIST so that the child inherits only its
 *     three standard handles (the O_CLOEXEC concern in compress.c: a child
 *     started by another thread must not keep our pipes open);
 *   - a writer thread for stdin and a reader thread for stderr;
 *   - closing our read end and ending the child when the output buffer is
 *     full (the child would otherwise die of SIGPIPE).
 */
#include <windows.h>
#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spawn.h"

/* Wait this long for a child that has been told we stopped reading. */
#define FILTER_EXIT_WAIT_MS 5000

struct pipe_job {
	HANDLE h;
	unsigned char *buf;	/* write: data to send; read: destination */
	size_t len;		/* write: bytes to send; read: capacity */
	size_t done;
};

static DWORD WINAPI
writer_thread(LPVOID arg)
{
	struct pipe_job *j = arg;

	while (j->done < j->len) {
		DWORD chunk, w;
		size_t left = j->len - j->done;

		chunk = left > 0x10000 ? 0x10000 : (DWORD)left;
		if (!WriteFile(j->h, j->buf + j->done, chunk, &w, NULL))
			break;		/* child exited or closed stdin */
		j->done += w;
	}
	CloseHandle(j->h);	/* EOF for the child */
	j->h = NULL;
	return 0;
}

static size_t
read_all(HANDLE h, unsigned char *buf, size_t cap)
{
	size_t done = 0;

	while (done < cap) {
		DWORD chunk, r;
		size_t left = cap - done;

		chunk = left > 0x10000 ? 0x10000 : (DWORD)left;
		if (!ReadFile(h, buf + done, chunk, &r, NULL) || r == 0)
			break;		/* ERROR_BROKEN_PIPE: child is done */
		done += r;
	}
	return done;
}

static DWORD WINAPI
reader_thread(LPVOID arg)
{
	struct pipe_job *j = arg;
	unsigned char sink[4096];

	j->done = read_all(j->h, j->buf, j->len);
	/* Keep draining so that the child never blocks on a full stderr. */
	while (read_all(j->h, sink, sizeof(sink)) == sizeof(sink))
		continue;
	return 0;
}

/* Last Windows error as text, without the trailing CR/LF. */
static void
win_error(char *emsg, size_t emsgsz, const char *what, const char *name)
{
	char sys[256];
	DWORD e = GetLastError();
	size_t l;

	if (FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM |
	    FORMAT_MESSAGE_IGNORE_INSERTS, NULL, e, 0, sys, sizeof(sys),
	    NULL) == 0)
		(void)snprintf(sys, sizeof(sys), "error %lu", e);
	l = strlen(sys);
	while (l > 0 && (sys[l - 1] == '\r' || sys[l - 1] == '\n' ||
	    sys[l - 1] == '.' || sys[l - 1] == ' '))
		sys[--l] = '\0';
	(void)snprintf(emsg, emsgsz, "%s `%s', %s", what, name, sys);
}

/*
 * Look `name' up in PATH, adding ".exe" when it has no extension. The
 * current directory is deliberately not searched (CreateProcess and
 * SearchPath would try it first), so that a gzip.exe dropped next to the
 * file being examined is never run.
 */
static int
find_in_path(const char *name, char *out, size_t outsz)
{
	const char *path = getenv("PATH");
	const char *p, *dot, *slash;
	const char *ext;
	size_t nlen = strlen(name);

	dot = strrchr(name, '.');
	slash = strpbrk(name, "\\/");
	ext = (dot == NULL || (slash != NULL && dot < slash)) ? ".exe" : "";

	if (slash != NULL || (nlen > 1 && name[1] == ':')) {
		/* An explicit path: use it as is. */
		DWORD a;
		if ((size_t)snprintf(out, outsz, "%s%s", name, ext) >= outsz)
			return -1;
		a = GetFileAttributesA(out);
		return (a != INVALID_FILE_ATTRIBUTES &&
		    !(a & FILE_ATTRIBUTE_DIRECTORY)) ? 0 : -1;
	}
	if (path == NULL)
		return -1;

	for (p = path; *p; ) {
		const char *end = strchr(p, ';');
		size_t dlen = end ? (size_t)(end - p) : strlen(p);
		const char *dir = p;
		DWORD a;

		p += dlen + (end != NULL);
		/* Entries may be quoted: "C:\Program Files\x" */
		if (dlen >= 2 && dir[0] == '"' && dir[dlen - 1] == '"') {
			dir++;
			dlen -= 2;
		}
		if (dlen == 0)
			continue;
		if ((size_t)snprintf(out, outsz, "%.*s%s%s%s", (int)dlen, dir,
		    (dir[dlen - 1] == '\\' || dir[dlen - 1] == '/') ? "" : "\\",
		    name, ext) >= outsz)
			continue;
		a = GetFileAttributesA(out);
		if (a != INVALID_FILE_ATTRIBUTES &&
		    !(a & FILE_ATTRIBUTE_DIRECTORY))
			return 0;
	}
	return -1;
}

/*
 * Append one argument to a command line, quoted the way the Microsoft C
 * runtime (and so almost every Windows program) splits it back into argv.
 */
static int
append_arg(char **cmd, size_t *len, size_t *cap, const char *arg)
{
	size_t need = strlen(arg) * 2 + 4;	/* worst case, plus "", space */
	int quote = *arg == '\0' || strpbrk(arg, " \t\n\v\"") != NULL;
	const char *s;
	char *d;

	if (*len + need + 1 > *cap) {
		size_t ncap = (*len + need + 1) * 2;
		char *n = realloc(*cmd, ncap);
		if (n == NULL)
			return -1;
		*cmd = n;
		*cap = ncap;
	}
	d = *cmd + *len;
	if (*len > 0)
		*d++ = ' ';
	if (!quote) {
		size_t l = strlen(arg);
		memcpy(d, arg, l);
		d += l;
	} else {
		*d++ = '"';
		for (s = arg; ; s++) {
			size_t bs = 0;
			while (*s == '\\') {
				bs++;
				s++;
			}
			if (*s == '\0') {
				/* Double the backslashes before the quote. */
				memset(d, '\\', bs * 2);
				d += bs * 2;
				break;
			}
			if (*s == '"') {
				memset(d, '\\', bs * 2 + 1);
				d += bs * 2 + 1;
			} else {
				memset(d, '\\', bs);
				d += bs;
			}
			*d++ = *s;
		}
		*d++ = '"';
	}
	*d = '\0';
	*len = (size_t)(d - *cmd);
	return 0;
}

static int
make_pipe(HANDLE *parent, HANDLE *child, int child_reads)
{
	SECURITY_ATTRIBUTES sa;
	HANDLE r, w;

	sa.nLength = sizeof(sa);
	sa.lpSecurityDescriptor = NULL;
	sa.bInheritHandle = TRUE;
	if (!CreatePipe(&r, &w, &sa, 0))
		return -1;
	*parent = child_reads ? w : r;
	*child = child_reads ? r : w;
	/* Only the child's end may be inherited. */
	(void)SetHandleInformation(*parent, HANDLE_FLAG_INHERIT, 0);
	return 0;
}

static void
close_h(HANDLE *h)
{
	if (*h != NULL && *h != INVALID_HANDLE_VALUE)
		CloseHandle(*h);
	*h = NULL;
}

int
file_win32_filter(const char *const *argv, int fd,
    const void *in, size_t inlen,
    unsigned char *out, size_t outmax, size_t *outlen,
    unsigned char *err, size_t errmax, size_t *errlen,
    char *emsg, size_t emsgsz)
{
	char exe[MAX_PATH * 2];
	char *cmd = NULL;
	size_t clen = 0, ccap = 0;
	size_t i;
	HANDLE c_in = NULL, c_out = NULL, c_err = NULL;
	HANDLE p_in = NULL, p_out = NULL, p_err = NULL;
	HANDLE t_write = NULL, t_err = NULL;
	HANDLE inherit[3];
	struct pipe_job wjob, ejob;
	STARTUPINFOEXA si;
	PROCESS_INFORMATION pi;
	LPPROC_THREAD_ATTRIBUTE_LIST attrs = NULL;
	SIZE_T asz = 0;
	int rv = -1;

	*outlen = *errlen = 0;
	memset(&pi, 0, sizeof(pi));
	memset(&wjob, 0, sizeof(wjob));
	memset(&ejob, 0, sizeof(ejob));

	if (find_in_path(argv[0], exe, sizeof(exe)) == -1) {
		(void)snprintf(emsg, emsgsz,
		    "Cannot run `%s', not found in PATH", argv[0]);
		return -1;
	}
	for (i = 0; argv[i] != NULL; i++)
		if (append_arg(&cmd, &clen, &ccap, argv[i]) == -1) {
			(void)snprintf(emsg, emsgsz, "Out of memory");
			goto out;
		}

	/* stdin: the file itself, or a pipe we write the buffer into. */
	if (fd != -1) {
		HANDLE h = (HANDLE)_get_osfhandle(fd);
		(void)_lseek(fd, 0, SEEK_SET);
		if (h == INVALID_HANDLE_VALUE ||
		    !DuplicateHandle(GetCurrentProcess(), h,
		    GetCurrentProcess(), &c_in, 0, TRUE,
		    DUPLICATE_SAME_ACCESS)) {
			win_error(emsg, emsgsz, "Cannot pass input to", argv[0]);
			goto out;
		}
	} else if (make_pipe(&p_in, &c_in, 1) == -1) {
		win_error(emsg, emsgsz, "Cannot create pipe for", argv[0]);
		goto out;
	}
	if (make_pipe(&p_out, &c_out, 0) == -1 ||
	    make_pipe(&p_err, &c_err, 0) == -1) {
		win_error(emsg, emsgsz, "Cannot create pipe for", argv[0]);
		goto out;
	}

	/* Let the child inherit these three handles and nothing else. */
	inherit[0] = c_in;
	inherit[1] = c_out;
	inherit[2] = c_err;
	(void)InitializeProcThreadAttributeList(NULL, 1, 0, &asz);
	attrs = malloc(asz);
	if (attrs == NULL ||
	    !InitializeProcThreadAttributeList(attrs, 1, 0, &asz) ||
	    !UpdateProcThreadAttribute(attrs, 0,
	    PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof(inherit),
	    NULL, NULL)) {
		free(attrs);
		attrs = NULL;
		win_error(emsg, emsgsz, "Cannot set up handles for", argv[0]);
		goto out;
	}

	memset(&si, 0, sizeof(si));
	si.StartupInfo.cb = sizeof(si);
	si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
	si.StartupInfo.hStdInput = c_in;
	si.StartupInfo.hStdOutput = c_out;
	si.StartupInfo.hStdError = c_err;
	si.lpAttributeList = attrs;

	(void)fflush(stdout);
	(void)fflush(stderr);
	if (!CreateProcessA(exe, cmd, NULL, NULL, TRUE,
	    CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
	    &si.StartupInfo, &pi)) {
		win_error(emsg, emsgsz, "Cannot run", argv[0]);
		goto out;
	}
	/* The child has its copies now; ours would keep the pipes open. */
	close_h(&c_in);
	close_h(&c_out);
	close_h(&c_err);

	if (p_in != NULL) {
		wjob.h = p_in;
		wjob.buf = (unsigned char *)(uintptr_t)in;
		wjob.len = inlen;
		p_in = NULL;	/* the writer thread closes it */
		t_write = CreateThread(NULL, 0, writer_thread, &wjob, 0, NULL);
		if (t_write == NULL) {
			p_in = wjob.h;
			win_error(emsg, emsgsz, "Cannot feed", argv[0]);
			TerminateProcess(pi.hProcess, 1);
			goto out;
		}
	}
	ejob.h = p_err;
	ejob.buf = err;
	ejob.len = errmax;
	t_err = CreateThread(NULL, 0, reader_thread, &ejob, 0, NULL);
	if (t_err == NULL) {
		win_error(emsg, emsgsz, "Cannot read from", argv[0]);
		TerminateProcess(pi.hProcess, 1);
		goto out;
	}

	*outlen = read_all(p_out, out, outmax);
	/* Stop reading; a child still writing then fails, as with SIGPIPE. */
	close_h(&p_out);
	if (WaitForSingleObject(pi.hProcess, FILTER_EXIT_WAIT_MS)
	    != WAIT_OBJECT_0) {
		TerminateProcess(pi.hProcess, 1);
		(void)WaitForSingleObject(pi.hProcess, INFINITE);
	}
	rv = 0;

out:
	/* With the child gone, both threads run into broken pipes and end. */
	if (t_write != NULL) {
		(void)WaitForSingleObject(t_write, INFINITE);
		CloseHandle(t_write);
	}
	if (t_err != NULL) {
		(void)WaitForSingleObject(t_err, INFINITE);
		CloseHandle(t_err);
		*errlen = ejob.done;
	}
	close_h(&c_in);
	close_h(&c_out);
	close_h(&c_err);
	close_h(&p_in);
	close_h(&p_out);
	close_h(&p_err);
	close_h(&pi.hThread);
	close_h(&pi.hProcess);
	if (attrs != NULL) {
		DeleteProcThreadAttributeList(attrs);
		free(attrs);
	}
	free(cmd);
	return rv;
}
