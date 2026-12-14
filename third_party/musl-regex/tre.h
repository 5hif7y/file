/*
  tre-internal.h - TRE internal definitions

  Copyright (c) 2001-2009 Ville Laurikari <vl@iki.fi>
  All rights reserved.

  Redistribution and use in source and binary forms, with or without
  modification, are permitted provided that the following conditions
  are met:

    1. Redistributions of source code must retain the above copyright
       notice, this list of conditions and the following disclaimer.

    2. Redistributions in binary form must reproduce the above copyright
       notice, this list of conditions and the following disclaimer in the
       documentation and/or other materials provided with the distribution.

  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDER AND CONTRIBUTORS
  ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
  LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
  A PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT
  HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
  SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
  LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
  DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
  THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
  (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
  OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

*/

#include <regex.h>

/* file: musl marks internal symbols with a visibility attribute; here they are
   just prefixed (__tre_mem_*) and kept in a static library. */
#ifndef hidden
#define hidden
#endif

#include <stdint.h>

/* file: from musl's <limits.h>; not every C library has them. */
#ifndef CHARCLASS_NAME_MAX
#define CHARCLASS_NAME_MAX 14
#endif
#ifndef RE_DUP_MAX
#define RE_DUP_MAX 255
#endif
#include <wchar.h>
#include <wctype.h>

#undef  TRE_MBSTATE

/* file: only if the build has not defined it already */
#ifndef NDEBUG
#define NDEBUG
#endif

#define TRE_REGEX_T_FIELD __opaque
typedef int reg_errcode_t;

typedef wchar_t tre_char_t;

#define DPRINT(msg) do { } while(0)

#define elementsof(x)	( sizeof(x) / sizeof(x[0]) )

/*
 * file: libmagic runs every regex in the C locale (file_regcomp() and
 * file_regexec() in src/funcs.c switch to it), so this copy works on bytes
 * with the C locale's ASCII classes, whatever the C library: glibc's
 * mbtowc() rejects bytes >= 0x80 in the C locale (no match on binary
 * data), MSVC's iswalpha() says yes to Latin-1 letters. A byte is a
 * character 0..255, as in glibc's own regex in single-byte locales.
 * (musl's C locale maps bytes >= 0x80 to 0xDF80+b instead; same matches.)
 */
#include <ctype.h>
#include <string.h>

static inline int
file_tre_mbtowc(wchar_t *pwc, const char *s)
{
	*pwc = (wchar_t)(unsigned char)*s;
	return *s != 0;
}
#undef mbtowc
#define mbtowc(pwc, s, n) file_tre_mbtowc((pwc), (s))
#define tre_mbrtowc(pwc, s, n, ps) file_tre_mbtowc((pwc), (s))

typedef wint_t tre_cint_t;
#define TRE_CHAR_MAX 0xff

#define FILE_TRE_ASCII(f, c) ((unsigned long)(c) < 0x80 && f((int)(c)))
#define tre_isalnum(c)  FILE_TRE_ASCII(isalnum, c)
#define tre_isalpha(c)  FILE_TRE_ASCII(isalpha, c)
#define tre_isblank(c)  ((c) == ' ' || (c) == '\t')
#define tre_iscntrl(c)  FILE_TRE_ASCII(iscntrl, c)
#define tre_isdigit(c)  FILE_TRE_ASCII(isdigit, c)
#define tre_isgraph(c)  FILE_TRE_ASCII(isgraph, c)
#define tre_islower(c)  FILE_TRE_ASCII(islower, c)
#define tre_isprint(c)  FILE_TRE_ASCII(isprint, c)
#define tre_ispunct(c)  FILE_TRE_ASCII(ispunct, c)
#define tre_isspace(c)  FILE_TRE_ASCII(isspace, c)
#define tre_isupper(c)  FILE_TRE_ASCII(isupper, c)
#define tre_isxdigit(c) FILE_TRE_ASCII(isxdigit, c)

#define tre_tolower(c) ((unsigned long)(c) < 0x80 ? \
    (tre_cint_t)tolower((int)(c)) : (tre_cint_t)(c))
#define tre_toupper(c) ((unsigned long)(c) < 0x80 ? \
    (tre_cint_t)toupper((int)(c)) : (tre_cint_t)(c))
#define tre_strlen  wcslen

/* The POSIX classes of the C locale, by name ([[:alpha:]]); 0 = unknown. */
typedef int tre_ctype_t;

static inline tre_ctype_t
tre_ctype(const char *name)
{
	static const char names[][7] = { "alnum", "alpha", "blank", "cntrl",
	    "digit", "graph", "lower", "print", "punct", "space", "upper",
	    "xdigit" };
	int i;

	for (i = 0; i < (int)(sizeof(names) / sizeof(names[0])); i++)
		if (strcmp(name, names[i]) == 0)
			return i + 1;
	return 0;
}

static inline int
tre_isctype(tre_cint_t c, tre_ctype_t class)
{
	switch (class) {
	case 1: return tre_isalnum(c);
	case 2: return tre_isalpha(c);
	case 3: return tre_isblank(c);
	case 4: return tre_iscntrl(c);
	case 5: return tre_isdigit(c);
	case 6: return tre_isgraph(c);
	case 7: return tre_islower(c);
	case 8: return tre_isprint(c);
	case 9: return tre_ispunct(c);
	case 10: return tre_isspace(c);
	case 11: return tre_isupper(c);
	case 12: return tre_isxdigit(c);
	default: return 0;
	}
}

/* Returns number of bytes to add to (char *)ptr to make it
   properly aligned for the type. */
/* file: musl aligns to `long', which is pointer-sized on LP64 only. On
   LLP64 (Win64) long is 4 bytes, so align to a pointer instead; the
   buffers carved this way hold pointers. Same result on LP64. */
#define ALIGN(ptr, type) \
  ((((uintptr_t)(ptr)) % sizeof(void *)) \
   ? (sizeof(void *) - (((uintptr_t)(ptr)) % sizeof(void *))) \
   : 0)

#undef MAX
#undef MIN
#define MAX(a, b) (((a) >= (b)) ? (a) : (b))
#define MIN(a, b) (((a) <= (b)) ? (a) : (b))

/* TNFA transition type. A TNFA state is an array of transitions,
   the terminator is a transition with NULL `state'. */
typedef struct tnfa_transition tre_tnfa_transition_t;

struct tnfa_transition {
  /* Range of accepted characters. */
  tre_cint_t code_min;
  tre_cint_t code_max;
  /* Pointer to the destination state. */
  tre_tnfa_transition_t *state;
  /* ID number of the destination state. */
  int state_id;
  /* -1 terminated array of tags (or NULL). */
  int *tags;
  /* Assertion bitmap. */
  int assertions;
  /* Assertion parameters. */
  union {
    /* Character class assertion. */
    tre_ctype_t class;
    /* Back reference assertion. */
    int backref;
  } u;
  /* Negative character class assertions. */
  tre_ctype_t *neg_classes;
};


/* Assertions. */
#define ASSERT_AT_BOL		  1   /* Beginning of line. */
#define ASSERT_AT_EOL		  2   /* End of line. */
#define ASSERT_CHAR_CLASS	  4   /* Character class in `class'. */
#define ASSERT_CHAR_CLASS_NEG	  8   /* Character classes in `neg_classes'. */
#define ASSERT_AT_BOW		 16   /* Beginning of word. */
#define ASSERT_AT_EOW		 32   /* End of word. */
#define ASSERT_AT_WB		 64   /* Word boundary. */
#define ASSERT_AT_WB_NEG	128   /* Not a word boundary. */
#define ASSERT_BACKREF		256   /* A back reference in `backref'. */
#define ASSERT_LAST		256

/* Tag directions. */
typedef enum {
  TRE_TAG_MINIMIZE = 0,
  TRE_TAG_MAXIMIZE = 1
} tre_tag_direction_t;

/* Instructions to compute submatch register values from tag values
   after a successful match.  */
struct tre_submatch_data {
  /* Tag that gives the value for rm_so (submatch start offset). */
  int so_tag;
  /* Tag that gives the value for rm_eo (submatch end offset). */
  int eo_tag;
  /* List of submatches this submatch is contained in. */
  int *parents;
};

typedef struct tre_submatch_data tre_submatch_data_t;


/* TNFA definition. */
typedef struct tnfa tre_tnfa_t;

struct tnfa {
  tre_tnfa_transition_t *transitions;
  unsigned int num_transitions;
  tre_tnfa_transition_t *initial;
  tre_tnfa_transition_t *final;
  tre_submatch_data_t *submatch_data;
  char *firstpos_chars;
  int first_char;
  unsigned int num_submatches;
  tre_tag_direction_t *tag_directions;
  int *minimal_tags;
  int num_tags;
  int num_minimals;
  int end_tag;
  int num_states;
  int cflags;
  int have_backrefs;
  int have_approx;
};

/* from tre-mem.h: */

#define TRE_MEM_BLOCK_SIZE 1024

typedef struct tre_list {
  void *data;
  struct tre_list *next;
} tre_list_t;

typedef struct tre_mem_struct {
  tre_list_t *blocks;
  tre_list_t *current;
  char *ptr;
  size_t n;
  int failed;
  void **provided;
} *tre_mem_t;

#define tre_mem_new_impl   __tre_mem_new_impl
#define tre_mem_alloc_impl __tre_mem_alloc_impl
#define tre_mem_destroy    __tre_mem_destroy

hidden tre_mem_t tre_mem_new_impl(int provided, void *provided_block);
hidden void *tre_mem_alloc_impl(tre_mem_t mem, int provided, void *provided_block,
                                int zero, size_t size);

/* Returns a new memory allocator or NULL if out of memory. */
#define tre_mem_new()  tre_mem_new_impl(0, NULL)

/* Allocates a block of `size' bytes from `mem'.  Returns a pointer to the
   allocated block or NULL if an underlying malloc() failed. */
#define tre_mem_alloc(mem, size) tre_mem_alloc_impl(mem, 0, NULL, 0, size)

/* Allocates a block of `size' bytes from `mem'.  Returns a pointer to the
   allocated block or NULL if an underlying malloc() failed.  The memory
   is set to zero. */
#define tre_mem_calloc(mem, size) tre_mem_alloc_impl(mem, 0, NULL, 1, size)

#ifdef TRE_USE_ALLOCA
/* alloca() versions.  Like above, but memory is allocated with alloca()
   instead of malloc(). */

#define tre_mem_newa() \
  tre_mem_new_impl(1, alloca(sizeof(struct tre_mem_struct)))

#define tre_mem_alloca(mem, size)					      \
  ((mem)->n >= (size)							      \
   ? tre_mem_alloc_impl((mem), 1, NULL, 0, (size))			      \
   : tre_mem_alloc_impl((mem), 1, alloca(TRE_MEM_BLOCK_SIZE), 0, (size)))
#endif /* TRE_USE_ALLOCA */


/* Frees the memory allocator and all memory allocated with it. */
hidden void tre_mem_destroy(tre_mem_t mem);

#define xmalloc malloc
#define xcalloc calloc
#define xfree free
#define xrealloc realloc

