/*
 * regex_posix - port test: the <regex.h> libmagic is built with must have
 * POSIX ERE semantics, with the flags softmagic.c uses
 * (REG_EXTENDED | REG_NEWLINE [| REG_ICASE]) in the C locale.
 *
 * The expected results are those of glibc, upstream's reference platform.
 * PCRE2's POSIX wrapper fails the first and fourth cases: it takes the
 * leftmost alternative instead of the longest match, and its [^x] matches
 * a newline under REG_NEWLINE, so a magic regex such as ^([^\t]+\t){11}
 * runs across lines.
 */
#include <regex.h>
#include <stdio.h>

static const struct {
	int icase;
	const char *pat, *subj;
	int so, eo;		/* -1: no match */
	const char *what;
} t[] = {
	{ 0, "a|ab", "ab", 0, 2, "alternation is leftmost-longest" },
	{ 0, "(a|ab)(c|bcd)", "abcd", 0, 4, "longest overall match" },
	{ 0, "(wee|week)(knights|night)", "weeknights", 0, 10, "POSIX classic" },
	{ 0, "a[^x]b", "a\nb", -1, -1, "REG_NEWLINE: [^x] excludes newline" },
	{ 0, "a.b", "a\nb", -1, -1, "REG_NEWLINE: . excludes newline" },
	{ 0, "^b", "a\nb", 2, 3, "REG_NEWLINE: ^ after a newline" },
	{ 0, "a$", "a\nb", 0, 1, "REG_NEWLINE: $ before a newline" },
	{ 0, "^([^\t]+\t){2}[0-9]+", "a\tb\nc\t1", -1, -1, "fields do not span lines" },
	{ 0, "[[:alpha:]]+", "caf\xe9", 0, 3, "C locale: byte 0xE9 is not alpha" },
	{ 1, "\xc9", "\xe9", -1, -1, "C locale: no case folding above ASCII" },
	{ 1, "ABC", "xabcx", 1, 4, "REG_ICASE" },
	{ 0, "[[:digit:]]{2,3}", "a12345", 1, 4, "bounded repetition" },
	{ 0, "a+?", "aaa", 0, 3, "+? is not a lazy quantifier" },
	{ 0, "[]a]+", "]a]", 0, 3, "] first in a bracket" },
	{ 0, "[^]a]", "]ab", 2, 3, "] first in a negated bracket" },
	{ 0, "[a-]+", "-a-", 0, 3, "- last in a bracket" },
	{ 0, "\\.[0-9]+$", "v1.25\n", 2, 5, "escaped dot, anchored" },
};

int
main(void)
{
	unsigned i, bad = 0;

	for (i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
		regex_t rx;
		regmatch_t m;
		int so = -1, eo = -1;

		if (regcomp(&rx, t[i].pat, REG_EXTENDED | REG_NEWLINE |
		    (t[i].icase ? REG_ICASE : 0)) != 0) {
			(void)printf("FAIL %s: does not compile\n", t[i].what);
			bad++;
			continue;
		}
		if (regexec(&rx, t[i].subj, 1, &m, 0) == 0) {
			so = (int)m.rm_so;
			eo = (int)m.rm_eo;
		}
		regfree(&rx);
		if (so != t[i].so || eo != t[i].eo) {
			(void)printf("FAIL %s: got %d:%d, want %d:%d\n",
			    t[i].what, so, eo, t[i].so, t[i].eo);
			bad++;
		} else
			(void)printf("ok   %s\n", t[i].what);
	}
	return bad != 0;
}
