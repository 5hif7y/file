/*
 * zbuffer - port test: run magic_buffer() with MAGIC_COMPRESS on a file
 * read into memory and print the result.
 *
 * magic_file() hands the external decompressor the open file; with
 * magic_buffer() there is no descriptor, so the data must be written to
 * the child's stdin through a pipe while its stdout is read (a second
 * forked writer on POSIX, a writer thread on Windows). The fixture is
 * larger than a pipe buffer so that both sides have to run at once.
 */
#include <stdio.h>
#include <stdlib.h>

#include "magic.h"

int
main(int argc, char **argv)
{
	struct magic_set *ms;
	const char *r;
	unsigned char *buf;
	long len;
	FILE *fp;

	if (argc != 2) {
		(void)fprintf(stderr, "Usage: %s FILE\n", argv[0]);
		return 2;
	}
	if ((fp = fopen(argv[1], "rb")) == NULL ||
	    fseek(fp, 0, SEEK_END) != 0 || (len = ftell(fp)) < 0 ||
	    fseek(fp, 0, SEEK_SET) != 0 ||
	    (buf = malloc((size_t)len + 1)) == NULL ||
	    fread(buf, 1, (size_t)len, fp) != (size_t)len) {
		perror(argv[1]);
		return 1;
	}
	(void)fclose(fp);

	if ((ms = magic_open(MAGIC_COMPRESS)) == NULL ||
	    magic_load(ms, NULL) == -1) {
		(void)fprintf(stderr, "magic: %s\n", ms ? magic_error(ms) :
		    "magic_open failed");
		return 1;
	}
	if ((r = magic_buffer(ms, buf, (size_t)len)) == NULL) {
		(void)fprintf(stderr, "magic_buffer: %s\n", magic_error(ms));
		return 1;
	}
	(void)printf("%s\n", r);
	magic_close(ms);
	free(buf);
	return 0;
}
