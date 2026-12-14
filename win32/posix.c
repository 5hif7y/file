/*
 * win32/posix.c - lstat(2) and readlink(2) for native MSVC builds.
 *
 * Windows has no S_IFLNK: links are reparse points. fsmagic.c needs lstat()
 * to tell a link from its target and readlink() to print where it points.
 * These report as symbolic links
 *   - symbolic links (mklink, mklink /D)     IO_REPARSE_TAG_SYMLINK
 *   - junctions (mklink /J), mount points    IO_REPARSE_TAG_MOUNT_POINT
 *   - symlinks made by WSL (ln -s)           IO_REPARSE_TAG_LX_SYMLINK
 * and as sockets the AF_UNIX socket files of Windows 10 1803+
 * (IO_REPARSE_TAG_AF_UNIX). Other reparse points (OneDrive placeholders,
 * deduplicated files, app execution aliases...) are files to the user and
 * are left to stat().
 */
#include <windows.h>
#include <winioctl.h>
#include <errno.h>
#include <limits.h>
#include <ctype.h>
#include <stdio.h>
#include <stdarg.h>
#include <io.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>

/* compat.h maps these names to the functions below. */
#undef stat
#undef lstat
#undef readlink
#undef open

ssize_t file_win32_readlink(const char *, char *, size_t);

#ifndef IO_REPARSE_TAG_AF_UNIX
#define IO_REPARSE_TAG_AF_UNIX 0x80000023L
#endif
#ifndef IO_REPARSE_TAG_LX_SYMLINK
#define IO_REPARSE_TAG_LX_SYMLINK 0xA000001DL
#endif
#ifndef SYMLINK_FLAG_RELATIVE
#define SYMLINK_FLAG_RELATIVE 1
#endif

/* REPARSE_DATA_BUFFER lives in the DDK's ntifs.h; this is its layout. */
typedef struct {
	ULONG ReparseTag;
	USHORT ReparseDataLength;
	USHORT Reserved;
	union {
		struct {
			USHORT SubstituteNameOffset;
			USHORT SubstituteNameLength;
			USHORT PrintNameOffset;
			USHORT PrintNameLength;
			ULONG Flags;
			WCHAR PathBuffer[1];
		} SymbolicLink;
		struct {
			USHORT SubstituteNameOffset;
			USHORT SubstituteNameLength;
			USHORT PrintNameOffset;
			USHORT PrintNameLength;
			WCHAR PathBuffer[1];
		} MountPoint;
		struct {
			ULONG Version;		/* 2 */
			CHAR Target[1];		/* UTF-8, not terminated */
		} LxSymlink;
	} u;
} file_reparse_buffer;

static void
set_errno_from_win(void)
{
	switch (GetLastError()) {
	case ERROR_FILE_NOT_FOUND:
	case ERROR_PATH_NOT_FOUND:
	case ERROR_INVALID_NAME:
	case ERROR_BAD_NETPATH:
		errno = ENOENT;
		break;
	case ERROR_ACCESS_DENIED:
	case ERROR_SHARING_VIOLATION:
		errno = EACCES;
		break;
	case ERROR_NOT_A_REPARSE_POINT:
		errno = EINVAL;
		break;
	case ERROR_NOT_ENOUGH_MEMORY:
	case ERROR_OUTOFMEMORY:
		errno = ENOMEM;
		break;
	default:
		errno = EIO;
		break;
	}
}

/* The reparse tag of `path', or 0 if it is not a reparse point. */
static DWORD
reparse_tag(const char *path, WIN32_FIND_DATAA *fd)
{
	HANDLE h;
	DWORD a = GetFileAttributesA(path);

	if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_REPARSE_POINT))
		return 0;
	/* FindFirstFile reports the tag of the entry itself, unfollowed. */
	if (strpbrk(path, "*?") != NULL)
		return 0;
	h = FindFirstFileA(path, fd);
	if (h == INVALID_HANDLE_VALUE)
		return 0;
	FindClose(h);
	return (fd->dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ?
	    fd->dwReserved0 : 0;
}

static __time64_t
filetime_to_time(const FILETIME *ft)
{
	ULARGE_INTEGER u;

	u.LowPart = ft->dwLowDateTime;
	u.HighPart = ft->dwHighDateTime;
	/* 100ns ticks since 1601 -> seconds since 1970 */
	return (__time64_t)(u.QuadPart / 10000000ULL - 11644473600ULL);
}

int
file_win32_lstat(const char *path, struct stat *sb)
{
	WIN32_FIND_DATAA fd;
	DWORD tag = reparse_tag(path, &fd);
	unsigned short type;

	switch (tag) {
	case IO_REPARSE_TAG_SYMLINK:
	case IO_REPARSE_TAG_MOUNT_POINT:
	case IO_REPARSE_TAG_LX_SYMLINK:
		type = 0xA000;	/* S_IFLNK */
		break;
	case IO_REPARSE_TAG_AF_UNIX:
		type = 0xC000;	/* S_IFSOCK */
		break;
	default:
		return stat(path, sb);
	}
	memset(sb, 0, sizeof(*sb));
	sb->st_mode = type | _S_IREAD | _S_IWRITE | _S_IEXEC;
	sb->st_nlink = 1;
	sb->st_size = (_off_t)(((unsigned __int64)fd.nFileSizeHigh << 32) |
	    fd.nFileSizeLow);
	sb->st_atime = (time_t)filetime_to_time(&fd.ftLastAccessTime);
	sb->st_mtime = (time_t)filetime_to_time(&fd.ftLastWriteTime);
	sb->st_ctime = (time_t)filetime_to_time(&fd.ftCreationTime);
	return 0;
}

ssize_t
file_win32_readlink(const char *path, char *buf, size_t bufsiz)
{
	union {
		file_reparse_buffer rb;
		char raw[MAXIMUM_REPARSE_DATA_BUFFER_SIZE];
	} u;
	const WCHAR *name;
	WCHAR lxname[MAXIMUM_REPARSE_DATA_BUFFER_SIZE / 2];
	size_t nlen;	/* in WCHARs */
	DWORD got;
	HANDLE h;
	int len;

	h = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE |
	    FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
	    FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
	if (h == INVALID_HANDLE_VALUE) {
		set_errno_from_win();
		return -1;
	}
	if (!DeviceIoControl(h, FSCTL_GET_REPARSE_POINT, NULL, 0, &u,
	    sizeof(u), &got, NULL)) {
		set_errno_from_win();
		CloseHandle(h);
		return -1;
	}
	CloseHandle(h);

	switch (u.rb.ReparseTag) {
	case IO_REPARSE_TAG_SYMLINK:
		/* The print name is what mklink was given ("..\x", "C:\y"). */
		if (u.rb.u.SymbolicLink.PrintNameLength != 0) {
			name = u.rb.u.SymbolicLink.PathBuffer +
			    u.rb.u.SymbolicLink.PrintNameOffset / 2;
			nlen = u.rb.u.SymbolicLink.PrintNameLength / 2;
		} else {
			name = u.rb.u.SymbolicLink.PathBuffer +
			    u.rb.u.SymbolicLink.SubstituteNameOffset / 2;
			nlen = u.rb.u.SymbolicLink.SubstituteNameLength / 2;
		}
		break;
	case IO_REPARSE_TAG_MOUNT_POINT:
		if (u.rb.u.MountPoint.PrintNameLength != 0) {
			name = u.rb.u.MountPoint.PathBuffer +
			    u.rb.u.MountPoint.PrintNameOffset / 2;
			nlen = u.rb.u.MountPoint.PrintNameLength / 2;
		} else {
			name = u.rb.u.MountPoint.PathBuffer +
			    u.rb.u.MountPoint.SubstituteNameOffset / 2;
			nlen = u.rb.u.MountPoint.SubstituteNameLength / 2;
		}
		break;
	case IO_REPARSE_TAG_LX_SYMLINK:
		/* A POSIX target ("sub/x", "/mnt/c/x"), kept as it is. */
		if (u.rb.ReparseDataLength <= sizeof(ULONG)) {
			errno = EINVAL;
			return -1;
		}
		nlen = (size_t)MultiByteToWideChar(CP_UTF8, 0,
		    u.rb.u.LxSymlink.Target,
		    (int)(u.rb.ReparseDataLength - sizeof(ULONG)), lxname,
		    (int)(sizeof(lxname) / sizeof(lxname[0])));
		name = lxname;
		break;
	default:
		errno = EINVAL;		/* not a link */
		return -1;
	}
	/* Drop the NT namespace prefix of substitute names: \??\C:\x */
	if (nlen >= 4 && name[0] == L'\\' && name[1] == L'?' &&
	    name[2] == L'?' && name[3] == L'\\') {
		name += 4;
		nlen -= 4;
	}
	if (nlen == 0) {
		errno = EINVAL;
		return -1;
	}
	/* Same code page as the narrow file APIs the rest of file(1) uses. */
	len = WideCharToMultiByte(AreFileApisANSI() ? CP_ACP : CP_OEMCP, 0,
	    name, (int)nlen, buf, (int)(bufsiz > INT_MAX ? INT_MAX : bufsiz),
	    NULL, NULL);
	if (len <= 0) {
		errno = GetLastError() == ERROR_INSUFFICIENT_BUFFER ?
		    ENAMETOOLONG : EINVAL;
		return -1;
	}
	return len;	/* like readlink(2): not NUL terminated */
}

/*
 * Follow WSL symlinks in `path', which Windows itself cannot open, into
 * `out'. NT symlinks and junctions are left to the system. A WSL target is
 * relative to the link's directory, or absolute; of the absolute ones only
 * the default drive mounts (/mnt/c/...) mean something on Windows.
 */
static int
resolve_lx(const char *path, char *out, size_t outsz)
{
	char target[MAX_PATH * 2], next[MAX_PATH * 4];
	WIN32_FIND_DATAA fd;
	int depth;

	if (strlen(path) >= outsz) {
		errno = ENAMETOOLONG;
		return -1;
	}
	strcpy(out, path);
	for (depth = 0; depth < 40; depth++) {
		ssize_t n;
		char *sep, *s1, *s2;

		if (reparse_tag(out, &fd) != IO_REPARSE_TAG_LX_SYMLINK)
			return 0;
		n = file_win32_readlink(out, target, sizeof(target) - 1);
		if (n < 0)
			return -1;
		target[n] = '\0';
		if (target[0] == '/') {
			/* /mnt/c/x -> c:/x */
			if (strncmp(target, "/mnt/", 5) != 0 ||
			    !isalpha((unsigned char)target[5]) ||
			    (target[6] != '/' && target[6] != '\0')) {
				errno = ENOENT;
				return -1;
			}
			(void)snprintf(next, sizeof(next), "%c:/%s",
			    target[5], target[6] ? target + 7 : "");
		} else {
			s1 = strrchr(out, '/');
			s2 = strrchr(out, '\\');
			sep = s1 > s2 ? s1 : s2;
			if (sep == NULL && out[0] != '\0' && out[1] == ':')
				sep = out + 1;
			if (sep == NULL)
				(void)snprintf(next, sizeof(next), "%s", target);
			else
				(void)snprintf(next, sizeof(next), "%.*s%s",
				    (int)(sep - out + 1), out, target);
		}
		if (strlen(next) >= outsz) {
			errno = ENAMETOOLONG;
			return -1;
		}
		strcpy(out, next);
	}
	errno = ELOOP;
	return -1;
}

/* stat(2) and open(2) that follow WSL symlinks too. */
int
file_win32_stat(const char *path, struct stat *sb)
{
	char real[MAX_PATH * 2];

	if (resolve_lx(path, real, sizeof(real)) == -1)
		return -1;
	return stat(real, sb);
}

int
file_win32_open(const char *path, int flags, ...)
{
	char real[MAX_PATH * 2];
	int mode = 0;

	if (flags & _O_CREAT) {
		va_list ap;
		va_start(ap, flags);
		mode = va_arg(ap, int);
		va_end(ap);
	}
	if (resolve_lx(path, real, sizeof(real)) == -1)
		return -1;
	return _open(real, flags, mode);
}
