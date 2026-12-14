/*
 * win32/dirent.h - opendir/readdir/closedir over FindFirstFileA, enough
 * for apprentice.c (loading or compiling a directory of magic files).
 */
#ifndef FILE_WIN32_DIRENT_H
#define FILE_WIN32_DIRENT_H

#ifndef WIN32_LEAN_AND_MEAN
# define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

struct dirent {
	char d_name[MAX_PATH];
};

typedef struct {
	HANDLE h;
	WIN32_FIND_DATAA fd;
	int first;
	struct dirent ent;
} DIR;

static __inline DIR *
opendir(const char *name)
{
	size_t len = strlen(name);
	char *pat = malloc(len + 3);
	DIR *d;

	if (pat == NULL)
		return NULL;
	memcpy(pat, name, len);
	if (len && name[len - 1] != '/' && name[len - 1] != '\\')
		pat[len++] = '\\';
	pat[len++] = '*';
	pat[len] = '\0';
	if ((d = calloc(1, sizeof(*d))) == NULL) {
		free(pat);
		return NULL;
	}
	d->h = FindFirstFileA(pat, &d->fd);
	free(pat);
	if (d->h == INVALID_HANDLE_VALUE) {
		free(d);
		errno = ENOENT;
		return NULL;
	}
	d->first = 1;
	return d;
}

static __inline struct dirent *
readdir(DIR *d)
{
	if (!d->first && !FindNextFileA(d->h, &d->fd))
		return NULL;
	d->first = 0;
	strncpy(d->ent.d_name, d->fd.cFileName, sizeof(d->ent.d_name) - 1);
	d->ent.d_name[sizeof(d->ent.d_name) - 1] = '\0';
	return &d->ent;
}

static __inline int
closedir(DIR *d)
{
	FindClose(d->h);
	free(d);
	return 0;
}

#endif /* FILE_WIN32_DIRENT_H */
